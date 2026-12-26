"""Lifted bodies in the form of a release build against the same bodies with separate globals (build_android.py --no-guest-cpu): registers as
one object, pointers with displacements, stack runs, calls without flags, direct jumps, loops that keep registers. Every body of a unit runs
from random states on random memory, calls go to a stand-in that mixes the state it got; both forms have to leave the same registers, x87 and
SSE state, function address and memory, and to call the same addresses with the same state. The flags that nobody reads differ on purpose, and every
fifth pass of a loop hands over to a thread that leaves other values everywhere.
usage: test_forms.py [-flip] [-cases N] [-seed N] [-only XXXXXXXX,...] [module/functions_NNNN.c ...]     (needs the pip package unicorn)
-only: these bodies, and for each one how much of its code ran in the runs that ended.
-flip: jumps go where new code is, whatever their condition says, in both forms alike, and the runs of a body go on until nothing new runs.
CRYO_X87SRC_ROOT = folder x87src_plain of a build; without it the copies are made here, which takes minutes."""
import ctypes
import mmap
import os
from pathlib import Path
import random
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tests"), str(ROOT / "tools")]
from unicorn import UC_HOOK_BLOCK, UC_PROT_READ, UC_PROT_WRITE, UcError
from unicorn import arm64_const as A
import arm64_user
import call_facts
import guest_address
import x87_locals

SAMPLE = ["cryostasis/functions_0012.c", "cryostasis/functions_0050.c", "cryostasis/functions_0070.c", "physxcore/functions_0033.c", "fmodex/functions_0011.c",
          "nxcooking/functions_0003.c", "nxcharacter/functions_0000.c", "fmodevent/functions_0005.c"]
NDK = Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin"
FLAGS = ["--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv", "-fvisibility=hidden", "-fPIC", "-ffp-contract=off",
         "-fno-math-errno", "-g0", "-w", "-DRECOMP_X87_WINDOW", "-DRECOMP_CALL_DIAG", "-DUT3_ANDROID_APP", "-DRECOMP_YIELD_EVERY=5u",
         "-I" + str(ROOT / "android/runtime"), "-I" + str(ROOT / "android/host")]
LIFTED = ["-DRECOMP_GENERATED_CODE", "-DRECOMP_GUEST_STATE_SEPARATE", "-mllvm", "-basic-aa-separate-storage",
          "-include", str(ROOT / "android/runtime/guest_state_prefix.h")]
FORM = ["-DRECOMP_GUEST_CPU", "-DRECOMP_NO_C1"]
WINDOW, ARENA, PAGES, STACK = 0x2000000000, 0x30000000, 16, 0x2FF00000

