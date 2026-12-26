"""Lifted bodies with the guest state in C locals (build_android.py --state-locals) against the short form (the default), on ARM64 in unicorn.

Every body of a unit runs alone from the same random state in both forms. Calls go to stand-ins that know the summary of the callee
(tools/state_locals.py). A stand-in compares what the summary lets the callee read, the stack pointer and the arguments that the callee pops,
and leaves random results. In the new form it writes garbage into everything the callee may change without promising it, and a run starts with
garbage in everything that the summary does not call an input: a body that needs more than was declared is found. At the end the registers,
flags, x87, MMX and SSE state that a caller may read, the callee-saved registers, the stack pointer and all memory above it have to be equal.
Every fifth pass of a loop hands over to a thread that leaves other values everywhere.

usage: test_state_locals.py [-flip] [-count] [-plant KIND] [-cases N] [-seed N] [-only XXXXXXXX,...] module/functions_NNNN.c ...
-flip   jumps go where new code is, whatever their condition says, in both forms alike (test_forms.py)
-count  also executed instructions of each form over the equal runs that ended, and their loads and stores of the
        guest state, one line per body: "count <body> <runs> <old> <new> state <old> <new>"
-plant  one fault in every body that has a place for it (FAULTS): the test has to find them
CRYO_STATE_WORK = folder with in/ (texts of the analysis), src/ (rewritten texts) and work/tables-*.pickle, made by
build_android.py --state-locals."""
import bisect
import os
from pathlib import Path
import pickle
import re
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tests"), str(ROOT / "tools")]
import test_forms as T
from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
import call_facts
import guest_address
import state_locals as S

SECONDS = int(os.environ.get("CRYO_TEST_SECONDS", 12))       # for one body: runs that never end cost four seconds each
WORK = Path(os.environ.get("CRYO_STATE_WORK", ROOT / "build/android/state"))
STATE = ROOT / "android/runtime/state"
BUILD = ROOT / "build/state_locals_test"
COUNT = "-count" in sys.argv        # then a loop hands over as rarely as in the game: the stand-in of the other thread would count
if COUNT:
    T.FLAGS = [f for f in T.FLAGS if not f.startswith("-DRECOMP_YIELD_EVERY")]
LIFTED_NEW = [*T.LIFTED[:-1], str(STATE / "guest_locals_prefix.h"), "-I" + str(STATE)]
RETURN = re.compile(r"RECOMP_FLAGS_OUT\(\); esp \+= (\d+);")

# struct recomp_cpu: offset and size of the units that an unknown callee may leave as garbage
UNIT_AT = {**{7 + i: (48 + 4 * i, 4) for i in range(4)}, **{12 + i: (104 + 8 * i, 8) for i in range(8)},
           **{20 + 3 * i + k: (176 + 16 * i + 4 * k, 8 if k == 2 else 4) for i in range(8) for k in range(3)}}

