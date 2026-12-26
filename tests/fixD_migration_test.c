#define _GNU_SOURCE
#include <sys/syscall.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include <errno.h>
#include <string.h>
static const char *fault;
static int no_replace(const char *a, const char *b) {
    if (!strcmp(fault,"normal")) return syscall(SYS_renameat2,AT_FDCWD,a,AT_FDCWD,b,1u);
    errno=!strcmp(fault,"eperm") ? EPERM : !strcmp(fault,"ioerror") ? EIO : ENOSYS;
    return -1;
}
static int no_link(const char *a, const char *b) {
    (void)a;
    if (!strcmp(fault,"race")) {
        int f=open(b,O_CREAT|O_EXCL|O_WRONLY,0600);
        if(f>=0){assert(write(f,"new",3)==3);close(f);}
    }
    errno=EPERM;return -1;
}
static int plain_rename(const char *a, const char *b) {
    if (!strcmp(fault,"interrupt")) _exit(77);
    int rc=rename(a,b);
    if (!rc&&!strcmp(fault,"published-hash")) {
        int f=open(b,O_WRONLY);if(f>=0){assert(write(f,"X",1)==1);close(f);}
    }
    return rc;
}
static ssize_t copy_write(int fd, const void *buf, size_t n) {
    if(!strcmp(fault,"copy-error")){errno=EIO;return -1;}
    if(!strcmp(fault,"copy-hash")) {
        unsigned char changed[32768];memcpy(changed,buf,n);changed[0]^=1;
        return write(fd,changed,n);
    }
    return write(fd,buf,n);
}
#define UD_RENAME_NOREPLACE no_replace
#define UD_LINK no_link
#define UD_RENAME plain_rename
#define write copy_write
#include "userdata_migration.h"
#undef write
int main(int argc,char **argv) {
    if(argc!=4)return 2;
    fault=argv[1];ud_result result;
    const char *selected=ud_select(argv[2],argv[3],&result);
    printf("%s\n%u %u\n",selected,result.copied,result.conflicts);
    return 0;
}