HARNESS = r"""
#include "recomp_types.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>
__asm__(".globl g_guest_mem\n\t.set g_guest_mem, 0x2000000000");
VOID_HIDDEN struct recomp_cpu g_cpu;
%(names)s
uint32_t g_backedges, g_gs_base, g_es_base;
uint16_t g_seg_cs = 0x23, g_seg_ds = 0x2B, g_seg_es = 0x2B, g_seg_fs = 0x53, g_seg_gs = 0x2B, g_seg_ss = 0x2B;
void (*recomp_yield_hook)(void);
static unsigned form, passes, calls, wide;
static uint64_t stream, trace;
static const uint32_t pairs[][2] = { %(pairs)s {0xFFFFFFFFu, 0} };

static __attribute__((noinline)) void leave(long why) {      /* the emulator stops here */
    register long x8 __asm__("x8") = 5000, x0 __asm__("x0") = why;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
}
static uint64_t mix(uint64_t h, uint64_t x) { h = (h ^ x) * 0x9E3779B97F4A7C15ull; return h ^ h >> 29; }
static uint32_t word(void) {                        /* pointers into the arena, small numbers, floats */
    stream = stream * 6364136223846793005ull + 1442695040888963407ull;
    uint32_t r = (uint32_t)(stream >> 33), kind = (uint32_t)(stream >> 28 & 15);
    if (wide && kind > 5 && kind < 13) return r & 15;
    if (kind < 11) return %(arena)s + (r & %(mask)s);
    if (kind < 13) return r & 15;
    return kind < 15 ? 0x3F000000u + (r & 0x81FFFFFFu) : r & 0xFF7FFFFFu;
}
static uint32_t final(uint32_t va) {
    for (unsigned lo = 0, hi = sizeof pairs / sizeof *pairs; lo < hi;) {
        unsigned at = (lo + hi) / 2;
        if (pairs[at][0] == va) return pairs[at][1];
        if (pairs[at][0] < va) lo = at + 1; else hi = at;
    }
    return va;
}
static void flags(uint64_t h, int read) {
    if (!read && form) h = ~h;                      /* nobody looks: the two forms see different ones */
    g_flag_k = h & 7; g_flag_a = (uint32_t)(h >> 8); g_flag_b = (uint32_t)(h >> 24); g_flag_cf = (uint32_t)(h >> 60 & 1);
}
/* the body behind a call */
void nc_called(uint32_t va, int in, int out) {
    uint64_t h = mix(final(va), g_cur_func);
    const uint32_t registers[8] = { g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi };
    for (int i = 0; i < 8; ++i) h = mix(h, registers[i]);
    for (int i = 0; i < 8; ++i) h = mix(mix(h, g_xmm[i].u64[0]), g_xmm[i].u64[1]);
    for (int i = 0; i < 4; ++i) h = mix(h, MEM32(g_esp + 4 * i));
    if (in) h = mix(mix(mix(mix(h, g_flag_k), g_flag_a), g_flag_b), g_flag_cf);
    h = mix(mix(h, (uint32_t)g_fp_sp), (uint32_t)g_fp_top);
    trace = mix(trace, h);
    if (++calls > (wide ? 3000 : 400)) leave(2);
    stream ^= h;
    g_eax = word(); g_ecx = word(); g_edx = word();
    MEM32(%(arena)s + ((uint32_t)h & %(mask)s & ~3u)) = word();
    g_esp += 4;
    flags(h, out);
}
static uint32_t indirect;
static void through_pointer(void) { nc_called(indirect, 0, 0); }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { indirect = va; return through_pointer; }
recomp_func_t void_resolve(uint32_t va) { indirect = va; return through_pointer; }
void void_lift_trap(uint32_t va, const char *text) { if (%(flip)d && text[0] == 'd' && text[1] == 'i' && text[2] == 'v' && text[3] == 'i') return; leave(3); }    /* -flip goes on behind a division by zero */
void void_bioshock_audio_return(uint32_t caller, uint32_t value) { leave(4); }
void recomp_eh_push(recomp_ehframe_t *frame) { }
void recomp_eh_pop(recomp_ehframe_t *frame) { }

#define TRASH(n) "movi v" #n ".16b, #0x5a\n\t"
static void other_thread(void) {
    struct recomp_cpu state = g_cpu;
    memset(&g_cpu, 0x5A, sizeof g_cpu);
    __asm__ volatile("" : : "m"(g_cpu));
    __asm__ volatile(TRASH(0) TRASH(1) TRASH(2) TRASH(3) TRASH(4) TRASH(5) TRASH(6) TRASH(7) TRASH(16) TRASH(17) TRASH(18) TRASH(19) TRASH(20)
                     TRASH(21) TRASH(22) TRASH(23) TRASH(24) TRASH(25) TRASH(26) TRASH(27) TRASH(28) TRASH(29) TRASH(30) TRASH(31)
                     "mov x1, #77\n\tmov x2, x1\n\tmov x3, x1\n\tmov x4, x1\n\tmov x5, x1\n\tmov x6, x1\n\tmov x7, x1\n\tmov x9, x1\n\t"
                     "mov x10, x1\n\tmov x11, x1\n\tmov x12, x1\n\tmov x13, x1\n\tmov x14, x1\n\tmov x15, x1"
                     : : : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "v0", "v1", "v2", "v3", "v4", "v5",
                       "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31");
    g_cpu = state;
    if (++passes > (wide ? 2000 : 300)) leave(1);
}
RECOMP_BACKEDGE_QUIET_CODE(nc_backedge_quiet_run);
__attribute__((used)) void nc_backedge_quiet_run(void) {
    struct recomp_cpu state = g_cpu;
    g_backedges = 0;
    other_thread();
    g_cpu = state;
}

/* The guide of test_forms.py -flip. For each side of a jump: how far it is to a side that no run has taken (Runner.steer). */
uint32_t nc_far[%(sides)s + 1];
static uint32_t here[%(sides)s + 1], tape[1 << 16];
static unsigned char seen[%(sides)s + 1];
static unsigned length, at, replay, wild;
static uint64_t coin;
static void guide(unsigned which, uint64_t seed) {
    replay = which; at = 0;
    if (which) return;
    while (length) here[tape[--length]] = 0;
    coin = seed * 0x9E3779B97F4A7C15ull; wild = seed %% 4 == 3;
}
unsigned nc_side(unsigned id, unsigned sides, unsigned c) {
    trace = mix(trace, (uint64_t)id << 32 | c);
    if (replay) return at < length && tape[at] - id < sides ? tape[at++] - id : c;
    coin = coin * 6364136223846793005ull + 1442695040888963407ull;
    unsigned side = c;
    if (wild && coin >> 63) side = (unsigned)(coin >> 32 & 0xFFFFFF) %% sides;
    else {
        uint32_t best = 0xFFFFFFFFu;
        for (unsigned i = 0; i < sides; ++i) {
            unsigned k = (c + i) %% sides;
            uint32_t score = seen[id + k] ? 1 + nc_far[id + k] + 4 * here[id + k] : 0;
            if (score < best) { best = score; side = k; }
        }
    }
    if (length == sizeof tape / sizeof *tape) leave(1);
    tape[length++] = id + side; ++here[id + side]; seen[id + side] = 1;
    return side;
}

/* one body from the state of a seed; reads: it may read the flags of its caller, back: a caller may read its flags */
uint64_t nc_run(uint64_t seed, void (*body)(void), unsigned which, int reads, int back, unsigned second) {
    stream = seed; trace = seed; form = which & 1; guide(which, seed); wide = second; passes = calls = 0; g_backedges = 0; recomp_yield_hook = other_thread;
    memset(&g_cpu, 0, sizeof g_cpu);
    g_eax = word(); g_ecx = word(); g_edx = word(); g_ebx = word(); g_ebp = word(); g_esi = word(); g_edi = word();
    g_esp = %(stack)s + 0xC000; if (seed & 1) g_ebp = g_esp + 0x40;
    g_fs_base = %(arena)s; g_cur_func = 0x12345678;
    g_fp_sp = 128; g_fpu_fast_limit = 8; g_fpu_cw = 0x027F; g_fpu_tw = 0xFFFF; g_mxcsr = 0x1F80; g_fp_round_mask = g_fp_store_mask = ~0ull;
    for (int i = 0; i < 8; ++i) for (int k = 0; k < 4; ++k) { uint32_t w = word(); memcpy(&g_xmm[i].f32[k], &w, 4); }
    for (int i = 0; i < 8; ++i) g_mm[i] = word();
    flags(mix(seed, 1), reads);
    body();
    if (!back) flags(0, 1);
    g_fpu_c1 = 0; g_fpu_sw &= ~0x200;
    return trace;
}
%(targets)s
int main(void) { printf("%%p", (void *)nc_run); leave(0); return 0; }
"""


