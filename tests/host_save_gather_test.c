#define _GNU_SOURCE
/* The writes of a save, gathered and one by one: the same random calls through the shipped Win32 entries in two
 * processes, every result and the bytes of every file compared. Needs Linux or Android (tests/run_save_gather_test.py). */
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include "../android/host/files.c"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s (errno %d)\n", __LINE__, #x, errno); _exit(1); } } while (0)
#define MEMORY 8000000u        /* with GAME_READY */
uint32_t g_eax, g_edx, g_ecx, g_esp;
ptrdiff_t g_mem_base;
int void_verbose;
static void_object *handles[8];
static uint32_t last_error, gathered_files, gathered_pieces, gathered_calls, one_by_one, checked;
void_object *void_handle_get(uint32_t h, int kind) { return h >= 1 && h <= 8 && handles[h - 1] && handles[h - 1]->kind == kind ? handles[h - 1] : NULL; }
void_object *void_object_new(int kind, size_t n) { void_object *o = calloc(1, sizeof *o); CHECK(o); o->refs = 1; o->kind = kind; o->data = calloc(1, n); CHECK(o->data); return o; }
uint32_t void_handle_new(void_object *o) { for (uint32_t i = 0; i < 8; ++i) if (!handles[i]) { handles[i] = o; return i + 1; } CHECK(0); return 0; }
uint32_t void_handle_dup(uint32_t h) { void_object *o = handles[h - 1]; CHECK(o); ++o->refs; return void_handle_new(o); }
int void_handle_close(uint32_t h) { void_object *o = handles[h - 1]; CHECK(o); handles[h - 1] = NULL; if (--o->refs) return 1; if (o->destroy) o->destroy(o); free(o->data); free(o); return 1; }
void void_set_last_error(uint32_t e) { last_error = e; }
uint32_t void_get_last_error(void) { return last_error; }
static unsigned handed_over;
void void_blocking_begin(void) { ++handed_over; }
void void_blocking_end(void) {}
#include "host_file_trace_stubs.h"
void void_machine_offer_audio(void) {}
void void_perf_add_calls(int kind, uint64_t calls, uint64_t bytes) { (void)kind; (void)calls; (void)bytes; }
int void_vm_writable(uint32_t a, uint32_t n) { return a < MEMORY && n <= MEMORY - a; }
int void_vm_readable(uint32_t a, uint32_t n) { return void_vm_writable(a, n); }
uint64_t void_perf_now_ns(void) { return 0; }
void void_perf_add(int kind, uint64_t ns, uint64_t bytes) { (void)kind; (void)ns; (void)bytes; }
void void_log(const char *fmt, ...)
{
    if (!strncmp(fmt, "[save] check of", 15)) {
        va_list ap; va_start(ap, fmt);
        (void)va_arg(ap, const char *); (void)va_arg(ap, long long);
        ++checked; CHECK(!strcmp(va_arg(ap, const char *), "EQUAL"));
        va_end(ap);
    }
    if (strncmp(fmt, "[save] %s: %u writes", 20)) return;
    va_list ap; va_start(ap, fmt);
    (void)va_arg(ap, const char *);
    ++gathered_files; gathered_pieces += va_arg(ap, uint32_t); gathered_calls += va_arg(ap, uint32_t);
    va_end(ap);
}
int void_obb_read(const char *p, void **d, size_t *n) { (void)p; (void)d; (void)n; return -1; }
char *void_astr_utf8(uint32_t va) { return strdup((const char *)GPTR(va)); }
char *void_wstr_utf8(uint32_t va) { (void)va; return NULL; }
uint32_t void_utf8_to_ga(const char *s, uint32_t out, uint32_t cap) { if (cap) snprintf((char *)GPTR(out), cap, "%s", s); return out; }
uint32_t void_utf8_to_gw(const char *s, uint32_t out, uint32_t cap) { (void)s; (void)cap; return out; }
int void_obb_stat(const char *p, struct stat *s) { (void)p; (void)s; return -1; }
int void_obb_list(const char *p, unsigned i, char *n, size_t c, int *d, struct stat *s) { (void)p; (void)i; (void)n; (void)c; (void)d; (void)s; return 1; }
int void_obb_lookup(const char *p, obb_file *o) { (void)p; (void)o; return -1; }
const zm_entry *zm_find(const zm_mount *m, const char *p) { (void)m; (void)p; return NULL; }
int zm_list(const zm_mount *m, const char *p, int (*v)(const zm_entry *, void *), void *u) { (void)m; (void)p; (void)v; (void)u; return 0; }
int zm_fd(const zm_mount *m) { (void)m; return -1; }
long long zm_pread(const zm_mount *m, const zm_entry *e, void *b, size_t n, uint64_t a) { (void)m; (void)e; (void)b; (void)n; (void)a; return -1; }
int void_cryo_aspect_fix_enabled(void) { return 0; }

