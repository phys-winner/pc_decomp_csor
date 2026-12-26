#define _GNU_SOURCE
/* Asset cache and load prefetch (cryo_asset_cache.h) against plain reads of the same files.
 * Runs as an Android binary: test <work directory>. Three "loads" of the same level: the first writes the list, the
 * others are served by the helper threads. Every handle gets random reads, seeks and size queries. */
#define OPEN_TEST_MAIN open_regression_main
#include "host_file_open_test.c"
enum { SCRIPTS = 300, TEXTURES = 160, FILES = SCRIPTS + TEXTURES };
static uint32_t sizes[FILES];
static unsigned rnd_state = 1;
static unsigned rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 8; }
static unsigned char expect(int file, uint32_t at) { return (unsigned char)(at * 31u + (at >> 9) * 7u + (unsigned)file * 13u); }
static void names(int i, char *host, char *guest, const char *root)
{
    if (i < SCRIPTS) { sprintf(host, "%s/Data/Scripts/Game/File_%d.s", root, i); sprintf(guest, "C:\\Games\\Cryostasis\\data\\scripts\\game\\file_%d.S", i); }
    else { sprintf(host, "%s/Data/Textures/Tex_%d.dds", root, i); sprintf(guest, "C:\\Games\\Cryostasis\\DATA\\textures\\tex_%d.DDS", i); }
}
static uint32_t guest_open(const char *path)
{
    strcpy((char *)GPTR(0x4000), path);
    ARG(0) = 0x4000; ARG(1) = GENERIC_READ_; ARG(2) = 1; ARG(3) = 0; ARG(4) = OPEN_EXISTING_; ARG(5) = 0; ARG(6) = 0;
    return CreateFileA_impl();
}
static void read_check(int file, uint32_t *position, uint32_t want, int overlapped)
{
    uint32_t at = overlapped ? rnd() % (sizes[file] + 100) : *position;
    uint32_t n = at >= sizes[file] ? 0 : want < sizes[file] - at ? want : sizes[file] - at;
    memset(GPTR(0x10000), 0xEE, want + 1);
    MEM32(0x6000) = 0x12345678u;
    if (overlapped) { memset(GPTR(0x7000), 0, 20); MEM32(0x7008) = at; }
    ARG(0) = 1; ARG(1) = 0x10000; ARG(2) = want; ARG(3) = 0x6000; ARG(4) = overlapped ? 0x7000 : 0;
    CHECK(ReadFile_impl() == 1);
    CHECK(MEM32(0x6000) == n);
    const unsigned char *got = (const unsigned char *)GPTR(0x10000);
    for (uint32_t i = 0; i < n; ++i) CHECK(got[i] == expect(file, at + i));
    CHECK(got[n] == 0xEE);
    if (!overlapped) *position += n;
}
static void exercise(int file)
{
    uint32_t position = 0;
    ARG(0) = 1; ARG(1) = 0;
    if (rnd() % 2) CHECK(GetFileSize_impl() == sizes[file]);
    int rounds = (int)(rnd() % 12);
    for (int i = 0; i < rounds; ++i) {
        unsigned what = rnd() % 10;
        if (what < 6) read_check(file, &position, what < 4 ? 1 + rnd() % 300 : rnd() % 200000, 0);
        else if (what == 6) read_check(file, &position, 1 + rnd() % 5000, 1);
        else {
            int whence = (int)(rnd() % 3), from = whence == 0 ? 0 : whence == 1 ? (int)position : (int)sizes[file];
            int to = (int)(rnd() % (sizes[file] + 50));
            ARG(0) = 1; ARG(1) = (uint32_t)(to - from); ARG(2) = 0; ARG(3) = (uint32_t)whence;
            CHECK(SetFilePointer_impl() == (uint32_t)to);
            position = (uint32_t)to;
        }
    }
    if (rnd() % 20 == 0) {
        ARG(0) = 1; ARG(1) = 0; ARG(2) = 0; ARG(3) = 0x5000;
        CHECK(GetFileTime_impl() == 1 && MEM64(0x5000) && !file_get(1)->blob);
        read_check(file, &position, 100, 0);
    }
    if (rnd() % 8 == 0) { position = 0; ARG(0) = 1; ARG(1) = ARG(2) = ARG(3) = 0; CHECK(!SetFilePointer_impl()); while (position < sizes[file]) read_check(file, &position, 65536, 0); }
}
#include <dirent.h>
static int descriptors(void)
{
    int n = 0; DIR *d = opendir("/proc/self/fd"); CHECK(d);
    while (readdir(d)) ++n;
    closedir(d); return n;
}
static double load(int pass, const char *root)
{
    int before = descriptors();
    char host[2048], guest[2048];
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    cryo_ls_observe(0, 0, 0, 0);
    CHECK(guest_open("C:\\Games\\Cryostasis\\Data\\Areas\\Bios99\\Sectors\\collection.dat") == WIN_INVALID_HANDLE);
    CHECK(cryo_ls_load_map(host) && !strcmp(host, "bios99"));
    if (pass && asset_megabytes) {                /* read ahead, but not yet past the checks that may replace a script */
        names(7, host, guest, root);
        asset_blob *b;
        while (!(b = asset_blob_find(host))) usleep(1000);
        asset_blob_put(b);
        CHECK(!asset_blob_cleared(host));
        CHECK(guest_open(guest) == 1 && file_get(1)->blob); close_test(1);
        CHECK((b = asset_blob_cleared(host))); asset_blob_put(b);
    }
    unsigned order = 77;
    for (int k = 0; k < FILES + 200; ++k) {
        int i = k < FILES ? (int)((unsigned)k * order % FILES) : (int)(rnd() % FILES);   /* 77 and 460 have no common factor */
        names(i, host, guest, root);
        uint32_t h = guest_open(guest);
        CHECK(h == 1);
        exercise(i);
        if (i < SCRIPTS) CHECK(asset_megabytes == 0 || sizes[i] > ASSET_SMALL || file_get(1)->blob || file_get(1)->fd >= 0);
        close_test(h);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("pass %d: small %u read-ahead %u taken %u again %u waited %u missed %u warmed %llu kept %llu\n", pass, asset_stats.small, asset_stats.small_ready,
           asset_stats.taken, asset_stats.again, asset_stats.waited, asset_stats.missed, (unsigned long long)asset_stats.warm_bytes, (unsigned long long)asset_bytes);
    if (pass) CHECK(asset_stats.taken + asset_stats.waited > 0 && asset_stats.again > 20);
    cryo_ls_observe(1, 1, 0, 0);
    for (int i = 0; i < 40 && cryo_ls_active(); ++i) { cryo_ls_input(1, 1, 0, 0); cryo_ls_present(1, 1, 0, 0); usleep(50000); }
    CHECK(!cryo_ls_active() && !asset_current && !asset_record.active);
    snprintf(host, sizeof host, "%s/cache/load-lists-v1/bios99.txt", root);
    for (int i = 0; i < 100 && access(host, R_OK); ++i) usleep(50000);
    CHECK(!access(host, R_OK));
    usleep(300000);
    CHECK(descriptors() == before);
    return (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
}
int main(int argc, char **argv)
{
    char root[1024], host[2048], guest[2048];
    CHECK(argc > 1); snprintf(root, sizeof root, "%s/asset-XXXXXX", argv[1]); CHECK(mkdtemp(root));
    snprintf(game_root, sizeof game_root, "%s", root);
    snprintf(data_root, sizeof data_root, "%s/userdata", root);
    unsigned char *mem = mmap((void *)(uintptr_t)VOID_GUEST_BASE, 2000000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    CHECK(mem != (unsigned char *)MAP_FAILED);
    g_mem_base = (ptrdiff_t)mem; g_esp = 0x100;
    mount_count = 1; mounts[0].win = "C:\\Games\\Cryostasis"; strcpy(mounts[0].host, root);
    snprintf(host, sizeof host, "%s/Data/Scripts/Game", root); mkdirs(host);
    snprintf(host, sizeof host, "%s/Data/Textures", root); mkdirs(host);
    snprintf(host, sizeof host, "%s/cache", root); mkdirs(host);
    cryo_asset_list_directory(host);
    static unsigned char data[400000];
    for (int i = 0; i < FILES; ++i) {
        static const uint32_t edge[] = {0, 1, 131071, 131072, 131073};
        sizes[i] = i % 40 < 5 ? edge[i % 40] : i < SCRIPTS ? rnd() % 60000 : rnd() % 400000;
        for (uint32_t k = 0; k < sizes[i]; ++k) data[k] = expect(i, k);
        names(i, host, guest, root);
        int fd = open(host, O_WRONLY | O_CREAT | O_EXCL, 0664); CHECK(fd >= 0 && write(fd, data, sizes[i]) == (ssize_t)sizes[i]); close(fd);
    }
    cryo_ls_init();
    cryo_ls_observe(1, 1, 1, 1);
    for (int pass = 0; pass < 3; ++pass) printf("pass %d: %.0f ms\n", pass, load(pass, root));
    if (asset_megabytes) {
        CHECK(asset_bytes > 0 && asset_stats.small > 0);
        /* A writer in the folder: open handles and new ones see the file itself again. */
        names(7, host, guest, root); sizes[7] = sizes[7];
        CHECK(guest_open(guest) == 1); CHECK(file_get(1)->blob);
        int fd = open(host, O_WRONLY | O_TRUNC); CHECK(fd >= 0 && write(fd, "new text", 8) == 8); close(fd);
        char dir[2048]; snprintf(dir, sizeof dir, "%s/Data/Scripts/Game", root);
        directory_writing(dir);
        ARG(0) = 1; ARG(1) = 0x10000; ARG(2) = 100; ARG(3) = 0x6000; ARG(4) = 0;
        CHECK(ReadFile_impl() == 1 && MEM32(0x6000) == 8 && !memcmp(GPTR(0x10000), "new text", 8) && !file_get(1)->blob);
        close_test(1);
        CHECK(guest_open(guest) == 1); CHECK(!file_get(1)->blob); close_test(1);
    }
    for (int i = 0; i < FILES; ++i) { names(i, host, guest, root); CHECK(!unlink(host)); }
    printf("PASS asset cache: %d files, 3 loads, cache %d MiB, %d helpers\n", FILES, asset_megabytes, asset_threads);
    return 0;
}