COIN = """#include <stdint.h>
__attribute__((visibility("hidden"))) unsigned nc_side(unsigned id, unsigned sides, unsigned c);
static inline uint32_t nc_pick(unsigned id, uint32_t c, const uint32_t *all, unsigned n) {
    unsigned k = 0;
    while (k < n && all[k] != c) ++k;
    k = nc_side(id, n + 1, k);
    return k < n ? all[k] : 0xFFFFFFF1u;
}
"""
SWITCH = re.compile(rb"switch \((_itail_tgt)\) \{(?=((?:\s*case 0x\w+: goto L_\w+;)+))")
JUMP = re.compile(rb"^([ \t]*)if \((.*)\) (goto L_\w+;)", re.M)


def flipped(old, new):
    """Both texts with a guide at their conditional jumps and jump tables (nc_side in the harness): the run of the old form takes the side that leads to code
    nobody saw yet (Runner.steer), whatever the condition says, and the run of the new form the same one. So a body runs everywhere its control flow goes, with any data,
    and leaves its loops. What the conditions said goes into the comparison."""
    def shape(text):
        return re.findall(rb"^void \w+?_(\w+)\(void\) \{|^[ \t]*if \(.*\) (goto L_\w+;)", text, re.M), [re.findall(rb"\w+", m[2]) for m in SWITCH.finditer(text)]
    assert shape(old) == shape(new), "the forms have different conditional jumps"
    out, sides = [], 0
    for text in (old, new):
        sides = 0

        def jump(m):
            nonlocal sides
            sides += 2
            return b"%sif (nc_side(%d, 2, (%s) != 0)) %s" % (m[1], sides - 2, m[2], m[3])

        def table(m):
            nonlocal sides
            targets = re.findall(rb"case (0x\w+):", m[2])
            sides += len(targets) + 1
            return b"switch (nc_pick(%d, _itail_tgt, (const uint32_t[]){ %s }, %d)) {" % (sides - len(targets) - 1, b", ".join(targets), len(targets))
        out.append(SWITCH.sub(table, JUMP.sub(jump, text)))
    heads = [(m.start(), m[1].decode()) for m in re.finditer(rb"^void \w+?_(\w+)\(void\) \{", out[0], re.M)] + [(len(out[0]), "")]
    return out, sides, {body: flow(out[0][a:b].decode("latin-1").split("\n")) for (a, body), (b, _) in zip(heads, heads[1:])}