MODEL = r"""
/* the body behind a call, by its summary. Units: state_locals.py UNIT, MM, XMM */
struct row { uint32_t va; uint64_t use, may, must, out, cs; int pop, args, host, gone; uint64_t lost; };
static const struct row rows[] = { %(rows)s };          /* 0: unknown callee */
static uint64_t unit(int u) {
    uint32_t *const r[] = { &g_eax, &g_ecx, &g_edx, &g_ebx, &g_ebp, &g_esi, &g_edi, &g_flag_k, &g_flag_a, &g_flag_b, &g_flag_cf, (uint32_t *)&void_fpu_cmp };
    if (u < 12) return *r[u];
    if (u < 20) return g_mm[u - 12];
    u -= 20;
    return u %% 3 == 2 ? g_xmm[u / 3].u64[1] : g_xmm[u / 3].u32[u %% 3];
}
static void set(int u, uint64_t v) {
    uint32_t *const r[] = { &g_eax, &g_ecx, &g_edx, &g_ebx, &g_ebp, &g_esi, &g_edi, &g_flag_k, &g_flag_a, &g_flag_b, &g_flag_cf, (uint32_t *)&void_fpu_cmp };
    if (u == 7) v &= 7;
    if (u == 10) v &= 1;
    if (u == 11) v = (int)(v %% 4) - 1;
    if (u < 12) *r[u] = (uint32_t)v;
    else if (u < 20) g_mm[u - 12] = v;
    else if ((u - 20) %% 3 == 2) g_xmm[(u - 20) / 3].u64[1] = v;
    else g_xmm[(u - 20) / 3].u32[(u - 20) %% 3] = (uint32_t)v;
}
int nc_at, nc_row;                                   /* number of the call through a pointer; row of its callee, if it is known */
int nc_site[] = { %(sites)s };                       /* bytes the callee pops there: a guess, main() corrects it */
int nc_order[64], nc_orders, nc_off;
static uint64_t junk[44], junked;            /* what an unknown callee left where the convention promises nothing */
static uint64_t nc_lost;                     /* undefined(): of the body under test */
static uint64_t bad = 0xBADBADBADBADull;
static uint64_t garbage(void) { bad = bad * 6364136223846793005ull + 1; return bad >> 7; }
static void behave(const struct row *t, int pop) {
    uint64_t h = mix(t->va, g_esp);
    if (t->host || !t->va) h = mix(h, g_cur_func);
    if (!t->va) h = mix(h, final(indirect));
    for (int u = 0; u < 44; ++u) if ((t->use & ~nc_lost) >> u & 1) h = mix(h, unit(u));
    for (int i = 0; i <= (t->args > pop ? t->args : pop) / 4; ++i) h = mix(h, MEM32(g_esp + 4 * i));
    h = mix(mix(h, (uint32_t)g_fp_sp), (uint32_t)g_fp_top);
    for (int i = 0; i < 4; ++i) { uint64_t v; memcpy(&v, &g_st[i], 8); h = mix(mix(h, v), (uint64_t)g_st_i64[i]); }
    trace = mix(trace, h);
    if (t->gone) leave(9);
    if (++calls > (wide ? 3000 : 400)) leave(2);
    stream ^= h;
    uint64_t chance = mix(h, 77);
    for (int u = 0; u < 44; ++u) {
        uint64_t one = 1ull << u, value = word();
        if (u >= 12 && u < 20 || u >= 20 && (u - 20) %% 3 == 2) value |= (uint64_t)word() << 32;
        if (t->cs & one) { set(u, value); continue; }
        if (!(t->may & one)) { if ((!t->va || t->must & one) && (0x780 & one || u >= 12)) {   /* must, never may: it called unknown code */
            set(u, value); junk[u] = unit(u); junked |= one; } continue; }
        if (!(t->must & one) && chance >> u & 1) continue;                  /* a way through the callee that leaves it alone */
        if (t->host && chance >> (63 - u %% 20) & 1) continue;               /* a native function that writes less */
        if (t->out & one) set(u, value);
        else set(u, form ? garbage() : value);
    }
    MEM32(%(arena)s + ((uint32_t)h & %(mask)s & ~3u)) = word();
    g_esp += 4 + pop;
}
void nc_called(uint32_t row) { behave(rows + row, rows[row].pop); }
static void through_pointer(void) { const int r = nc_row; nc_row = 0; if (!r && nc_orders < 64) nc_order[nc_orders++] = nc_at; behave(rows + r, r ? rows[r].pop : nc_site[nc_at]); }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { indirect = va; return through_pointer; }
recomp_func_t void_resolve(uint32_t va) { indirect = va; return through_pointer; }
"""
FINISH = r"""
int nc_dead;
uint32_t nc_table(uint32_t index, uint32_t table) { nc_dead = 1; switch (table) { %(tables)s } leave(3); return 0; }
uint32_t nc_entry[5];
uint64_t nc_junk;
int nc_hit;                                          /* a planted fault was executed */
/* like nc_run of test_forms.py; self: the row of the body */
uint64_t nc_go(uint64_t seed, void (*body)(void), unsigned which, uint32_t self, unsigned second) {
    const struct row *t = rows + self;
    nc_lost = t->lost;
    stream = seed; trace = seed; form = which & 1; guide(which, seed); wide = second; passes = calls = 0; g_backedges = 0; junked = 0; nc_row = nc_orders = nc_hit = nc_dead = 0; recomp_yield_hook = other_thread;
    memset(&g_cpu, 0, sizeof g_cpu);
    g_eax = word(); g_ecx = word(); g_edx = word(); g_ebx = word(); g_ebp = word(); g_esi = word(); g_edi = word();
    g_esp = %(stack)s + 0xC000; if (seed & 1) g_ebp = g_esp + 0x40;
    g_fs_base = %(arena)s; g_cur_func = 0x12345678;
    g_fp_sp = 128; g_fpu_fast_limit = 8; g_fpu_cw = 0x027F; g_fpu_tw = 0xFFFF; g_mxcsr = 0x1F80; g_fp_round_mask = g_fp_store_mask = ~0ull;
    for (int i = 0; i < 8; ++i) for (int k = 0; k < 4; ++k) { uint32_t w = word(); memcpy(&g_xmm[i].f32[k], &w, 4); }
    for (int i = 0; i < 8; ++i) g_mm[i] = word();
    set(7, mix(seed, 1)); set(8, mix(seed, 2)); set(9, mix(seed, 3)); set(10, mix(seed, 4)); set(11, mix(seed, 5));
    const uint64_t saved = 0x78, input = t->use | t->out & ~t->must | saved;
    if (form) for (int u = 0; u < 44; ++u) if (!(input >> u & 1)) set(u, garbage());
    nc_entry[0] = g_esp + 4 + t->pop; nc_entry[1] = g_ebx; nc_entry[2] = g_ebp; nc_entry[3] = g_esi; nc_entry[4] = g_edi;
    body();
    unsigned odd = g_esp != nc_entry[0];
    nc_off = (int)(g_esp - nc_entry[0]);
    for (int u = 3; u < 7; ++u) if (!(t->cs >> u & 1) && unit(u) != nc_entry[u - 2]) odd |= 2;
    for (int u = 0; u < 44; ++u) if (!((t->out & t->may | saved) >> u & 1)) set(u, 0);
    nc_junk = 0;
    for (int u = 0; u < 44; ++u) if (junked >> u & 1 && unit(u) == junk[u]) nc_junk |= 1ull << u;
    g_cur_func = 0; g_fpu_c1 = 0; g_fpu_sw &= ~0x200; nc_entry[0] = odd;
    return trace;
}
"""


def pops(folder):
    """{body: bytes it pops behind its return address}"""
    returns, tails = {}, {}
    for path in sorted(folder.glob("functions_*.c")):
        text = path.read_text(encoding="latin-1")
        for m in S.BODY_START.finditer(text):
            body = text[m.end():S.BODY_END.search(text, m.end()).end()]
            found = [int(v) - 4 for v in RETURN.findall(body)]
            if found:
                returns[m[1]] = max(set(found), key=found.count)
            elif tail := S.ITAIL_CONST.search(body):
                tails[m[1]] = "sub_" + tail[1]
    for name in tails:
        at, seen = name, set()
        while at in tails and at not in seen:
            seen.add(at)
            at = tails[at]
        returns[name] = returns.get(at, 0)
    return returns


