/* Exact storage-transfer tests: compare every backing slot and metadata byte,
 * including inactive slots, lazy backing TW/SW, C1 and exact FILD shadows. */
#define RECOMP_GENERATED_CODE
#include "recomp_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

/* Compile the production helper itself; unused native entry points are GCed. */
#include "../android/native/hot_x87.c"

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf;
int g_fp_top, g_fp_sp, void_fpu_cmp;
uint16_t g_fpu_cw, g_fpu_sw, g_fpu_tw;
unsigned g_fpu_top_bias;
uint64_t g_fp_round_mask, g_fp_store_mask;
double g_st_win[RECOMP_X87_SLOTS];
int64_t g_st_i64_win[RECOMP_X87_SLOTS];

struct state {
    double values[RECOMP_X87_SLOTS];
    int64_t shadows[RECOMP_X87_SLOTS];
    int top, sp, cmp;
    uint16_t cw, sw, tw;
    uint8_t c1, irregular;
    unsigned bias, limit;
    uint64_t round_mask, store_mask;
};
static void save(struct state *s) {
    memset(s, 0, sizeof *s);
    memcpy(s->values, g_st_win, sizeof s->values);
    memcpy(s->shadows, g_st_i64_win, sizeof s->shadows);
    s->top=g_fp_top; s->sp=g_fp_sp; s->cmp=void_fpu_cmp;
    s->cw=g_fpu_cw; s->sw=g_fpu_sw; s->tw=g_fpu_tw;
    s->c1=g_fpu_c1; s->irregular=g_fpu_irregular;
    s->bias=g_fpu_top_bias; s->limit=g_fpu_fast_limit;
    s->round_mask=g_fp_round_mask; s->store_mask=g_fp_store_mask;
}
static void restore(const struct state *s) {
    memcpy(g_st_win, s->values, sizeof s->values);
    memcpy(g_st_i64_win, s->shadows, sizeof s->shadows);
    g_fp_top=s->top; g_fp_sp=s->sp; void_fpu_cmp=s->cmp;
    g_fpu_cw=s->cw; g_fpu_sw=s->sw; g_fpu_tw=s->tw;
    g_fpu_c1=s->c1; g_fpu_irregular=s->irregular;
    g_fpu_top_bias=s->bias; g_fpu_fast_limit=s->limit;
    g_fp_round_mask=s->round_mask; g_fp_store_mask=s->store_mask;
}
static uint64_t rng=0x9e3779b97f4a7c15ull;
static uint64_t random64(void) {
    rng ^= rng << 13; rng ^= rng >> 7; return rng ^= rng << 17;
}
static void prepare(int depth, int sp, unsigned seed) {
    static const uint64_t special[] = {0, 0x8000000000000000ull, 1,
        0x7ff0000000000000ull, 0xfff0000000000000ull, 0x7ff8123456789abcull,
        0x7ff0123456789abcull, 0xfff0000000000001ull};
    for (unsigned j=0; j<RECOMP_X87_SLOTS; ++j) {
        uint64_t bits = j<8 ? special[(seed+j)&7] : random64();
        memcpy(&g_st_win[j], &bits, sizeof bits);
        g_st_i64_win[j] = (int64_t)random64();
    }
    g_fp_top=depth; g_fp_sp=sp;
    g_fpu_top_bias=random64()&7;
    g_fpu_tw=random64();
    g_fpu_irregular=(seed>>1)&1;
    g_fpu_fast_limit=g_fpu_irregular ? 0 : 8;
    g_fpu_c1=seed&1;
    fp_set_cw(random64()); g_fpu_sw=random64();
    void_fpu_cmp=(seed&4) ? (int)(0x10000u | (random64()&0xffff)) : (int)(seed%4)-1;
}
static struct state wrapper_input;
static unsigned wrapper_mode, wrapper_calls;
void sub_0060E030(void) {
    save(&wrapper_input); ++wrapper_calls;
    /* The wrapper remains opaque and may observe inactive registers/shadows. */
    if (wrapper_mode & 1) {
        double value=fp_pop(); fp_push(sqrt(value));
        g_st_i64[0]=(int64_t)0x7fffffffffffffffull;
    } else {
        g_st[0]=sqrt(g_st[0]); g_st_i64[0]=0;
    }
    if (wrapper_mode & 2) {
        fp_set_cw(_fpu_cw ^ 0x0f3fu);
        g_fpu_sw ^= 0x7fffu; g_fpu_c1 ^= 1;
        g_fpu_tw ^= 0x55aau; g_fpu_top_bias=(g_fpu_top_bias+3)&7;
        g_fpu_irregular=1; g_fpu_fast_limit=0;
    }
    g_esp += 4;
}
#include "af47.inc"