def flow(lines):
    """{side of a jump: (first side, number of sides) of the next jump behind it, or None}"""
    labels, jumps, sides = {}, {}, {}
    for n, line in enumerate(lines):
        if m := re.match(r"\s*(L_\w+|_ljump):", line):
            labels[m[1]] = n
        if m := re.search(r"\bnc_side\((\d+), 2, .* goto (L_\w+);", line):
            jumps[n] = int(m[1]), 2
            sides[int(m[1])], sides[int(m[1]) + 1] = n + 1, m[2]
        elif m := re.search(r"\bnc_pick\((\d+), .*, (\d+)\)", line):
            jumps[n], k = (int(m[1]), int(m[2]) + 1), n + 1
            cases = [c for l in lines[n:n + int(m[2]) + 2] for c in re.findall(r"case 0x\w+: goto (L_\w+);", l)]
            sides.update({int(m[1]) + i: c for i, c in enumerate(cases)} | {int(m[1]) + int(m[2]): None})

    def behind(at):
        passed = set()
        while at is not None:
            n = labels[at] if isinstance(at, str) else at
            if n in passed or n >= len(lines):
                return None
            passed.add(n)
            if n in jumps:
                return jumps[n]
            m = re.search(r"\bgoto (L_\w+|_ljump);", lines[n])
            at = m[1] if m else None if "return;" in lines[n] else n + 1
        return None
    return {side: behind(to) for side, to in sides.items()}


def texts(unit, plan):
    """The unit as --no-guest-cpu builds it and as the default does, with names for both and stand-ins for all bodies it calls."""
    module = unit.split("/")[0]
    if plan is None:
        copy = Path(os.environ["CRYO_X87SRC_ROOT"]) / unit
        plain = (copy if copy.is_file() else ROOT / "generated" / unit).read_bytes()        # no copy: the pass left the unit as it is
        assert b"char *_sp;" not in plain, "these copies are in the new form"
    else:
        plain = x87_locals.normalize_c1(x87_locals.apply_x87((ROOT / "generated" / unit).read_bytes(), plan, regions=module in x87_locals.REGION_MODULES))
    if "CRYO_NO_NATIVE_ENTRY" in os.environ:         # the lifted text behind the entry of a native function, which is there for the cases that it declines
        plain = re.sub(rb"^( *)if \((void_cryo_fmod_\w+)\(\)\) return;", rb"\1/* \2 declines */", plain, flags=re.M)
    facts, called = call_facts.load()[module], set()
    out = []
    for name, text in (("old", plain), ("new", guest_address.fold(plain, facts))):
        text = re.sub(rb"^void sub_(\w+)\(void\) \{", rb"void " + name.encode() + rb"_\1(void) {", text, flags=re.M)
        bodies = re.findall(rb"^void " + name.encode() + rb"_(\w+)\(void\) \{", text, re.M)

        def target(m):
            called.add(m[2].decode())
            return m[1] + b"to_" + m[2]
        out.append(re.sub(rb"(\bRECOMP_(?:I?CALL\w*|TAIL)\((?:-?\d+, )?)sub_(\w+)", target, text))
    return module, facts, out, sorted(called), [b.decode() for b in bodies]