PUSH = re.compile(r"\bPUSH32\(esp, ")
CLEAN = re.compile(r"\besp = esp \+ (0x[0-9A-F]+|\d+)u?;")


def site_pops(name, body, program, known):
    """Bytes popped by the callee at each call through a pointer or unknown tail, in text order: the pushes since the last call that save no register,
    unless the caller takes them back itself. A guess; the run says whether the stack came out even."""
    saves, k = program.saves(name), 0
    out, pushed, cleans = [], 0, {}
    lines = [S.COMMENT.sub("", line) for line in body.split("\n")]
    for n, line in enumerate(lines):
        if S.LABEL.match(line) and False:
            pushed = 0
        for m in re.finditer(r"\bPUSH32\(esp, (\w+)", line):
            save = False
            if m[1] in S.CS_REGS and re.match(r"PUSH32\(esp, \w+\);", line[m.start():]):
                save = k < len(saves) and saves[k]
                k += 1
            pushed += 0 if save else 4
        tail = "RECOMP_ITAIL(_itail_tgt)" in line or "RECOMP_ITAIL(0x" in line
        if "RECOMP_ICALL(" in line or "RECOMP_CALL(" in line:
            clean = 0
            for later in lines[n + 1:n + 14]:
                if re.search(r"CALL\(|\breturn;|^L_", later):
                    break
                if m := CLEAN.search(later):
                    clean = int(m[1], 0)
                    break
            if "RECOMP_ICALL(" in line:
                out.append(0 if clean else pushed)
            pushed = 0
        elif tail:
            out.append(known.get(name, 0))
        elif CLEAN.search(line) or "= POP32_VAL(esp);" in line:
            pushed = 0
    return out


SITE_OLD = re.compile(r"\bRECOMP_(?:ICALL\w*|ITAIL)\(")
SITE_NEW = re.compile(r"\bRC_I(?:CALL|TAIL)\(|\bRECOMP_(?:ICALL\w*|ITAIL)\(")


def rename(text, form, called, sites, own):
    """Bodies as <form>_X with stand-ins behind their calls. own: they keep the name sub_X, under which the profile knows them."""
    out = []
    for m in S.BODY_START.finditer(text):
        end = S.BODY_END.search(text, m.end()).end()
        body, name, k = text[m.end():end], m[1], 0
        plan = sites[name]

        def site(s):
            nonlocal k
            k += 1
            pop, at = plan[k - 1]             # pop: index in nc_site
            if at:                                    # a constant jump: the summary of its target is known
                called.add(at)
            return "nc_at = %d; %s%s" % (pop, "nc_row = nc_row_%s; " % at if at else "", s[0])
        body = (SITE_OLD if form == "old" else SITE_NEW).sub(site, body)
        assert k == len(plan), (name, form, k, len(plan))

        def target(s):
            called.add(s[2])
            return s[1] + "to_" + s[2]
        body = re.sub(r"(\b(?:RECOMP_(?:CALL\w*|TAIL)\((?:-?\d+, )?|RC_(?:H?CALL|TAIL)\())sub_(\w+)", target, body)
        out.append("void %s_%s(void) {%s" % ("sub" if own else form, name[4:], body))
    return out


FAULTS = {   # kind: (the statement to break, what it becomes). One place in every body that has one.
    "publish": (re.compile(r"(?<=[ ,;])(?:g_e(?:ax|cx|dx|bx|si|di) = \w+|g_ebp = \w+|g_xmm\[\d\] = \w+|void_fpu_cmp = l_fpu);(?=[^\n]*(?:CALL|TAIL)?)"), ";"),
    "wrong": (re.compile(r"(?<=[ ,;])(g_e(?:ax|cx|dx|bx|si|di) = )(\w+);"), r"\1\2 ^ 0x40;"),       # where "publish" may leave out what is there already
    "reload": (re.compile(r"(?<=[ ,;])(?:l_e\w\w = g_e\w\w|l_x\d = g_xmm\[\d\]|l_fpu = void_fpu_cmp|RC_BP_SET\(g_ebp\));(?=[^\n]*\);)"), ";"),
    "entry": (re.compile(r"(?m)(?<=^    uint32_t l_)(e\w\w) = g_e\w\w;"), r"\1 = 0;"),
    "exit": (re.compile(r"(?<=g_esp = esp; )(?:g_e\w\w = \w+|g_xmm\[\d\] = \w+|void_fpu_cmp = l_fpu);(?=[^\n]*return;)"), ";"),
    "push": (re.compile(r"\bRC_PUSH32\(e(?:bx|si|di)\);"), "RC_DROP32();"),
    "clobber": (re.compile(r"\bRC_BACKEDGE_QUIET\(\);"), "RECOMP_BACKEDGE_QUIET();"),        # guest memory is not read again behind a hand-over
    "counter": (re.compile(r"\bRC_BACKEDGE_QUIET\(\);"),                                    # for test_state_yield.py: a counter that is not read again
                "{ static uint32_t _own; g_backedges = ++_own; if (_own >= RECOMP_YIELD_EVERY && recomp_yield_hook) { _own = 0; recomp_yield_hook(); } }"),
    "store": (re.compile(r"\bRC_M32\((l_sp|l_bp|RC_PTR\(\w+\)), (-?\d+)\) = "), r"RC_M32(\1, \2 + 4) = "),
}


