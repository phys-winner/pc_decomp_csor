"""Bit-compare native hot game bodies with the lifted C (PC, WSL gcc)."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include "recomp_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>

extern void sub_00402031(void);
extern void sub_00402031__lifted(void);
extern void sub_004081AC(void);
extern void sub_004081AC__lifted(void);

/* Linked because the extracted _stricmp names them. The fast path never calls. */
void sub_0060F467(void) { g_eax = 1; g_esp += 16; }
void sub_00616033(void) { g_eax = 0x700000u; }
void sub_00615FBB(void) { g_esp += 4; }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    (void)site; (void)va; return 0;
}
void void_log(const char *fmt, ...) { (void)fmt; }

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);

static int failures;

typedef struct {
    uint32_t gpr[8];
    uint32_t flag[4];
    uint32_t back;
    uint64_t mm[8];
    int fp_sp, fp_top, cmp;
    uint16_t cw;
    double st[8];
    int64_t sti[8];
} Snap;

static void save(Snap *s) {
    memset(s, 0, sizeof *s);
    s->gpr[0]=g_eax; s->gpr[1]=g_ecx; s->gpr[2]=g_edx; s->gpr[3]=g_ebx;
    s->gpr[4]=g_esp; s->gpr[5]=g_esi; s->gpr[6]=g_edi; s->gpr[7]=g_ebp;
    s->flag[0]=g_flag_k; s->flag[1]=g_flag_a; s->flag[2]=g_flag_b; s->flag[3]=g_flag_cf;
    s->back=g_backedges;
    memcpy(s->mm, g_mm, sizeof s->mm);
    s->fp_sp=g_fp_sp; s->fp_top=g_fp_top; s->cmp=void_fpu_cmp; s->cw=g_fpu_cw;
    memcpy(s->st, &g_st[0], sizeof s->st);
    memcpy(s->sti, &g_st_i64[0], sizeof s->sti);
}
static void restore(const Snap *s) {
    g_eax=s->gpr[0]; g_ecx=s->gpr[1]; g_edx=s->gpr[2]; g_ebx=s->gpr[3];
    g_esp=s->gpr[4]; g_esi=s->gpr[5]; g_edi=s->gpr[6]; g_ebp=s->gpr[7];
    g_flag_k=s->flag[0]; g_flag_a=s->flag[1]; g_flag_b=s->flag[2]; g_flag_cf=s->flag[3];
    g_backedges=s->back;
    memcpy(g_mm, s->mm, sizeof g_mm);
    g_fp_sp=s->fp_sp; g_fp_top=s->fp_top; void_fpu_cmp=s->cmp; g_fpu_cw=s->cw;
    memcpy(&g_st[0], s->st, sizeof s->st);
    memcpy(&g_st_i64[0], s->sti, sizeof s->sti);
}
static void prime(void) {
    memset(g_st_win, 0, sizeof g_st_win);
    memset(g_st_i64_win, 0, sizeof g_st_i64_win);
    g_fp_sp = 128; g_fp_top = 2;
    g_st[0] = 1.25; g_st[1] = -4.5;
    g_st_i64[0] = 0x1111; g_st_i64[1] = 0x2222;
    g_fpu_cw = 0x027F;
    g_eax=0xA1A1A1A1u; g_ecx=0xC1C1C1C1u; g_edx=0xD1D2D3D4u;
    g_ebx=0xB1B1B1B1u; g_esi=0x51515151u; g_edi=0xE1E1E1E1u; g_ebp=0xEBEBEBEBu;
    g_esp=0x50000u; g_backedges=50;
    g_flag_k=3; g_flag_a=9; g_flag_b=8; g_flag_cf=1;
    memset(g_mm, 0x5a, sizeof g_mm);
    void_fpu_cmp = 7;
    MEM32(g_esp) = 0xDEAD0000u;
}

static void fail(const char *name, const char *why, const Snap *a, const Snap *b) {
    fprintf(stderr, "FAIL %s (%s)\n  lift eax=%08x ecx=%08x edx=%08x ebx=%08x esp=%08x esi=%08x edi=%08x ebp=%08x fl=%u/%08x/%08x/cf=%u back=%u\n  nat  eax=%08x ecx=%08x edx=%08x ebx=%08x esp=%08x esi=%08x edi=%08x ebp=%08x fl=%u/%08x/%08x/cf=%u back=%u\n",
        name, why,
        a->gpr[0], a->gpr[1], a->gpr[2], a->gpr[3], a->gpr[4], a->gpr[5], a->gpr[6], a->gpr[7], a->flag[0], a->flag[1], a->flag[2], a->flag[3], a->back,
        b->gpr[0], b->gpr[1], b->gpr[2], b->gpr[3], b->gpr[4], b->gpr[5], b->gpr[6], b->gpr[7], b->flag[0], b->flag[1], b->flag[2], b->flag[3], b->back);
    failures++;
}

static void check(void (*nat)(void), void (*lift)(void), const char *name,
                  uint32_t *vas, uint32_t *ns, int nreg) {
    Snap in, a, b;
    uint8_t *pre[8], *mid[8];
    const char *why = NULL;
    int i;
    uint8_t args[32];
    uint8_t stack[0x120];
    memcpy(args, (void *)ADDR(g_esp), 32);
    memcpy(stack, (void *)ADDR(g_esp - 0x100), 0x100);
    for (i = 0; i < nreg; i++) {
        pre[i] = malloc(ns[i]); mid[i] = malloc(ns[i]);
        memcpy(pre[i], (void *)ADDR(vas[i]), ns[i]);
    }
    save(&in);
    lift();
    save(&a);
    for (i = 0; i < nreg; i++) memcpy(mid[i], (void *)ADDR(vas[i]), ns[i]);
    uint8_t stack_l[0x100];
    memcpy(stack_l, (void *)ADDR(in.gpr[4] - 0x100), 0x100);
    restore(&in);
    memcpy((void *)ADDR(g_esp), args, 32);
    memcpy((void *)ADDR(g_esp - 0x100), stack, 0x100);
    for (i = 0; i < nreg; i++) memcpy((void *)ADDR(vas[i]), pre[i], ns[i]);
    nat();
    save(&b);
    if (memcmp(a.gpr, b.gpr, sizeof a.gpr)) why = "gpr";
    else if (memcmp(a.flag, b.flag, sizeof a.flag)) why = "flags";
    else if (a.back != b.back) why = "backedges";
    else if (memcmp(a.mm, b.mm, sizeof a.mm)) why = "mm";
    else if (a.fp_sp != b.fp_sp || a.fp_top != b.fp_top || a.cmp != b.cmp || a.cw != b.cw) why = "x87ctl";
    else if (memcmp(a.st, b.st, sizeof a.st) || memcmp(a.sti, b.sti, sizeof a.sti)) why = "x87";
    if (!why && memcmp(stack_l, (void *)ADDR(in.gpr[4] - 0x100), 0x100) != 0) {
        why = "stack";
        uint32_t k;
        for (k = 0; k < 0x100; k += 4) {
            uint32_t lv, nv;
            memcpy(&lv, stack_l + k, 4);
            memcpy(&nv, (void *)ADDR(in.gpr[4] - 0x100 + k), 4);
            if (lv != nv) fprintf(stderr, "  stack -%u lift %08x nat %08x\n", 0x100 - k, lv, nv);
        }
    }
    for (i = 0; i < nreg && !why; i++) {
        if (memcmp(mid[i], (void *)ADDR(vas[i]), ns[i]) != 0) {
            why = "mem";
            uint32_t k;
            fprintf(stderr, "  region %08x\n", vas[i]);
            for (k = 0; k < ns[i] && k < 64; k += 4) {
                uint32_t lv, nv;
                memcpy(&lv, mid[i] + k, 4);
                memcpy(&nv, (void *)ADDR(vas[i] + k), 4);
                if (lv != nv) fprintf(stderr, "    +%u lift %08x nat %08x\n", k, lv, nv);
            }
        }
    }
    if (why) fail(name, why, &a, &b);
    for (i = 0; i < nreg; i++) { free(pre[i]); free(mid[i]); }
}

static void fill(uint32_t va, uint32_t n, uint8_t v) {
    memset((void *)ADDR(va), v, n);
}
static void putstr(uint32_t va, const char *s) {
    size_t n = strlen(s) + 1u;
    memcpy((void *)ADDR(va), s, n);
}

static void check_find(int32_t count, const char *name) {
    const uint32_t cont = 0x25000u, recs = 0x21000u, key = 0x22000u;
    const uint32_t holder = 0x24000u, table = 0x23000u;
    uint32_t vas[2], ns[2];
    prime();
    g_esp = 0x50000u;
    MEM32(g_esp) = 0xDEAD0000u;
    MEM32(g_esp + 4) = cont;
    MEM32(g_esp + 8) = holder;
    MEM32(g_esp + 12) = key;
    MEM32(cont) = recs;
    MEM32(cont + 8) = (uint32_t)count;
    MEM32(holder) = table;
    vas[0] = cont; ns[0] = 16;
    vas[1] = g_esp; ns[1] = 16;
    check(sub_00402031, sub_00402031__lifted, name, vas, ns, 2);
}

static void check_look(const char *name) {
    const uint32_t obj = 0x26000u, recs = 0x30000u;
    uint32_t vas[2], ns[2];
    prime();
    g_esp = 0x50000u;
    MEM32(g_esp) = 0xDEAD0000u;
    g_ecx = obj;
    vas[0] = obj; ns[0] = 16;
    vas[1] = recs; ns[1] = 0x2CCu * 4u;
    check(sub_004081AC, sub_004081AC__lifted, name, vas, ns, 2);
}

int main(void) {
    void *page;
    int i;
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x20000u), 0x40000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x8860000u), 0x2000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap locale"); return 2; }
    MEM32(0x8861754) = 0;

    /* ---- 0x4472F0 memcmp scan ---- */
    fill(0x21000u, 0x34u * 4u, 0);
    fill(0x22000u, 0x40u, 0);
    check_find(0, "find-empty");
    check_find(-1, "find-neg");

    fill(0x22000u, 0x34u, 0x5A);
    fill(0x21000u, 0x34u, 0x5A);
    MEM32(0x23000u) = 0x11110001u;
    check_find(1, "find-hit0");

    fill(0x21000u, 0x34u * 3u, 0x11);
    fill(0x21000u + 0x34u, 0x34u, 0x22);
    fill(0x21000u + 0x68u, 0x34u, 0x33);
    fill(0x22000u, 0x34u, 0x33);
    MEM32(0x23000u) = 0xA0u;
    MEM32(0x23004u) = 0xA1u;
    MEM32(0x23008u) = 0xA2u;
    check_find(3, "find-hit2");

    fill(0x22000u, 0x34u, 0x33);
    MEM8(0x22000u) = 0x32;
    check_find(3, "find-miss-b0");

    fill(0x22000u, 0x34u, 0x33);
    MEM8(0x22000u + 0x33u) = 0x34;
    check_find(3, "find-miss-last");

    fill(0x22000u, 0x34u, 0x33);
    MEM8(0x22000u + 6u) = 0x00;
    check_find(3, "find-miss-mid");

    fill(0x22000u, 0x34u, 0x33);
    MEM8(0x21000u + 0x68u) = 0xFF;
    MEM8(0x22000u) = 0x01;
    check_find(1, "find-below");

    fill(0x21000u, 0x34u, 0x10);
    fill(0x21000u + 0x34u, 0x34u, 0x20);
    fill(0x22000u, 0x34u, 0x20);
    MEM8(0x22000u + 5u) = 0x21;
    MEM32(0x23000u) = 0xB0u;
    MEM32(0x23004u) = 0xB1u;
    check_find(2, "find-second");

    /* ---- named-object lookup ---- */
    fill(0x26000u, 16, 0);
    fill(0x30000u, 0x2CCu * 4u, 0);
    MEM32(0x26000u) = 0x30000u;
    MEM32(0x26000u + 8) = 0;
    MEM32(0x50004u) = 0x28000u;
    MEM32(0x50008u) = 0;
    MEM32(0x5000Cu) = 0;
    putstr(0x28000u, "Alpha");
    check_look("look-empty");

    MEM32(0x50004u) = 0;
    check_look("look-nullq");

    MEM32(0x26000u + 8) = 3;
    putstr(0x30000u, "Alpha");
    putstr(0x30000u + 0x2CCu, "Bravo");
    putstr(0x30000u + 0x2CCu * 2u, "charlie");
    MEM32(0x50004u) = 0x28000u;
    putstr(0x28000u, "Alpha");
    MEM32(0x50008u) = 0;
    MEM32(0x5000Cu) = 0;
    check_look("look-hint-hit");

    putstr(0x28000u, "bRaVo");
    MEM32(0x50008u) = 0;
    MEM32(0x5000Cu) = 0;
    check_look("look-scan-fold");

    putstr(0x28000u, "charlie");
    MEM32(0x50008u) = -1;
    MEM32(0x5000Cu) = 0;
    check_look("look-neg-hint");

    putstr(0x28000u, "delta");
    MEM32(0x50008u) = 1;
    MEM32(0x5000Cu) = 0;
    check_look("look-miss");

    putstr(0x28000u, "");
    putstr(0x30000u + 0x2CCu, "");
    MEM32(0x50008u) = 5;
    MEM32(0x5000Cu) = 1;
    check_look("look-empty-str");

    putstr(0x30000u + 0x2CCu, "Bravo");
    putstr(0x28000u, "nope");
    MEM32(0x50008u) = 0;
    MEM32(0x5000Cu) = 3;
    check_look("look-start-past");

    putstr(0x28000u, "AlphaX");
    putstr(0x30000u, "Alpha");
    MEM32(0x50008u) = 0;
    MEM32(0x5000Cu) = 0;
    check_look("look-prefix");

    MEM32(0x8861754) = 1;
    putstr(0x28000u, "Alpha");
    check_look("look-locale");
    MEM32(0x8861754) = 0;

    /* Four records, hint points at a different name, scan starts at 0. */
    MEM32(0x26000u + 8) = 4;
    putstr(0x30000u + 0x2CCu * 3u, "Echo");
    putstr(0x28000u, "ECHO");
    MEM32(0x50008u) = 0;
    MEM32(0x5000Cu) = 2;
    check_look("look-from2");

    if (failures) fprintf(stderr, "%d failures\n", failures);
    else printf("PASS native game diff\n");
    return failures ? 1 : 0;
}
"""