static uint64_t rng;
static unsigned kills = 300;
static uint32_t rnd(uint32_t n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)((rng >> 11) % n); }
static uint64_t hash(const void *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; ++i) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull; return h; }
#define NAME 0x4000u
#define OUT 0x5000u
#define DATA 0x10000u
#define BACK 0x100000u

static uint32_t open_file(const char *name, uint32_t access, uint32_t how)
{
    snprintf((char *)GPTR(NAME), 256, "C:\\Games\\Cryostasis\\data\\save\\%s", name);
    ARG(0) = NAME; ARG(1) = access; ARG(2) = 1; ARG(3) = 0; ARG(4) = how; ARG(5) = 0x80; ARG(6) = 0;
    return CreateFileA_impl();
}
static uint32_t close_file(uint32_t h) { uint32_t e = void_file_closing(h); CHECK(void_handle_close(h)); return e; }

static void session(FILE *out, const char *root, unsigned number)
{
    static const uint32_t common[] = { 4, 4, 4, 4, 4, 4, 1, 1, 12, 36, 24, 1156, 19, 8 };
    char name[32], host[1024];
    snprintf(name, sizeof name, rnd(8) ? "%u.dat" : "%u.save", 100 + rnd(3));
    uint32_t access = rnd(3) ? 0x40000000u : 0xC0000000u, how = rnd(4) ? 2u : 4u;
    uint32_t h = open_file(name, access, how);
    fprintf(out, "%u open %s %08X %u -> %u error %u\n", number, name, access, how, h, last_error);
    CHECK(h != WIN_INVALID_HANDLE);
    for (unsigned i = 0, n = rnd(6000); i < n; ++i) {
        uint32_t kind = rnd(strstr(name, ".dat") ? 993 : 1000), result = 0, a = 0, b = 0;   /* a .dat has its name only when it is complete */
        last_error = 77;
        if (kind < 960) {
            a = kind == 0 ? 0 : kind < 8 ? 1 + rnd(90000) : common[rnd(sizeof common / sizeof *common)];
            b = kind == 9 ? MEMORY + 4096 : DATA + rnd(100000);
            ARG(0) = h; ARG(1) = b; ARG(2) = a; ARG(3) = kind & 1 ? OUT : 0; ARG(4) = 0;
            MEM32(OUT) = 0x55;
            if (kind == 11) { ARG(4) = OUT + 64; MEM32(OUT + 72) = rnd(50000); MEM32(OUT + 76) = 0; }
            result = WriteFile_impl(); ++one_by_one;
            b = MEM32(OUT);
        } else if (kind < 975) {
            ARG(0) = h; ARG(1) = 0; ARG(2) = 0; ARG(3) = 1; result = SetFilePointer_impl();
        } else if (kind < 980) {
            a = rnd(60000); b = rnd(3);
            ARG(0) = h; ARG(1) = b ? 0u - a : a; ARG(2) = 0; ARG(3) = b; result = SetFilePointer_impl();
        } else if (kind < 984) {
            ARG(0) = h; ARG(1) = 0; result = GetFileSize_impl();
        } else if (kind < 988) {
            memset(GPTR(BACK), 0, 5000);
            ARG(0) = h; ARG(1) = BACK; ARG(2) = 1 + rnd(5000); ARG(3) = OUT; ARG(4) = 0; MEM32(OUT) = 0x55;
            result = ReadFile_impl(); a = MEM32(OUT); b = (uint32_t)hash(GPTR(BACK), 5000);
        } else if (kind < 991) {
            ARG(0) = h; result = SetEndOfFile_impl();
        } else if (kind < 993) {
            ARG(0) = h; result = FlushFileBuffers_impl();
        } else if (kind < 996) {          /* the same file through a second handle */
            uint32_t r = open_file(name, 0x80000000u, 3u);
            CHECK(r != WIN_INVALID_HANDLE);
            memset(GPTR(BACK), 0, 800000);
            ARG(0) = r; ARG(1) = BACK; ARG(2) = 800000; ARG(3) = OUT; ARG(4) = 0; MEM32(OUT) = 0x55;
            result = ReadFile_impl(); a = MEM32(OUT); b = (uint32_t)hash(GPTR(BACK), 800000);
            close_file(r);
        } else {                          /* its size by name */
            snprintf((char *)GPTR(NAME), 256, "C:\\Games\\Cryostasis\\data\\save\\%s", name);
            memset(GPTR(OUT), 0, 64);
            ARG(0) = NAME; ARG(1) = 0; ARG(2) = OUT; result = GetFileAttributesExA_impl(); a = MEM32(OUT + 32);
        }
        fprintf(out, "%u.%u %u: %u %u %u error %u\n", number, i, kind, result, a, b, last_error);
    }
    CHECK(!close_file(h));
    /* The game loads what it has just saved: by name, in the other spelling, in the same process. */
    snprintf((char *)GPTR(NAME), 256, "Data\\Save\\%.3s.%s", name, strstr(name, ".dat") ? "DAT" : "SAVE");
    memset(GPTR(OUT), 0, 64);
    ARG(0) = NAME; ARG(1) = 0; ARG(2) = OUT; uint32_t found = GetFileAttributesExA_impl(), size = MEM32(OUT + 32);
    ARG(0) = NAME; ARG(1) = 0x80000000u; ARG(2) = 1; ARG(3) = 0; ARG(4) = 3; ARG(5) = 0x80; ARG(6) = 0;
    uint32_t r = CreateFileA_impl(); CHECK(r != WIN_INVALID_HANDLE);
    memset(GPTR(BACK), 0, 800000);
    ARG(0) = r; ARG(1) = BACK; ARG(2) = 800000; ARG(3) = OUT; ARG(4) = 0; CHECK(ReadFile_impl());
    fprintf(out, "%u loaded: found %u size %u, read %u %016llx\n", number, found, size, MEM32(OUT), (unsigned long long)hash(GPTR(BACK), 800000));
    CHECK(found && MEM32(OUT) == (size < 800000 ? size : 800000));
    close_file(r);
    snprintf(host, sizeof host, "%s/Data/Save/%s", root, name);
    int fd = open(host, O_RDONLY); CHECK(fd >= 0);
    struct stat st; CHECK(!fstat(fd, &st));
    uint8_t *all = malloc((size_t)st.st_size + 1); CHECK(all && read(fd, all, (size_t)st.st_size) == st.st_size);
    fprintf(out, "%u closed: %lld bytes %016llx\n", number, (long long)st.st_size, (unsigned long long)hash(all, (size_t)st.st_size));
    free(all); close(fd);
}