def planted(name, text, kind):
    """The body with one fault, or None. Which place: by the address of the body."""
    places = list(FAULTS[kind][0].finditer(text))
    if not places:
        return None
    if kind == "counter":                    # all loops of the body
        return FAULTS[kind][0].sub(lambda m: "nc_hit = 1; " + FAULTS[kind][1], text)
    m = places[int(name[4:], 16) * 2654435761 % 2**32 % len(places)]
    fault = m.expand(FAULTS[kind][1])
    if kind == "entry":                      # a declaration: the mark goes behind the declarations
        at = text.index("\nL_", m.end())
        return text[:m.start()] + fault + text[m.end():at] + "\nnc_hit = 1;" + text[at:]
    mark = "nc_hit = 1; "
    if kind == "store":                      # a statement with its value behind it, possibly after a condition
        return text[:m.start()] + "*(nc_hit = 1, &" + fault.removesuffix(" = ") + ") = " + text[m.end():]
    return text[:m.start()] + (mark + fault if kind != "push" else "{ " + mark + fault + " }") + text[m.end():]


TABLE = re.compile(r"\(uint32_t\)\(MEM32\((\w+) \* 4 \+ (0x[0-9A-F]+)\)\)(?=; goto _ljump;)")


def jump_tables(module, text):
    """{address: entries} of the jump tables: they come from the image, and their entries are the cases of the body (random numbers there would
    send both forms through the default, which the analysis rightly takes for dead: the index is checked before)."""
    import pefile
    spec, = [s for s in S.modules() if s["name"] == module]
    pe = pefile.PE(str(ROOT / "generated/input" / spec["file"]), fast_load=True)
    base, data, out = pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image(), {}
    for m in S.BODY_START.finditer(text):
        body = text[m.end():S.BODY_END.search(text, m.end()).end()]
        cases = {int(x, 16) for x in re.findall(r"case 0x([0-9A-F]+)u: goto", body)}
        for _, at in TABLE.findall(body):
            entries, offset = [], int(at, 16) - base
            for k in range(1024):
                entry = int.from_bytes(data[offset + 4 * k:offset + 4 * k + 4], "little")
                if entry in cases:
                    entries.append(entry)
                elif k:
                    break
            if entries:
                out[at] = entries
    return out