def extract(text, name, rename=False):
    token = f"void {name}(void) {{".encode()
    start = text.find(token)
    if start < 0:
        raise SystemExit(f"missing {name}")
    depth = 0
    for index in range(start, len(text)):
        byte = text[index]
        if byte == ord("{"):
            depth += 1
        elif byte == ord("}"):
            depth -= 1
            if depth == 0:
                body = text[start:index + 1]
                if rename:
                    body = body.replace(f"void {name}(void)".encode(), f"void {name}__lifted(void)".encode(), 1)
                return body
    raise SystemExit(f"unclosed {name}")


def main():
    scratch = ROOT / "build" / "native_diff_game"
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise SystemExit("runtime platform guard changed")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend test. */"), encoding="utf-8")
    fn04 = (ROOT / "generated/cryostasis/functions_0004.c").read_bytes()
    fn28 = (ROOT / "generated/cryostasis/functions_0028.c").read_bytes()
    fn68 = (ROOT / "generated/cryostasis/functions_0068.c").read_bytes()
    look = extract(fn28, "sub_004081AC", rename=True)
    look = look.replace(b"RECOMP_CALL(sub_0060F53A)", b"RECOMP_CALL(sub_0060F53A__lifted)")
    parts = [
        b'#include <stdio.h>\n#include <stdlib.h>\n#include "recomp_types.h"\n',
        b"void sub_0060F53A__lifted(void);\nvoid sub_0060F467(void);\nvoid sub_00616033(void);\nvoid sub_00615FBB(void);\n",
        extract(fn04, "sub_00402031", rename=True),
        look,
        extract(fn68, "sub_0060F53A", rename=True),
    ]
    (scratch / "lifted_game.c").write_bytes(b"\n".join(parts) + b"\n")
    (scratch / "harness.c").write_text(HARNESS, encoding="utf-8")
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "native_diff_game"
    command = [
        "gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv",
        "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
        "-Wno-attributes", "-Wno-unused-function", "-Wno-unused-variable",
        "-I" + linux_path(scratch),
        "-I" + linux_path(ROOT / "android/native"),
        "-I" + linux_path(ROOT / "android/runtime"),
        linux_path(scratch / "lifted_game.c"),
        linux_path(scratch / "harness.c"),
        linux_path(ROOT / "android/native/native_rt.c"),
        linux_path(ROOT / "android/native/hot_game.c"),
        "-lm", "-o", linux_path(output),
    ]
    subprocess.run(prefix + command, check=True)
    subprocess.run(prefix + [linux_path(output)], check=True)
    clang = Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    if clang.is_file():
        obj = scratch / "hot_game.o"
        cflags = [
            str(clang), "--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv",
            "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
            "-DRECOMP_GUEST_STATE_SEPARATE", "-DRECOMP_CALL_DIAG", "-c",
            "-Iandroid/runtime", "-Iandroid/native",
            "-include", "android/runtime/guest_state_prefix.h",
            "-w", "android/native/hot_game.c", "-o", str(obj),
        ]
        subprocess.run(cflags, check=True, cwd=str(ROOT))
        print("clang -c hot_game.c ok")


if __name__ == "__main__":
    main()
