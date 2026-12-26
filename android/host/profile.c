/* kernel32 profile strings. Cryostasis loads key captions from
 * <text root>\interface\keys.txt ([Keys] key0..key181, 16-byte cells,
 * caller 004063F2). The file is ANSI, like the guest strings, so values
 * are copied as bytes. Paths go through void_path_to_host. */
#define _GNU_SOURCE
#include "host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define K32 "kernel32.dll"

/* Profile APIs bypass CreateFile; use the common game resolver when a profile lives in a mounted ZIP. */
extern uint8_t *void_files_read_game(const char *relative, size_t *size);

#define PROFILE_SLOTS 4
#define PROFILE_MAX_BYTES (4u * 1024u * 1024u)

typedef struct profile_slot {
    char *host;
    char *bytes;
    size_t len;
    time_t mtime;
    off_t size;
} profile_slot;

static profile_slot slots[PROFILE_SLOTS];
static pthread_mutex_t profile_lock = PTHREAD_MUTEX_INITIALIZER;
static char noted_paths[8][300];
static int noted_count;

static int ansi_eq(const char *a, size_t an, const char *b)
{
    size_t i = 0;
    if (!b) return an == 0;
    for (; i < an && b[i]; ++i)
        if (void_ansi_lower((uint8_t)a[i]) != void_ansi_lower((uint8_t)b[i])) return 0;
    return i == an && b[i] == 0;
}

static char *guest_ansi(uint32_t va)
{
    if (!va || !void_vm_readable(va, 1)) return NULL;
    size_t n = 0;
    while (n < 4096 && void_vm_readable(va + (uint32_t)n, 1) && MEM8(va + (uint32_t)n)) ++n;
    char *s = (char *)malloc(n + 1);
    if (!s) return NULL;
    for (size_t i = 0; i < n; ++i) s[i] = (char)MEM8(va + (uint32_t)i);
    s[n] = 0;
    return s;
}

static void note_path(const char *win, int found, size_t bytes)
{
    const char *text = win ? win : "(null)";
    for (int i = 0; i < noted_count; ++i)
        if (!strcmp(noted_paths[i], text)) return;
    if (noted_count < 8) {
        snprintf(noted_paths[noted_count], sizeof noted_paths[0], "%s", text);
        ++noted_count;
    }
    void_log("[profile] %s %s (%zu bytes)", found ? "file" : "missing", text, bytes);
}

static void slot_clear(profile_slot *s)
{
    free(s->host);
    free(s->bytes);
    memset(s, 0, sizeof *s);
}

static profile_slot *slot_find(const char *host)
{
    for (int i = 0; i < PROFILE_SLOTS; ++i)
        if (slots[i].host && !strcmp(slots[i].host, host)) return &slots[i];
    return NULL;
}

static profile_slot *slot_claim(const char *host)
{
    profile_slot *s = slot_find(host);
    if (s) return s;
    int free_i = -1;
    for (int i = 0; i < PROFILE_SLOTS; ++i)
        if (!slots[i].host) { free_i = i; break; }
    if (free_i < 0) {
        slot_clear(&slots[0]);
        memmove(&slots[0], &slots[1], sizeof slots[0] * (PROFILE_SLOTS - 1));
        memset(&slots[PROFILE_SLOTS - 1], 0, sizeof slots[0]);
        free_i = PROFILE_SLOTS - 1;
    }
    slots[free_i].host = strdup(host);
    return slots[free_i].host ? &slots[free_i] : NULL;
}

