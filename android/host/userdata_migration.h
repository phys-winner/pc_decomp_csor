/* Copy-only migration. No source writes; caller must run before user files open.
 * SHA-256 is deliberately local: no Android, guest runtime or crypto dependency. */
#ifndef CRYO_USERDATA_MIGRATION_H
#define CRYO_USERDATA_MIGRATION_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/syscall.h>
#include <time.h>
#include <pthread.h>
#ifndef UD_LOG
#define UD_LOG(...) do { fprintf(stderr,__VA_ARGS__); fputc('\n',stderr); } while(0)
#endif

/* Injectable publication primitives for host filesystem fault tests. */
#ifndef UD_RENAME_NOREPLACE
#define UD_RENAME_NOREPLACE(a,b) syscall(SYS_renameat2,AT_FDCWD,a,AT_FDCWD,b,1u)
#endif
#ifndef UD_LINK
#define UD_LINK link
#endif
#ifndef UD_RENAME
#define UD_RENAME rename
#endif
/* Only required operations may set the failure record. Capture before cleanup,
 * optional probes or logging can change errno. ud_select serializes this state. */
static const char *ud_error_call;
static int ud_error_number;
static struct {
    unsigned noreplace,hardlink,plain;
    int flock_ok,fcntl_ok,lock_open_error,flock_error,fcntl_error;
    int noreplace_error,link_error,file_time_error,dir_time_error,dirsync_ok,dirsync_error;
} ud_used;
static int ud_failure(const char *call,int error) {
    if(!ud_error_call){ud_error_call=call;ud_error_number=error?error:EIO;}
    errno=ud_error_number;
    return -1;
}
static int ud_fail(const char *call) { return ud_failure(call,errno); }
/* The app runs migration before opening user files. Supported advisory locks
 * additionally serialize cooperating processes; the mutex also covers threads
 * when FUSE implements neither lock. With neither lock nor no-replace supported,
 * checked rename requires that startup ownership (no external destination writer).
 * POSIX rename alone cannot provide compare-and-swap against arbitrary writers. */
static int ud_publish(const char *tmp,const char *dst) {
    if(!UD_RENAME_NOREPLACE(tmp,dst)){ud_used.noreplace++;return 0;}
    ud_used.noreplace_error=errno;
    /* Every error of these optional accelerators falls back, including EIO. */
    if(!UD_LINK(tmp,dst)){ud_used.hardlink++;return 0;}
    ud_used.link_error=errno;
    struct stat target;
    if(!lstat(dst,&target))return ud_failure("lstat(publish-existing)",EEXIST);
    if(errno!=ENOENT)return ud_fail("lstat(publish)");
    if(UD_RENAME(tmp,dst))return ud_fail("rename");
    ud_used.plain++;return 0;
}