static void setup(const char *root)
{
    char path[1024];
    mkdir(root, 0775);
    snprintf(path, sizeof path, "%s/Data", root); mkdir(path, 0775);
    snprintf(path, sizeof path, "%s/Data/Save", root); mkdir(path, 0775);
    /* A SIGKILL in the preceding seed may leave a partially written temporary file. */
    snprintf(path, sizeof path, "%s/Data/Save/saving.tmp", root); unlink(path);
    snprintf(path, sizeof path, "%s/Data/Textures", root); mkdir(path, 0775);      /* before the first look into Data: its list is kept */
    for (int i = 0; i < 3; ++i) { snprintf(path, sizeof path, "%s/Data/Save/%d.dat", root, 100 + i); unlink(path); snprintf(path, sizeof path, "%s/Data/Save/%d.save", root, 100 + i); unlink(path); }
    void *mem = mmap((void *)(uintptr_t)VOID_GUEST_BASE, MEMORY, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    CHECK(mem != MAP_FAILED);
    g_mem_base = (ptrdiff_t)mem; g_esp = 0x100;
    snprintf(game_root, sizeof game_root, "%s", root);
    snprintf(data_root, sizeof data_root, "%s/userdata", root);
    mount_count = 1; mounts[0].win = "C:\\Games\\Cryostasis"; strcpy(mounts[0].host, root);
    pthread_once(&file_options_once, file_options_init);
    for (uint32_t i = 0; i < 200000; ++i) *(uint8_t *)GPTR(DATA + i) = (uint8_t)(i * 31 + (i >> 8) * 7);
}

/* What a slot holds, and that nothing is left beside it. */
static uint64_t slot(const char *root, const char *name, long long *size)
{
    char path[1024]; struct stat st;
    snprintf(path, sizeof path, "%s/Data/Save/%s", root, name);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { *size = -1; return 0; }
    CHECK(!fstat(fd, &st));
    uint8_t *all = malloc((size_t)st.st_size + 1);
    CHECK(all && read(fd, all, (size_t)st.st_size) == st.st_size);
    uint64_t h = hash(all, (size_t)st.st_size);
    *size = st.st_size; free(all); close(fd);
    return h;
}
static int left_over(const char *root) { char path[1024]; snprintf(path, sizeof path, "%s/Data/Save/saving.tmp", root); return !access(path, F_OK); }

/* A save of `n` pieces of 4 bytes whose content depends on `version`. Returns the number of refused writes. */
static unsigned save_version(const char *name, uint32_t version, uint32_t n, uint32_t *closing)
{
    unsigned refused = 0, after = 0;
    uint32_t h = open_file(name, 0x40000000u, 2u);
    CHECK(h != WIN_INVALID_HANDLE);
    for (uint32_t i = 0; i < n; ++i) {
        MEM32(DATA + 4 * (i & 1023)) = version * 2654435761u + i;
        ARG(0) = h; ARG(1) = DATA + 4 * (i & 1023); ARG(2) = 4; ARG(3) = OUT; ARG(4) = 0;
        if (!WriteFile_impl()) { ++refused; CHECK(MEM32(OUT) == 0 && last_error); } else if (refused) ++after;
    }
    CHECK(!after);
    *closing = close_file(h);
    return refused;
}

/* The one place that touches the flag of the game: 0 becomes 1 when the second open of a failed save is refused, and nothing else changes it. */
static void ready_flag(const char *root)
{
    uint32_t closing, h;
    CHECK(MEM8(GAME_READY) == 0);                                   /* after all the calls before this one */
    CHECK(!save_version("100.dat", 5, 5000, &closing) && !closing);
    CHECK((h = open_file("100.dat", 0xC0000000u, 3u)) != WIN_INVALID_HANDLE); close_file(h);
    CHECK(MEM8(GAME_READY) == 0);                                   /* a good save */
    /* Closing one copy must not publish the slot while another handle still writes. */
    long long length;
    uint64_t original = slot(root, "100.dat", &length);
    h = open_file("100.dat", 0x40000000u, 2u);
    CHECK(h != WIN_INVALID_HANDLE);
    uint32_t other = void_handle_dup(h);
    CHECK(!close_file(h) && left_over(root) && slot(root, "100.dat", &length) == original);
    ARG(0) = other; ARG(1) = DATA; ARG(2) = 4; ARG(3) = OUT; ARG(4) = 0;
    CHECK(WriteFile_impl() && MEM32(OUT) == 4 && !close_file(other));
    CHECK(!left_over(root) && slot(root, "100.dat", &length) != original && length == 4);
    CHECK(!save_version("100.dat", 5, 5000, &closing) && !closing);
    for (int before = 0; before < 4; ++before) {
        long long size; uint64_t old = slot(root, "100.dat", &size);
        setenv("CRYO_SAVE_TEST_FAIL", "100.dat", 1);
        MEM8(GAME_READY) = (uint8_t)before;
        CHECK(!save_version("100.dat", 6, 5000, &closing) && closing);
        CHECK(MEM8(GAME_READY) == before);                          /* the failed save itself */
        CHECK((h = open_file("100.dat", 0x80000000u, 3u)) != WIN_INVALID_HANDLE); close_file(h);
        CHECK((h = open_file("101.dat", 0xC0000000u, 4u)) != WIN_INVALID_HANDLE); close_file(h);
        CHECK(MEM8(GAME_READY) == before);                          /* a reader of the slot, a writer of another one */
        last_error = 0;
        CHECK(open_file("100.dat", 0xC0000000u, 3u) == WIN_INVALID_HANDLE && last_error == 112);
        CHECK(MEM8(GAME_READY) == (before ? before : 1));           /* refused: 0 becomes 1, other values stay */
        MEM8(GAME_READY) = 0;
        CHECK((h = open_file("100.dat", 0xC0000000u, 3u)) != WIN_INVALID_HANDLE); close_file(h);
        CHECK(MEM8(GAME_READY) == 0 && slot(root, "100.dat", &size) == old);     /* refused once only */
        unsetenv("CRYO_SAVE_TEST_FAIL");
    }
    printf("the flag of the game is set by a refused second open only: PASS\n");
}

/* The storage is full in the middle, or only at the last block: the game is told, the slot keeps the old save. */
static void full(const char *root)
{
    static const struct { uint32_t limit, pieces; int at_close; } cases[] = { { 300000, 100000, 0 }, { 262144 + 10, 65536 + 100, 1 }, { 100, 50, 1 }, { 0, 20000, 0 } };
    signal(SIGXFSZ, SIG_IGN);
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        uint32_t closing; long long before, size;
        CHECK(!save_version("100.dat", 7 + i, 5000, &closing) && !closing);
        uint64_t old = slot(root, "100.dat", &before); CHECK(before == 20000);
        pid_t child = fork(); CHECK(child >= 0);
        if (!child) {
            struct rlimit limit = { cases[i].limit, cases[i].limit };
            CHECK(!setrlimit(RLIMIT_FSIZE, &limit));
            unsigned refused = save_version("100.dat", 99, cases[i].pieces, &closing);
            CHECK(closing && (cases[i].at_close ? !refused : refused));
            _exit(0);
        }
        int status; CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
        CHECK(slot(root, "100.dat", &size) == old && size == before && !left_over(root));
    }
    printf("full storage: the game is told, the old save stays, nothing is left over: PASS\n");
}