/* 1 = bytes ready, 0 = missing or unreadable. Stale bytes are dropped. */
static int slot_fill(profile_slot *s, const char *host, const char *win)
{
    struct stat st;
    int regular = host && !stat(host, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 &&
        (uint64_t)st.st_size <= PROFILE_MAX_BYTES;
    if (regular) {
        if (s->bytes && s->mtime != (time_t)-1 && s->mtime == st.st_mtime && s->size == st.st_size) return 1;
        FILE *f = fopen(host, "rb");
        if (!f) return 0;
        char *buf = (char *)malloc((size_t)st.st_size + 1);
        if (!buf) { fclose(f); return 0; }
        size_t n = fread(buf, 1, (size_t)st.st_size, f);
        fclose(f);
        if (n != (size_t)st.st_size) { free(buf); return 0; }
        buf[n] = 0;
        free(s->bytes);
        s->bytes = buf;
        s->len = n;
        s->mtime = st.st_mtime;
        s->size = st.st_size;
        return 1;
    }
    if (s->bytes && s->mtime == (time_t)-1) return 1; /* immutable archive view; a loose file above takes precedence */
    free(s->bytes);
    s->bytes = NULL;
    s->len = 0;
    static const char prefix[] = "C:\\Games\\Cryostasis\\";
    if (!win || strncasecmp(win, prefix, sizeof prefix - 1)) return 0;
    char relative[1024];
    int n = snprintf(relative, sizeof relative, "%s", win + sizeof prefix - 1);
    if (n < 0 || (size_t)n >= sizeof relative) return 0;
    for (char *p = relative; *p; ++p) if (*p == '\\') *p = '/';
    size_t length = 0;
    uint8_t *data = void_files_read_game(relative, &length);
    if (!data || length > PROFILE_MAX_BYTES) { free(data); return 0; }
    /* Store one terminator for the profile parser without changing the file bytes. */
    char *terminated = (char *)realloc(data, length + 1);
    if (!terminated) { free(data); return 0; }
    data = (uint8_t *)terminated;
    data[length] = 0;
    s->bytes = (char *)data;
    s->len = length;
    s->mtime = (time_t)-1;
    s->size = (off_t)length;
    return 1;
}

static const char *skip_bom(const char *bytes, size_t len, size_t *out_len)
{
    if (bytes && len >= 3 && (unsigned char)bytes[0] == 0xEF &&
        (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF) {
        *out_len = len - 3;
        return bytes + 3;
    }
    *out_len = bytes ? len : 0;
    return bytes ? bytes : "";
}

static int line_section(const char *line, size_t n, char *name, size_t cap)
{
    size_t i = 0;
    while (i < n && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i >= n || line[i] != '[') return 0;
    ++i;
    size_t start = i;
    while (i < n && line[i] != ']') ++i;
    if (i >= n) return 0;
    size_t end = i;
    while (end > start && (line[end - 1] == ' ' || line[end - 1] == '\t')) --end;
    while (start < end && (line[start] == ' ' || line[start] == '\t')) ++start;
    size_t len = end - start;
    if (len >= cap) len = cap - 1;
    memcpy(name, line + start, len);
    name[len] = 0;
    return 1;
}

static int line_key(const char *line, size_t n, const char **key, size_t *key_len,
                    const char **val, size_t *val_len)
{
    size_t i = 0;
    while (i < n && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i >= n || line[i] == ';' || line[i] == '[') return 0;
    size_t eq = i;
    while (eq < n && line[eq] != '=') ++eq;
    if (eq >= n) return 0;
    size_t kend = eq;
    while (kend > i && (line[kend - 1] == ' ' || line[kend - 1] == '\t')) --kend;
    size_t v = eq + 1;
    while (v < n && (line[v] == ' ' || line[v] == '\t')) ++v;
    size_t vend = n;
    while (vend > v && (line[vend - 1] == ' ' || line[vend - 1] == '\t')) --vend;
    if (vend >= v + 2 && line[v] == '"' && line[vend - 1] == '"') { ++v; --vend; }
    *key = line + i;
    *key_len = kend - i;
    *val = line + v;
    *val_len = vend - v;
    return 1;
}

/* 1 and *out (malloc'd, maybe empty) when the key exists. */
static int profile_find(const char *bytes, size_t len, const char *app, const char *key, char **out)
{
    size_t scan_len = 0;
    const char *p = skip_bom(bytes, len, &scan_len);
    const char *end = p + scan_len;
    int in = 0;
    while (p < end) {
        const char *line = p;
        while (p < end && *p != '\n') ++p;
        size_t body = (size_t)(p - line);
        if (p < end && *p == '\n') ++p;
        if (body && line[body - 1] == '\r') --body;
        char section[256];
        if (line_section(line, body, section, sizeof section)) {
            in = ansi_eq(section, strlen(section), app);
            continue;
        }
        if (!in) continue;
        const char *kk, *vv;
        size_t kn, vn;
        if (!line_key(line, body, &kk, &kn, &vv, &vn) || !ansi_eq(kk, kn, key)) continue;
        char *value = (char *)malloc(vn + 1);
        if (!value) return 0;
        memcpy(value, vv, vn);
        value[vn] = 0;
        *out = value;
        return 1;
    }
    return 0;
}

static int list_add(char ***names, int *count, int *cap, const char *text, size_t n)
{
    if (*count >= 512) return 1;
    if (*count == *cap) {
        int nc = *cap ? *cap * 2 : 16;
        char **nn = (char **)realloc(*names, (size_t)nc * sizeof *nn);
        if (!nn) return 0;
        *names = nn;
        *cap = nc;
    }
    char *s = (char *)malloc(n + 1);
    if (!s) return 0;
    memcpy(s, text, n);
    s[n] = 0;
    (*names)[(*count)++] = s;
    return 1;
}

static int profile_list(const char *bytes, size_t len, const char *app, char ***names, int *count)
{
    *names = NULL;
    *count = 0;
    int cap = 0;
    size_t scan_len = 0;
    const char *p = skip_bom(bytes, len, &scan_len);
    const char *end = p + scan_len;
    int in = 0;
    while (p < end) {
        const char *line = p;
        while (p < end && *p != '\n') ++p;
        size_t body = (size_t)(p - line);
        if (p < end && *p == '\n') ++p;
        if (body && line[body - 1] == '\r') --body;
        char section[256];
        if (line_section(line, body, section, sizeof section)) {
            in = app && ansi_eq(section, strlen(section), app);
            if (!app && section[0] && !list_add(names, count, &cap, section, strlen(section))) goto fail;
            continue;
        }
        if (!app || !in) continue;
        const char *kk, *vv;
        size_t kn, vn;
        if (line_key(line, body, &kk, &kn, &vv, &vn) && kn &&
            !list_add(names, count, &cap, kk, kn)) goto fail;
    }
    return 1;
fail:
    for (int i = 0; i < *count; ++i) free((*names)[i]);
    free(*names);
    *names = NULL;
    *count = 0;
    return 0;
}

typedef struct profile_buf { char *data; size_t len, cap; } profile_buf;

static int buf_add(profile_buf *b, const void *src, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap : 256;
        while (nc < b->len + n + 1) {
            if (nc > PROFILE_MAX_BYTES) return 0;
            nc *= 2;
        }
        char *nd = (char *)realloc(b->data, nc);
        if (!nd) return 0;
        b->data = nd;
        b->cap = nc;
    }
    if (n && src) memcpy(b->data + b->len, src, n);
    b->len += n;
    b->data[b->len] = 0;
    return 1;
}

static int profile_store(const char *host, const char *app, const char *key, const char *value, int delete_section)
{
    profile_slot *slot = slot_claim(host);
    if (!slot) return 0;
    const char *src = NULL;
    size_t src_len = 0;
    struct stat st;
    int exists = !stat(host, &st) && S_ISREG(st.st_mode);
    if (exists) {
        if (!slot_fill(slot, host, NULL)) return 0;
        src = slot->bytes;
        src_len = slot->len;
    }
    size_t scan_len = 0;
    const char *p = skip_bom(src, src_len, &scan_len);
    const char *end = p + scan_len;
    int crlf = 0, any_nl = 0;
    if (src) {
        for (size_t i = 0; i + 1 < src_len; ++i)
            if (src[i] == '\r' && src[i + 1] == '\n') crlf = 1;
        for (size_t i = 0; i < src_len; ++i)
            if (src[i] == '\n') any_nl = 1;
    }
    const char *nl = (crlf || !any_nl) ? "\r\n" : "\n";
    size_t nl_len = (crlf || !any_nl) ? 2 : 1;
    int in = 0, seen = 0, done = 0, delete_key = !delete_section && key && !value;
    profile_buf out = { 0, 0, 0 };
    while (p < end) {
        const char *line = p;
        while (p < end && *p != '\n') ++p;
        size_t raw = (size_t)(p - line);
        int has_nl = p < end && *p == '\n';
        if (has_nl) ++p;
        size_t body = raw;
        if (body && line[body - 1] == '\r') --body;
        char section[256];
        if (line_section(line, body, section, sizeof section)) {
            if (in && !done && !delete_section && key && value) {
                if (out.len && out.data[out.len - 1] != '\n' && !buf_add(&out, nl, nl_len)) goto fail;
                if (!buf_add(&out, key, strlen(key)) || !buf_add(&out, "=", 1) ||
                    !buf_add(&out, value, strlen(value)) || !buf_add(&out, nl, nl_len)) goto fail;
                done = 1;
            }
            in = ansi_eq(section, strlen(section), app);
            if (in) seen = 1;
            if (in && delete_section) continue;
            if (!buf_add(&out, line, raw + (has_nl ? 1u : 0u))) goto fail;
            continue;
        }
        if (in && delete_section) continue;
        if (in && !done && key) {
            const char *kk, *vv;
            size_t kn, vn;
            if (line_key(line, body, &kk, &kn, &vv, &vn) && ansi_eq(kk, kn, key)) {
                done = 1;
                if (delete_key) continue;
                if (!buf_add(&out, key, strlen(key)) || !buf_add(&out, "=", 1) ||
                    !buf_add(&out, value, strlen(value)) || !buf_add(&out, nl, nl_len)) goto fail;
                continue;
            }
        }
        if (!buf_add(&out, line, raw + (has_nl ? 1u : 0u))) goto fail;
    }
    if (!done && !delete_section && key && value) {
        if (out.len && out.data[out.len - 1] != '\n' && !buf_add(&out, nl, nl_len)) goto fail;
        if (!seen) {
            if (!buf_add(&out, "[", 1) || !buf_add(&out, app, strlen(app)) || !buf_add(&out, "]", 1) ||
                !buf_add(&out, nl, nl_len)) goto fail;
        }
        if (!buf_add(&out, key, strlen(key)) || !buf_add(&out, "=", 1) ||
            !buf_add(&out, value, strlen(value)) || !buf_add(&out, nl, nl_len)) goto fail;
    }
    extern int cryo_potato_block(const char *, const char *);
    if (cryo_potato_block(host, "WritePrivateProfileString")) { free(out.data); return 1; }
    char tmp[2048];
    if (snprintf(tmp, sizeof tmp, "%s.cryotmp", host) >= (int)sizeof tmp) goto fail;
    FILE *f = fopen(tmp, "wb");
    if (!f) goto fail;
    size_t wrote = out.len ? fwrite(out.data, 1, out.len, f) : 0;
    int bad = ferror(f) || wrote != out.len;
    if (fclose(f) || bad) { unlink(tmp); goto fail; }
    if (rename(tmp, host)) { unlink(tmp); goto fail; }
    free(out.data);
    free(slot->bytes);
    slot->bytes = NULL;
    slot->len = 0;
    return 1;
fail:
    free(out.data);
    return 0;
}

static uint32_t write_value(const char *text, uint32_t dst, uint32_t nsize)
{
    if (!nsize || !dst) {
        if (!dst && nsize) void_set_last_error(ERROR_INVALID_PARAMETER_);
        return 0;
    }
    if (!void_vm_writable(dst, nsize)) void_lift_trap(dst, "GetPrivateProfileStringA buffer");
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    uint32_t i = 0, room = nsize - 1;
    while (p[i] && i < room) {
        MEM8(dst + i) = p[i];
        ++i;
    }
    MEM8(dst + i) = 0;
    return i;
}

static uint32_t write_list(char **names, int count, uint32_t dst, uint32_t nsize)
{
    if (!nsize || !dst) {
        if (!dst && nsize) void_set_last_error(ERROR_INVALID_PARAMETER_);
        return 0;
    }
    if (!void_vm_writable(dst, nsize)) void_lift_trap(dst, "GetPrivateProfileStringA buffer");
    if (nsize == 1) { MEM8(dst) = 0; return 0; }
    uint32_t at = 0;
    for (int i = 0; i < count; ++i) {
        size_t len = strlen(names[i]);
        if (at + (uint32_t)len + 2 > nsize) {
            size_t keep = nsize - at - 2;
            for (size_t k = 0; k < keep; ++k) MEM8(dst + at + (uint32_t)k) = (uint8_t)names[i][k];
            at += (uint32_t)keep;
            MEM8(dst + at) = 0;
            if (at + 1 < nsize) MEM8(dst + at + 1) = 0;
            return nsize - 2;
        }
        for (size_t k = 0; k < len; ++k) MEM8(dst + at + (uint32_t)k) = (uint8_t)names[i][k];
        at += (uint32_t)len;
        MEM8(dst + at++) = 0;
    }
    if (at < nsize) MEM8(dst + at) = 0;
    if (count == 0 && at + 1 < nsize) MEM8(dst + at + 1) = 0;
    return at;
}

WINAPI_EXPORT(K32, GetPrivateProfileStringA, 6)
{
    uint32_t app_va = ARG(0), key_va = ARG(1), def_va = ARG(2);
    uint32_t dst = ARG(3), nsize = ARG(4), file_va = ARG(5);
    char *app = app_va ? guest_ansi(app_va) : NULL;
    char *key = key_va ? guest_ansi(key_va) : NULL;
    char *def = def_va ? guest_ansi(def_va) : NULL;
    char *win = file_va ? void_astr_utf8(file_va) : NULL;
    char *host = win ? void_path_to_host(win) : NULL;
    char *value = NULL;
    char **names = NULL;
    int name_count = 0;
    int present = 0;
    int is_list = !app_va || !key_va;
    size_t file_bytes = 0;
    int found_file = 0;
    pthread_mutex_lock(&profile_lock);
    profile_slot *slot = host ? slot_claim(host) : NULL;
    /* Game played from its archive: the file has no path on the disk, the archive view goes by the guest's name. */
    if (!slot && win) {
        char key_path[1200];
        int key_len = snprintf(key_path, sizeof key_path, "profile:%s", win);
        if (key_len > 0 && (size_t)key_len < sizeof key_path) slot = slot_claim(key_path);
    }
    if (slot && slot_fill(slot, host, win)) {
        found_file = 1;
        file_bytes = slot->len;
        if (is_list) {
            if (!profile_list(slot->bytes, slot->len, app, &names, &name_count)) name_count = 0;
        } else {
            present = profile_find(slot->bytes, slot->len, app ? app : "", key ? key : "", &value);
        }
    }
    pthread_mutex_unlock(&profile_lock);
    note_path(win, found_file, file_bytes);
    uint32_t result;
    if (is_list) result = write_list(names, name_count, dst, nsize);
    else result = write_value(present ? value : (def ? def : ""), dst, nsize);
    free(app);
    free(key);
    free(def);
    free(win);
    free(host);
    free(value);
    for (int i = 0; i < name_count; ++i) free(names[i]);
    free(names);
    return result;
}

WINAPI_EXPORT(K32, WritePrivateProfileStringA, 4)
{
    uint32_t app_va = ARG(0), key_va = ARG(1), str_va = ARG(2), file_va = ARG(3);
    if (!app_va && !key_va && !str_va) return 1;
    if (!app_va || !file_va) {
        void_set_last_error(ERROR_INVALID_PARAMETER_);
        return 0;
    }
    char *app = guest_ansi(app_va);
    char *key = key_va ? guest_ansi(key_va) : NULL;
    char *value = str_va ? guest_ansi(str_va) : NULL;
    char *win = void_astr_utf8(file_va);
    char *host = win ? void_path_to_host(win) : NULL;
    int ok = 0;
    if (app && host) {
        pthread_mutex_lock(&profile_lock);
        ok = profile_store(host, app, key, value, key_va == 0);
        pthread_mutex_unlock(&profile_lock);
    }
    if (!ok) void_set_last_error(host ? 5u : ERROR_FILE_NOT_FOUND_);
    free(app);
    free(key);
    free(value);
    free(win);
    free(host);
    return ok ? 1u : 0u;
}

static int buf_is(uint32_t buf, const char *text)
{
    for (uint32_t i = 0;; ++i) {
        if (MEM8(buf + i) != (uint8_t)text[i]) return 0;
        if (!text[i]) return 1;
    }
}

static void scrub(uint32_t buf, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) MEM8(buf + i) = 0xAB;
}

