#define _GNU_SOURCE
#include <sys/syscall.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include <pthread.h>
static const char *fault;
static int code, writes, renames, links, dirsyncs;
static int optional(const char *name) {
    return !strcmp(fault,"all") || !strcmp(fault,"threads") || !strcmp(fault,name);
}
static int unsupported(void) { errno=code;return -1; }
static int test_open(const char *path,int flags,...) {
    if(strstr(path,"/.migration.lock")&&!strcmp(fault,"lock-open"))return unsupported();
    mode_t mode=0;
    if(flags&O_CREAT){va_list ap;va_start(ap,flags);mode=va_arg(ap,int);va_end(ap);}
    return open(path,flags,mode);
}
static int test_flock(int fd,int op) {
    return optional("flock")?unsupported():flock(fd,op);
}
static int test_fcntl(int fd,int op,struct flock *lock) {
    return optional("fcntl")?unsupported():fcntl(fd,op,lock);
}
static int test_fsync(int fd) {
    struct stat st;if(fstat(fd,&st))return -1;
    if(S_ISDIR(st.st_mode)){dirsyncs++;if(optional("dir-fsync"))return unsupported();}
    else if(!strcmp(fault,"file-fsync"))return unsupported();
    return fsync(fd);
}
static int test_futimens(int fd,const struct timespec times[2]) {
    return optional("futimens")?unsupported():futimens(fd,times);
}
static int test_utimensat(int fd,const char *p,const struct timespec times[2],int flags) {
    return optional("utimensat")?unsupported():utimensat(fd,p,times,flags);
}
static int test_noreplace(const char *a,const char *b) {
    renames++;
    if(optional("publication"))return unsupported();
    return syscall(SYS_renameat2,AT_FDCWD,a,AT_FDCWD,b,1u);
}
static int test_link(const char *a,const char *b) {
    links++;
    return optional("publication")?unsupported():link(a,b);
}
static int test_linkat(int oldfd,const char *a,int newfd,const char *b,int flags) {
    links++;
    return optional("publication")?unsupported():linkat(oldfd,a,newfd,b,flags);
}
static ssize_t test_write(int fd,const void *p,size_t n) {
    if(!strcmp(fault,"crash") && ++writes==9) {
        /* Kill after a genuinely partial temporary file, before fsync/hash/publish. */
        if(n>1){ssize_t partial=write(fd,p,n/2);if(partial<=0)_exit(78);}
        _exit(77);
    }
    if(!strcmp(fault,"write"))return unsupported();
    return write(fd,p,n);
}
static int test_close(int fd) { int rc=close(fd);if(!rc)errno=EBADF;return rc; }
static int test_mkstemp(char *path) {
    if(!strcmp(fault,"manifest-create")&&strstr(path,"/.manifest-"))return unsupported();
    return mkstemp(path);
}
#define UD_RENAME_NOREPLACE test_noreplace
#define UD_LINK test_link
#define linkat(...) test_linkat(__VA_ARGS__)
#define open(...) test_open(__VA_ARGS__)
#define flock(fd,op) test_flock(fd,op)
#define fcntl(fd,op,arg) test_fcntl(fd,op,arg)
#define fsync test_fsync
#define futimens test_futimens
#define utimensat test_utimensat
#define write test_write
#define close test_close
#define mkstemp test_mkstemp
#include "userdata_migration.h"
static const char *thread_old,*thread_new;
static void *migrate_thread(void *ignored) {
    (void)ignored;ud_result r;
    if(ud_select(thread_old,thread_new,&r)!=thread_new)return (void *)1;
    return NULL;
}
int main(int argc,char **argv) {
    if(argc!=5)return 2;
    fault=argv[1];code=atoi(argv[2]);ud_result r;
    if(!strcmp(fault,"threads")) {
        thread_old=argv[3];thread_new=argv[4];pthread_t workers[4];
        for(int i=0;i<4;i++)if(pthread_create(&workers[i],NULL,migrate_thread,NULL))return 3;
        for(int i=0;i<4;i++){void *result;if(pthread_join(workers[i],&result)||result)return 4;}
    }
    const char *root=ud_select(argv[3],argv[4],&r);
    printf("%s\n%u %u\nprimitives renameat2=%d link=%d dir-fsync=%d\n",root,r.copied,r.conflicts,renames,links,dirsyncs);
    return 0;
}