def build(unit, plan, flip=False):
    module, facts, (old, new), called, bodies = texts(unit, plan)
    sides, facts["sides"] = 1, {}
    if flip:
        (old, new), sides, facts["sides"] = flipped(old, new)
    folder = ROOT / "build/forms" / (unit.replace("/", "_").removesuffix(".c") + "_flip" * flip)
    folder.mkdir(parents=True, exist_ok=True)
    core = (ROOT / "android/host/core.c").read_text(encoding="utf-8")
    names = core[core.index("/* The names of the separate globals"):core.index("#undef NAME")]
    final = lambda va: facts["jumps"].get(va, va)
    known = lambda key, x: int(f"sub_{final(int(x, 16)):08X}" in facts[key])
    values = {"sides": sides, "names": names, "pairs": " ".join(f"{{0x{a:X}u, 0x{b:X}u}}," for a, b in sorted(facts["jumps"].items())),
              "arena": hex(ARENA), "flip": int(flip), "mask": hex(PAGES * 4096 - 4), "stack": hex(STACK),
              "targets": "\n".join(f"void to_{x}(void) {{ nc_called(0x{x}u, {known('in', x)}, {known('out', x)}); }}" for x in called)}
    for name, text in (("harness.c", (HARNESS % values).encode()), ("to.h", (COIN * flip + "".join(f"void to_{x}(void);\n" for x in called)).encode()),
                       ("old.c", old), ("new.c", new)):
        if not (folder / name).is_file() or (folder / name).read_bytes() != text:
            (folder / name).write_bytes(text)
    headers = max((ROOT / "android/runtime" / h).stat().st_mtime for h in ("recomp_types.h", "guest_state_prefix.h", "instruction_math.h"))

    def stale(name):
        made = (folder / f"{name}.o").stat().st_mtime if (folder / f"{name}.o").is_file() else 0
        return made <= max(headers, (folder / f"{name}.c").stat().st_mtime, (folder / "to.h").stat().st_mtime)
    lifted = [*FLAGS, *LIFTED, "-I" + str(ROOT / "generated" / module), "-I" + str(ROOT / "generated"), "-include", str(folder / "to.h")]
    jobs = []
    for name, flags in (("harness", [*FLAGS, *FORM]), ("old", lifted), ("new", [*lifted, *FORM])):
        if stale(name):
            jobs.append(subprocess.Popen([str(NDK / "clang.exe"), *flags, "-c", str(folder / f"{name}.c"), "-o", str(folder / f"{name}.o")]))
            if os.environ.get("CRYO_ONE_JOB"):
                jobs[-1].wait()
    if any(job.wait() for job in jobs):
        raise SystemExit("compile failed: " + unit)
    program = folder / "forms"
    link = [str(NDK / "clang.exe"), FLAGS[0], "-static", "-Wl,--unresolved-symbols=ignore-all,--error-limit=0",
            *(str(folder / f"{n}.o") for n in ("harness", "old", "new")), "-lm", "-o", str(program)]
    if first := subprocess.run(link, capture_output=True, text=True).stderr:      # host functions stay open: a call to them ends the run
        missing = sorted(set(re.findall(r"undefined hidden symbol: (\w+)", first)))
        subprocess.run([*link, *(f"-Wl,--defsym={name}=0" for name in missing)], check=True)
    symbols = subprocess.run([str(NDK / "llvm-nm.exe"), str(program)], capture_output=True, text=True, check=True).stdout
    return program, {line.split()[2]: int(line.split()[0], 16) for line in symbols.splitlines() if len(line.split()) == 3}, bodies, facts