def build(unit, program, known, flip, plant=None):
    module = unit.split("/")[0]
    facts = call_facts.load()[module]
    plain = (WORK / "in" / unit).read_text(encoding="utf-8", errors="surrogateescape")
    fresh = (WORK / "src" / unit).read_text(encoding="utf-8", errors="surrogateescape")
    texts = guest_address.fold(plain.encode("utf-8", "surrogateescape"), facts).decode("utf-8", "surrogateescape"), fresh
    tables = jump_tables(module, plain)
    assert TABLE.findall(texts[0]) == TABLE.findall(texts[1]) or not tables
    if tables:                              # -flip chooses the sides of the switch, the default as well: behind a table it ends the run
        texts = [TABLE.sub(lambda m: f"nc_table({m[1]}, {m[2]}u)" if m[2] in tables else m[0], text) for text in texts]
        texts = [re.sub(r"\{ (?=_itail_tgt = \(uint32_t\))", "{ nc_dead = 0; ", text) for text in texts]
        texts = [re.sub(r"(?m)^(\s*default: )(?=RECOMP_ITAIL|RC_ITAIL)", r'\1if (nc_dead) void_lift_trap(0, "default of a table"); ', text) for text in texts]
    fresh = texts[1]
    _, parsed = S.parse_with_seams(((module, "x", plain, str(WORK / "work/parse")), {}))
    for b in parsed:
        program.cut(b)
        program.bodies[b.name] = b
    sites, bodies = {}, []
    for m in S.BODY_START.finditer(plain):
        body = plain[m.end():S.BODY_END.search(plain, m.end()).end()]
        # guest_address turns a constant tail into a direct one where it may, state_rewrite does the same
        code = S.COMMENT.sub("", body)
        guess = site_pops(m[1], body, program, known)
        kinds = [x[0] for x in re.finditer(r"\bRECOMP_ICALL\(|\bRECOMP_ITAIL\((?:_itail_tgt|0x[0-9A-F]{8}u)\)", code)]
        assert len(kinds) == len(guess), (m[1], kinds, guess)
        sites[m[1]] = (list(zip(kinds, guess)))
        bodies.append(m[1][4:])

    guesses, first_site = [], {}
    for name in sites:
        first_site[name] = len(guesses)
        guesses += [pop for _, pop in sites[name]]

    def left(name, direct):
        out = []
        for number, (kind, _) in enumerate(sites[name], first_site[name]):
            at = kind[15:23] if kind.startswith("RECOMP_ITAIL(0x") else None
            if not (at and direct(name, "sub_" + at)):
                out.append((number, at if at and "sub_" + at in program.modules else None))
        return out
    called, profile = set(), os.environ.get("CRYO_TEST_PROFILE")
    kept = {n for n in sites if re.search(r'guest_mode_globals\.h"\nvoid %s\(' % n, fresh)}
    folded = lambda name, target: int(target[4:], 16) in facts["bodies"]
    old = rename(texts[0], "old", called, {n: left(n, folded) for n in sites}, profile)
    new = rename(texts[1], "new", called, {n: left(n, folded) for n in sites}, profile)
    broken = set()
    if plant:
        for i, n in enumerate(sites):
            if n not in kept and (one := planted(n, new[i], plant)):
                new[i] = one
                broken.add(n[4:])
    # The frame helpers of the CRT move the stack pointer and ebp: both forms call the lifted text itself.
    helpers, frames = {x for x in called if "sub_" + x in program.helper}, b""
    if helpers:
        for path in sorted((WORK / "in" / module).glob("functions_*.c")):
            text = path.read_text(encoding="utf-8", errors="surrogateescape")
            for m in S.BODY_START.finditer(text):
                if m[1][4:] in helpers:
                    one = text[m.start():S.BODY_END.search(text, m.end()).end()].replace("void " + m[1], "void to_" + m[1][4:], 1)
                    frames += b"\n" + guest_address.fold(one.encode("utf-8", "surrogateescape"), facts) + b"\n"
    head = '#include "functions.h"\n'
    glob, loc = '#include "guest_mode_globals.h"\n', '#include "guest_mode_locals.h"\n'
    # Third form: the new one, but the pushes that only save a register are stored, as in the old one. A body that differs without them and
    # is equal with them reads such a slot: a copy with a wild count, or a register that was taken for saved and is not.
    pushed = dict((m[2], m[1]) for m in re.finditer(r"PUSH32\(esp, (ebx|ebp|esi|edi)\); /\* (0x[0-9A-F]{8})", plain))
    stored = [re.sub(r"RC_DROP32\(\);(\s*/\* (0x[0-9A-F]{8}))", lambda m: f"RC_PUSH32(g_{pushed[m[2]]});{m[1]}", b).replace("void %s_" % ("sub" if profile else "new"), "void sav_", 1)
              for b in new]
    old = head + "".join(old)
    new = head + "".join(glob + b + loc if n in kept else b for n, b in zip(sites, new))
    stored = head + "".join(glob + b + loc if n in kept else b for n, b in zip(sites, stored))
    old, new, stored = [text.encode("utf-8", "surrogateescape") for text in (old, new, stored)]
    sides, flows = 1, {}
    if flip:
        plain_old = old
        (old, new), sides, flows = T.flipped(old, new)
        stored = T.flipped(plain_old, stored)[0][1]
    old += frames
    # rows: 0 unknown callee, then the bodies of this unit and all callees
    names = [*bodies, *sorted(called - set(bodies))]
    index = {n: i + 1 for i, n in enumerate(names)}
    rows = ["{0, 0x807, 0x807, 7, 0x807, 0, 0, 0, 1, 0, 0}"]
    for n in names:
        s = "sub_" + n
        if s in program.modules:
            use, out = program.use_in[s] | program.cs_in[s], program.out[s]
            helper = program.helper.get(s)
            cs = S.HELPERS[helper][1] if helper else program.cs_out[s]
            if "in" in facts and s not in facts["in"]:
                use &= ~S.FLAGS         # guest_address hands no flags over where call_facts.py found no reader
            if "out" in facts and s not in facts["out"]:
                out &= ~S.FLAGS
            row = (int(n, 16), use, program.may_write[s] & S.NOCS, program.must_def[s], out, cs, known.get(s, 0), known.get(s, 0), int(s in program.observed), int(s in program.noreturn))
        else:
            row = (int(n, 16), 0x807, 0x807, 7, 0x807, 0, 0, 0, 1, 0)
        rows.append("{0x%xu, 0x%xull, 0x%xull, 0x%xull, 0x%xull, 0x%xull, %d, %d, %d, %d, 0x%xull}" % (*row, undefined(program, s)))
    folder = BUILD / (unit.replace("/", "_").removesuffix(".c") + "_flip" * flip + f"_{plant}" * bool(plant) + "_pgo" * bool(os.environ.get("CRYO_TEST_PROFILE")) + "_count" * COUNT)
    folder.mkdir(parents=True, exist_ok=True)
    core = (ROOT / "android/host/core.c").read_text(encoding="utf-8")
    values = {"sides": sides, "names": core[core.index("/* The names of the separate globals"):core.index("#undef NAME")],
              "pairs": " ".join(f"{{0x{a:X}u, 0x{b:X}u}}," for a, b in sorted(facts["jumps"].items())), "arena": hex(T.ARENA), "flip": int(flip),
              "mask": hex(T.PAGES * 4096 - 4), "stack": hex(T.STACK), "rows": ",\n".join(rows), "sites": ", ".join(map(str, guesses)) or "0",
              "tables": "".join(f"case {at}u: {{ static const uint32_t e[] = {{ {', '.join(map(hex, e))} }}; return e[index %% {len(e)}u]; }}\n".replace("%%", "%") for at, e in tables.items()),
              "targets": "\n".join(f"void to_{x}(void) {{ nc_called({index[x]}u); }}" for x in sorted(called - helpers))}
    text = T.HARNESS
    a, b = text.index("/* the body behind a call */"), text.index("void void_lift_trap(")
    text = text[:a] + "static uint32_t indirect;\n" + MODEL + text[b:]
    # the other thread writes guest memory as well
    text = text.replace("    g_cpu = state;\n    if (++passes", "    for (int i = 0; i < 4; ++i) MEM32(%(arena)s + ((uint32_t)mix(stream, passes * 4 + i) & %(mask)s & ~3u)) = (uint32_t)mix(i, passes);\n    g_cpu = state;\n    if (++passes", 1)
    a = text.index("%(targets)s")
    text = text[:a] + FINISH + text[a:].replace("(void *)nc_run", "(void *)nc_go")
    protos = "extern int nc_at, nc_row, nc_hit, nc_dead;\nvoid void_lift_trap(uint32_t, const char *);\nuint32_t nc_table(uint32_t index, uint32_t table);\n" + "".join(f"enum {{ nc_row_{x} = {index[x]} }};\n" for x in sorted(called)) + "".join(f"void to_{x}(void);\n" for x in sorted(called)) + "".join(f"void {f}_{x}(void);\n" for f in ("old", "new", "sav") for x in bodies)
    for name, data in (("harness.c", (text % values).encode()), ("to.h", (T.COIN * flip + protos).encode()), ("old.c", old), ("new.c", new), ("sav.c", stored)):
        if not (folder / name).is_file() or (folder / name).read_bytes() != data:
            (folder / name).write_bytes(data)
    headers = max(h.stat().st_mtime for h in [*(ROOT / "android/runtime").glob("*.h"), *STATE.glob("*.h")])

    def stale(name):
        made = (folder / f"{name}.o").stat().st_mtime if (folder / f"{name}.o").is_file() else 0
        return made <= max(headers, (folder / f"{name}.c").stat().st_mtime, (folder / "to.h").stat().st_mtime)
    common = ["-I" + str(ROOT / "generated" / module), "-I" + str(ROOT / "generated"), "-include", str(folder / "to.h")]
    profile = ["-fprofile-use=" + profile, "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date", "-Wno-backend-plugin"] if profile else []
    for name, flags in (("harness", [*T.FLAGS, *T.FORM]), ("old", [*T.FLAGS, *T.LIFTED, *T.FORM, *common, *profile]), ("new", [*T.FLAGS, *LIFTED_NEW, *T.FORM, *common, *profile]),
                        ("sav", [*T.FLAGS, *LIFTED_NEW, *T.FORM, *common])):
        if stale(name) and subprocess.run([str(T.NDK / "clang.exe"), *flags, "-c", str(folder / f"{name}.c"), "-o", str(folder / f"{name}.o")]).returncode:
            raise SystemExit("compile failed: " + unit)
        if name == "harness":           # its own section: the counter leaves it out
            subprocess.run([str(T.NDK / "llvm-objcopy.exe"), "--rename-section=.text=.harness", str(folder / "harness.o")], check=True)
        elif profile and name != "sav":
            (folder / "names.txt").write_text("".join(f"sub_{x} {name}_{x}\n" for x in bodies))
            subprocess.run([str(T.NDK / "llvm-objcopy.exe"), "--redefine-syms=" + str(folder / "names.txt"), str(folder / f"{name}.o")], check=True)
    exe = folder / "forms"
    link = [str(T.NDK / "clang.exe"), T.FLAGS[0], "-static", "-Wl,--unresolved-symbols=ignore-all,--error-limit=0", *(str(folder / f"{n}.o") for n in ("harness", "old", "new", "sav")), "-lm", "-o", str(exe)]
    if first := subprocess.run(link, capture_output=True, text=True).stderr:
        missing = sorted(set(re.findall(r"undefined hidden symbol: (\w+)", first)))
        subprocess.run([*link, *(f"-Wl,--defsym={name}=0" for name in missing)], check=True)
    symbols = subprocess.run([str(T.NDK / "llvm-nm.exe"), str(exe)], capture_output=True, text=True, check=True).stdout
    symbols = {line.split()[2]: int(line.split()[0], 16) for line in symbols.splitlines() if len(line.split()) == 3}
    symbols["nc_run"] = symbols["nc_go"]
    sections = subprocess.run([str(T.NDK / "llvm-readelf.exe"), "-SW", str(exe)], capture_output=True, text=True, check=True).stdout
    symbols[".harness"] = tuple(int(x, 16) for x in re.search(r" \.harness +PROGBITS +([0-9a-f]+) [0-9a-f]+ ([0-9a-f]+)", sections).groups())
    return exe, symbols, [b for b in bodies if b in broken] if plant else bodies, index, flows, kept