/* Killed in the middle of a save, again and again: the slot always holds a complete save, the old or the new one. */
static void killed(const char *root, int mode)
{
    static uint8_t text[4 * 60000];
    unsigned old_ones = 0, new_ones = 0, broken = 0;
    uint32_t closing, held = 1, pieces = 60000;
    CHECK(!save_version("102.dat", held, pieces, &closing) && !closing);
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    CHECK(!save_version("102.dat", held, pieces, &closing));
    clock_gettime(CLOCK_MONOTONIC, &b);
    uint32_t took = (uint32_t)((b.tv_sec - a.tv_sec) * 1000000 + (b.tv_nsec - a.tv_nsec) / 1000);
    for (uint32_t version = 2; version < 2 + kills; ++version) {
        pid_t child = fork(); CHECK(child >= 0);
        if (!child) { save_version("102.dat", version, pieces, &closing); for (;;) pause(); }
        usleep(rnd(took + took / 3 + 1000));
        CHECK(!kill(child, SIGKILL)); int status; CHECK(waitpid(child, &status, 0) == child);
        long long size; uint64_t h = slot(root, "102.dat", &size), want[2];
        for (int k = 0; k < 2; ++k) {
            for (uint32_t i = 0; i < pieces; ++i) { uint32_t v = (k ? version : held) * 2654435761u + i; memcpy(text + 4 * i, &v, 4); }
            want[k] = hash(text, sizeof text);
        }
        if (size == (long long)sizeof text && h == want[0]) ++old_ones;
        else if (size == (long long)sizeof text && h == want[1]) { ++new_ones; held = version; }
        else { ++broken; CHECK(!save_version("102.dat", held, pieces, &closing) && !closing); }
    }
    printf("killed %u times during a save of %u ms (%s): old save %u, new save %u, broken %u\n", kills, took / 1000, mode ? "new way" : "old way", old_ones, new_ones, broken);
    fflush(stdout);
    CHECK(!mode || (!broken && old_ones > kills / 20 && new_ones > kills / 20));
}

