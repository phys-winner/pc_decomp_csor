/* Differential parser oracle + concurrent first-use of the shipped runtime.
 * Dead state/verify functions are discarded by the PC runner's gc-sections. */
#include "../android/native/native_rt.c"
#include <assert.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
static unsigned random_state = 0xa610e;
static unsigned random_next(void) {
    random_state ^= random_state << 13; random_state ^= random_state >> 17;
    return random_state ^= random_state << 5;
}
static int old_has(const char *list, uint32_t va) {
    const char *cursor = list;
    while (*cursor) {
        char *end = NULL;
        while (*cursor && !isxdigit((unsigned char)*cursor)) cursor++;
        if (!*cursor) break;
        unsigned long value = strtoul(cursor, &end, 16);
        if (end == cursor) { cursor++; continue; }
        if ((uint32_t)value == va) return 1;
        cursor = end;
    }
    return 0;
}
static int expected_on, expected_verify;
static void *check_thread(void *unused) {
    (void)unused;
    for (int i=0;i<10000;++i) {
        assert(cryo_native_on(0x004013c5)==expected_on);
        assert(cryo_native_verify(0x004013c5)==expected_verify);
    }
    return NULL;
}
int main(void) {
    const char *cases[]={"", "0", "1", "004013C5", "0x004013c5,0X60E030", "+-004013C5/60E030",
        "face;garbage;dead beef", "00000000000000000000000000000000000000001",
        "1004013c5,fffffffffffffffffffffffffffffffffff", "0x;0X;0xg,0", "a,a,A,a"};
    const char alphabet[]="0123456789abcdefABCDEFxX+- ,:/\t_z";
    unsigned queries=0;
    for (unsigned trial=0;trial<20000;++trial) {
        char input[1024], old[512];
        if (trial<sizeof cases/sizeof *cases) snprintf(input,sizeof input,"%s",cases[trial]);
        else {
            size_t n=random_next()%sizeof input;
            for(size_t i=0;i<n;++i) input[i]=alphabet[random_next()%(sizeof alphabet-1)];
            input[n]=0;
        }
        strncpy(old,input,sizeof old-1);old[sizeof old-1]=0;
        native_list list={0};parse_list(&list,input);
        assert(list.count<=256);
        for(size_t i=0;i<list.count;++i) { assert(old_has(old,list.values[i]));++queries; }
        for(unsigned i=0;i<32;++i) {
            uint32_t va=i==0?0:i==1?0xffffffff:i==2?0x4013c5:random_next();
            assert(list_has(&list,va)==old_has(old,va));++queries;
        }
    }
    /* The maximum token count fits without dropping the last address. */
    char maximal[512];for(unsigned i=0;i<511;++i) maximal[i]=i%2?',':'a';maximal[511]=0;
    native_list max_list={0};parse_list(&max_list,maximal);assert(max_list.count==256);
    for(unsigned mode=0;mode<6;++mode) {
        pid_t child=fork();assert(child>=0);
        if(!child) {
            unsetenv("CRYO_NATIVE");unsetenv("CRYO_NATIVE_VERIFY");
            expected_on=0;expected_verify=0;
            if(mode==1) {setenv("CRYO_NATIVE","",1);expected_on=1;}
            if(mode==2) {setenv("CRYO_NATIVE","0",1);setenv("CRYO_NATIVE_VERIFY","1",1);expected_verify=1;}
            if(mode==3) {setenv("CRYO_NATIVE","004013C5",1);setenv("CRYO_NATIVE_VERIFY","0x004013c5",1);expected_verify=1;}
            if(mode==4) {setenv("CRYO_NATIVE","60e030",1);expected_on=1;setenv("CRYO_NATIVE_VERIFY","0",1);}
            if(mode==5) {setenv("CRYO_NATIVE","00",1);expected_on=1;setenv("CRYO_NATIVE_VERIFY","01",1);}
            pthread_t threads[12];
            for(int i=0;i<12;++i) assert(!pthread_create(&threads[i],NULL,check_thread,NULL));
            for(int i=0;i<12;++i) assert(!pthread_join(threads[i],NULL));
            setenv("CRYO_NATIVE","004013C5",1);setenv("CRYO_NATIVE_VERIFY","1",1);
            check_thread(NULL); /* Both options were already immutable before p2c. */
            _exit(0);
        }
        int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    }
    printf("PASS native options: %u old-parser differential queries; 6 launch modes x 12 concurrent threads\n",queries);
    return 0;
}