class Runner(T.Runner):
    def count(self, start, size):
        """self.ran: instructions executed outside of [start, start + size), self.state: their loads and stores of the guest CPU state"""
        self.ran = self.state = 0
        self.body = False
        end = start + size

        names = sorted((at, name) for name, at in self.symbols.items() if name != ".harness" and isinstance(at, int))
        starts, library = [at for at, _ in names], {}

        def block(uc, address, size, data):
            if start <= address < end:
                self.body = False
            else:                            # the C library counts for its caller
                if address not in library:
                    name = names[max(0, bisect.bisect_right(starts, address) - 1)][1]
                    library[address] = not name.startswith(("old_", "new_", "sav_", "sub_", "to_", "OUTLINED"))
                self.body = self.body or not library[address]
            if self.body:
                self.ran += size // 4

        def access(uc, kind, address, size, value, data):
            self.state += self.body
        self.uc.hook_add(UC_HOOK_BLOCK, block)
        at = self.symbols["g_cpu"]
        self.uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, access, None, at, at + T.CPU - 1)


def undefined(program, name):
    """Registers that `name` hands on although a call through a pointer lies in between: undefined on x86. That is the upper half of xmm
    registers under scalar instructions and the carry under a shift by cl; the old form hands on what the call left, the new one its own."""
    b = program.bodies.get(name)
    if b is None or name in program.opaque:
        return 0
    live, found = program.live(name, program.out[name]), 0
    for i, block in enumerate(b.blocks):
        if block.call is not None and not program.target(block.call):
            found |= program.after(b.blocks, live, i, program.out[name]) & ~(S.VOLATILE | S.FPU)
    return found


