#define _GNU_SOURCE
/* Differential tests of real shipped Win32 file entries, with cache ON/OFF.
 * Only guest memory, handles, perf and scheduling are test adapters. */
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
static int machine_held = 1, timestamp_outside_machine;
static int checked_futimens(int fd, const struct timespec times[2]) {
    if (!machine_held) timestamp_outside_machine = 1;
    return futimens(fd, times);
}
#define futimens checked_futimens
#ifndef CRYO_TEST_FILES_SOURCE
#define CRYO_TEST_FILES_SOURCE "../android/host/files.c"
#endif
#include CRYO_TEST_FILES_SOURCE
#undef futimens
static void (*on_reentry)(void);
uint32_t g_eax,g_edx,g_ecx,g_esp;
ptrdiff_t g_mem_base;
static void_object objects[2];
static uint32_t last_error;
void_object *void_handle_get(uint32_t h,int kind) { return h>=1&&h<=2&&(kind==VOID_OBJ_FILE||kind==VOID_OBJ_FIND)?&objects[h-1]:NULL; }
uint32_t void_handle_dup(uint32_t h) { return h; }
int void_handle_close(uint32_t h) { (void)h; return 1; }
void void_set_last_error(uint32_t e) { last_error=e; }
uint32_t void_get_last_error(void) { return last_error; }
void void_blocking_begin(void) { machine_held = 0; }
void void_blocking_end(void) {
    machine_held = 1;
    if (on_reentry) { void (*hook)(void) = on_reentry; on_reentry = NULL; hook(); }
}
int void_vm_writable(uint32_t a,uint32_t n) { return a<2000000 && n<=2000000-a; }
int void_vm_readable(uint32_t a,uint32_t n) { return void_vm_writable(a,n); }
#include "host_file_trace_stubs.h"
void void_machine_offer_audio(void) {}
void void_perf_add_calls(int kind, uint64_t calls, uint64_t bytes) { (void)kind; (void)calls; (void)bytes; }
uint64_t void_perf_now_ns(void) { return 0; }
void void_perf_add(int kind,uint64_t ns,uint64_t bytes) { (void)kind;(void)ns;(void)bytes; }
void void_log(const char *fmt,...) { (void)fmt; }
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %d iteration %d packed %d\n",__LINE__,iteration,packed); return 1; } } while(0)
static file_t replacement;
static void reuse_handle(void) { objects[0].data = &replacement; }
int main(void) {
    unsigned char *mem=mmap((void *)(uintptr_t)VOID_GUEST_BASE,2000000,
        PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
    if(mem==MAP_FAILED) { perror("guest mmap"); return 2; }
    g_mem_base=(ptrdiff_t)mem; g_esp=0x100;
    int iteration=0,packed=0;
    /* Each child is a fresh launch; runtime env edits must not change policy. */
    const char *policies[] = {NULL, "", "0", "yes", "1", "01"};
    for (unsigned i = 0; i < sizeof policies / sizeof *policies; ++i) {
        pid_t child = fork(); CHECK(child >= 0);
        if (!child) {
            if (policies[i]) setenv("CRYO_READ_AHEAD", policies[i], 1);
            else unsetenv("CRYO_READ_AHEAD");
            int expected = !policies[i] || !strcmp(policies[i], "1");
            CHECK(read_ahead_on() == expected);
            setenv("CRYO_READ_AHEAD", expected ? "0" : "1", 1);
            CHECK(read_ahead_on() == expected);
            __atomic_store_n(&read_untracked_writes, 1, __ATOMIC_SEQ_CST);
            CHECK(!read_ahead_on());
            _exit(0);
        }
        int status; CHECK(waitpid(child, &status, 0) == child);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    unsetenv("CRYO_READ_AHEAD"); CHECK(read_ahead_on());
    puts("PASS cached launch policies and live untracked-write override");
    __atomic_store_n(&cryo_ls_enabled, 1, __ATOMIC_RELAXED);
    char path[]="/tmp/cryo-file-read-XXXXXX";
    int fd=mkstemp(path); CHECK(fd>=0);
    unsigned char data[4096]; for(unsigned i=0;i<sizeof data;i++) data[i]=(i*73+i/9)&255;
    for(int i=0;i<256;i++) CHECK(write(fd,data,sizeof data)==sizeof data);
    strcpy(game_root,"/tmp");
    for(packed=0;packed<2;packed++) {
        file_t f[2]={0};
        for(int k=0;k<2;k++) {
            f[k].fd=open(path,O_RDONLY); CHECK(f[k].fd>=0);
            f[k].host_path=path; f[k].ahead_regular_readonly=1;
            f[k].granted_access=GENERIC_READ_; f[k].packed=packed;
            f[k].packed_size=700003; f[k].bias=packed?123:0;
            /* Loose files: handle 1 keeps its own position (asset), handle 2 uses the kernel's: the reference. */
            f[k].asset=k==0&&file_is_asset(&f[k]); CHECK(packed||k||f[k].asset);
            pthread_mutex_init(&f[k].lock,NULL); objects[k].data=&f[k];
        }
        for(iteration=0;iteration<30000;iteration++) {
            unsigned op=rand()%8;
            uint32_t n=rand()%3?rand()%16384:16384+rand()%45000;
            uint32_t at=rand()%1100000;
            int overlap=rand()%3==0;
            if(iteration<500) { op=0;n=32;overlap=0; }
            uint32_t result[2],err[2],count[2]; unsigned char output[2][65536];
            uint64_t position[2];
            for(int k=0;k<2;k++) {
                /* Exercise the live bypass in this isolated harness. Production
                 * never clears this flag after exporting an fd/writable map. */
                __atomic_store_n(&read_untracked_writes, k, __ATOMIC_SEQ_CST);
                ARG(0)=k+1;ARG(1)=0x10000;ARG(2)=n;ARG(3)=0x200;ARG(4)=overlap?0x300:0;
                MEM32(0x308)=at; MEM32(0x30c)=0; MEM32(0x300)=0xdeadbeef;MEM32(0x304)=0xdeadbeef;
                memset(GPTR(0x10000),0x6a,65536); last_error=0x1234;
                if(op<4) result[k]=ReadFile_impl();
                else if(op==4) { ARG(1)=at;ARG(2)=0;ARG(3)=0;result[k]=SetFilePointer_impl(); }
                else if(op==5) { ARG(1)=(uint32_t)(int32_t)(at%200-100);ARG(2)=0;ARG(3)=1;result[k]=SetFilePointer_impl(); }
                else if(op==6) { ARG(1)=0x200;result[k]=GetFileSize_impl(); }
                else { ARG(1)=at;ARG(2)=0;ARG(3)=0x200;ARG(4)=0;result[k]=SetFilePointerEx_impl(); }
                err[k]=last_error;count[k]=MEM32(0x200);memcpy(output[k],GPTR(0x10000),65536);
                position[k]=packed||f[k].asset?f[k].position:(uint64_t)lseek(f[k].fd,0,SEEK_CUR);
                if(k) CHECK(MEM32(0x300)==(op<4&&overlap&&result[k]?0u:0xdeadbeefu));
            }
            CHECK(result[0]==result[1] && err[0]==err[1] && count[0]==count[1]);
            CHECK(position[0]==position[1] && !memcmp(output[0],output[1],65536));
            if(iteration%137==0) { /* writes through another handle */
                ARG(0)=2; int saved=f[1].fd; f[1].fd=fd; f[1].packed=0;
                ARG(1)=0x400;MEM32(0x400)=iteration;ARG(2)=4;ARG(3)=0;ARG(4)=0x300;
                MEM32(0x308)=at;MEM32(0x30c)=0;CHECK(WriteFile_impl()==1);
                f[1].fd=saved;f[1].packed=packed;
            }
        }
        __atomic_store_n(&read_untracked_writes, 0, __ATOMIC_SEQ_CST);
        CHECK(f[0].ahead.data!=NULL && f[1].ahead.data==NULL);
        CHECK(lseek(fd,0,SEEK_SET)==0);
        for(int j=0;j<256;++j) CHECK(write(fd,data,sizeof data)==sizeof data);
        read_invalidate();
        /* Guest sizes proven at 004E09AF/004E09D6: count then uint16 elements.
         * Include 1/4/32-byte reads and assert actual kernel-read reduction. */
        for (unsigned n = 1; n <= 32; n = n == 1 ? 2 : n == 2 ? 4 : 32) {
            file_t *seq = &f[0]; free(seq->ahead.data); memset(&seq->ahead, 0, sizeof seq->ahead);
            CHECK(file_seek(seq, 0, SEEK_SET) == 0);
            uint64_t before_calls = cryo_ls_counters[CLS_READFILE].calls;
            uint64_t before_sys = cryo_ls_counters[CLS_READ_SYSCALL].calls;
            for (int j = 0; j < 10000; ++j) {
                ARG(0)=1; ARG(1)=0x10000; ARG(2)=n; ARG(3)=0x200; ARG(4)=0;
                CHECK(ReadFile_impl()==1 && MEM32(0x200)==n);
                for (unsigned k=0;k<n;++k)
                    CHECK(MEM8(0x10000+k)==data[(seq->bias+(uint64_t)j*n+k)%4096]);
            }
            CHECK(cryo_ls_counters[CLS_READFILE].calls-before_calls==10000);
            uint64_t sys = cryo_ls_counters[CLS_READ_SYSCALL].calls-before_sys;
            CHECK(sys<=4);
            CHECK((packed||seq->asset?seq->position:(uint64_t)lseek(seq->fd,0,SEEK_CUR))==10000*n);
            printf("PASS default ReadFile packed=%d size=%u calls=10000 read_syscalls=%llu\n",packed,n,(unsigned long long)sys);
            if(n==32) break;
        }
        /* Writable/save/userdata/native-fd paths must never consume a warm
         * cache, even when it contains exactly the requested bytes. */
        file_t *guarded=&f[0];
        for (int guard=0;guard<4;++guard) {
            guarded->host_path=guard==1?"/tmp/Save/asset":guard==2?"/tmp/userdata/asset":path;
            guarded->granted_access=guard==0?GENERIC_READ_|FILE_WRITE_DATA_:GENERIC_READ_;
            /* Packed members are immutable by definition; pathname exclusions
             * apply to loose files only, so use a loose fixture here. */
            guarded->packed=0; guarded->bias=0; guarded->asset=file_is_asset(guarded);
            CHECK(guarded->asset==(guard==3));
            __atomic_store_n(&read_untracked_writes,guard==3,__ATOMIC_SEQ_CST);
            CHECK(file_seek(guarded,0,SEEK_SET)==0);
            uint64_t before_sys=cryo_ls_counters[CLS_READ_SYSCALL].calls;
            for(int j=0;j<20;++j) {
                ARG(0)=1;ARG(1)=0x10000;ARG(2)=2;ARG(3)=0x200;ARG(4)=0;
                CHECK(ReadFile_impl()==1 && MEM32(0x200)==2);
            }
            CHECK(cryo_ls_counters[CLS_READ_SYSCALL].calls-before_sys==20);
        }
        __atomic_store_n(&read_untracked_writes,0,__ATOMIC_SEQ_CST);
        for(int k=0;k<2;k++) { free(f[k].ahead.data);close(f[k].fd);pthread_mutex_destroy(&f[k].lock); }
        printf("PASS real ReadFile/seek/size ON vs OFF: packed=%d, 30000 operations\n",packed);
    }
    /* Deterministic close/reuse at guest reentry. A retained read must restore
     * its original object's times, never the new occupant of the handle slot.
     * Also check timestamp policy is accessed only after machine reacquisition. */
    for (int small = 0; small < 2; ++small) {
        file_t original = {0};
        original.fd = open(path, O_RDONLY); CHECK(original.fd >= 0);
        original.host_path = path; original.ahead_regular_readonly = 1;
        original.granted_access = GENERIC_READ_; original.keep_times = 1; original.asset = file_is_asset(&original); CHECK(original.asset);
        struct stat st; CHECK(fstat(original.fd, &st) == 0);
        original.kept_times[0] = st.st_atim;
        pthread_mutex_init(&original.lock, NULL);
        replacement = (file_t){0}; replacement.fd = -1; replacement.keep_times = 1;
        objects[0].data = &original;
        __atomic_store_n(&read_untracked_writes, 0, __ATOMIC_SEQ_CST);
        ARG(0)=1; ARG(1)=0x10000; ARG(2)=small?32:32768; ARG(3)=0x200; ARG(4)=0;
        timestamp_outside_machine=0; on_reentry=reuse_handle;
        CHECK(ReadFile_impl()==1 && MEM32(0x200)==(small?32u:32768u));
        CHECK(objects[0].data==&replacement && !timestamp_outside_machine);
        CHECK(original.position==(small?32u:32768u) && lseek(original.fd,0,SEEK_CUR)==0);
        free(original.ahead.data);close(original.fd);pthread_mutex_destroy(&original.lock);
    }
    puts("PASS retained object after handle reuse and timestamp machine-lock policy");
    /* The same for WriteFile: a large write runs without the machine, a small one keeps it, and the handle may be reused meanwhile. */
    for (int small = 0; small < 2; ++small) {
        char out[1024]; snprintf(out, sizeof out, "%s.out", path);
        file_t original = {0};
        original.fd = open(out, O_RDWR | O_CREAT | O_TRUNC, 0600); CHECK(original.fd >= 0);
        original.host_path = out; original.granted_access = GENERIC_WRITE_;
        pthread_mutex_init(&original.lock, NULL);
        replacement = (file_t){0}; replacement.fd = -1; replacement.keep_times = 1;
        objects[0].data = &original;
        uint32_t n = small ? 4095 : 786486;
        for (uint32_t i = 0; i < n; ++i) ((uint8_t *)GPTR(0x10000))[i] = (uint8_t)(i * 7 + (i >> 8));
        ARG(0)=1; ARG(1)=0x10000; ARG(2)=n; ARG(3)=0x200; ARG(4)=0;
        timestamp_outside_machine=0; on_reentry=reuse_handle;
        CHECK(WriteFile_impl()==1 && MEM32(0x200)==n && !timestamp_outside_machine);
        CHECK((objects[0].data==&replacement) == !small); on_reentry=NULL;
        static uint8_t back[800000];
        CHECK(lseek(original.fd,0,SEEK_CUR)==(off_t)n && pread(original.fd,back,sizeof back,0)==(ssize_t)n && !memcmp(back,GPTR(0x10000),n));
        close(original.fd); unlink(out); pthread_mutex_destroy(&original.lock);
    }
    puts("PASS WriteFile: large writes without the machine lock, position and bytes right, handle reused meanwhile");
    close(fd);unlink(path);munmap(mem,2000000);return 0;
}