class Runner(arm64_user.Program):
    """arm64_user.Program, stopped in main; run() then calls nc_run as often as one likes."""
    def __init__(self, program, symbols):
        super().__init__(str(program), [], False)
        self.symbols, self.why, self.extra = symbols, None, {}
        source, small, last = random.Random(1), 0, ARENA

        def word():
            nonlocal last
            kind = source.random()
            if small and kind < .8:
                if kind < .4:
                    return source.getrandbits(4)
                last = last + 4 * source.getrandbits(4) if kind < .55 else ARENA + (source.getrandbits(16) & (PAGES * 4096 - 4))      # begin and end of a list
                return last
            if kind < .65:
                return ARENA + (source.getrandbits(16) & (PAGES * 4096 - 4))
            if kind < .8:
                return source.getrandbits(4)
            return 0x3F000000 + (source.getrandbits(32) & 0x81FFFFFF) if kind < .95 else source.getrandbits(32) & 0xFF7FFFFF
        self.pages = [struct.pack("<1024I", *(word() for _ in range(1024))) for _ in range(97)]
        self.arenas = [b"".join(source.choice(self.pages) for _ in range(PAGES)) for _ in range(23)]
        self.stacks = [b"".join(source.choice(self.pages) for _ in range(16)) for _ in range(7)]
        small = 1           # the second round: more small numbers, and the ends of the window are memory
        self.second = [struct.pack("<1024I", *(word() for _ in range(1024))) for _ in range(97)]
        self.mixed = [b"".join(source.choice(self.second) for _ in range(PAGES)) for _ in range(23)]
        self.ends = [mmap.mmap(-1, 0x10000) for _ in range(2)]          # low, high
        self.round = 0
        self.blocks = None          # {address: size} of what ran
        self.uc.emu_start(self.entry, 0)
        if self.why != 0:
            raise SystemExit(f"the program did not start: {self.why}")
        self.sp = self.uc.reg_read(A.UC_ARM64_REG_SP) - 0x4000 & ~15
        self.uc.mem_map(WINDOW + ARENA, PAGES * 4096)
        self.uc.mem_map(WINDOW + STACK, 0x10000)

    def watch(self, start, end):
        """self.blocks collects the code between start and end that runs"""
        self.uc.hook_add(UC_HOOK_BLOCK, lambda uc, address, size, data: self.blocks.update({address: size}), None, start, end - 1)

    def steer(self, flow):
        """Writes the distances for the next run; how many sides were taken."""
        first, count = min(flow), max(flow) - min(flow) + 1
        seen, before = self.uc.mem_read(self.symbols["seen"] + first, count), {}
        for side, jump in flow.items():
            for s in range(jump[0], sum(jump)) if jump else ():
                before.setdefault(s, []).append(side)
        far = {side: 0 for side in flow if not seen[side - first]}
        edge = list(far)
        while edge:
            edge = [b for side in edge for b in before.get(side, ()) if b not in far and far.setdefault(b, far[side] + 1)]
        self.uc.mem_write(self.symbols["nc_far"] + 4 * first, struct.pack(f"<{count}I", *(far.get(first + i, 1000) for i in range(count))))
        return sum(seen[side - first] for side in flow)

    def select(self, second):
        """second: 64 KiB at both ends of the window are memory, and a pointer that leaves the window finds the other end, as in 32 bits. So
        bodies go on that take a small number for a pointer; both forms have to agree there as well."""
        if self.round != second:
            low, high = (ctypes.addressof(ctypes.c_char.from_buffer(end)) for end in self.ends)
            for address, host in ((WINDOW - 0x10000, high), (WINDOW, low), (WINDOW + (1 << 32) - 0x10000, high), (WINDOW + (1 << 32), low)):
                if second:
                    self.uc.mem_map_ptr(address, 0x10000, UC_PROT_READ | UC_PROT_WRITE, host)
                else:
                    self.uc.mem_unmap(address, 0x10000)
        self.round = second

    def system(self, number, a):
        if number == 5000:
            self.why = a[0]
            self.uc.emu_stop()
            return None
        return super().system(number, a)

    def unmapped(self, uc, access, address, size, value, data):
        address &= (1 << 56) - 1
        if not WINDOW + 0x10000 <= address < WINDOW + (1 << 32) - 0x10000:          # the ends of the window are never mapped
            if getattr(self, "sp", None) is None:
                return super().unmapped(uc, access, address, size, value, data)
            self.why = 5
            return False
        for page in {address & ~4095, address + size - 1 & ~4095}:
            if page not in self.extra and page < WINDOW + (1 << 32) and not WINDOW + ARENA <= page < WINDOW + ARENA + PAGES * 4096:
                if len(self.extra) > (1000 if self.round else 200):
                    self.why = 6
                    return False
                uc.mem_map(page, 4096)
                uc.mem_write(page, (self.second if self.round else self.pages)[(page >> 12) % 97])
                self.extra[page] = 1
        return True

    def case(self, seed, name, form, reads, back):
        uc, symbols = self.uc, self.symbols
        uc.mem_write(WINDOW + ARENA, (self.mixed if self.round else self.arenas)[seed % 23])
        uc.mem_write(WINDOW + STACK, self.stacks[seed % 7])
        if self.round:
            for k, end in enumerate(self.ends):
                end[:] = self.mixed[(seed + 5 * k) % 23][:0x10000]
        for register, value in ((A.UC_ARM64_REG_X0, seed * 0x9E3779B97F4A7C15 & (1 << 64) - 1 & ~1 | seed & 1), (A.UC_ARM64_REG_X1, symbols[name]), (A.UC_ARM64_REG_X2, form),
                                (A.UC_ARM64_REG_X3, reads), (A.UC_ARM64_REG_X4, back), (A.UC_ARM64_REG_X5, self.round),
                                (A.UC_ARM64_REG_SP, self.sp), (A.UC_ARM64_REG_LR, symbols["main"])):
            uc.reg_write(register, value)
        self.why, self.extra = None, {}
        try:
            uc.emu_start(symbols["nc_run"], symbols["main"], timeout=4_000_000)
        except UcError:
            self.why = self.why or 7
        memory = {page: bytes(uc.mem_read(page, 4096)) for page in self.extra}
        for page in self.extra:
            uc.mem_unmap(page, 4096)
        if self.round:
            memory.update((k, bytes(end)) for k, end in enumerate(self.ends))
        if self.why is None and uc.reg_read(A.UC_ARM64_REG_PC) != symbols["main"]:
            self.why = 8
        if self.why is not None:            # what was called and written before a bad pointer or before one call too many
            return self.why, (bytes(uc.mem_read(symbols["trace"], 8)), bytes(uc.mem_read(WINDOW + ARENA, PAGES * 4096)), bytes(uc.mem_read(WINDOW + STACK, 0x10000)), memory)
        return None, (uc.reg_read(A.UC_ARM64_REG_X0), bytes(uc.mem_read(symbols["g_cpu"], CPU)), bytes(uc.mem_read(WINDOW + ARENA, PAGES * 4096)),
                      bytes(uc.mem_read(WINDOW + STACK, 0x10000)), memory)