def odd_nans(x, y):
    """Do the results differ only inside NaNs? Which operand's NaN a sum keeps depends on the order the compiler chose. T.nans looks at the
    sign of whole words only; here also the rest of the NaN, float or double, at any address."""
    def nan(v, at, size):
        w = int.from_bytes(v[at:at + size], "little")
        return at >= 0 and at + size <= len(v) and (w & 0x7FFFFFFF > 0x7F800000 if size == 4 else w & (1 << 63) - 1 > 0x7FF << 52)

    if x[0] != y[0] or x[4].keys() != y[4].keys():
        return False
    for p, q in [*zip(x[1:4], y[1:4]), *((x[4][page], y[4][page]) for page in x[4])]:
        if len(p) != len(q):
            return False
        for k in range(len(p)) if p != q else ():
            if p[k] != q[k] and not any(nan(p, at, size) and nan(q, at, size) for size in (4, 8) for at in range(k - size + 1, k + 1)):
                return False
    return True


def compared(runner, a, b, junk):
    """What counts of two results: calls, state, arena, stack, other memory."""
    x, y = list(a[1]), list(b[1])
    esp = struct.unpack_from("<I", x[1], 12)[0] - T.STACK
    for r in (x, y):                 # below the stack pointer nothing lives
        r[3] = r[3][min(max(esp, 0), 0x10000):]
        r[1] = bytearray(r[1][:T.CPU])
        for u in range(44):          # passed on from an unknown callee: nobody's value
            if junk >> u & 1:
                at, size = UNIT_AT[u]
                r[1][at:at + size] = bytes(size)
        r[1] = bytes(r[1])
        r[4] = dict(r[4])
    for page in set(x[4]) ^ set(y[4]):      # one form left out a load or store: a page it never touched counts as untouched
        side = x[4] if page in x[4] else y[4]
        if side[page] == (runner.second if runner.round else runner.pages)[(page >> 12) % 97]:
            del side[page]
    return x, y


