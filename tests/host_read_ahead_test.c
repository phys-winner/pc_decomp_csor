/* Exercise the exact production helper, with real pread and counted syscalls. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
static unsigned sysreads;
static ssize_t counted_pread(int fd, void *b, size_t n, off_t at) {
    ++sysreads; return pread(fd, b, n, at);
}
#define pread counted_pread
#include "read_ahead.h"
#undef pread
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d\n",__LINE__); return 1; } } while (0)
static ssize_t cached(cryo_read_ahead *c, int fd, void *b, size_t n, uint64_t at,
                      uint64_t bias, uint64_t limit, uint64_t epoch) {
    if (at > limit) n = 0;
    else if (n > limit-at) n = limit-at;
    ssize_t got = cryo_ahead_read(c,fd,b,n,at,bias,limit,epoch,1);
    if (got < 0) return got;
    size_t done=got;
    while (done<n) {
        ssize_t part=counted_pread(fd,(char *)b+done,n-done,bias+at+done);
        if (part<0) return -1;
        if (!part) break;
        done+=part;
    }
    return done;
}
int main(void) {
    char path[]="/tmp/cryo-ahead-XXXXXX";
    int fd=mkstemp(path); CHECK(fd>=0); unlink(path);
    unsigned char data[4096],a[65536],b[65536];
    for (unsigned i=0;i<sizeof data;i++) data[i]=(i*71+i/17)&255;
    for (int i=0;i<256;i++) CHECK(write(fd,data,sizeof data)==sizeof data);
    uint64_t epoch=0;
    for (int packed=0;packed<2;packed++) {
        cryo_read_ahead c={0};
        uint64_t bias=packed?123:0, limit=packed?700003:1048576, pos=0;
        unsigned before=sysreads;
        for (int i=0;i<10000;i++) {
            uint64_t at=(i*32u)%600000;
            CHECK(cached(&c,fd,a,32,at,bias,limit,epoch)==32);
            CHECK(pread(fd,b,32,bias+at)==32 && !memcmp(a,b,32));
        }
        unsigned seqreads=sysreads-before;
        CHECK(seqreads<10);
        for (int i=0;i<50000;i++) {
            unsigned op=rand()%10;
            if(op<2) pos=rand()%(limit+30000); /* SetFilePointer */
            if(op==2) { /* mutation through another fd/handle: global epoch */
                unsigned char value=i;
                CHECK(pwrite(fd,&value,1,rand()%700000)==1); ++epoch;
            }
            size_t n=(rand()%4)?(size_t)(rand()%16384):(size_t)(16384+rand()%45000);
            int overlap=rand()%3==0;
            uint64_t at=overlap?(uint64_t)(rand()%(limit+30000)):pos;
            ssize_t x=cached(&c,fd,a,n,at,bias,limit,epoch);
            size_t want=at>=limit?0:n>limit-at?limit-at:n;
            ssize_t y=pread(fd,b,want,bias+at);
            CHECK(x==y && x>=0 && !memcmp(a,b,x));
            if(!overlap) pos+=x;
            CHECK(lseek(fd,0,SEEK_CUR)==1048576); /* pread never moves descriptor */
        }
        free(c.data);
        printf("PASS read-ahead packed=%d: 10000 sequential + 50000 random cases; sequential preads=%u\n",packed,seqreads);
    }
    cryo_read_ahead c={0};
    CHECK(cached(&c,fd,a,32,0,0,UINT64_MAX,++epoch)==32);
    CHECK(cached(&c,fd,a,32,32,0,UINT64_MAX,epoch)==32);
    CHECK(ftruncate(fd,47)==0); ++epoch;
    CHECK(cached(&c,fd,a,32,32,0,UINT64_MAX,epoch)==15);
    CHECK(cached(&c,fd,a,32,47,0,UINT64_MAX,epoch)==0);
    free(c.data);
    /* Mixed guest scalar reads must share one fill, with explicit offsets not
     * changing the descriptor position, and a cross-buffer request exact. */
    CHECK(ftruncate(fd,1048576)==0);
    c=(cryo_read_ahead){0};
    unsigned before=sysreads;
    uint64_t pos=0;
    for(int i=0;i<10000;++i) {
        size_t n=i%3==0?4:i%3==1?2:1;
        CHECK(cached(&c,fd,a,n,pos,0,1048576,epoch)==(ssize_t)n);
        pos+=n;
    }
    CHECK(sysreads-before==2);
    CHECK(lseek(fd,0,SEEK_CUR)==1048576);
    CHECK(cached(&c,fd,a,32,CRYO_AHEAD_BYTES-8,0,1048576,epoch)==32);
    CHECK(pread(fd,b,32,CRYO_AHEAD_BYTES-8)==32&&!memcmp(a,b,32));
    free(c.data); close(fd);
    puts("PASS truncate/EOF invalidation"); return 0;
}