static unsigned test_af47(void) {
    static const int positions[]={0,7,8,9,10,11,12,16,120,128,239,240,246,247};
    struct state initial, slow, fast, slow_call;
    unsigned cases=0;
    uint8_t before[256], slow_memory[256], fast_memory[256], slow_stack[128];
    uint32_t registers[12], want_regs[12];
    for (unsigned seed=0; seed<32; ++seed)
    for (int depth=-1; depth<=9; ++depth)
    for (unsigned pos=0; pos<sizeof positions/sizeof *positions; ++pos) {
        prepare(depth,positions[pos],seed); save(&initial);
        for (unsigned j=0; j<256; ++j) before[j]=(uint8_t)random64();
        static const uint32_t special[]={0,0x80000000u,1,0x80000001u,
            0x7f800000u,0xff800000u,0x7fc01234u,0x7f801234u};
        for (unsigned j=0; j<3; ++j) {
            uint32_t value=seed<8 ? special[(seed+j)&7] : (uint32_t)random64();
            memcpy(before+j*4,&value,4);
        }
        *(double*)ADDR(0x67a210)=0x1p-30;
        wrapper_mode=(seed>>2)&3;
        for (unsigned variant=0; variant<2; ++variant) {
            restore(&initial);
            memcpy((void*)ADDR(0x28000),before,sizeof before);
            memset((void*)ADDR(0x30000-64),0x6a,128);
            MEM32(0x30004)=0x28040;
            g_eax=0x12345678; g_ecx=0x28000; g_edx=0x28700; g_esp=0x30000;
            g_ebx=0x1234; g_esi=0x5678; g_edi=0x9abc; g_ebp=0x31000;
            g_flag_k=FK_NONE; g_flag_a=g_flag_b=g_flag_cf=0;
            wrapper_calls=0;
            if (variant) local_af47(); else original_af47();
            if (wrapper_calls!=1) { fprintf(stderr,"FAIL AF47 wrapper calls\n"); exit(1); }
            uint32_t regs[]={g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp,g_flag_k,g_flag_a,g_flag_b,g_flag_cf};
            memcpy(registers,regs,sizeof regs);
            if (!variant) {
                save(&slow); slow_call=wrapper_input;
                memcpy(slow_memory,(void*)ADDR(0x28000),sizeof slow_memory);
                memcpy(want_regs,registers,sizeof registers);
                memcpy(slow_stack,(void*)ADDR(0x30000-64),sizeof slow_stack);
                /* Include guest stack scratch, except return-address bytes are
                 * the same zero sentinel in both direct wrapper calls. */
            } else {
                save(&fast);
                memcpy(fast_memory,(void*)ADDR(0x28000),sizeof fast_memory);
                if (memcmp(&slow,&fast,sizeof slow) || memcmp(&slow_call,&wrapper_input,sizeof slow_call) ||
                        memcmp(slow_memory,fast_memory,sizeof slow_memory) || memcmp(registers,want_regs,sizeof registers) ||
                        memcmp(slow_stack,(void*)ADDR(0x30000-64),sizeof slow_stack)) {
                    fprintf(stderr,"FAIL AF47 seed=%u depth=%d sp=%d mode=%u\n",seed,depth,positions[pos],wrapper_mode);
                    const unsigned char *a=(const unsigned char*)&slow, *b=(const unsigned char*)&fast;
                    for (unsigned j=0;j<sizeof slow;++j) if(a[j]!=b[j]) {
                        fprintf(stderr,"state byte %u: %02x/%02x\n",j,a[j],b[j]); break;
                    }
                    exit(1);
                }
            }
        }
        ++cases;
    }
    return cases;
}
int main(void) {
    void *wanted=(void*)(uintptr_t)(VOID_GUEST_BASE+0x10000u);
    void *memory=mmap(wanted,0x700000u,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (memory==MAP_FAILED || memory!=wanted) { perror("guest mmap"); return 2; }
    static const int positions[]={0,7,8,9,10,15,16,120,128,231,239,240,246,247};
    struct state initial, slow, fast;
    unsigned cases=0, damage_cases=0, eligible[3]={0};
    for (unsigned seed=0; seed<16; ++seed)
    for (int depth=-1; depth<=9; ++depth)
    for (unsigned pos=0; pos<sizeof positions/sizeof *positions; ++pos)
    for (unsigned n=0; n<=8; ++n) {
        prepare(depth, positions[pos], seed); save(&initial);
        double values[8], got[8], want[8]; int64_t shadows[8], gi[8], wi[8];
        for (unsigned j=0; j<8; ++j) {
            memcpy(&values[j], &initial.values[(seed+j)&7], sizeof(double));
            shadows[j]=j==0 ? INT64_MAX : j==1 ? INT64_MIN : (int64_t)random64();
        }
        uint8_t c1=g_fpu_c1;
        for (unsigned j=0; j<n; ++j) X87_GPUSH(values[j],shadows[j]);
        g_fpu_c1=c1; save(&slow); restore(&initial);
        eligible[0] += n>=2 && !g_fpu_irregular && (unsigned)depth<=8-n &&
            g_fp_sp>=(int)n+8 && g_fp_sp<=RECOMP_X87_SLOTS-8;
        lift32_x87_publish(n,values,shadows); save(&fast);
        if (memcmp(&slow,&fast,sizeof slow)) {
            fprintf(stderr,"FAIL publish seed=%u depth=%d sp=%d n=%u\n",seed,depth,positions[pos],n); return 1;
        }
        restore(&initial);
        memset(want,0,sizeof want); memset(wi,0,sizeof wi);
        memset(got,0,sizeof got); memset(gi,0,sizeof gi);
        for (unsigned j=0; j<n; ++j) X87_GPOP(want[j],wi[j]);
        save(&slow); restore(&initial);
        eligible[1] += n>=2 && !g_fpu_irregular && (unsigned)depth<=8 && (unsigned)depth>=n &&
            g_fp_sp<=RECOMP_X87_SLOTS-9-(int)n;
        lift32_x87_import(n,got,gi); save(&fast);
        if (memcmp(&slow,&fast,sizeof slow) || memcmp(want,got,sizeof want) || memcmp(wi,gi,sizeof wi)) {
            fprintf(stderr,"FAIL import seed=%u depth=%d sp=%d n=%u\n",seed,depth,positions[pos],n); return 1;
        }
        restore(&initial);
        for (unsigned j=0; j<n; ++j) fp_push(0.0);
        for (unsigned j=0; j<n; ++j) (void)fp_pop();
        save(&slow); restore(&initial);
        eligible[2] += n && !g_fpu_irregular && (unsigned)depth<=8-n &&
            g_fp_sp>=(int)n+8 && g_fp_sp<=RECOMP_X87_SLOTS-9;
        x87_damage((int)n); save(&fast);
        if (memcmp(&slow,&fast,sizeof slow)) {
            fprintf(stderr,"FAIL damage seed=%u depth=%d sp=%d n=%u\n",seed,depth,positions[pos],n); return 1;
        }
        ++damage_cases;
        cases+=2;
    }
    if (!eligible[0] || !eligible[1]) return 2;
    printf("PASS %u exact boundary cases (eligible publish/import %u/%u); all 256 value/shadow slots and raw metadata\n",cases,eligible[0],eligible[1]);
    printf("PASS %u exact native damage cases (eligible %u)\n",damage_cases,eligible[2]);
    printf("PASS %u complete AF47 cases, including opaque-wrapper entry and mutation\n",test_af47());
    munmap(memory,0x700000u);
    return 0;
}