typedef struct { uint32_t h[8]; uint64_t bytes; unsigned used; unsigned char block[64]; } ud_sha;
static uint32_t ud_rr(uint32_t x, unsigned n) { return x >> n | x << (32-n); }
static void ud_block(ud_sha *s, const unsigned char *p) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64];
    for (unsigned i=0;i<16;i++) w[i]=(uint32_t)p[4*i]<<24 | (uint32_t)p[4*i+1]<<16 | (uint32_t)p[4*i+2]<<8 | p[4*i+3];
    for (unsigned i=16;i<64;i++) w[i]=w[i-16]+(ud_rr(w[i-15],7)^ud_rr(w[i-15],18)^(w[i-15]>>3))+w[i-7]+(ud_rr(w[i-2],17)^ud_rr(w[i-2],19)^(w[i-2]>>10));
    uint32_t a=s->h[0],b=s->h[1],c=s->h[2],d=s->h[3],e=s->h[4],f=s->h[5],g=s->h[6],h=s->h[7];
    for(unsigned i=0;i<64;i++) {
        uint32_t t=h+(ud_rr(e,6)^ud_rr(e,11)^ud_rr(e,25))+((e&f)^(~e&g))+k[i]+w[i];
        uint32_t u=(ud_rr(a,2)^ud_rr(a,13)^ud_rr(a,22))+((a&b)^(a&c)^(b&c));
        h=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+u;
    }
    s->h[0]+=a;s->h[1]+=b;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;s->h[5]+=f;s->h[6]+=g;s->h[7]+=h;
}
static void ud_update(ud_sha *s, const unsigned char *p, size_t n) {
    s->bytes+=n;
    while(n) { size_t m=64-s->used;if(m>n)m=n;memcpy(s->block+s->used,p,m);s->used+=m;p+=m;n-=m;if(s->used==64){ud_block(s,s->block);s->used=0;} }
}
static int ud_hash(const char *path, char hex[65], off_t *size) {
    int fd=open(path,O_RDONLY|O_NOFOLLOW);if(fd<0)return ud_fail("open(hash)");
    struct stat st,after;int failed=0;
    if(fstat(fd,&st))failed=ud_fail("fstat(hash)");
    else if(!S_ISREG(st.st_mode))failed=ud_failure("fstat(hash-type)",EINVAL);
    ud_sha s={{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19},0,0,{0}};
    unsigned char buf[32768];
    while(!failed) {
        ssize_t n=read(fd,buf,sizeof buf);
        if(n<0){if(errno==EINTR)continue;failed=ud_fail("read(hash)");break;}
        if(!n)break;
        ud_update(&s,buf,(size_t)n);
    }
    if(!failed) {
        if(fstat(fd,&after))failed=ud_fail("fstat(hash-after)");
        else if(s.bytes!=(uint64_t)st.st_size||after.st_size!=st.st_size||
            after.st_mtim.tv_sec!=st.st_mtim.tv_sec||after.st_mtim.tv_nsec!=st.st_mtim.tv_nsec)
            failed=ud_failure("verify(hash-stability)",EIO);
    }
    if(close(fd))failed=ud_fail("close(hash)");
    if(failed)return -1;
    *size=(off_t)s.bytes; uint64_t bits=s.bytes*8;
    unsigned char tail[128]={0x80}; unsigned pad=s.used<56?56-s.used:120-s.used;
    for(unsigned i=0;i<8;i++)tail[pad+i]=(unsigned char)(bits>>(56-i*8));
    ud_update(&s,tail,pad+8);
    for(unsigned i=0;i<8;i++)snprintf(hex+i*8,9,"%08x",s.h[i]);
    return 0;
}
typedef struct { unsigned copied,conflicts; FILE *manifest; int already; } ud_result;
static int ud_join(char out[4096],const char *a,const char *b) {
    int n=snprintf(out,4096,"%s/%s",a,b);
    return n<0||n>=4096?ud_failure("path-length",ENAMETOOLONG):0;
}
static int ud_dir(const char *path) {
    struct stat st;
    if(!lstat(path,&st))return S_ISDIR(st.st_mode)?0:ud_failure("lstat(directory-type)",ENOTDIR);
    if(errno!=ENOENT)return ud_fail("lstat(directory)");
    if(!mkdir(path,0775))return 0;
    int error=errno;
    if(error==EEXIST&&!lstat(path,&st)&&S_ISDIR(st.st_mode))return 0;
    return ud_failure("mkdir",error);
}
/* Directory durability is best effort on shared storage. File fsync is required.
 * Do not turn a successfully verified copy into fallback-old over metadata APIs. */
