#include "../android/host/zipmount.h"
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

static int count_entry(const zm_entry *entry, void *user)
{
    (void)entry;
    ++*(unsigned *)user;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    int fd = _open(argv[1], _O_RDONLY | _O_BINARY);
    if (fd < 0) return 3;
    zm_mount *mount = zm_open(fd, argv[2], NULL);
    if (!mount) return 4;
    int failed = 0;
    const zm_entry *e = zm_find(mount, "data\\MANY\\N00000.BIN");
    if (!e || e->size != 1) { fprintf(stderr, "ASCII lookup miss/size\n"); failed = 1; }
    if (e) {
        char byte = 0;
        if (zm_pread(mount, e, &byte, 1, 0) != 1 || byte != 'x') { fprintf(stderr, "ASCII read mismatch\n"); failed = 1; }
    }
    e = zm_find(mount, "Data/large.bin");
    if (!e || e->size != 0x100000011ULL || e->offset != 64) { fprintf(stderr, "large lookup %p size %llu offset %llu\n", (void *)e, e ? (unsigned long long)e->size : 0, e ? (unsigned long long)e->offset : 0); failed = 1; }
    if (e) {
        char byte = 1;
        if (zm_pread(mount, e, &byte, 1, e->size - 1) != 1 || byte != 0) { fprintf(stderr, "large read mismatch\n"); failed = 1; }
    }
    e = zm_find(mount, "DATA/POST/MARKER.TXT");
    if (!e || e->size != 8 || e->offset < 0x100000000ULL) { fprintf(stderr, "post lookup %p size %llu offset %llu\n", (void *)e, e ? (unsigned long long)e->size : 0, e ? (unsigned long long)e->offset : 0); failed = 1; }
    if (e) {
        char bytes[8] = {0};
        if (zm_pread(mount, e, bytes, sizeof bytes, 0) != 8 || memcmp(bytes, "AFTER4GB", 8)) { fprintf(stderr, "post read mismatch: %.*s\n", 8, bytes); failed = 1; }
    }
    if (!zm_find(mount, "Data/Russian-\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9.dat")) { fprintf(stderr, "CP866-decoded lookup miss\n"); failed = 1; }
    if (!zm_find(mount, "Data/utf8-\xE9\x9B\xAA.txt")) { fprintf(stderr, "UTF-8 lookup miss\n"); failed = 1; }
    unsigned listed = 0;
    if (zm_list(mount, "data/many", count_entry, &listed) != 0 || listed != 65536) { fprintf(stderr, "list count %u\n", listed); failed = 1; }
    if (zm_count(mount) != 65540) { fprintf(stderr, "mount count %lu\n", (unsigned long)zm_count(mount)); failed = 1; }
    zm_close(mount);
    _close(fd);
    if (failed) { fprintf(stderr, "zipmount lookup test failed\n"); return 1; }
    puts("zipmount ZIP64 lookup PASS (65,540 entries; >4 GiB size and offset; CP866/UTF-8 index paths)");
    return 0;
}