/* A texture that the game opens three times in a load: the second and third time without the storage and without the hand-over. */
static uint32_t open_asset(uint32_t access, uint32_t how, uint32_t flags)
{
    strcpy((char *)GPTR(NAME), "Data\\Textures\\Stone.dds");
    ARG(0) = NAME; ARG(1) = access; ARG(2) = 1; ARG(3) = 0; ARG(4) = how; ARG(5) = flags; ARG(6) = 0;
    return CreateFileA_impl();
}
static uint64_t read_asset(uint32_t h, uint32_t at, uint32_t n)
{
    memset(GPTR(BACK), 0, 300000);
    ARG(0) = h; ARG(1) = at; ARG(2) = 0; ARG(3) = 0; CHECK(SetFilePointer_impl() == at);
    ARG(0) = h; ARG(1) = BACK; ARG(2) = n; ARG(3) = OUT; ARG(4) = 0; CHECK(ReadFile_impl());
    return hash(GPTR(BACK), 300000) + MEM32(OUT);
}
static void repeated(const char *root, int fast)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/Data/Textures/stone.dds", root);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0664); CHECK(fd >= 0);
    for (int i = 0; i < 2; ++i) CHECK(write(fd, GPTR(DATA), 100000) == 100000);
    close(fd);
    asset_plan *p = calloc(1, sizeof *p); CHECK(p);
    p->refs = 1; p->count = 1; p->items = calloc(1, sizeof *p->items); CHECK(p->items && asset_slots(16, &p->mask, &p->slots));
    p->items[0].path = strdup(path); p->items[0].key = path_key(path, strlen(path)); p->items[0].size = 200000; p->items[0].fd = -1;
    unsigned at = (unsigned)p->items[0].key & p->mask; p->slots[at] = 1;
    asset_current = p;
    CHECK(asset_cache_on() && asset_plan_find(p, path, p->items[0].key) == 0);
    uint64_t whole = 0, part = 0;
    for (int i = 0; i < 5; ++i) {
        unsigned before = handed_over;
        uint32_t h = open_asset(0x80000000u, 3u, i == 3 ? 0x08000080u : 0x80u);
        CHECK(h != WIN_INVALID_HANDLE && last_error == 0);
        CHECK(handed_over - before == (i && fast ? 0u : 1u));
        file_t *f = file_peek(h); CHECK(f->asset && f->planned && f->ahead_regular_readonly && f->granted_access == 0x80000000u && f->position == 0);
        ARG(0) = h; ARG(1) = 0; CHECK(GetFileSize_impl() == 200000);
        uint64_t a = read_asset(h, 0, 200000), b = read_asset(h, 150001, 70000);
        CHECK(!i || (a == whole && b == part)); whole = a; part = b;
        close_file(h);
        CHECK(p->items[0].state == ITEM_BACK);
    }
    uint32_t one = open_asset(0x80000000u, 3u, 0x80u), two = open_asset(0x80000000u, 3u, 0x80u);   /* two at a time: two descriptors */
    CHECK(file_peek(one)->fd != file_peek(two)->fd && read_asset(one, 0, 200000) == whole && read_asset(two, 0, 200000) == whole);
    close_file(one); close_file(two);
    uint32_t w = open_asset(0x40000000u, 3u, 0x80u); CHECK(w != WIN_INVALID_HANDLE);                /* a writer: from now on the long way */
    ARG(0) = w; ARG(1) = DATA + 5; ARG(2) = 1000; ARG(3) = OUT; ARG(4) = 0; CHECK(WriteFile_impl());
    close_file(w);
    unsigned before = handed_over;
    uint32_t h = open_asset(0x80000000u, 3u, 0x80u);
    CHECK(h != WIN_INVALID_HANDLE && handed_over == before + 1 && read_asset(h, 0, 200000) != whole);
    close_file(h);
    printf("repeated opens, short way %s: PASS\n", fast ? "on" : "off");
}