def nans(a, b):
    """Whether a and b, results of case(), differ only in words that are NaNs in both. Of two NaN operands ARM takes the first one, and the
    compiler may swap the operands of + and *: the sign of the result is not fixed by the lifted C, in no form."""
    if a[0] != b[0] or a[4].keys() != b[4].keys():
        return False
    for x, y in [*zip(a[1:4], b[1:4]), *((a[4][page], b[4][page]) for page in a[4])]:
        if x != y and any(v != w and not (v & 0x7FFFFFFF > 0x7F800000 and w & 0x7FFFFFFF > 0x7F800000)
                          for (v,), (w,) in zip(struct.iter_unpack("<I", x), struct.iter_unpack("<I", y))):
            return False
    return True


CPU = 4416
WHY = {1: "endless", 2: "many calls", 3: "lift trap", 5: "no memory", 6: "many pages", 7: "fault", 8: "time"}


def main():
    arguments, cases, first, only, flip = sys.argv[1:], 12, 1, None, "-flip" in sys.argv
    if flip:
        arguments.remove("-flip")
    while arguments and arguments[0] in ("-cases", "-seed", "-only"):
        if arguments[0] == "-cases":
            cases = int(arguments[1])
        elif arguments[0] == "-only":
            only = arguments[1].split(",")
        else:
            first = int(arguments[1])
        del arguments[:2]
    plan, bad = None if "CRYO_X87SRC_ROOT" in os.environ else x87_locals.Plan(), 0
    for unit in arguments or SAMPLE:
        program, symbols, bodies, facts = build(unit, plan, flip)
        runner, equal, left = Runner(program, symbols), 0, {}
        unsteady, signs, never, again = [], 0, [], 0
        for body in bodies:
            if only and body not in only:
                continue
            reached = differs = 0
            stopped = [0, 0]
            ran, touched, start = set(), set(), symbols["new_" + body]
            most = grown = todo = 0
            size = (min(a for a in symbols.values() if a > start) - start) // 4 if only or flip else 0
            if only or flip:
                runner.watch(start, start + 4 * size)
            for k in range(max(25 * cases, 2 * len(facts["sides"][body])) if flip else 6 * cases):
                if not flip and k >= cases and reached >= (12 if only else 1 if k == cases else cases // 2):         # the second round is for bodies without an end in the first
                    break
                if only or flip:
                    if len(ran | touched) > most:
                        most, grown = len(ran | touched), k
                    if k >= cases + 12 and k - grown >= (40 if todo else 16 if flip else 12) or most == size and k >= 2 * cases:             # nothing new
                        break
                runner.select(int(flip or k >= cases))
                if flip and facts["sides"][body]:
                    todo = len(facts["sides"][body]) - runner.steer(facts["sides"][body])
                seed, name = first * 1000003 + int(body, 16) * 31 + k, "sub_" + body
                runner.blocks = {} if only or flip else None
                results = [runner.case(seed, f"{form}_{body}", i, name in facts["in"], name in facts["out"]) for i, form in enumerate(("old", "new"))]
                if results[0][0] or results[1][0]:
                    if results[0][0] != results[1][0]:
                        differs = differs or f"ended by {WHY.get(results[0][0])} / {WHY.get(results[1][0])}"
                    why = results[0][0] or results[1][0]
                    if results[0][0] == results[1][0] and why in (2, 5):
                        same = results[0][1] == results[1][1]
                        stopped[not same] += 1
                        if same:
                            touched.update(a for b, n in (runner.blocks or {}).items() for a in range(b, b + n, 4))
                    left[why] = left.get(why, 0) + 1
                    continue
                reached += 1
                ran.update(a for b, n in (runner.blocks or {}).items() for a in range(b, b + n, 4))
                if results[0][1] != results[1][1]:
                    a, b = results[0][1], results[1][1]
                    if nans(a, b):
                        signs += 1
                        continue
                    if runner.case(seed, "old_" + body, 2 if flip else 0, name in facts["in"], name in facts["out"])[1] != a:     # rdtsc
                        unsteady.append(name)
                        break
                    where = [n for n, x, y in zip(("calls", "state", "arena", "stack", "other memory"), a, b) if x != y]
                    at = [i for i in range(0, CPU, 4) if a[1][i:i + 4] != b[1][i:i + 4]][:6]
                    differs = differs or f"case {k}: {', '.join(where)} differ, state at {[hex(i) for i in at]} {[(a[1][i:i + 4][::-1].hex(), b[1][i:i + 4][::-1].hex()) for i in at[:3]]}"
            equal += reached
            if not reached:
                never.append(body)
            again += reached > 0 and k > cases
            if only or flip:
                print(f"{unit} new_{body}: {reached} runs to the end, {100 * len(ran) // size} % of its {size} instructions ran; "
                      f"{stopped[0]} runs that stop early did the same up to there, {stopped[1]} not; {100 * len(ran | touched) // size} % ran in either"
                      + (f"; {runner.steer(facts['sides'][body]) if facts['sides'][body] else 0} of {len(facts['sides'][body])} jump sides taken" if flip else ""), flush=True)
            if differs:
                bad += 1
                print(f"{unit} sub_{body}: {differs}", flush=True)
        print(f"{unit}: {len(bodies)} bodies, {equal} runs to the end in both forms, {again} bodies only from the second kind of states, "
              f"{len(never)} without one: {' '.join(never) or 'none'}; not compared: "
              f"{', '.join(f'{WHY.get(k, k)} {v}' for k, v in sorted(left.items()))}"
              f"; other NaN {signs}; the old form differs from itself: {' '.join(unsteady) or 'none'}", flush=True)
    print("DIFFERENT" if bad else "equal", bad, "bodies")
    return bad > 0


if __name__ == "__main__":
    raise SystemExit(main())