def main():
    arguments, cases, first, only = sys.argv[1:], 12, 1, None
    flip, count = "-flip" in arguments, "-count" in arguments
    arguments = [a for a in arguments if a not in ("-flip", "-count")]
    plant = None
    while arguments and arguments[0] in ("-cases", "-seed", "-only", "-plant"):
        if arguments[0] == "-cases":
            cases = int(arguments[1])
        elif arguments[0] == "-plant":
            plant = arguments[1]
        elif arguments[0] == "-only":
            only = arguments[1].split(",")
        else:
            first = int(arguments[1])
        del arguments[:2]
    table = max((WORK / "work").glob("tables-*.pickle"), key=lambda p: p.stat().st_mtime)
    program = S.Program.of_tables(pickle.loads(table.read_bytes()))
    different = 0
    for unit in arguments:
        known = pops(WORK / "in" / unit.split("/")[0])
        exe, symbols, bodies, index, flows, kept = build(unit, program, known, flip, plant)
        runner, total, never, uneven, bad, signs, unsteady, open_sides, cut, slow, partly, settled = Runner(exe, symbols), 0, [], 0, [], 0, [], 0, 0, 0, 0, 0
        if count:
            runner.count(*symbols[".harness"])
        executed, open_stack, slots = set(), set(), set()
        for body in bodies:
            if only and body not in only:
                continue
            reached, differs, spent, taken = 0, None, [0, 0, 0, 0], -1
            flow, idle, began, hit = flows.get(body) or {}, 0, time.monotonic(), 0
            for k in range(max(25 * cases, 2 * len(flow)) * (4 if plant else 1) if flip else 6 * cases):
                if plant and (differs or hit >= 24):    # a fault gets 24 runs that execute it: a callee may leave the register alone
                    break
                if not flip and k >= cases and reached >= cases // 2 and not plant:
                    break
                if time.monotonic() - began > SECONDS and k:
                    slow += 1
                    break
                if flip and k >= cases and (idle >= 16 or not flow or taken == len(flow)) and not plant:
                    break
                runner.select(int(flip or k >= cases))
                if flip and flow:
                    now = runner.steer(flow)
                    idle = 0 if now > taken else idle + 1
                    taken = max(taken, now)
                seed, results, spend = first * 1000003 + int(body, 16) * 31 + k, [], []

                def run(i):
                    runner.ran = runner.state = 0
                    r = runner.case(seed, f"{('old', 'new')[i]}_{body}", i, index[body], runner.round)
                    return (*r, bytes(runner.uc.mem_read(symbols["nc_entry"], 4))), (runner.ran, runner.state)
                one = run(0)
                if not one[0][0] and one[0][2][0]:
                    # The short form ends with another stack or other saved registers: which call pops something else than guessed? First the
                    # call that explains the distance, then (a frame pointer hides it) every small number for every call.
                    word = lambda at: int.from_bytes(runner.uc.mem_read(at, 4), "little", signed=True)
                    off, calls = word(symbols["nc_off"]), [word(symbols["nc_order"] + 4 * i) for i in range(word(symbols["nc_orders"]))]
                    was = {site: word(symbols["nc_site"] + 4 * site) for site in reversed(calls)}
                    tries = [(site, was[site] - off // calls.count(site)) for site in was if off and off % (4 * calls.count(site)) == 0]
                    if len(was) <= 8:
                        tries += [(site, pop) for pop in (4, 8, 12, 0, 16, 20, 24) for site in was]
                    for site, pop in tries:
                        if pop == was[site] or not 0 <= pop <= 64 or time.monotonic() - began > SECONDS:
                            continue
                        runner.uc.mem_write(symbols["nc_site"] + 4 * site, pop.to_bytes(4, "little"))
                        again = run(0)
                        if not again[0][0] and not again[0][2][0]:
                            one = again
                            settled += 1
                            break
                        runner.uc.mem_write(symbols["nc_site"] + 4 * site, was[site].to_bytes(4, "little"))
                    else:
                        one = run(0)
                for result, ran in (one, run(1)):
                    results.append(result)
                    spend += ran
                junk = int.from_bytes(runner.uc.mem_read(symbols["nc_junk"], 8), "little")
                here = plant and runner.uc.mem_read(symbols["nc_hit"], 1)[0]
                a, b = results
                odd = int.from_bytes(a[2], "little")
                if a[0] in (3, 7, 9, 2) and a[0] == b[0]:        # stopped alike by a trap, a bad pointer, an end of the program or too many calls:
                    hit += bool(here)                            # the calls up to there have to be the same, with all that they were given
                    if a[1][0] != b[1][0] and not differs:       # (a guess of the popped bytes that is too large takes saved registers for arguments)
                        third = runner.case(seed, "sav_" + body, 1, index[body], runner.round)
                        if third[0] == a[0] and third[1][0] == a[1][0]:
                            slots.add(body)
                            differs = plant and "the slot of a saved register"
                        else:
                            differs = f"case {k}: other calls before both ended by {T.WHY.get(a[0], a[0])}"
                    elif a[0] != 9:
                        partly += 1
                if a[0] or b[0]:
                    if a[0] == b[0] == 9 and a[1][0] == b[1][0]:
                        reached += 1
                    elif a[0] in (5, 6, 8) or a[0] == 2 and b[0] == 8:     # the short form ran out of pages, time or calls; the new one may leave out a load or store nobody needs
                        cut += 1
                    elif not a[0] and odd:
                        uneven += 1
                    elif a[0] != b[0] and not differs:
                        differs = f"case {k}: ended by {T.WHY.get(a[0], a[0])} / {T.WHY.get(b[0], b[0])}"
                    continue
                hit += bool(here)
                x, y = compared(runner, a, b, junk)
                if x != y:
                    if T.nans(x, y) or odd_nans(x, y):
                        signs += 1
                        continue
                    if odd:                     # the guess of the pops was wrong, or a wild store hit a saved register
                        uneven += 1
                        if here:
                            open_stack.add(body)
                        continue
                    if runner.case(seed, "old_" + body, 2 if flip else 0, index[body], runner.round)[1][:3] != a[1][:3]:
                        unsteady.append(body)
                        break
                    third = runner.case(seed, "sav_" + body, 1, index[body], runner.round)
                    if third[0] is None and (lambda p, q: p == q)(*compared(runner, a, third, int.from_bytes(runner.uc.mem_read(symbols["nc_junk"], 8), "little"))):
                        slots.add(body)
                        differs = differs or plant and "the slot of a saved register"
                        continue
                    where = [n for n, p, q in zip(("calls", "state", "arena", "stack", "other memory"), x, y) if p != q]
                    at = [i for i in range(0, T.CPU, 4) if x[1][i:i + 4] != y[1][i:i + 4]][:6]
                    differs = differs or f"case {k}: {', '.join(where)} differ, state at {[hex(i) for i in at]} {[(x[1][i:i + 4][::-1].hex(), y[1][i:i + 4][::-1].hex()) for i in at[:3]]}"
                    continue
                reached += 1
                spent = [x + y for x, y in zip(spent, spend)]
            if flip and flow:
                open_sides += len(flow) - max(taken, runner.steer(flow))
            total += reached
            if hit:
                executed.add(body)
            if not reached:
                never.append(body)
            if count:
                print(f"count {body} {reached} {spent[0]} {spent[2]} state {spent[1]} {spent[3]}{' kept' if 'sub_' + body in kept else ''}", flush=True)
            if differs:
                bad.append(body)
            if differs and not plant:
                print(f"{unit} sub_{body}: {differs}", flush=True)
        different += len(bad)
        if plant:
            missed = [b for b in bodies if b in executed and b not in bad]
            print(f"{unit}: fault '{plant}' planted in {len(bodies)} bodies, executed in {len(executed)}, found in {len(bad)}; executed and not found "
                  f"{len(missed)} (* differs, but with an uneven stack): {' '.join(b + '*' * (b in open_stack) for b in missed) or 'none'}", flush=True)
            continue
        print(f"{unit}: {len(bodies)} bodies ({len(kept)} keep the short form), {total} equal runs to the end, {partly} to the same stop, {len(bad)} bodies differ, {len(never)} without an equal run: "
              f"{' '.join(never) or 'none'}; uneven stack {uneven} (corrected calls {settled}), out of pages or time {cut}, bodies cut short after {SECONDS} s {slow}, other NaN {signs}, unsteady {' '.join(unsteady) or 'none'}, differ only by the slot of a saved register {' '.join(sorted(slots)) or 'none'}" + (f", open jump sides {open_sides}" if flip else ""), flush=True)
    print("DIFFERENT" if different else "equal", different, "bodies")
    return different > 0


if __name__ == "__main__":
    raise SystemExit(main())
