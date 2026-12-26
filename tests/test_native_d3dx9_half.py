"""android/host/cryo_d3dx9.c against the lifted D3DX9_39.dll: D3DXFloat32To16Array, the path that the DLL picks on the port's CPU answers
(sub_30365A1E: groups of eight by sub_30365968, the rest by sub_301819CC), as an aarch64 program on Unicorn, without WSL. Every half pattern,
its neighbours and the ties between two halves, one by one and in groups; then random arrays: any bits, unaligned, overlapping, three rounding
modes. The same list of values also goes through the machine code of the DLL itself (x86 on Unicorn): the hashes of both results must agree.
usage: [random arrays] [seeds]"""
import os
import struct
import subprocess
import sys

os.environ["CRYO_TEST_UNICORN"] = "1"
import module_case
from native_case import emulator

module_case.IMAGES["d3dx9"] = "d3dx9_39.dll"
IN, OUT, STACK, SPAN = 0x9000000, 0x9100000, 0x9200000, 0x4000
SSE2, SCALAR = 0x30365A1E, 0x301819CC

HARNESS = r"""
#define void_log counted_log
#include "cryo_d3dx9.c"
#define IN 0x9000000u
#define OUT 0x9100000u
#define STACK 0x9200000u
#define SPAN 0x4000u
static unsigned logs;
void counted_log(const char *fmt, ...) { ++logs; }
char *void_astr_utf8(uint32_t va) { return strdup((const char *)ADDR(va)); }
void sub_30365A1E(void);
static uint8_t start[SPAN], after[SPAN];
static uint64_t hash = 0xCBF29CE484222325ull;

static const char *call(int native, uint32_t out, uint32_t in, uint32_t n, nc_regs *r)
{
    g_esp = STACK; MEM32(STACK) = 0xDEAD0000u; MEM32(STACK + 4) = out; MEM32(STACK + 8) = in; MEM32(STACK + 12) = n;
    g_eax = 0x11111111u; g_ebx = 0x22222222u; g_esi = 0x33333333u; g_edi = 0x44444444u; g_ebp = 0x55555555u;
    if (native) D3DXFloat32To16Array_entry(); else sub_30365A1E();
    nc_save(r);
    return NULL;
}
/* the span around both arrays before the call is put back between the two runs */
static const char *both(uint32_t out, uint32_t in, uint32_t n, uint32_t base)
{
    nc_regs a, b;
    memcpy(start, (void *)ADDR(base), SPAN);
    call(0, out, in, n, &a);
    memcpy(after, (void *)ADDR(base), SPAN);
    memcpy((void *)ADDR(base), start, SPAN);
    call(1, out, in, n, &b);
    if (a.eax != out) return "the lifted body does not return the output array";
    if (a.esp != STACK + 16) return "the lifted body does not pop its arguments";
    const char *bad = nc_differs(&a, &b);
    if (!bad && memcmp(after, (void *)ADDR(base), SPAN)) bad = "memory";
    return bad;
}
static uint32_t widen(uint32_t h)     /* exponent 31 as an ordinary power, so that 65536 to 131008 are in the list too */
{
    uint32_t sign = (h & 0x8000u) << 16, e = h >> 10 & 31, m = h & 0x3FF;
    if (e) return sign | (e + 112) << 23 | m << 13;
    return sign | bits_of((float)m / 16777216.0f);
}
static uint32_t listed(uint32_t i)    /* eight values for every half: -2 -1 0 +1 +2 around it, -1 0 +1 around the tie with the next one */
{
    uint32_t h = i >> 3, a = widen(h), b, k = i & 7;
    if (k < 5) return a + k - 2;
    if ((h & 0x7C00u) == 0) b = (a & 0x80000000u) | bits_of(((float)(h & 0x3FF) + 0.5f) / 16777216.0f);
    else b = a + 0x1000u;
    return b + k - 6;
}
int main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), overlaps = 0, values = 0;
    nc_map(); nc_image(argv[1]);
    if (seed == 1) {
        for (uint32_t i = 0; i < 65536u * 8; i += 8) {
            for (int k = 0; k < 8; ++k) MEM32(IN + 4 * k) = listed(i + k);
            for (uint32_t n = 1; n <= 8; n += 7) for (int k = 0; k < (n == 8 ? 1 : 8); ++k) {
                nc_regs a, b; uint16_t got[2][8];
                call(0, OUT, IN + 4 * k, n, &a); memcpy(got[0], (void *)ADDR(OUT), 2 * n); memset((void *)ADDR(OUT), 0xCC, 32);
                call(1, OUT, IN + 4 * k, n, &b); memcpy(got[1], (void *)ADDR(OUT), 2 * n);
                const char *bad = nc_differs(&a, &b);
                if (bad || memcmp(got[0], got[1], 2 * n) || MEM16(OUT + 2 * n) != 0xCCCC) {
                    printf("half %04x, value %d, %u at once: %s, lifted %04x native %04x\n", i >> 3, k, n, bad ? bad : "result", got[0][0], got[1][0]); return 1; }
                for (uint32_t j = 0; j < n; ++j) { hash = (hash ^ got[1][j]) * 0x100000001B3ull; ++values; }
            }
        }
        printf("%u listed results equal, hash %016llx\n", values, (unsigned long long)hash);
    }
    for (unsigned c = 0; c < cases; ++c) {
        for (uint32_t p = 0; p < SPAN; p += 4) {
            const uint32_t what = below(8);
            MEM32(IN + p) = what < 3 ? rnd() : what < 6 ? listed(rnd() & 0x7FFFF) : what == 6 ? bits_of(coordinate(3)) : (rnd() & 0x807FFFFFu) | below(2) * 0x7F800000u;
        }
        const uint32_t n = below(8) ? below(70) : below(600), in = IN + 0x1000 + below(64) * (below(4) ? 4 : 1);
        uint32_t out = IN + 0x3000 + below(64) * (below(4) ? 2 : 1);
        if (below(2)) { out = in - 80 + below(160 + 4 * n); ++overlaps; }
        g_mxcsr = below(8) ? 0x1F80 : 0x1F80 + 0x2000 * below(4);
        const char *bad = both(out, in, n, IN);
        if (bad) { printf("array %u: out %x in %x n %u: %s\n", c, out, in, n, bad); return 1; }
    }
    printf("%u random arrays equal, %u of them overlapping\n", cases, overlaps);
    /* the other import: an error, no effect, no error buffer, eight arguments popped */
    memcpy((void *)ADDR(IN), "blur.fxo", 9);
    g_esp = STACK; for (int i = 0; i < 9; ++i) MEM32(STACK + 4 * i) = i == 2 ? IN : i == 7 ? OUT : i == 8 ? OUT + 4 : 0;
    MEM32(OUT) = MEM32(OUT + 4) = 77; logs = 0;
    D3DXCreateEffectFromFileA_entry();
    if ((int32_t)g_eax >= 0 || g_esp != STACK + 36 || MEM32(OUT) || MEM32(OUT + 4) || logs != 1) { puts("D3DXCreateEffectFromFileA"); return 1; }
    puts("D3DXCreateEffectFromFileA: error, nothing created, one log line");
    return 0;
}
"""