/* The write calls of a real save, recorded in the game (their sizes, one per line), with the bytes of a real save, in the order of
 * the game (sub_4ED700): write everything and close; open the file again by name for reading and writing, read 4 bytes, write the
 * last 4 at offset 4, close. If it cannot be opened again the game runs process_unabletosave. */
static int replay(const char *root, const char *calls, const char *bytes)
{
    setup(root);
    uint32_t closing = 0, size, written = 0, refused = 0, n = 0, last = 0, again = 0;
    CHECK(!save_version("100.dat", 7, 5000, &closing) && !closing);
    FILE *f = fopen(calls, "r"), *data = fopen(bytes, "r"); CHECK(f && data);
    static uint32_t sizes[200000];
    while (n < 200000 && fscanf(f, "%u", &size) == 1) sizes[n++] = size;
    fclose(f);
    CHECK(write(1, "begin\n", 6) == 6);
    uint32_t h = open_file("100.dat", 0x40000000u, 2u);
    printf("open %d error %u\n", h != WIN_INVALID_HANDLE, last_error);
    for (uint32_t i = 0; i < n && h != WIN_INVALID_HANDLE; ++i) {
        if (i == n - 1) {
            CHECK(sizes[0] == 4 && sizes[i] == 4);
            closing = close_file(h);
            last_error = 0;
            MEM8(GAME_READY) = 0;                      /* the game does so before it writes, and sets it only after a good save */
            h = open_file("100.dat", 0xC0000000u, 3u); again = last_error;
            printf("opened again %d error %u\n", h != WIN_INVALID_HANDLE, again);
            CHECK(MEM8(GAME_READY) == (h == WIN_INVALID_HANDLE));
            if (h == WIN_INVALID_HANDLE) break;
            ARG(0) = h; ARG(1) = BACK; ARG(2) = 4; ARG(3) = OUT; ARG(4) = 0; CHECK(ReadFile_impl() && MEM32(OUT) == 4);
        }
        CHECK(sizes[i] < 1000000 && fread(GPTR(DATA), 1, sizes[i], data) == sizes[i]);
        ARG(0) = h; ARG(1) = DATA; ARG(2) = sizes[i]; ARG(3) = OUT; ARG(4) = 0;
        if (!WriteFile_impl()) { ++refused; last = last_error; }
        written += MEM32(OUT);
    }
    if (h != WIN_INVALID_HANDLE) CHECK(!close_file(h));
    printf("%u calls, %u bytes, refused %u error %u, closing error %u, compared %u, handed over %u times\n", n, written, refused, last, closing, checked, handed_over);
    /* After a refusal the next save has to work, and its second open too. */
    if (again) {
        uint32_t ok = 0;
        CHECK(!save_version("101.dat", 8, 5000, &ok) && !ok && (h = open_file("101.dat", 0xC0000000u, 3u)) != WIN_INVALID_HANDLE);
        close_file(h);
        CHECK((h = open_file("100.dat", 0xC0000000u, 3u)) != WIN_INVALID_HANDLE);
        close_file(h);
    }
    fflush(stdout);
    return 0;
}

