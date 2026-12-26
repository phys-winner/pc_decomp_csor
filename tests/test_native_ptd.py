"""Differential test of the native __getptd (android/native/crt_ptd.c) against the lifted body, on aarch64 under qemu.
The kernel32 entries are the bodies of android/host/threads.c, taken from the source. usage: test_native_ptd.py [rounds]"""
import os, re, subprocess, sys
from pathlib import Path
from run_host_runtime_test import linux_path
from run_native_diff_test import extract
import qemu_count

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "native_rt.h"
void sub_0061560B(void); void sub_0061560B__lifted(void);
#define TLS_SLOTS 1088
typedef struct void_thread { uint32_t tib, last_error, id; uint32_t tls[TLS_SLOTS]; } void_thread;
static __thread void_thread *t_self;
static void_thread threads[4];
static unsigned created, lookups;
__attribute__((noinline)) void_thread *void_thread_self(void) { ++lookups; __asm__ volatile("" ::: "memory"); return t_self; }
#define ERROR_INVALID_PARAMETER_ 87u
#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define K32 "kernel32.dll"
#define WINAPI_EXPORT(dll, name, nargs) static uint32_t name##_impl(void); \
    static void name##_entry(void) { uint32_t _r = name##_impl(); g_eax = _r; g_esp += 4u + 4u * (nargs); } static uint32_t name##_impl(void)
/*HOST*/
WINAPI_EXPORT(K32, FlsGetValueReal, 1) { return 0x7777u; }
WINAPI_EXPORT(K32, GetCurrentThreadId, 0) { return t_self->id; }
/* CRT helpers of the first-use path: only their effect matters here. */
void sub_0061EE17(void) { uint32_t p = 0x300000u + 0x400u * ++created; memset((void *)ADDR(p), 0, 0x214); g_eax = p; g_esp += 4u; }   /* __calloc_crt */
void sub_006153BB(void) { g_eax = MEM32(g_esp + 4u); g_esp += 4u; }                    /* __decode_pointer */
void sub_006154D5(void) { MEM32(MEM32(g_esp + 4u) + 0x14u) = 1; g_esp += 4u; }         /* __initptd */
void sub_00610401(void) { abort(); }
void sub_0061EFB9(void) { abort(); }
int cryo_native_plain = 1; uint64_t cryo_native_one_off = 0x4013C5;
int cryo_native_on_slow(uint32_t va) { return 1; } int cryo_native_verify_slow(uint32_t va) { return 0; }
void cryo_native_report(uint32_t va, unsigned c, unsigned b, const char *d) { }
uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi, g_fs_base, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_cur_func;
typedef void (*fn)(void);
enum { VA_GLE = 0x20001000, VA_SLE = 0x20001010, VA_TGV = 0x20001020, VA_TSV = 0x20001030, VA_FGV = 0x20001040, VA_TID = 0x20001050 };
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va)
{
    recomp_func_t f = va == VA_GLE ? GetLastError_entry : va == VA_SLE ? SetLastError_entry : va == VA_TGV ? TlsGetValue_entry : va == VA_TSV ? TlsSetValue_entry :
        va == VA_FGV ? FlsGetValueReal_entry : va == VA_TID ? GetCurrentThreadId_entry : NULL;
    if (!f) { printf("bad target %08x\n", va); exit(1); }
    site->fn = f; site->key = ~va; return f;
}
void void_log(const char *fmt, ...) { (void)fmt; }
static uint64_t seed;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 20); }
#define SP 0x200000u
typedef struct { uint32_t g[8], f[4], esp, err, teb_err, made; } result;
static void shot(result *r) { uint32_t g[8] = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_ebp, 0 }; memcpy(r->g, g, sizeof g); uint32_t f[4] = { g_flag_k, g_flag_a, g_flag_b, g_flag_cf };
    memcpy(r->f, f, sizeof f); r->esp = g_esp; r->err = t_self->last_error; r->teb_err = MEM32(t_self->tib + 0x34); r->made = created; }