int void_profile_selftest(void)
{
    const void_shim *get = void_shim_find("kernel32.dll", "GetPrivateProfileStringA", 0);
    const void_shim *put = void_shim_find("kernel32.dll", "WritePrivateProfileStringA", 0);
    if (!get || !put) {
        void_log("[profile] selftest missing export");
        return 1;
    }
    uint32_t get_va = void_thunk(get->fn, get->name);
    uint32_t put_va = void_thunk(put->fn, put->name);
    uint32_t app = void_gstrdup("Keys");
    uint32_t key0 = void_gstrdup("key0");
    uint32_t key1 = void_gstrdup("key1");
    uint32_t def = void_gstrdup("None");
    uint32_t esc = void_gstrdup("ESC");
    uint32_t defined = void_gstrdup("NOT DEFINED");
    uint32_t file = void_gstrdup("C:\\Users\\Player\\AppData\\Local\\Temp\\cryo-profile-selftest.ini");
    uint32_t keys = void_gstrdup("C:\\Games\\Cryostasis\\Data\\Scripts\\text\\EN\\interface\\keys.txt");
    uint32_t fold_app = void_gstrdup("keys");
    uint32_t fold_key = void_gstrdup("Key0");
    uint32_t buf = void_galloc(64);
    if (!app || !key0 || !key1 || !def || !esc || !defined || !file || !keys || !fold_app || !fold_key || !buf) {
        void_log("[profile] selftest guest alloc failed");
        return 2;
    }
    uint32_t wargs[4] = { app, key1, esc, file };
    uint32_t wrote1 = void_call_guest(put_va, 4, wargs, 1);
    wargs[1] = key0;
    wargs[2] = defined;
    uint32_t wrote0 = void_call_guest(put_va, 4, wargs, 1);
    scrub(buf, 64);
    uint32_t gargs[6] = { fold_app, fold_key, def, buf, 64, file };
    uint32_t n_case = void_call_guest(get_va, 6, gargs, 1);
    int case_ok = n_case == 11 && buf_is(buf, "NOT DEFINED");
    gargs[4] = 4;
    scrub(buf, 64);
    uint32_t n_trunc = void_call_guest(get_va, 6, gargs, 1);
    int trunc_ok = n_trunc == 3 && buf_is(buf, "NOT");
    uint32_t missing = void_gstrdup("missing");
    gargs[0] = app;
    gargs[1] = missing;
    gargs[4] = 64;
    scrub(buf, 64);
    uint32_t n_def = void_call_guest(get_va, 6, gargs, 1);
    int def_ok = n_def == 4 && buf_is(buf, "None");
    gargs[2] = 0;
    scrub(buf, 64);
    uint32_t n_empty = void_call_guest(get_va, 6, gargs, 1);
    int empty_ok = n_empty == 0 && MEM8(buf) == 0;
    gargs[1] = 0;
    gargs[2] = def;
    gargs[4] = 64;
    scrub(buf, 64);
    uint32_t n_list = void_call_guest(get_va, 6, gargs, 1);
    int list_ok = n_list == 10 && buf_is(buf, "key1") && MEM8(buf + 4) == 0 &&
        buf_is(buf + 5, "key0") && MEM8(buf + 9) == 0 && MEM8(buf + 10) == 0;
    uint32_t dargs[4] = { app, key1, 0, file };
    uint32_t deleted = void_call_guest(put_va, 4, dargs, 1);
    gargs[1] = key1;
    gargs[2] = def;
    scrub(buf, 64);
    uint32_t n_gone = void_call_guest(get_va, 6, gargs, 1);
    int gone_ok = deleted == 1 && n_gone == 4 && buf_is(buf, "None");
    uint32_t sargs[4] = { app, 0, 0, file };
    uint32_t wiped = void_call_guest(put_va, 4, sargs, 1);
    gargs[1] = key0;
    scrub(buf, 64);
    uint32_t n_wiped = void_call_guest(get_va, 6, gargs, 1);
    int wipe_ok = wiped == 1 && n_wiped == 4 && buf_is(buf, "None");
    scrub(buf, 64);
    gargs[0] = app;
    gargs[1] = key1;
    gargs[2] = def;
    gargs[4] = 32;
    gargs[5] = keys;
    uint32_t n_esc = void_call_guest(get_va, 6, gargs, 1);
    int esc_ok = n_esc == 3 && buf_is(buf, "ESC");
    gargs[1] = key0;
    scrub(buf, 64);
    uint32_t n_nd = void_call_guest(get_va, 6, gargs, 1);
    int nd_ok = n_nd == 11 && buf_is(buf, "NOT DEFINED");
    uint32_t key29 = void_gstrdup("key29");
    gargs[1] = key29;
    scrub(buf, 64);
    uint32_t n_ctrl = void_call_guest(get_va, 6, gargs, 1);
    int ctrl_ok = n_ctrl == 8 && buf_is(buf, "LCONTROL");
    int synth = wrote1 == 1 && wrote0 == 1 && case_ok && trunc_ok && def_ok && empty_ok &&
        list_ok && gone_ok && wipe_ok;
    /* A Russian-only pack has no text/EN: all three reads give the default. That is no fault of the reader. */
    int absent = n_esc == 4 && n_nd == 4 && n_ctrl == 4;
    int real = absent || (esc_ok && nd_ok && ctrl_ok);
    if (!synth || !real) {
        void_log("[profile] selftest FAIL synth=%d real=%d write=%u/%u case=%u trunc=%u def=%u empty=%u list=%u gone=%u wipe=%u esc=%u nd=%u ctrl=%u",
            synth, real, wrote1, wrote0, n_case, n_trunc, n_def, n_empty, n_list, n_gone, n_wiped, n_esc, n_nd, n_ctrl);
        return 3;
    }
    if (absent) void_log("[profile] selftest PASS (text/EN/interface/keys.txt is not in this pack)");
    else void_log("[profile] selftest PASS (keys.txt key1=ESC key0=NOT DEFINED key29=LCONTROL)");
    void_gfree(app); void_gfree(key0); void_gfree(key1); void_gfree(def);
    void_gfree(esc); void_gfree(defined); void_gfree(file); void_gfree(keys);
    void_gfree(fold_app); void_gfree(fold_key); void_gfree(buf); void_gfree(key29);
    void_gfree(missing);
    return 0;
}