static void ud_sync_dir(const char *path) {
    int fd=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(fd<0){ud_used.dirsync_error=errno;return;}
    if(fsync(fd))ud_used.dirsync_error=errno;else ud_used.dirsync_ok=1;
    if(close(fd))ud_used.dirsync_error=errno;
}
/* Manifest paths use hex encoding, so tabs/newlines in names remain unambiguous. */
static int ud_record(ud_result *r,const char *rel,const char *status,off_t size,const char *hash) {
    if(fprintf(r->manifest,"%s\t%lld\t%s\t",status,(long long)size,hash)<0)return ud_fail("fprintf(manifest)");
    for(const unsigned char *p=(const unsigned char *)rel;*p;p++)
        if(fprintf(r->manifest,"%02x",*p)<0)return ud_fail("fprintf(manifest-path)");
    return fputc('\n',r->manifest)==EOF?ud_fail("fputc(manifest)"):0;
}
static int ud_file(const char *src,const char *dst,const char *rel,ud_result *r) {
    char sh[65],dh[65];off_t ss,ds;struct stat st,existing;
    if(lstat(src,&st))return ud_fail("lstat(source)");
    if(!S_ISREG(st.st_mode))return ud_failure("lstat(source-type)",EINVAL);
    if(ud_hash(src,sh,&ss))return -1;
    if(!lstat(dst,&existing)) {
        if(!S_ISREG(existing.st_mode))return ud_failure("lstat(destination-type)",EINVAL);
        if(ud_hash(dst,dh,&ds))return -1;
        int conflict=ss!=ds||strcmp(sh,dh);
        if(conflict){r->conflicts++;UD_LOG("[userdata] conflict keep-new %s",dst);}
        return ud_record(r,rel,conflict?"keep-new":"same",ds,dh);
    }
    if(errno!=ENOENT)return ud_fail("lstat(destination)");
    char tmp[4096];int n=snprintf(tmp,sizeof tmp,"%s.ud-XXXXXX",dst);
    if(n<0||n>=(int)sizeof tmp)return ud_failure("path-length(temp)",ENAMETOOLONG);
    int out=mkstemp(tmp);if(out<0)return ud_fail("mkstemp(copy)");
    int in=open(src,O_RDONLY|O_NOFOLLOW),failed=0;
    if(in<0)failed=ud_fail("open(source)");
    unsigned char buf[32768];
    while(!failed) {
        ssize_t got=read(in,buf,sizeof buf);
        if(got<0){if(errno==EINTR)continue;failed=ud_fail("read(copy)");break;}
        if(!got)break;
        ssize_t pos=0;
        while(pos<got) {
            ssize_t w=write(out,buf+pos,(size_t)(got-pos));
            if(w<0&&errno==EINTR)continue;
            if(w<=0){failed=w<0?ud_fail("write"):ud_failure("write",EIO);break;}
            pos+=w;
        }
    }
    if(in>=0&&close(in))failed=ud_fail("close(source)");
    struct timespec times[2]={st.st_atim,st.st_mtim};
    if(!failed) {
        if(futimens(out,times))ud_used.file_time_error=errno;
        if(fsync(out))failed=ud_fail("fsync(file)");
    }
    if(close(out))failed=ud_fail("close(copy)");
    char again[65];off_t as;
    if(!failed) {
        if(ud_hash(tmp,dh,&ds)||ud_hash(src,again,&as))failed=1;
        else if(ss!=ds||strcmp(sh,dh)||ss!=as||strcmp(sh,again))failed=ud_failure("verify(copy)",EIO);
    }
    if(!failed) {
        if(ud_publish(tmp,dst))failed=1;
        else if(ud_hash(dst,dh,&ds))failed=1;
        else if(ss!=ds||strcmp(sh,dh))failed=ud_failure("verify(published)",EIO);
        /* Never delete a published destination on failure: it may be user data. */
    }
    unlink(tmp); /* only our unpublished staging file (or extra hardlink) */
    if(failed)return -1;
    r->copied++;return ud_record(r,rel,"copied",ds,dh);
}
static int ud_tree(const char *src,const char *dst,const char *rel,ud_result *r) {
    struct stat st,original,target;
    if(lstat(src,&original))return ud_fail("lstat(source-directory)");
    if(!S_ISDIR(original.st_mode))return ud_failure("lstat(source-directory-type)",ENOTDIR);
    int created=lstat(dst,&target)!=0;
    if(ud_dir(dst))return -1;
    DIR *dir=opendir(src);if(!dir)return ud_fail("opendir");
    int failed=0;struct dirent *entry;
    for(;;) {
        errno=0;entry=readdir(dir);
        if(!entry){if(errno)failed=ud_fail("readdir");break;}
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        if(!*rel&&(!strcmp(entry->d_name,".migrated")||!strcmp(entry->d_name,".migration.lock"))) {
            failed=ud_failure("reserved-source-name",EINVAL);break;
        }
        char a[4096],b[4096],name[4096];
        if(ud_join(a,src,entry->d_name)||ud_join(b,dst,entry->d_name)||ud_join(name,rel,entry->d_name)){failed=1;break;}
        if(lstat(a,&st)){failed=ud_fail("lstat(entry)");break;}
        if(S_ISDIR(st.st_mode)) {if(ud_tree(a,b,name,r)){failed=1;break;}}
        else if(ud_file(a,b,name,r)){failed=1;break;}
    }
    if(closedir(dir))failed=ud_fail("closedir");
    if(created&&!failed) {
        struct timespec times[2]={original.st_atim,original.st_mtim};
        if(utimensat(AT_FDCWD,dst,times,AT_SYMLINK_NOFOLLOW))ud_used.dir_time_error=errno;
    }
    if(!failed)ud_sync_dir(dst);
    return failed?-1:0;
}
/* Returns new root on success, old root on failure. Marker only after complete
 * traversal and verification. An absent old root is a successful fresh profile. */