int main(int argc, char **argv)
{
    CHECK(argc > 2);
    if (argc > 4 && !strcmp(argv[2], "replay")) return replay(argv[1], argv[3], argv[4]);
    if (argc > 4) kills = (unsigned)atoi(argv[4]);
    unsigned rounds = argc > 3 ? (unsigned)atoi(argv[3]) : 60;
    char names[2][1024];
    for (int mode = 0; mode < 2; ++mode) {
        snprintf(names[mode], sizeof names[mode], "%s.calls%d", argv[1], mode);
        pid_t child = fork(); CHECK(child >= 0);
        if (!child) {
            setenv("CRYO_SAVE_GATHER", mode ? "7" : "0", 1);
            setenv("CRYO_OPEN_FAST", mode ? "1" : "0", 1);
            setup(argv[1]);
            rng = strtoull(argv[2], NULL, 0) * 2654435761u + 1;
            FILE *out = fopen(names[mode], "w"); CHECK(out);
            for (unsigned i = 0; i < rounds; ++i) session(out, argv[1], i);
            CHECK(!fclose(out));
            printf("mode %d: %u writes; gathered files %u, their writes %u in %u system calls\n", mode, one_by_one, gathered_files, gathered_pieces, gathered_calls);
            CHECK(mode ? gathered_files > rounds / 5 && checked == gathered_files : !gathered_files);
            CHECK(!left_over(argv[1]));
            repeated(argv[1], mode);
            file_options.save_gather &= 3;
            if (mode) ready_flag(argv[1]);
            CHECK(MEM8(GAME_READY) == 0);
            if (mode) full(argv[1]);
            killed(argv[1], mode);
            fflush(stdout); _exit(0);
        }
        int status; CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    }
    FILE *a = fopen(names[0], "r"), *b = fopen(names[1], "r"); CHECK(a && b);
    char x[512], y[512]; unsigned lines = 0;
    for (;;) {
        char *p = fgets(x, sizeof x, a), *q = fgets(y, sizeof y, b);
        CHECK(!p == !q);
        if (!p) break;
        if (strcmp(x, y)) { printf("MISMATCH line %u\n one by one: %s gathered:   %s", lines, x, y); return 1; }
        ++lines;
    }
    unlink(names[0]); unlink(names[1]);
    printf("PASS %u results equal\n", lines);
    return 0;
}