def widen(h):
    sign, e, m = (h & 0x8000) << 16, h >> 10 & 31, h & 0x3FF
    return sign | (e + 112) << 23 | m << 13 if e else sign | struct.unpack("<I", struct.pack("<f", m / 16777216.0))[0]


def original():
    """The same list through the DLL's own code."""
    from unicorn import Uc, UC_ARCH_X86, UC_HOOK_CODE, UC_MODE_32
    from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_CR0, UC_X86_REG_CR4, UC_X86_REG_MXCSR
    data = module_case.image("d3dx9").read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    count, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    base, size = struct.unpack_from("<I", data, pe + 52)[0], struct.unpack_from("<I", data, pe + 80)[0]
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    cpu.mem_map(base, (size + 0xFFF) & ~0xFFF)
    for i in range(count):
        va, raw_size, raw = struct.unpack_from("<III", data, pe + 24 + optional + 40 * i + 12)
        cpu.mem_write(base + va, data[raw:raw + raw_size])
    cpu.mem_map(IN, 0x400000)
    cpu.reg_write(UC_X86_REG_CR0, (cpu.reg_read(UC_X86_REG_CR0) & ~4) | 2)
    cpu.reg_write(UC_X86_REG_CR4, cpu.reg_read(UC_X86_REG_CR4) | 0x600)
    cpu.reg_write(UC_X86_REG_MXCSR, 0x1F80)
    values = []
    for h in range(65536):
        a = widen(h)
        tie = (a & 0x80000000) | struct.unpack("<I", struct.pack("<f", ((h & 0x3FF) + 0.5) / 16777216.0))[0] if not h & 0x7C00 else a + 0x1000
        values += [(a + k) & 0xFFFFFFFF for k in (-2, -1, 0, 1, 2)] + [(tie + k) & 0xFFFFFFFF for k in (-1, 0, 1)]

    def convert(numbers, function):
        cpu.mem_write(IN, struct.pack(f"<{len(numbers)}I", *numbers))
        cpu.mem_write(STACK + 0x100000, struct.pack("<4I", 0x9300000, OUT, IN, len(numbers)))
        cpu.reg_write(UC_X86_REG_ESP, STACK + 0x100000)
        cpu.emu_start(function, 0x9300000)
        if cpu.reg_read(UC_X86_REG_EAX) != OUT or cpu.reg_read(UC_X86_REG_ESP) != STACK + 0x100010:
            raise SystemExit("the DLL's code did not return as expected")
        return struct.unpack(f"<{len(numbers)}H", cpu.mem_read(OUT, 2 * len(numbers)))

    # one at a time is the scalar loop, groups of eight are the vector kernel
    ones, groups = [], []
    for at in range(0, len(values), 0x8000):
        part = values[at:at + 0x8000]
        ones += convert(part, SCALAR)
        groups += convert(part, SSE2)
    digest = 0xCBF29CE484222325
    for i in range(0, len(values), 8):
        for h in (*ones[i:i + 8], *groups[i:i + 8]):
            digest = (digest ^ h) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return len(ones) + len(groups), digest, sum(a != b for a, b in zip(ones, groups))


def main():
    cases, seeds = (int(sys.argv[k]) if len(sys.argv) > k else d for k, d in ((1, 1500), (2, 3)))
    program = module_case.build("d3dx9_half", "d3dx9", HARNESS, "raw", plain=["sub_30365A1E", "sub_301819CC", "sub_30365968"])
    failed, text = 0, ""
    for seed in range(1, seeds + 1):
        run = subprocess.run(emulator(program, [module_case.image("d3dx9"), cases, seed]), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(f"seed {seed}: exit {run.returncode}\n{run.stdout.strip()}", flush=True)
        text += run.stdout
        failed += run.returncode != 0
    count, digest, different = original()
    same = f"{count} listed results equal, hash {digest:016x}" in text
    print(f"x86 code of the DLL: {count} results, hash {digest:016x}, {'the same' if same else 'DIFFERENT'}; the vector and the scalar path differ in {different} of {count // 2} values")
    raise SystemExit(bool(failed) or not same)


if __name__ == "__main__":
    main()