static const char *ud_select(const char *old,const char *dest,ud_result *r) {
    static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mutex);
    memset(r,0,sizeof *r);memset(&ud_used,0,sizeof ud_used);
    ud_error_call=NULL;ud_error_number=0;
    char marker[4096],lockpath[4096],temp[4096]={0};struct stat st;
    int lock=-1,fd=-1,failed=1,temp_owned=0;FILE *manifest=NULL;
    if(ud_dir(dest)||ud_join(marker,dest,".migrated")||ud_join(lockpath,dest,".migration.lock"))goto done;
    /* Open/acquisition of advisory locks is optional too. Local serialization and
     * the startup lifecycle remain available even if these APIs all fail. */
    lock=open(lockpath,O_RDWR|O_CREAT|O_NOFOLLOW,0664);
    if(lock<0)ud_used.lock_open_error=errno;
    else {
        int rc=flock(lock,LOCK_EX);
        if(rc)ud_used.flock_error=errno;else ud_used.flock_ok=1;
        struct flock record_lock={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=0,.l_len=0};
        rc=fcntl(lock,F_SETLKW,&record_lock);
        if(rc)ud_used.fcntl_error=errno;else ud_used.fcntl_ok=1;
    }
    if(!lstat(marker,&st)) {
        if(!S_ISREG(st.st_mode)){ud_failure("lstat(marker-type)",EINVAL);goto done;}
        r->already=1;failed=0;goto done;
    }
    if(errno!=ENOENT){ud_fail("lstat(marker)");goto done;}
    if(ud_join(temp,dest,".manifest-XXXXXX"))goto done;
    fd=mkstemp(temp);if(fd<0){ud_fail("mkstemp(manifest)");goto done;}
    temp_owned=1;
    manifest=fdopen(fd,"w");
    if(!manifest){ud_fail("fdopen(manifest)");close(fd);goto done;}
    r->manifest=manifest;
    if(!lstat(old,&st)){if(ud_tree(old,dest,"",r))goto done;}
    else if(errno!=ENOENT){ud_fail("lstat(legacy)");goto done;}
    if(fflush(manifest)){ud_fail("fflush(manifest)");goto done;}
    if(fsync(fd)){ud_fail("fsync(manifest)");goto done;}
    int rc=fclose(manifest);manifest=NULL;r->manifest=NULL;
    if(rc){ud_fail("fclose(manifest)");goto done;}
    /* Both data and manifest are synced before publishing the marker last. */
    if(ud_publish(temp,marker))goto done;
    ud_sync_dir(dest);failed=0;
done:
    if(manifest){if(fclose(manifest))ud_fail("fclose(manifest)");r->manifest=NULL;}
    if(temp_owned)unlink(temp);
    if(lock>=0)close(lock); /* optional lock cleanup cannot change the recorded error */
    UD_LOG("[userdata] primitives publish=renameat2:%u,link:%u,rename:%u probe_errno=renameat2:%d,link:%d locks=mutex,flock:%d,fcntl:%d lock_errno=open:%d,flock:%d,fcntl:%d timestamps_errno=futimens:%d,utimensat:%d dir-fsync=%d dir-fsync_errno=%d",
        ud_used.noreplace,ud_used.hardlink,ud_used.plain,ud_used.noreplace_error,ud_used.link_error,
        ud_used.flock_ok,ud_used.fcntl_ok,ud_used.lock_open_error,ud_used.flock_error,ud_used.fcntl_error,
        ud_used.file_time_error,ud_used.dir_time_error,ud_used.dirsync_ok,ud_used.dirsync_error);
    if(failed)UD_LOG("[userdata] migration failed old=%s new=%s call=%s errno=%d",old,dest,
        ud_error_call?ud_error_call:"unknown",ud_error_number?ud_error_number:EIO);
    int error=ud_error_number;
    pthread_mutex_unlock(&mutex);
    if(failed)errno=error?error:EIO;
    return failed?old:dest;
}
#endif