static void prepare(int kind)
{
    static const uint32_t tib[4] = { 0x7E000000u, 0x7E010000u, 0x7E020000u, 0x7E030000u };
    int n = rnd() & 3; t_self = &threads[n]; t_self->tib = tib[n]; t_self->id = 100 + n; g_fs_base = tib[n];
    memset(t_self->tls, 0, sizeof t_self->tls); memset((void *)ADDR(tib[n] + 0xE10), 0, 256);
    uint32_t a = kind == 3 ? 64 + rnd() % 8 : rnd() % 64, b;
    do b = kind == 4 ? 64 + rnd() % 8 : rnd() % 64; while (a == b);
    MEM32(0x6C3454) = a; MEM32(0x6C3450) = b;
#define SLOT(i, v) (t_self->tls[i] = (v), (i) < 64 ? (void)(MEM32(t_self->tib + 0xE10 + 4 * (i)) = (v)) : (void)0)
    SLOT(a, kind == 1 ? VA_FGV : VA_TGV);
    uint32_t block = 0x400000u + (rnd() & 0xFFFF0u) + 16;
    if (kind != 2) SLOT(b, block);
    t_self->last_error = MEM32(t_self->tib + 0x34) = rnd() % 200;
    MEM32(0x88613FC) = VA_TGV; MEM32(0x8861400) = VA_TSV;
    g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP;
    g_flag_k = FK_CMP; g_flag_a = rnd(); g_flag_b = rnd(); g_flag_cf = rnd() & 1;
}
int main(int argc, char **argv)
{
    void *m = mmap((void *)ADDR(0), 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    if (m != (void *)ADDR(0)) { perror("mmap"); return 2; }
    MEM32(0x88649C8) = VA_GLE; MEM32(0x8864998) = VA_SLE; MEM32(0x88649AC) = VA_TGV; MEM32(0x88649A4) = VA_TSV; MEM32(0x8864AC4) = VA_TID;
    if (argc == 3) {            /* cost: <lifted|native> <calls> */
        seed = 7; prepare(0);
        for (long i = strtol(argv[2], 0, 10); i > 0; --i) { g_esp = SP; if (argv[1][0] == 'l') sub_0061560B__lifted(); else sub_0061560B(); }
        return 0;
    }
    unsigned long fast = 0, self = 0;
    for (int s = 1; s <= 4; ++s) {
        seed = 0x9E3779B97F4A7C15ull * s;
        for (long r = strtol(argv[1], 0, 10); r > 0; --r) {
            int kind = rnd() % 8; if (kind > 4) kind = 0;     /* 1: a real FlsGetValue, 2: no block yet, 3/4: index outside the TEB */
            uint64_t keep = seed; unsigned made = created; result out[3];
            for (int pass = 0; pass < 3; ++pass) {
                seed = keep; created = made; prepare(kind); unsigned before = lookups;
                if (pass < 2) sub_0061560B__lifted(); else { sub_0061560B(); fast += lookups == before; }
                shot(&out[pass]);
            }
            if (memcmp(&out[0], &out[1], sizeof(result))) { ++self; continue; }
            if (memcmp(&out[0], &out[2], sizeof(result))) { printf("seed %d kind %d differs: eax %08x %08x esp %08x %08x err %u %u flags %u %u\n", s, kind, out[0].g[0], out[2].g[0], out[0].esp, out[2].esp, out[0].err, out[2].err, out[0].f[0], out[2].f[0]); return 1; }
        }
    }
    printf("getptd: 4 seeds x %s rounds equal, %lu on the native path, %lu lifted self-disagreements\n", argv[1], fast, self);
    return 0;
}
"""


def main():
    rounds = sys.argv[1] if len(sys.argv) > 1 else "100000"
    scratch = ROOT / "build/native_ptd"; scratch.mkdir(parents=True, exist_ok=True)
    text = (ROOT / "generated/cryostasis/functions_0070.c").read_bytes()
    parts = [b'#include "recomp_types.h"\n' + b"".join(b"void sub_%s(void);\n" % n for n in (b"0061EE17", b"006153BB", b"006154D5", b"00610401", b"0061EFB9", b"0061544D", b"00615594"))]
    parts += [extract(text, "sub_0061544D"), extract(text, "sub_00615594"), extract(text, "sub_0061560B", rename=True)]
    (scratch / "lifted.c").write_bytes(b"\n".join(parts) + b"\n")
    host = (ROOT / "android/host/threads.c").read_text(encoding="utf-8")
    pieces = re.findall(r"^(?:uint32_t void_get_last_error|void void_set_last_error)\(.*$", host, re.M)
    for name in ("GetLastError", "SetLastError", "TlsGetValue", "TlsSetValue"):
        pieces.append(re.search(r"^WINAPI_EXPORT\(K32, %s, \d\)(?: \{[^\n]*\}$|\n\{.*?^\})" % name, host, re.M | re.S)[0])
    (scratch / "harness.c").write_text(HARNESS.replace("/*HOST*/", "\n".join(pieces)), encoding="utf-8")
    clang = Path(os.environ.get("LOCALAPPDATA", "")) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    flags = [str(clang), "--target=aarch64-linux-android29", "-O2", "-mcpu=cortex-a76", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-DRECOMP_X87_WINDOW", "-w",
             "-I" + str(ROOT / "android/runtime"), "-I" + str(ROOT / "android/native")]
    objects = []
    for source, extra in ((scratch / "lifted.c", ["-DRECOMP_GENERATED_CODE"]), (scratch / "harness.c", []), (ROOT / "android/native/crt_ptd.c", [])):
        objects.append(str(scratch / (source.stem + ".o")))
        subprocess.run(flags + extra + ["-c", str(source), "-o", objects[-1]], check=True)
    program = scratch / "test"
    subprocess.run([str(clang), "--target=aarch64-linux-android29", "-static", *objects, "-lm", "-o", str(program)], check=True)
    subprocess.run(qemu_count.PREFIX + ["qemu-aarch64", linux_path(program), rounds], check=True)
    for arm in ("lifted", "native"):
        print(f"{arm}: {qemu_count.per_call(program, [arm]):.0f} aarch64 instructions per call (static binary; the phone adds the TLS descriptor call)", flush=True)


if __name__ == "__main__":
    main()
