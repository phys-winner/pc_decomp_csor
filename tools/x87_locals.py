"""x87 stack to C locals for Cryostasis's lifted bodies with a known depth.

Ported read-only from BioShock's tools/x87_locals.py (itself from Heroes V).
Writes only build/x87; generated inputs, arithmetic, CW/MXCSR and rounding
helpers are unchanged. capstone and pefile are also used by the lifter.

The lifted code keeps the x87 stack in a global window (_st[i], fp_push,
fp_pop, fp_xch: android/runtime/recomp_types.h, RECOMP_X87_WINDOW). Every push
and pop moves the window pointer and writes value and integer shadow, and every
_st[i] is a load through it, so x87 arithmetic is a chain of memory operations
(about 15 ARM64 instructions per x86 one in BioShock's hot math).

MSVC code keeps the x87 stack empty at calls, except for the CRT's x87
argument helpers (_CIsqrt, _CIpow, ...), and returns a float in st(0). This
tool computes, per body, the stack depth at every instruction relative to its
entry and the body's x87 interface: c values consumed from its caller's stack
and p values left for it. A body whose depth is consistent, and whose x87 code
only uses the generated forms below, gets one C local per stack slot:

    _st[i]            -> the slot at depth-1-i
    g_st_i64[i]       -> that slot's integer shadow
    fp_push(v)        -> slot(depth) = v, shadow 0
    fp_push_i64(v)    -> slot(depth) = v with the exact shadow
    fp_pop()          -> slot(depth-1)
    fp_xch(i)         -> swap two slots and their shadows

The global window is touched only at the body's x87 boundaries: consumed
values are popped at entry, results pushed before each return, and around a
call the callee's x87 arguments are pushed and its results popped back. The
arithmetic is the same C on the same doubles, so results are identical to the
window model; only the storage changes. Anything else naming the x87 state
(fsave/frstor, fprem, the window itself, bare _st) keeps the body on the
window, as do exception-handling bodies and x87 interfaces with tail exits.

    python tools/x87_locals.py --x87-check   # analyse, rewrite, static checks

--x87-check also enables RECOMP_PROTOCOL_CHECK when used by build_android.py:
that runtime check validates the net global stack depth at ordinary returns,
not numeric equivalence. tests/run_x87_locals_test.py compares values on a PC.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import pickle
import re
import sys
import time

import capstone
from capstone import x86_const as X

import call_facts
import guest_address
import linked_modules

ROOT = Path(__file__).resolve().parents[1]
GENERATED = ROOT / 'generated'
OUT_DIR = ROOT / 'build/x87'
X87_JSON = OUT_DIR / 'x87.json'
PASS_VERSION = 'cryo-x87-locals-6-regN-regions'


def manifest():
    """The linked modules in modules.inc order, with their source chunks."""
    modules = []
    for spec in linked_modules.linked():
        report = json.loads((GENERATED / spec['name'] / 'report.json').read_text())
        spec['sources'] = [GENERATED / spec['name'] / s for s in report['sources']]
        modules.append(spec)
    return modules


FUNC_RE = re.compile(rb'^void (sub_([0-9A-F]{8}))\(void\) \{\r?$', re.M)
END_RE = re.compile(rb'\n\}\r?\n')
# The disassembly text may contain '*' (scaled index: [edx + ecx*4]).
INSN_RE = re.compile(rb'/\* 0x([0-9A-F]{8}): ([^\r\n]*?) \*/')
CALL_LINE_RE = re.compile(rb'RECOMP_CALL\((sub_[0-9A-F]{8}|recomp_\w+)\);')
LABEL_RE = re.compile(rb'^L_([0-9A-F]{8}):', re.M)
# An int3/ud2 the lifter turned into a trap carries no instruction comment.
TRAP_RE = re.compile(rb'^\s*void_lift_trap\(0x([0-9A-F]{8})u')


# --- decoding ---------------------------------------------------------------
class Decoded:
    __slots__ = ('address', 'size', 'mnemonic', 'op_str', 'kind', 'target', 'imm', 'table', 'iat')


def classify(insn):
    d = Decoded()
    d.address, d.size, d.mnemonic, d.op_str = insn.address, insn.size, insn.mnemonic, insn.op_str
    m = insn.mnemonic.split()[-1]
    d.kind, d.target, d.imm, d.table, d.iat = 'op', None, 0, 0, 0
    ops = insn.operands
    if m == 'call':
        d.kind = 'call' if ops and ops[0].type == X.X86_OP_IMM else 'icall'
        d.target = ops[0].imm & 0xFFFFFFFF if d.kind == 'call' else None
    elif m in ('ret', 'retn'):
        d.kind = 'ret'
        d.imm = ops[0].imm if ops and ops[0].type == X.X86_OP_IMM else 0
    elif m == 'jmp':
        d.kind = 'jmp' if ops and ops[0].type == X.X86_OP_IMM else 'ijmp'
        d.target = ops[0].imm & 0xFFFFFFFF if d.kind == 'jmp' else None
    elif insn.group(X.X86_GRP_JUMP):
        d.kind = 'jcc'
        d.target = ops[0].imm & 0xFFFFFFFF if ops and ops[0].type == X.X86_OP_IMM else None
    elif m in ('int3', 'hlt', 'ud2'):
        d.kind = 'stop'
    if m == 'push' and ops and ops[0].type == X.X86_OP_IMM:
        d.imm = ops[0].imm & 0xFFFFFFFF
    # jmp [index*4 + table] (no base): a switch over a table of local targets;
    # 1 for jmp reg (targets unknown, may be local); 0 for other indirect jumps.
    if d.kind == 'ijmp' and ops and ops[0].type == X.X86_OP_MEM and ops[0].mem.index != 0 \
            and ops[0].mem.scale == 4 and ops[0].mem.base == 0:
        d.table = ops[0].mem.disp & 0xFFFFFFFF
    elif d.kind == 'ijmp' and ops and ops[0].type == X.X86_OP_REG:
        d.table = 1
    # call/jmp dword ptr [abs]: an import address table slot.
    if d.kind in ('icall', 'ijmp') and ops and ops[0].type == X.X86_OP_MEM and ops[0].mem.base == 0 \
            and ops[0].mem.index == 0 and ops[0].size == 4:
        d.iat = ops[0].mem.disp & 0xFFFFFFFF
    return d


class Image:
    def __init__(self, path):
        import pefile
        pe = pefile.PE(str(path), fast_load=True)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.data = pe.get_memory_mapped_image()
        pe.close()

    def code(self, va, size=16):
        offset = va - self.base
        return self.data[offset:offset + size]


def load_decoded(module, addresses, cache_dir):
    image_path = GENERATED / 'input' / module['file']
    digest = hashlib.sha256(image_path.read_bytes()).hexdigest()[:16]
    cache = cache_dir / f"decode-{module['name']}-{digest}.pickle"
    decoded = {}
    if cache.exists():
        for address, row in pickle.loads(cache.read_bytes()).items():
            if row is None:
                decoded[address] = None
                continue
            d = Decoded()
            for slot, value in zip(Decoded.__slots__, row):
                setattr(d, slot, value)
            decoded[address] = d
    missing = sorted(a for a in addresses if a not in decoded)
    if missing:
        image = Image(image_path)
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        md.detail = True
        for address in missing:
            got = next(md.disasm(image.code(address), address, 1), None)
            decoded[address] = classify(got) if got else None
        rows = {address: None if d is None else tuple(getattr(d, slot) for slot in Decoded.__slots__)
                for address, d in decoded.items()}
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_bytes(pickle.dumps(rows, protocol=pickle.HIGHEST_PROTOCOL))
    return decoded


# --- bodies -----------------------------------------------------------------
class Function:
    __slots__ = ('name', 'va', 'module', 'source', 'addresses', 'tags', 'callees', 'eh', 'labels', 'switch_after')

    def __init__(self, name, va, module, source):
        self.name, self.va, self.module, self.source = name, va, module, source
        self.addresses, self.tags, self.callees, self.eh, self.labels = [], [], {}, False, set()
        # The generator rewrites a computed jump into `{ _itail_tgt = ...;
        # goto _ljump; }` and drops its comment: remember where it sits, the
        # jump is decoded after it.
        self.switch_after = set()


def lifted_tag(line):
    """How the lifter emitted the instruction on this line."""
    if b'void_lift_trap(' in line:
        return 'trap'
    if b'RECOMP_CALL(' in line:
        return 'call'
    if b'RECOMP_ICALL(' in line:
        return 'icall'
    if b'RECOMP_ITAIL(' in line or b'RECOMP_RET_JUMP(' in line:
        return 'tail'
    if b'goto _ljump' in line or b'goto *_jt' in line:
        return 'switch'
    if b'return;' in line:
        return 'ret'
    return 'op'


def parse_functions(modules):
    functions = {}
    for module in modules:
        for chunk in module['sources']:
            text = chunk.read_bytes()
            for match in FUNC_RE.finditer(text):
                end = END_RE.search(text, match.end())
                body = text[match.end():end.end()]
                f = Function(match[1].decode(), int(match[2], 16), module, chunk.name)
                f.eh = b'RECOMP_EH_ENTER()' in body
                f.labels = {int(x, 16) for x in LABEL_RE.findall(body)}
                seen = set()
                last = label = None
                for line in body.split(b'\n'):
                    insn = INSN_RE.search(line)
                    trap = None if insn else TRAP_RE.match(line)
                    if trap:
                        address = int(trap[1], 16)
                        if address not in seen:
                            seen.add(address)
                            f.addresses.append(address)
                            f.tags.append('trap')
                            last = address
                        label = None
                        continue
                    if not insn:
                        at = LABEL_RE.match(line)
                        if at:
                            label = int(at[1], 16)
                        elif b'_itail_tgt = ' in line and b'goto _ljump' in line and (label is not None or last is not None):
                            f.switch_after.add((len(f.addresses), label, last))
                        continue
                    label = None
                    address = int(insn[1], 16)
                    if address in seen:
                        continue
                    seen.add(address)
                    tag = lifted_tag(line)
                    if tag == 'call' and b'; jmp 0x' in insn[2]:
                        tag = 'pushjmp'
                    f.addresses.append(address)
                    f.tags.append(tag)
                    last = address
                    if tag in ('call', 'pushjmp'):
                        callee = CALL_LINE_RE.search(line)
                        if callee:
                            f.callees[address] = callee[1].decode()
                if f.name in functions:
                    raise ValueError(f'duplicate generated body {f.name}')
                functions[f.name] = f
    return functions


class Body:
    """Compact CFG of one lifted body: instruction i has successors succ[i]
    (indices) and an exit kind exit[i]: None, ('ret',), ('tail', name|None),
    ('stop',). call[i] is ('direct', name) / ('import', name) / ('native',) / None."""
    __slots__ = ('f', 'insns', 'succ', 'exit', 'call')


IMAGES = {}


def image_u32(module, va):
    image = IMAGES.get(module['name'])
    if image is None:
        image = IMAGES[module['name']] = Image(GENERATED / 'input' / module['file'])
    offset = va - image.base
    if offset < 0 or offset + 4 > len(image.data):
        return None
    return int.from_bytes(image.data[offset:offset + 4], 'little')


NORETURN_IMPORTS = {'ExitProcess', 'TerminateProcess', 'ExitThread', 'FatalAppExitA', 'FatalAppExitW',
                    'RaiseException', 'abort', 'exit', '_exit', '_amsg_exit', '_CxxThrowException', 'longjmp',
                    '_cexit', '__report_gsfailure', 'FatalExit'}
# The MSVC CRT's x87 argument helpers (st0, or st1/st0, in; the result in
# st0) and the cdecl math functions (double arguments on the stack, the
# result in st0): (values consumed from the caller's x87 stack, values left).
X87_IMPORTS = {name: (1, 1) for name in ('_CIsqrt', '_CIsin', '_CIcos', '_CItan', '_CIasin', '_CIacos', '_CIatan',
                                         '_CIexp', '_CIlog', '_CIlog10', '_CIsinh', '_CIcosh', '_CItanh')}
X87_IMPORTS.update({name: (2, 1) for name in ('_CIpow', '_CIatan2', '_CIfmod')})
# Cryostasis's shipped CRT consumes ST0 and returns EDX:EAX, preserving the
# exact fild-qword shadow (android/host/msvcrt.c), regardless of the guest RC.
X87_IMPORTS['_ftol'] = (1, 0)
X87_IMPORTS.update({name: (0, 1) for name in ('floor', 'ceil', 'sqrt', 'sin', 'cos', 'tan', 'asin', 'acos', 'atan',
                                              'atan2', 'pow', 'exp', 'log', 'log10', 'fmod', 'fabs', 'ldexp',
                                              'frexp', 'modf', 'atof', 'strtod', 'difftime')})
IAT_NAMES = {}


def iat_names(modules):
    """IAT slot VA -> imported function name, for every module."""
    if not IAT_NAMES:
        import pefile
        for module in modules:
            pe = pefile.PE(str(GENERATED / 'input' / module['file']), fast_load=True)
            pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
            for entry in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', []) or []:
                for imp in entry.imports:
                    if imp.name:
                        IAT_NAMES[imp.address] = imp.name.decode(errors='replace')
            pe.close()
        IAT_NAMES[0] = ''
    return IAT_NAMES


def build_body(f, decoded, names, iat):
    b = Body()
    b.f = f
    n = len(f.addresses)
    index = {a: i for i, a in enumerate(f.addresses)}
    insns = [decoded.get(a) for a in f.addresses]
    succ, exits, calls = [[] for _ in range(n)], [None] * n, [None] * n
    leaders = sorted(index[a] for a in f.labels if a in index)

    def flow(i, address):
        if address in index:
            succ[i].append(index[address])
        elif exits[i] is None:
            exits[i] = ('tail', names.get(address))
        else:
            exits[i] = ('tail', None)

    for i, d in enumerate(insns):
        tag = f.tags[i]
        if d is None or tag == 'trap':
            exits[i] = ('stop',)
            continue
        nxt = d.address + d.size
        if tag == 'pushjmp':
            # push label; jmp func: a call returning to the pushed label.
            calls[i] = ('direct', f.callees.get(d.address))
            flow(i, d.imm)
            continue
        if d.kind == 'ret':
            exits[i] = ('ret',)
        elif d.kind == 'stop':
            exits[i] = ('stop',)
        elif d.kind == 'jmp':
            flow(i, d.target)
        elif d.kind == 'ijmp':
            if d.table == 1:
                succ[i].extend(leaders)
            elif d.table:
                # Entries while they stay inside this body: the index is
                # range-checked before the jump.
                for k in range(1024):
                    target = image_u32(f.module, d.table + 4 * k)
                    if target is None or target not in index:
                        break
                    succ[i].append(index[target])
                if succ[i]:
                    continue
            exits[i] = ('tail', ('import', iat.get(d.iat, '')) if d.iat else None)
        elif d.kind == 'jcc':
            if d.target is not None:
                flow(i, d.target)
            flow(i, nxt)
        elif d.kind in ('call', 'icall'):
            if tag == 'op' and d.kind == 'call' and d.target == (nxt & 0xFFFFFFFF):
                flow(i, nxt & 0xFFFFFFFF)  # Inline CALL-next is a push, with no callee boundary.
                continue
            if tag == 'tail':
                exits[i] = ('tail', None)
                continue
            if tag == 'call':
                calls[i] = ('direct', f.callees.get(d.address))
            elif d.iat and iat.get(d.iat, '') in X87_IMPORTS:
                calls[i] = ('import', iat[d.iat])
            else:
                calls[i] = ('native',)
            if tag != 'call' and d.iat and iat.get(d.iat, '') in NORETURN_IMPORTS:
                exits[i] = ('stop',)
                continue
            flow(i, nxt)
        else:
            if tag == 'tail':
                exits[i] = ('tail', None)
                continue
            flow(i, nxt)
    b.insns, b.succ, b.exit, b.call = insns, succ, exits, calls
    assert all(0 <= s_ < n for row in succ for s_ in row), f.name
    return b


def mark_noreturn(bodies):
    noreturn = set()
    while True:
        grew = False
        for name, b in bodies.items():
            if name in noreturn or not b.insns:
                continue
            entry = b.f.addresses.index(b.f.va) if b.f.va in b.f.addresses else 0
            seen, work, returns = {entry}, [entry], False
            while work and not returns:
                i = work.pop()
                e = b.exit[i]
                c = b.call[i]
                if c is not None and c[0] == 'direct' and c[1] in noreturn:
                    continue
                if e is not None and e[0] in ('ret', 'tail'):
                    returns = True
                    break
                for s_ in b.succ[i]:
                    if s_ not in seen:
                        seen.add(s_)
                        work.append(s_)
            if not returns:
                noreturn.add(name)
                grew = True
        if not grew:
            break
    for b in bodies.values():
        for i, c in enumerate(b.call):
            if c is not None and c[0] == 'direct' and c[1] in noreturn:
                b.succ[i] = []
                b.exit[i] = ('stop',)
    return noreturn


def prepare(out_dir=OUT_DIR):
    """Parsed bodies with recovered computed jumps, decoded instructions and CFGs."""
    start = time.time()
    modules = manifest()
    functions = parse_functions(modules)
    print(f'parsed {len(functions)} bodies in {time.time() - start:.1f}s', flush=True)
    by_module = defaultdict(set)
    for f in functions.values():
        by_module[f.module['name']].update(f.addresses)
    decoded = {}
    for module in modules:
        decoded.update(load_decoded(module, by_module[module['name']], out_dir))
    print(f'decoded {len(decoded)} instructions in {time.time() - start:.1f}s', flush=True)

    def jump_address(entry):
        position, label, last = entry
        if label is not None:
            return label
        d = decoded.get(last)
        return d.address + d.size if d is not None else None
    missing = defaultdict(set)
    for f in functions.values():
        for entry in f.switch_after:
            address = jump_address(entry)
            if address is not None and address not in decoded:
                missing[f.module['name']].add(address)
    for module in modules:
        if missing[module['name']]:
            decoded.update(load_decoded(module, missing[module['name']] | by_module[module['name']], out_dir))
    switches = 0
    for f in functions.values():
        for entry in sorted(f.switch_after, key=lambda e: -e[0]):
            target = jump_address(entry)
            j = decoded.get(target) if target is not None else None
            if j is None or j.kind not in ('ijmp', 'jmp') or target in f.addresses:
                continue
            f.addresses.insert(entry[0], target)
            f.tags.insert(entry[0], 'switch')
            switches += 1
    print(f'recovered {switches} computed jumps', flush=True)
    names = {f.va: f.name for f in functions.values()}
    iat = iat_names(modules)
    bodies = {name: build_body(f, decoded, names, iat) for name, f in functions.items()}
    noreturn = mark_noreturn(bodies)
    print(f'built bodies, {len(noreturn)} noreturn ({time.time() - start:.1f}s)', flush=True)
    return functions, bodies


# --- x87 depth analysis -------------------------------------------------------
PUSH = {'fld', 'fild', 'fbld', 'fldz', 'fld1', 'fldpi', 'fldl2e', 'fldl2t', 'fldlg2', 'fldln2'}
POP1 = {'fstp', 'fistp', 'fisttp', 'fbstp', 'fcomp', 'fucomp', 'ficomp', 'fcompi', 'fucompi', 'fcomip',
        'fucomip', 'faddp', 'fsubp', 'fsubrp', 'fmulp', 'fdivp', 'fdivrp', 'fpatan', 'fyl2x', 'fyl2xp1'}
POP2 = {'fcompp', 'fucompp'}
ZERO = {'fst', 'fist', 'fcom', 'fucom', 'fcomi', 'fucomi', 'ficom', 'fadd', 'fsub', 'fsubr', 'fmul', 'fdiv',
        'fdivr', 'fiadd', 'fisub', 'fisubr', 'fimul', 'fidiv', 'fidivr', 'fchs', 'fabs', 'fsqrt', 'fsin', 'fcos',
        'frndint', 'fscale', 'f2xm1', 'fxam', 'ftst', 'fxch', 'fldcw', 'fnstcw', 'fstcw', 'fnstsw', 'fstsw',
        'fnclex', 'fclex', 'fwait', 'wait', 'fnop', 'ffree', 'fcmovb', 'fcmove', 'fcmovbe', 'fcmovu',
        'fcmovnb', 'fcmovne', 'fcmovnbe', 'fcmovnu'}
READS_ST1 = {'fcompp', 'fucompp', 'fpatan', 'fyl2x', 'fyl2xp1', 'fscale', 'fprem', 'fprem1'}
# Anything else that names the x87 state: opaque (the body keeps the window).
BARRIER = {'fninit', 'finit', 'fnsave', 'fsave', 'frstor', 'fxsave', 'fxrstor', 'fldenv', 'fnstenv', 'fstenv',
           'fincstp', 'fdecstp', 'ffreep', 'fsincos', 'fxtract', 'fprem', 'fprem1'}
# The window model gives emms no effect (the lifter emits a comment).
NO_X87 = {'emms', 'femms'}
ST_RE = re.compile(r'st\((\d)\)')


def x87_effect(d):
    """(delta, highest st index read) or None for a barrier; (0, -1) for non-x87."""
    m = d.mnemonic.split()[-1]
    if m in BARRIER:
        return None
    if m in NO_X87:
        return 0, -1
    if m == 'fptan':
        return 1, 0                                    # st(0) = tan(st(0)), then push 1.0
    if m in PUSH:
        delta = 1
    elif m in POP1:
        delta = -1
    elif m in POP2:
        delta = -2
    elif m in ZERO:
        delta = 0
    elif m.startswith('f') and m not in ('fs', 'fs:'):
        return None                                    # an x87 form this pass does not know
    else:
        return 0, -1
    reads = [int(k) for k in ST_RE.findall(d.op_str)]
    high = max(reads) if reads else -1
    if m in PUSH:
        return delta, high
    if m in ('fldcw', 'fnstcw', 'fstcw', 'fnstsw', 'fstsw', 'fnclex', 'fclex', 'fwait', 'wait', 'fnop', 'ffree'):
        return 0, -1
    high = max(high, 0)
    if m in READS_ST1 or (m in ('faddp', 'fsubp', 'fsubrp', 'fmulp', 'fdivp', 'fdivrp', 'fxch',
                                'fcom', 'fcomp', 'fucom', 'fucomp') and not d.op_str.strip()):
        high = max(high, 1)
    return delta, high


class Summary:
    __slots__ = ('ok', 'known', 'c', 'p', 'depth', 'calls', 'reason', 'maxdepth', 'delta', 'pending')


EXIT = 'exit'


def callee_interface(c, summaries):
    """(c, p) of a call target when it is known, else None."""
    if c[0] == 'import':
        return X87_IMPORTS.get(c[1])
    if c[0] == 'direct' and c[1]:
        callee = summaries.get(c[1])
        if callee is not None and callee.ok and callee.known:
            return callee.c, callee.p
    return None


def call_result(b, i, effects, summaries, limit=8192):
    """Whether call i, made at an empty stack to a callee of unknown interface,
    leaves a float, judged from every path after it (see the Heroes V tool)."""
    if b.exit[i] is not None:
        return 0 if b.exit[i][0] == 'stop' else None
    results, seen, steps = set(), set(), 0
    work = [(t, 0) for t in b.succ[i]]
    while work:
        j, local = work.pop()
        if (j, local) in seen:
            continue
        seen.add((j, local))
        steps += 1
        if steps > limit:
            return None
        c = b.call[j]
        if c is not None:
            known = callee_interface(c, summaries)
            cg = known[0] if known is not None else 0
            if cg == local:
                results.add(0)
            elif cg == local + 1:
                results.add(1)
            else:
                return None
            continue
        delta, high = effects[j]
        if high >= local or local + delta < 0:
            results.add(1)
            continue
        local += delta
        e = b.exit[j]
        if e is not None:
            if e[0] != 'stop':
                results.add(EXIT)
            continue
        for t in b.succ[j]:
            work.append((t, local))
    decided = results - {EXIT}
    if len(decided) > 1:
        return None
    if decided:
        return decided.pop()
    return EXIT if results else 0


def analyse_body(name, b, summaries, assume=0):
    """Depth at every instruction (relative to entry) and the (c, p) interface."""
    s = Summary()
    s.ok, s.known, s.c, s.p, s.depth, s.calls, s.reason, s.maxdepth, s.delta, s.pending = (
        False, True, 0, 0, {}, {}, '', 0, {}, False)
    n = len(b.insns)
    if not n:
        s.reason = 'empty'
        return s
    entry = b.f.addresses.index(b.f.va) if b.f.va in b.f.addresses else 0
    effects = []
    for d in b.insns:
        if d is None:
            effects.append((0, -1))
            continue
        e = x87_effect(d)
        if e is None:
            s.reason = 'barrier ' + d.mnemonic
            return s
        effects.append(e)
    depth = [None] * n
    depth[entry] = 0
    work = [entry]
    need = 0
    net = None
    inferred = False
    while work:
        i = work.pop()
        d0 = depth[i]
        delta, high = effects[i]
        c = b.call[i]
        if c is not None:
            known = callee_interface(c, summaries)
            if known is not None:
                cg, pg = known
                if d0 < cg:
                    s.reason = f'call consumes below entry at {b.f.addresses[i]:08X}'
                    return s
            else:
                if d0 != 0:
                    s.reason = f'call at depth {d0} with unknown x87 interface at {b.f.addresses[i]:08X}'
                    return s
                pg = call_result(b, i, effects, summaries)
                if pg is None:
                    s.reason = f'unknown result at {b.f.addresses[i]:08X}'
                    return s
                if pg == EXIT:
                    pg = assume
                    s.pending = True
                cg = 0
                inferred = True
            after = d0 - cg + pg
            s.calls[b.f.addresses[i]] = (cg, pg)
        else:
            if high >= 0 and d0 - 1 - high < -need:
                need = high + 1 - d0
            after = d0 + delta
            if after < -need:
                need = -after
        e = b.exit[i]
        if e is not None:
            if e[0] == 'ret':
                exit_net = after
            elif e[0] == 'tail':
                target = e[1]
                if isinstance(target, tuple):
                    known = X87_IMPORTS.get(target[1])
                else:
                    summary = summaries.get(target) if target else None
                    known = (summary.c, summary.p) if summary is not None and summary.ok and summary.known else None
                if known is None:
                    s.reason = f'tail with unknown x87 interface at {b.f.addresses[i]:08X}'
                    return s
                if isinstance(target, tuple):
                    # An import thunk: hands the caller's stack to the import.
                    if after != 0:
                        s.reason = f'import tail at depth {after}'
                        return s
                    exit_net = known[1] - known[0]
                    need = max(need, known[0])
                else:
                    if after != 0 or known[0]:
                        s.reason = f'tail at depth {after}'
                        return s
                    exit_net = known[1]
            else:
                exit_net = None
            if exit_net is not None:
                if net is None:
                    net = exit_net
                elif net != exit_net:
                    s.reason = 'inconsistent return depth'
                    return s
        for t in b.succ[i]:
            if depth[t] is None:
                depth[t] = after
                work.append(t)
            elif depth[t] != after:
                s.reason = f'depth conflict at {b.f.addresses[t]:08X}'
                return s
        s.maxdepth = max(s.maxdepth, after, d0)
    if need and inferred:
        s.reason = 'consumes below entry with an inferred call'
        return s
    s.c = need
    s.p = (net if net is not None else 0) + need
    if s.p < 0 or s.p > 2 or s.c > 3 or (s.pending and (s.c or s.p > 1)):
        s.reason = f'unusual interface c={s.c} p={s.p}'
        return s
    s.depth = {b.f.addresses[i]: depth[i] for i in range(n) if depth[i] is not None}
    s.delta = {f'{b.f.addresses[i]:08X}': effects[i][0] for i in range(n)
               if b.call[i] is None and effects[i][0]}
    s.ok = True
    return s


def analyse_full(name, b, summaries):
    s0 = analyse_body(name, b, summaries, 0)
    if not s0.pending:
        return s0
    s1 = analyse_body(name, b, summaries, 1)
    if s0.ok and s1.ok:
        s0.known = False
        return s0
    if s1.ok:
        return s1
    return s0


def analyse(out=X87_JSON):
    start = time.time()
    functions, bodies = prepare(out.parent)
    summaries = {}
    for round_ in range(40):
        changed = 0
        for name, b in bodies.items():
            s = analyse_full(name, b, summaries)
            old = summaries.get(name)
            if (old is None or old.ok != s.ok or (s.ok and ((old.c, old.p, old.known) != (s.c, s.p, s.known)
                                                              or old.calls != s.calls))):
                changed += 1
            summaries[name] = s
        ok = sum(1 for s in summaries.values() if s.ok)
        print(f'x87 round {round_ + 1}: ok={ok} changed={changed} ({time.time() - start:.1f}s)', flush=True)
        if not changed:
            break
    else:
        raise SystemExit('x87 summaries did not converge')
    for name, s in summaries.items():
        if not s.ok:
            continue
        b = bodies[name]
        for i, c in enumerate(b.call):
            if c is None:
                continue
            known = callee_interface(c, summaries)
            if known is not None:
                assert s.calls.get(b.f.addresses[i], known) == known, (name, c)
    reasons = Counter(s.reason.split(' at ')[0].split(' ')[0] for s in summaries.values() if not s.ok)
    print('not ok:', reasons.most_common(12), flush=True)
    interfaces = Counter((s.c, s.p) if s.known else 'unknown' for s in summaries.values() if s.ok)
    print('interfaces:', interfaces.most_common(10), flush=True)
    data = {name: dict(c=s.c, p=s.p, depth={f'{a:08X}': v for a, v in s.depth.items() if v},
                       calls={f'{a:08X}': list(v) for a, v in s.calls.items() if v != (0, 0)},
                       delta=s.delta, **({} if s.known else dict(u=1)))
            for name, s in summaries.items() if s.ok}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(data, separators=(',', ':')) + '\n')
    # Why the others keep the window (for widening the pass where it pays).
    rejected = {name: s.reason for name, s in summaries.items() if not s.ok}
    out.with_name(out.stem + '-rejected.json').write_text(json.dumps(rejected, indent=0, sort_keys=True) + '\n')
    return summaries


# --- source rewrite ----------------------------------------------------------
class Unsupported(Exception):
    pass


FUNCTION_START = re.compile(rb'^void (sub_[0-9A-F]{8})\(void\) \{\r?$', re.M)
FUNCTION_END = re.compile(rb'\n\}\r?\n')
COMMENT_ADDR = re.compile(rb'/\* 0x([0-9A-F]{8}): ')
LABEL_LINE = re.compile(rb'^L_([0-9A-F]{8}):')
TOKEN = re.compile(rb'fp_push_i64\(|fp_push\(|fp_pop\(\)|fp_xch\(|lift32_status\(\)|lift32_fist_status\(|fp_occupy\(|_st\[(\d+)\]|g_st_i64\[(\d+)\]'
                   rb'|\b(?:g_st|_st|g_st_i64|_fp_top|g_fp_top|g_fp_sp|g_st_win|g_st_i64_win|fp_window_\w+|'
                   rb'void_fpu_remainder|void_fpu_state|fp_push_impl|fp_pop_impl)\b')
CALL_START = re.compile(rb'RECOMP_(?:CALL|ICALL)\(')
SKIP_BODY = (b'RECOMP_EH_ENTER', b'void_fpu_remainder', b'void_fpu_state',
             # Native seams have extra edges/returns absent from the PE CFG.
             # Preserve their entire bodies byte for byte, including fallback.
             b'extern ', b'L_native_', b'void_cryo_', b'void_bioshock_')

ALLOWED_LIFT32 = frozenset((b'lift32_status', b'lift32_fist_status',
    b'lift32_set_cmp', b'lift32_set_sw',
    b'lift32_imul', b'lift32_divide', b'lift32_read', b'lift32_write',
    b'lift32_mmx_pmaxsw', b'lift32_fscale', b'lift32_fnclex', b'lift32_shadow_sign'))
LIFT32_NAME = re.compile(rb'\blift32_\w+\b')
GLOBAL_METADATA = re.compile(rb'\b(?:g_fpu_tw|g_fpu_top_bias|g_fp_top|_fp_top)\b')


def check_body(body):
    code = re.sub(rb'/\*.*?\*/|//[^\n]*', b'', body, flags=re.S)
    if any(marker in code for marker in SKIP_BODY):
        raise Unsupported('excluded body')
    if GLOBAL_METADATA.search(code):
        raise Unsupported('global x87 metadata')
    for name in LIFT32_NAME.findall(code):
        if name not in ALLOWED_LIFT32:
            raise Unsupported('unsupported helper: ' + name.decode())

# Limited rollout for measured hot bodies whose whole-body interfaces are
# unresolved. Regions make no assumptions about callees or switch successors.
REGION_BODIES = {
    'sub_005B6C20', 'sub_005C9370', 'sub_005ED520', 'sub_00402D60',
    # No whole-body summary; straight-line regions do not depend on callee ABI.
    # Profile: main-thread self >= 60 us/frame in at least one scene.
    'sub_005F1080', 'sub_004013C5', 'sub_00401B2C', 'sub_00405628',
    'sub_00508B13', 'sub_005E52F0', 'sub_0060E04D', 'sub_0040AF47',
    'sub_00408F9E', 'sub_004016D1',
    'sub_004054ED', 'sub_005EB5A0', 'sub_005B07E0', 'sub_00408ACB', 'sub_005BC8F0',
    'sub_0060E030', 'sub_005DC930', 'sub_00570540', 'sub_004053EE', 'sub_005E4490',
    'sub_005E8090', 'sub_004060A5', 'sub_0040896D', 'sub_00409BD3',
    'sub_0040484A', 'sub_00404B56', 'sub_0040B7F8',
    'sub_005335D0', 'sub_0040AF0B', 'sub_005F3980', 'sub_00403238',
    'sub_004034EF', 'sub_00403B0C', 'sub_004055F1',
}
# In these modules every other body that keeps the x87 stack in memory is treated
# the same way (354 bodies, 6705 regions). tests/run_x87_locals_test.py checks each
# of these regions with --all-regions K/N.
REGION_MODULES = ('cryostasis', 'physxcore', 'fmodex', 'fmodevent')
# Preserve copy-only float transfers (including signaling-NaN quieting).
ARITHMETIC_REGION_BODIES = {'sub_00402D60'}


def slot(n):
    return b'_x87s%d' % n if n >= 0 else b'_x87m%d' % -n


def islot(n):
    return b'_x87i%d' % n if n >= 0 else b'_x87im%d' % -n


def publish(slots):
    slots = list(slots)
    if not slots:
        return b''
    # N=1 specializes to the original scalar sequence in the runtime helper.
    return (b'lift32_x87_publish(%d, (double[]){%s}, (int64_t[]){%s}); ' %
            (len(slots), b', '.join(slot(k) for k in slots),
             b', '.join(islot(k) for k in slots)))


def import_slots(slots):
    slots = list(slots)
    if not slots:
        return b''
    assignments = b' '.join(b'%s = _x87_v[%d]; %s = _x87_i[%d];' %
                            (slot(k), j, islot(k), j) for j, k in enumerate(slots))
    return (b'{ double _x87_v[%d]; int64_t _x87_i[%d]; '
            b'lift32_x87_import(%d, _x87_v, _x87_i); %s }' %
            (len(slots), len(slots), len(slots), assignments))


def matching(text, start):
    """Index just past the parenthesis that closes the one before `start`."""
    depth, i = 1, start
    while i < len(text):
        c = text[i]
        if c == 0x28:
            depth += 1
        elif c == 0x29:
            depth -= 1
            if not depth:
                return i + 1
        i += 1
    raise Unsupported('unbalanced')


STATUS_AX = re.compile(rb'SET_LO16\(eax, lift32_status_depth\((-?\d+)\)\);')
STATUS_CONDITION = (b'(void_fpu_cmp >= 0x10000 ? (unsigned)void_fpu_cmp & 0x4500u : '
                    b'void_fpu_cmp == 2 ? 0x4500u : void_fpu_cmp < 0 ? 0x100u : '
                    b'void_fpu_cmp == 0 ? 0x4000u : 0u) | ((unsigned)g_fpu_c1 << 9)')
STATUS_SAFE_CALLS = frozenset((
    b'ADDR', b'MEM8', b'MEM16', b'MEM32', b'MEM64', b'MEMF', b'HI8', b'LO8', b'LO16',
    b'SET_LO8', b'SET_HI8', b'SET_LO16', b'X87_SET', b'X87_SET_I64', b'X87_XCH',
    b'FPU_CMP', b'fp_pc', b'fp_f32', b'fp_round_cw', b'fabs', b'sqrt', b'sin', b'cos',
    b'atan', b'atan2', b'log', b'log2', b'exp', b'pow', b'floor', b'ceil', b'trunc',
    b'lift32_set_cmp', b'lift32_clear_c1', b'lift32_shadow_sign', b'lift32_widen_float',
    b'lift32_import_legacy_cmp', b'lift32_status_depth', b'uint32_t', b'unsigned',
    b'if', b'TEST_Z', b'TEST_NZ', b'RECOMP_PF', b'FK_NARROW', b'recomp_cond_cf',
    b'recomp_cond', b'CMP_UA', b'CMP_UBE', b'CMP_EQ', b'CMP_NE'))


def status_demand(body):
    """Prove low-AX death on the emitted C CFG, independently of PE liveness.

    Only canonical TEST AH operand capture is an allowed read. A following
    FNSTSW kills low AX even though SET_LO16 retains the *upper* half of EAX.
    Calls, exports, partial writes, missing targets and cycles fail closed.
    SAHF additionally needs proof that its non-condition flags cannot escape.
    """
    lines = body.split(b'\n')
    code = [re.sub(rb'/\*.*?\*/|//[^\n]*', b'', s).strip() for s in lines]
    # The lifted CFG uses single-line conditional gotos. Structured C control
    # (including an unbraced conditional governing the next statement) has
    # implicit edges this deliberately small analyser does not model.
    control_safe = all(not s.startswith(b'#') and
                       (not re.search(rb'\b(?:if|else|for|while|do|switch|case|break|continue)\b', s)
                        or re.fullmatch(rb'if \([^;]*\) goto L_\w+;', s)) for s in code)
    labels = {}
    for i, s in enumerate(code):
        m = re.fullmatch(rb'(L_\w+):', s)
        if m:
            labels[m[1]] = i

    def successors(i):
        s = code[i]
        targets = re.findall(rb'\bgoto (L_\w+);', s)
        if b'goto' in s:
            if len(targets) != 1 or targets[0] not in labels:
                return None
            if re.fullmatch(rb'if \([^;]*\) goto L_\w+;', s):
                return [i + 1, labels[targets[0]]]
            if re.fullmatch(rb'goto L_\w+;', s):
                return [labels[targets[0]]]
            return None
        if re.search(rb'\b(?:if|else|for|while|do|switch|case|break|continue)\b', s):
            return None
        return [i + 1]

    def consumer(i):
        s = code[i]
        m = re.fullmatch(rb'_flag_a = \(uint32_t\)\(HI8\(eax\)\) << 24; '
                         rb'_flag_b = \(uint32_t\)\((0x[0-9a-fA-F]+|[0-9]+)u?\) << 24;', s)
        if m and int(m[1], 0) & ~0x47 == 0:
            return 'TEST AH'
        if s == b'_flag_a = (eax >> 8) & 0xD5u; _flag_b = 0; _cf = _flag_a & 1u; _flag_k = FK_EFLAGS;':
            # SF/AF in SAHF depend on B/TOP. Until flags are replaced, permit
            # only unsigned/equality/parity branches, never an export or call.
            pending, seen = [i + 1], set()
            while pending:
                k = pending.pop()
                if k >= len(code):
                    return None
                if k in seen:
                    continue
                seen.add(k)
                t = code[k]
                if t == b'_flag_a = 0; _flag_b = 0; _cf = 0; _flag_k = FK_NONE;':
                    continue
                if re.search(rb'\b(?:return|RECOMP_(?!PF\b)\w+)\b', t):
                    return None
                if any(x in t for x in (b'_flag_', b'_cf')):
                    cm = INSN_RE.search(lines[k])
                    if not cm or cm[2].split(None, 1)[0] not in (b'ja', b'jae', b'jb', b'jbe', b'je', b'jne', b'jp', b'jnp'):
                        return None
                nxt = successors(k)
                if nxt is None:
                    return None
                pending.extend(nxt)
            return 'SAHF'
        return None

    result = []
    for start, line in enumerate(lines):
        match = STATUS_AX.fullmatch(code[start])
        if not match:
            continue
        active, memo, reads = set(), {}, {}

        def visit(i):
            if i in memo:
                return memo[i]
            if i >= len(code) or i in active or len(active) >= 128:
                return False
            s = code[i]
            # Whole EAX assignment with no old-EAX dependency, or a new AX
            # status write, proves death before any implicit export.
            kill = re.fullmatch(rb'eax\s*=\s*([^;]+);', s)
            if re.search(rb'\b(?:g_eax|l_eax)\b', s):
                return False
            if STATUS_AX.fullmatch(s) or (kill and not re.search(rb'\beax\b', kill[1])
                                         and not (set(re.findall(rb'\b(\w+)\s*\(', kill[1])) - STATUS_SAFE_CALLS)):
                return True
            if re.search(rb'\b(?:return|RECOMP_(?!PF\b)\w+)\b', s):
                return False
            if set(re.findall(rb'\b(\w+)\s*\(', s)) - STATUS_SAFE_CALLS:
                return False
            if re.search(rb'\beax\b', s):
                kind = consumer(i)
                if kind is None:
                    return False
                reads[i] = kind
            nxt = successors(i)
            if nxt is None:
                return False
            active.add(i)
            good = all(visit(j) for j in nxt)
            active.remove(i)
            memo[i] = good
            return good

        dead = visit(start + 1) if control_safe else False
        # A rewritten consumer must be dominated by this definition, including
        # paths entering from outside the forward liveness walk. Requiring
        # every consumer to remain in the defining C basic block proves that
        # without assuming PE dominance or ignoring an alternate C entry.
        if dead:
            for read in reads:
                if read <= start:
                    dead = False
                    break
                for j in range(start + 1, read + 1):
                    s = code[j]
                    if (re.search(rb'\b(?:if|else|for|while|do|switch|case|break|continue|goto|return)\b|^\w+:', s)
                            or s.count(b'{') != s.count(b'}')):
                        dead = False
                        break
                if not dead:
                    break
        result.append(dict(line=start, extra=int(match[1]), dead=dead, control_safe=bool(control_safe),
                           consumers=sorted(reads), kinds=sorted(set(reads.values()))))
    return result


def lower_status(body, audit=None):
    """Exact demand lowering, then basic-block caching of invariant metadata.

    Local arithmetic/FPU_CMP/clear_c1 do not update sticky guest exceptions.
    FIST, FSCALE and FNCLEX do; CW writes, stack transfers, unknown helpers,
    calls and all CFG edges end a cache span. Ordinary guest memory accesses
    address the disjoint guest arena. No runtime/header semantics are changed.
    """
    if b'lift32_status_depth(' not in body:
        return body
    rows = status_demand(body)
    if rows and not rows[0]['control_safe']:
        if audit is not None:
            audit.extend(dict(row, lowering='unchanged') for row in rows)
        return body
    lines = body.split(b'\n')
    declarations = []
    for row in rows:
        if not row['dead']:
            continue
        i = row['line']
        tmp = b'_x87_cc%d' % i
        declarations.append(b'uint32_t ' + tmp + b';')
        replacement = b'lift32_import_legacy_cmp(); ' + tmp + b' = ' + STATUS_CONDITION + b';'
        lines[i] = STATUS_AX.sub(lambda m: replacement, lines[i])
        for j in row['consumers']:
            lines[j] = re.sub(rb'\beax\b', tmp, lines[j])
        row['lowering'] = 'condition-only'
    # Cache only within a straight-line span. The whitelist is deliberately
    # explicit: a newly supported helper must first have its side effects audited.
    safe = STATUS_SAFE_CALLS
    span = None
    byline = {r['line']: r for r in rows}
    for i, line in enumerate(lines):
        s = re.sub(rb'/\*.*?\*/', b'', line).strip()
        calls = set(re.findall(rb'\b(\w+)\s*\(', s))
        barrier = (bool(calls - safe) or bool(re.search(rb'\b(?:if|else|for|while|do|switch|case|break|continue|goto|return)\b|\b\w+\s*:', s))
                   or s.count(b'{') != s.count(b'}')
                   or bool(re.search(rb'\b(?:g_fpu_sw|g_fpu_cw|_fpu_cw|g_fpu_top_bias|g_fp_top|_fp_top)\b', s)))
        if barrier:
            span = None
            continue
        m = STATUS_AX.fullmatch(s)
        if not m:
            continue
        prefix = b''
        if span is None:
            span = i
            tag = b'%d' % span
            declarations.extend([b'unsigned _x87_top' + tag + b';', b'unsigned _x87_sw' + tag + b';'])
            prefix = (b'_x87_top' + tag + b' = g_fpu_top_bias - (unsigned)g_fp_top; '
                      b'_x87_sw' + tag + b' = g_fpu_sw & 0x7fu; '
                      b'if ((_x87_sw' + tag + b' & 63u) & ~g_fpu_cw) _x87_sw' + tag + b' |= 0x8080u; ')
        tag = b'%d' % span
        replacement = (prefix + b'lift32_import_legacy_cmp(); SET_LO16(eax, (_x87_sw' + tag +
                       b' | (((_x87_top' + tag + b' - ' + m[1] + b') & 7u) << 11) | (' + STATUS_CONDITION + b')));')
        lines[i] = STATUS_AX.sub(lambda m: replacement, line)
        byline[i]['lowering'] = 'cheap-full'
    for row in rows:
        row.setdefault('lowering', 'unchanged')
    if audit is not None:
        audit.extend(rows)
    if declarations:
        at = next((i for i, s in enumerate(lines) if b'RECOMP_REGS_LOCALS' in s), None)
        if at is None:
            # Region scopes have their own declarations; never hoist across
            # a caller's C scope or label.
            return body
        lines.insert(at + 1, b'    ' + b' '.join(declarations))
    return b'\n'.join(lines)


class Rewriter:
    def __init__(self, low):
        self.low = low          # lowest slot index that exists (-c)
        self.used = set()

    def use(self, n):
        if n < self.low:
            raise Unsupported('slot below the consumed values')
        self.used.add(n)
        return n

    def code(self, text, depth, allow_stack=True):
        out, pos = [], 0
        while True:
            m = TOKEN.search(text, pos)
            if not m:
                break
            out.append(text[pos:m.start()])
            tok = m.group(0)
            if tok in (b'fp_push(', b'fp_push_i64('):
                if not allow_stack:
                    raise Unsupported('push inside an operand')
                end = matching(text, m.end())
                inner, _ = self.code(text[m.end():end - 1], depth, allow_stack=False)
                if tok == b'fp_push(' and re.search(rb'\(\s*float\s*\*\s*\)', inner):
                    inner = re.sub(rb'\*\(float\*\)&MEM32\(', b'MEMF(', inner)
                    inner = b'lift32_widen_float(%s)' % inner
                n = self.use(depth)
                macro = b'X87_SET' if tok == b'fp_push(' else b'X87_SET_I64'
                out.append(b'%s(%s, %s, (%s))' % (macro, slot(n), islot(n), inner))
                depth += 1
                pos = end
            elif tok == b'fp_pop()':
                if not allow_stack:
                    raise Unsupported('pop inside an operand')
                n = self.use(depth - 1)
                out.append(slot(n))
                depth -= 1
                pos = m.end()
            elif tok == b'fp_xch(':
                end = matching(text, m.end())
                k = int(text[m.end():end - 1])
                a, b = self.use(depth - 1), self.use(depth - 1 - k)
                out.append(b'X87_XCH(%s, %s, %s, %s)' % (slot(a), islot(a), slot(b), islot(b)))
                pos = end
            elif tok == b'lift32_status()':
                out.append(b'lift32_status_depth(%d)' % (depth - self.low))
                pos = m.end()
            elif tok == b'lift32_fist_status(':
                end = matching(text, m.end())
                args = text[m.end():end - 1]
                if not re.match(rb'\s*_st\[0\]\s*,\s*g_st_i64\[0\]\s*,', args):
                    raise Unsupported('unsupported fist operands')
                self.use(depth - 1)
                inner, _ = self.code(args, depth, allow_stack=False)
                out.append(b'lift32_fist_status_depth(%s, %d)' % (inner, depth - self.low))
                pos = end
            elif tok == b'fp_occupy(':
                end = matching(text, m.end())
                arg = text[m.end():end - 1].strip()
                if not re.fullmatch(rb'\d+', arg) or int(arg) >= depth - self.low:
                    raise Unsupported('occupy nonlocal slot')
                self.use(depth - 1 - int(arg))
                out.append(b'lift32_clear_c1()')
                pos = end
            elif m.group(1) is not None:
                out.append(slot(self.use(depth - 1 - int(m.group(1)))))
                pos = m.end()
            elif m.group(2) is not None:
                out.append(islot(self.use(depth - 1 - int(m.group(2)))))
                pos = m.end()
            else:
                raise Unsupported('global x87 state: ' + tok.decode())
        out.append(text[pos:])
        return b''.join(out), depth


class WindowRewriter:
    """Keep physical window offsets in locals, including every inactive write.

    This is deliberately separate from logical-stack localization: a pop copies
    the old ST0 to the new ST7 even when that value is no longer live arithmetic.
    Only the measured AF47 rollout uses this stronger storage-level proof.
    """
    def __init__(self):
        self.used = set()
        self.peak = 0
        self.low = 0

    def use(self, offset):
        self.used.add(offset)
        return offset

    def code(self, text, depth, allow_stack=True):
        out, pos = [], 0
        while True:
            m = TOKEN.search(text, pos)
            if not m:
                break
            out.append(text[pos:m.start()])
            tok = m.group(0)
            if tok in (b'fp_push(', b'fp_push_i64('):
                if not allow_stack:
                    raise Unsupported('nested window push')
                end = matching(text, m.end())
                inner, _ = self.code(text[m.end():end - 1], depth, False)
                if tok == b'fp_push(' and re.search(rb'\(\s*float\s*\*\s*\)', inner):
                    inner = re.sub(rb'\*\(float\*\)&MEM32\(', b'MEMF(', inner)
                    inner = b'lift32_widen_float(%s)' % inner
                depth += 1
                n = self.use(-depth)
                macro = b'X87_SET' if tok == b'fp_push(' else b'X87_SET_I64'
                out.append(b'%s(%s, %s, (%s))' % (macro, slot(n), islot(n), inner))
                pos = end
            elif tok == b'fp_pop()':
                if not allow_stack:
                    raise Unsupported('nested window pop')
                src, dst = self.use(-depth), self.use(8 - depth)
                out.append(b'(%s = %s, %s = %s, %s)' %
                           (slot(dst), slot(src), islot(dst), islot(src), slot(src)))
                depth -= 1
                pos = m.end()
            elif tok == b'fp_xch(':
                end = matching(text, m.end())
                k = int(text[m.end():end - 1])
                a, b = self.use(-depth), self.use(k - depth)
                out.append(b'X87_XCH(%s, %s, %s, %s)' % (slot(a), islot(a), slot(b), islot(b)))
                pos = end
            elif m.group(1) is not None:
                out.append(slot(self.use(int(m.group(1)) - depth)))
                pos = m.end()
            elif m.group(2) is not None:
                out.append(islot(self.use(int(m.group(2)) - depth)))
                pos = m.end()
            else:
                # No status/environment/occupancy extension without a proof.
                raise Unsupported('opaque exact-window instruction')
            self.peak = max(self.peak, depth)
            self.low = min(self.low, depth)
        out.append(text[pos:])
        return b''.join(out), depth


def coalesce_local_c1(code):
    """Coalesce only a complete, straight-line, observation-free local span.

    Reject unknown calls, global metadata, status helpers and conditional
    execution. The first real local FLD/FXCH still clears C1. Every subsequent
    clear is redundant because every permitted operation preserves that zero.
    """
    plain = re.sub(rb'/\*.*?\*/|//[^\n]*', b'', code, flags=re.S)
    if b'\"' in plain or b"'" in plain:
        return code
    if re.search(rb'\b(?:if|goto|return|for|while|switch|case)\b|[?:]|&&|\|\||'
                 rb'\b(?:g_|_fpu_|void_fpu_)\w+|(?m:^\s*[A-Za-z_]\w*\s*:)', plain):
        return code
    safe = {b'X87_SET', b'X87_SET_I64', b'X87_XCH', b'MEM32', b'MEMF', b'ADDR',
            b'float', b'double', b'int64_t', b'uint32_t', b'lift32_widen_float',
            b'PUSH32', b'POP32_VAL',
            b'fp_pc', b'fp_f32', b'lift32_shadow_sign'}
    if any(call not in safe for call in re.findall(rb'\b([A-Za-z_]\w*)\s*\(', plain)):
        return code
    seen = False
    def replace(match):
        nonlocal seen
        if match[1] is None:  # Comment text cannot establish the C1 fact.
            return match[0]
        if not seen:
            seen = True
            return match[0]
        return match[1] + b'_C1_ZERO('
    return re.sub(rb'/\*.*?\*/|//[^\n]*|\b(X87_SET_I64|X87_SET|X87_XCH)\(',
                  replace, code, flags=re.S)


def exact_window_region(raw, depths, need, final_depth):
    plain = re.sub(rb'/\*.*?\*/|//[^\n]*', b'', raw, flags=re.S)
    safe = {b'fp_push', b'fp_push_i64', b'fp_pop', b'fp_xch', b'MEM32', b'MEMF',
            b'ADDR', b'PUSH32', b'POP32_VAL', b'float', b'double', b'int64_t',
            b'uint32_t', b'fp_pc', b'fp_f32'}
    if re.search(rb'\b(?:g_fpu_|void_fpu_|_fpu_)\w+', plain) or any(
            call not in safe for call in re.findall(rb'\b([A-Za-z_]\w*)\s*\(', plain)):
        raise Unsupported('opaque exact-window operation')
    rw, depth, start, delta = WindowRewriter(), 0, 0, 0
    output = []
    for line, at_depth, effect in depths:
        if at_depth is not None:
            if depth - start != delta or depth != at_depth:
                raise Unsupported('exact window depth differs')
            start, delta = depth, effect
        comment = COMMENT_ADDR.search(line)
        cut = comment.start() if comment else len(line)
        code, tail = re.sub(rb'/\*.*?\*/', b'', line[:cut]), line[cut:]
        code, depth = rw.code(code, depth)
        output.append(code + tail)
    if depth - start != delta or depth != final_depth or not rw.used:
        raise Unsupported('exact window final depth differs')
    if rw.peak + need > 8:
        raise Unsupported('exact window peak exceeds x87 capacity')
    output = coalesce_local_c1(b'\n'.join(output)).split(b'\n')
    offsets = sorted(rw.used)
    declarations = [b'        int _x87_win_sp = g_fp_sp;']
    for k in offsets:
        declarations.append(b'        double %s = g_st_win[_x87_win_sp + (%d)]; '
                            b'int64_t %s = g_st_i64_win[_x87_win_sp + (%d)];' %
                            (slot(k), k, islot(k), k))
    exports = [b'        g_st_win[_x87_win_sp + (%d)] = %s; '
               b'g_st_i64_win[_x87_win_sp + (%d)] = %s;' %
               (k, slot(k), k, islot(k)) for k in offsets]
    exports += [b'        g_fp_sp = _x87_win_sp - (%d); g_fp_top += (%d);' % (depth, depth)]
    # The complete push/pop sequence stays canonical and never recentres.
    # Original text is the fallback, so irregular tags and full/empty stacks
    # retain every slow-path metadata side effect without ABI assumptions.
    guard = (b'    if (RECOMP_X87_LOCAL_AF47 && !g_fpu_irregular && g_fpu_fast_limit == 8 && '
             b'(unsigned)g_fp_top <= %du && g_fp_top >= %d && '
             b'g_fp_sp >= %d && g_fp_sp <= RECOMP_X87_SLOTS - 9 + (%d)) {' %
             (8 - rw.peak, need, 8 + rw.peak, rw.low))
    return b'\n'.join([guard, b'        /* x87 exact-window region */', *declarations,
                        *output, *exports, b'    } else {', raw, b'    }'])


def transform_regions(name, body, *, arithmetic_only=False, exact_window=False):
    """Localize straight-line regions, restoring architectural state at edges.

    The region consumes precisely the deepest stack operand it reads and
    publishes all remaining values/shadows. Opaque instructions, control flow,
    calls and backedges execute with the complete original global stack. This
    proof is independent of entry depth, call ABI, switch bounds and flags.
    """
    check_body(body)
    # Split before every instruction that can leave the region or expose guest
    # state. Also split at standalone scaffolding, including backedge polling.
    boundary = re.compile(rb'\b(?:if|goto|return)\b|\bRECOMP_\w+\s*\(')
    pieces, region, changed = [], [], 0

    def flush():
        nonlocal changed
        if not region:
            return
        raw = b'\n'.join(region)
        region.clear()
        code = re.sub(rb'/\*.*?\*/', b'', raw, flags=re.S)
        # A partial C scope, opaque state, or an unusual emitted instruction
        # is kept byte for byte. Never move a declaration out of its scope.
        if code.count(b'{') != code.count(b'}') or not TOKEN.search(code):
            pieces.append(raw)
            return
        if arithmetic_only and not re.search(rb'_st\[\d+\]\s*(?:[+*/-]=|=\s*[^;]*[+*/-])', code):
            pieces.append(raw)
            return
        depth, need, current, expected, seen = 0, 0, None, 0, set()
        depths = []
        for line in raw.split(b'\n'):
            insn = INSN_RE.search(line)
            if insn:
                address = int(insn[1], 16)
                if address not in seen:
                    seen.add(address)
                    text = insn[2].decode().strip().split(None, 1)
                    d = Decoded()
                    d.mnemonic, d.op_str = text[0], text[1] if len(text) > 1 else ''
                    effect = x87_effect(d)
                    if effect is None:
                        pieces.append(raw)
                        return
                    delta, high = effect
                    need = max(need, high + 1 - depth, -(depth + delta))
                    current, expected = address, delta
                    depths.append((line, depth, expected))
                    depth += delta
                    continue
            depths.append((line, None, None))
        if need > 8 or depth + need > 8:
            pieces.append(raw)
            return
        if exact_window:
            try:
                pieces.append(exact_window_region(raw, depths, need, depth))
                changed += 1
            except Unsupported:
                pieces.append(raw)
            return
        rw, local, start, delta = Rewriter(-need), 0, 0, 0
        output = []
        try:
            for line, at_depth, effect in depths:
                if at_depth is not None:
                    if local - start != delta:
                        raise Unsupported('region instruction stack effect differs')
                    if local != at_depth:
                        raise Unsupported('region depth differs')
                    start, delta = local, effect
                comment = COMMENT_ADDR.search(line)
                cut = comment.start() if comment else len(line)
                code, tail = re.sub(rb'/\*.*?\*/', b'', line[:cut]), line[cut:]
                rewritten, local = rw.code(code, local)
                output.append(rewritten + tail)
            if local - start != delta or local != depth:
                raise Unsupported('region final stack effect differs')
            for k in range(-need, depth):
                rw.use(k)
            if not rw.used:
                pieces.append(raw)
                return
            slots = sorted(rw.used)
            declarations = (b'    ' + b'double ' + b', '.join(slot(k) + b' = 0' for k in slots) + b';\n' +
                            b'    int64_t ' + b', '.join(islot(k) + b' = 0' for k in slots) + b';')
            imports = import_slots(range(-1, -need - 1, -1))
            exports = publish(range(-need, depth))
            result = b'\n'.join([b'    { /* x87 straight-line region */', declarations,
                                  b'    ' + imports, *output, b'    ' + exports, b'    }'])
            # Only explicit transfers may still refer to the global window.
            if TOKEN.search(re.sub(rb'/\*.*?\*/', b'', result, flags=re.S)):
                raise Unsupported('unrewritten region state')
        except Unsupported:
            pieces.append(raw)
            return
        pieces.append(result)
        changed += 1

    for line in body.split(b'\n'):
        code = re.sub(rb'/\*.*?\*/', b'', line)
        if LABEL_LINE.match(line) or boundary.search(code) or b'RECOMP_REGS_' in code:
            flush()
            pieces.append(line)
        else:
            region.append(line)
    flush()
    return b'\n'.join(pieces) if changed else None


def localize_reverb_part(name, body):
    # Copy-only regions can expose compiler-dependent signaling-NaN
    # quieting when float->double->float is folded. Keep them byte-identical.
    return transform_regions(name, body, arithmetic_only=True) or body


def transform_reverb_regions(name, body):
    """Keep the exact native butterfly seam and fallback opaque.

    Region transfers restore the complete x87 window before every edge; no
    PE CFG assumptions are made across the native seam's additional edge.
    Validate both known insertions before accepting this one measured body.
    """
    if name != 'sub_0A020CE9':
        raise Unsupported('not the reverb body')
    from fmod_seams import SEAMS
    normalized = body.replace(b'\r\n', b'\n')
    for seam in SEAMS:
        if 'butterfly' in seam.name:
            if normalized.count(seam.replacement.encode()) != 1:
                raise Unsupported('reverb butterfly seam drift')
    whole = next(s for s in SEAMS if 'whole-loop reverb' in s.name)
    newline = b'\r\n' if b'\r\n' in body else b'\n'
    whole_old = whole.original.encode().replace(b'\n', newline)
    whole_new = whole.replacement.encode().replace(b'\n', newline)
    if body.count(whole_new) != 1:
        raise Unsupported('whole-loop reverb seam drift')
    body = body.replace(whole_new, whole_old)
    first = body.index(b'L_0A0214C9:')
    last = body.index(b'L_native_after_butterfly:')
    prefix, opaque, suffix = body[:first], body[first:last], body[last:]
    # The continuation label itself remains byte-identical and is a boundary.
    label_end = suffix.index(b'\n') + 1
    tail = suffix[label_end:]
    for seam in SEAMS:
        if 'allpass' in seam.name and normalized.count(seam.replacement.encode()) != 1:
            raise Unsupported('reverb allpass seam drift')
    a = prefix.index(b'L_0A021244:')
    b = prefix.index(b'L_0A021281:')
    entry = next(s for s in SEAMS if 'allpass entry' in s.name)
    tail_seam = next(s for s in SEAMS if 'allpass continuation' in s.name)
    newline = b'\r\n' if b'\r\n' in body else b'\n'
    entry_end = a + len(entry.replacement.encode().replace(b'\n', newline))
    tail_start = prefix.index(tail_seam.replacement.encode().replace(b'\n', newline))
    head_new = (localize_reverb_part(name, prefix[:a]) + prefix[a:entry_end] +
                localize_reverb_part(name, prefix[entry_end:tail_start]) +
                prefix[tail_start:b] + localize_reverb_part(name, prefix[b:]))
    tail_new = localize_reverb_part(name, tail)
    result = ((head_new if head_new is not None else prefix) + opaque +
              suffix[:label_end] + (tail_new if tail_new is not None else tail))
    return result.replace(whole_old, whole_new, 1)


def transform_function(name, body, info):
    """Rewrite one body; raise Unsupported to leave it on the window."""
    if name == 'sub_0A0287C8' and b'void_cryo_fmod_routeloop' in body:
        from fmod_loopnat_regions import ROUTE_START, ROUTE_END, route_seam
        newline = b'\r\n' if b'\r\n' in body else b'\n'
        original, replacement = (s.encode().replace(b'\n', newline) for s in route_seam())
        if body.count(replacement) != 1 or any(info.get('depth', {}).get(f'{a:08X}', 0) != 0
                                              for a in (ROUTE_START, ROUTE_END)):
            raise Unsupported('whole-loop route seam/depth drift')
        result = transform_function(name, body.replace(replacement, original), info)
        if result is None or result.count(original) != 1:
            raise Unsupported('whole-loop route original was not localized')
        return result.replace(original, replacement)
    if name == 'sub_0A0506B0' and b'void_cryo_fmod_decodeloop' in body:
        from fmod_loopnat_regions import DECODE_START, DECODE_END, decode_seam, localized_decode_seam
        newline = b'\r\n' if b'\r\n' in body else b'\n'
        original, replacement = (s.encode().replace(b'\n', newline) for s in decode_seam())
        if body.count(replacement) != 1 or any(info.get('depth', {}).get(f'{a:08X}', 0) != 1
                                              for a in (DECODE_START, DECODE_END)):
            raise Unsupported('whole-loop decode seam/depth drift')
        result = transform_function(name, body.replace(replacement, original), info)
        if result is None or result.count(original) != 1:
            raise Unsupported('whole-loop decode original was not localized')
        return result.replace(original, localized_decode_seam().encode().replace(b'\n', newline))
    if name == 'sub_0A02352E' and b'void_cryo_fmod_gainloop' in body:
        # The checked whole-loop calls consume/publish no live x87 slots.
        # Strip only canonical seams, localize the complete original function,
        # then restore each entry. Disabling native must retain full locals.
        from fmod_loopnat_regions import SHIPPED_GAIN, gain_seam
        newline = b'\r\n' if b'\r\n' in body else b'\n'
        plain, pairs = body, []
        for path, start, end in SHIPPED_GAIN:
            original, replacement = (s.encode().replace(b'\n', newline)
                                     for s in gain_seam(path, start, end))
            if plain.count(replacement) != 1:
                raise Unsupported('whole-loop gain seam drift')
            if any(info.get('depth', {}).get(f'{a:08X}', 0) != 0 for a in (start, end)):
                raise Unsupported('whole-loop gain live x87 entry/exit')
            plain = plain.replace(replacement, original)
            pairs.append((original, replacement))
        result = transform_function(name, plain, info)
        if result is None:
            raise Unsupported('whole-loop gain original was not localized')
        for original, replacement in pairs:
            if result.count(original) != 1:
                raise Unsupported('whole-loop gain localized anchor drift')
            result = result.replace(original, replacement)
        return result
    check_body(body)
    if not TOKEN.search(body) and not info.get('calls'):
        return None
    c, p = info['c'], info['p']
    depths = {int(a, 16): v for a, v in info.get('depth', {}).items()}
    calls = {int(a, 16): tuple(v) for a, v in info.get('calls', {}).items()}
    net = p - c
    if (c or p) and (b'RECOMP_ITAIL' in body or b'RECOMP_RET_JUMP' in body or b'goto _ljump' in body):
        raise Unsupported('x87 interface with a tail exit')
    rw = Rewriter(-c)
    lines = body.split(b'\n')
    out = []
    depth = 0
    entered = False
    deltas = {int(a, 16): v for a, v in info.get('delta', {}).items()}
    current, start_depth = None, 0
    for line in lines:
        cm = COMMENT_ADDR.search(line)
        lm = LABEL_LINE.match(line)
        if cm or lm:
            # The text of the previous instruction must move the stack exactly
            # as its decoded instruction does.
            if current is not None and current not in calls and depth - start_depth != deltas.get(current, 0):
                raise Unsupported('instruction text and stack effect differ')
            current = None
        if lm:
            depth = depths.get(int(lm.group(1), 16), 0)
        if cm:
            address = int(cm.group(1), 16)
            depth = depths.get(address, 0)
            current, start_depth = address, depth
        else:
            address = None
        cut = cm.start() if cm else len(line)
        code, tail = re.sub(rb'/\*.*?\*/', b'', line[:cut]), line[cut:]
        call = CALL_START.search(code)
        if call and address in calls:
            cg, pg = calls[address]
            pre, depth = rw.code(code[:call.start()], depth)
            before = depth
            end = matching(code, call.end())
            stmt_end = end + 1 if code[end:end + 1] == b';' else end
            spill = publish([rw.use(k) for k in range(before - cg, before)])
            fill = b' ' + import_slots([rw.use(k) for k in range(before - cg + pg - 1, before - cg - 1, -1)])
            code = pre + spill + code[call.start():stmt_end] + fill + code[stmt_end:]
            depth = before - cg + pg
        else:
            code, depth = rw.code(code, depth)
        line = code + tail
        if b'return;' in line and cm is not None and b': ret' in tail:
            if depth != net:
                raise Unsupported('return depth')
            push = publish([rw.use(k) for k in range(-c, net)])
            push += b'X87_CHECK_EXIT(0x%08Xu, %d, %d, %d); ' % (int(name[4:], 16), c, p, int(info.get('u', 0)))
            indent = len(line) - len(line.lstrip())
            line = line[:indent] + push + line[indent:]
        out.append(line)
        if not entered and b'RECOMP_ENTER(' in line:
            entered = True
            pops = import_slots([rw.use(k) for k in range(-1, -c - 1, -1)])
            out.append(b'    X87_CHECK_ENTER(); ' + pops)
    if not rw.used:
        return None
    if not entered:
        raise Unsupported('no entry marker')
    names = sorted(rw.used)
    declare = (b'    double ' + b', '.join(slot(n) + b' = 0' for n in names) + b';' +
               b' int64_t ' + b', '.join(islot(n) + b' = 0' for n in names) + b';')
    text = b'\n'.join(out)
    # Fail closed if a comment split hid a stack operation from the rewriter.
    code = re.sub(rb'/\*.*?\*/', b'', text, flags=re.S)
    if TOKEN.search(code):
        raise Unsupported('unrewritten x87 state')
    marker = b'RECOMP_REGS_LOCALS'
    at = text.find(marker)
    if at < 0:
        raise Unsupported('no locals marker')
    at = text.find(b'\n', at)
    return lower_status(text[:at + 1] + declare + b'\r' * (b'\r\n' in text) + b'\n' + text[at + 1:])


class Plan:
    def __init__(self, path=X87_JSON):
        self.info = json.loads(Path(path).read_text())
        self.stats = Counter()
        self.outcomes = {}


def apply_x87(text, plan, only=None, regions=False):
    """Rewrite every body of one generated source the plan allows (or only
    those named in `only`). `regions`: straight-line regions of the bodies that
    can not be rewritten as a whole, not only of REGION_BODIES."""
    parts, pos = [], 0
    for match in FUNCTION_START.finditer(text):
        end = FUNCTION_END.search(text, match.end())
        if not end or match.start() < pos:
            continue
        name = match[1].decode()
        body = text[match.end():end.end()]
        info = plan.info.get(name)
        new = None
        if only is not None and name not in only:
            outcome = 'not selected'
        elif info is not None:
            try:
                new = transform_function(name, body, info)
                outcome = 'rewritten' if new is not None else 'no x87'
            except Unsupported as error:
                outcome = 'kept: ' + str(error).split(':')[0]
                new = None
        else:
            outcome = 'no summary'
        if new is None and (regions or name in REGION_BODIES) and name != 'sub_0A020CE9' and (only is None or name in only):
            try:
                new = transform_regions(name, body, arithmetic_only=name in ARITHMETIC_REGION_BODIES,
                                        exact_window=name == 'sub_0040AF47')
                if new is not None:
                    outcome = 'rewritten regions'
            except Unsupported:
                pass
        if new is None and name == 'sub_0A020CE9' and (only is None or name in only):
            try:
                new = transform_reverb_regions(name, body)
                outcome = 'rewritten reverb regions'
            except Unsupported:
                pass
        if new is not None and outcome in ('rewritten regions', 'rewritten reverb regions'):
            new = lower_status(new)
        plan.stats[outcome] += 1
        plan.outcomes[name] = outcome
        parts += [text[pos:match.end()], new if new is not None else body]
        pos = end.end()
    return b''.join(parts + [text[pos:]]) if parts else text


def input_digest(sources):
    """Include every input used by decoding, CFG and source rewriting."""
    digest = hashlib.sha256(PASS_VERSION.encode())
    paths = [Path(__file__).resolve(), ROOT / 'tools/fmod_loopnat_regions.py',
             ROOT / 'tools/fmod_seams.py', ROOT / 'config/modules.json', GENERATED / 'modules.inc',
             ROOT / 'android/runtime/recomp_types.h', ROOT / 'android/host/msvcrt.c']
    paths += [GENERATED / 'input' / m['file'] for m in manifest()]
    # dispatch has no lifted bodies. Keep the standalone and build entry
    # points on the same fingerprint regardless of whether it is supplied.
    paths += sorted((p for p in sources if p != GENERATED / 'dispatch.c'), key=str)
    for path in paths:
        digest.update(path.relative_to(ROOT).as_posix().encode())
        with path.open('rb') as stream:
            for block in iter(lambda: stream.read(1 << 20), b''):
                digest.update(block)
    return digest.hexdigest()


def normalize_c1(text):
    """Adapt legacy lifted status writes in build copies, including opaque bodies.

    This is independent of localization: generated/ stays immutable. Assignment
    RHSs in the lifter's forms have no statement expressions or semicolons.
    """
    def comparison(match):
        rhs = match[1].strip()
        prefix = b'lift32_set_cmp('
        if rhs.startswith(prefix) and matching(rhs, len(prefix)) == len(rhs):
            return match[0]
        return match[0][:match[0].index(b'=') + 1] + b' ' + prefix + rhs + b');'

    text = re.sub(rb'\b(?:_fpu_cmp|void_fpu_cmp)\s*=\s*(?!=)([^;]+);',
                  comparison, text)
    return re.sub(rb'\bg_fpu_sw\s*=\s*(?!=)([^;]+);',
                  lambda m: b'lift32_set_sw(' + m[1].strip() + b');', text)


def rewrite_sources(sources, folder=OUT_DIR / 'src', *, check=False, localize=True, folded=lambda module: True):
    """Return original->build copy mapping and a reproducible receipt.

    folded(module): whether its guest addresses become pointer and displacement (guest_address.py, needs RECOMP_GUEST_CPU). The text
    before that step goes to <folder>_plain, for the tests that build bodies in both forms.

    Every accepted body is checked against decoded instruction stack effects
    during rewriting, even outside check mode. Rejected bodies stay intact.
    """
    sources = list(sources)
    inputs = input_digest(sources) if localize else 'c1-only'
    stamp = OUT_DIR / 'x87.stamp'
    if localize and (not X87_JSON.is_file() or not stamp.is_file() or stamp.read_text().strip() != inputs):
        analyse()
        stamp.write_text(inputs + '\n')
    plan = Plan() if localize else None
    mapping, modules = {}, {}
    facts = call_facts.load()
    for source in sources:
        if source == GENERATED / 'dispatch.c':
            continue
        before = plan.stats.copy() if plan else Counter()
        raw = source.read_bytes()
        localized = apply_x87(raw, plan, regions=source.parent.name in REGION_MODULES) if plan else raw
        rewritten = normalize_c1(localized)
        if folded(source.parent.name):
            plain = folder.parent / (folder.name + '_plain') / source.relative_to(GENERATED)
            plain.parent.mkdir(parents=True, exist_ok=True)
            if not plain.is_file() or plain.read_bytes() != rewritten:
                plain.write_bytes(rewritten)
            rewritten = guest_address.fold(rewritten, facts.get(source.parent.name))
        counts = modules.setdefault(source.parent.name, Counter())
        if plan: counts.update(plan.stats - before)
        if rewritten == raw:
            continue
        target = folder / source.relative_to(GENERATED)
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.is_file() or target.read_bytes() != rewritten:
            target.write_bytes(rewritten)
        if check:
            # Only function bodies may change; declarations and seam bodies
            # must remain identical. apply_x87's accepted bodies have no raw
            # stack tokens and each instruction's push/pop effect is checked.
            original = list(FUNCTION_START.finditer(raw))
            transformed = list(FUNCTION_START.finditer(localized))
            if [m[1] for m in original] != [m[1] for m in transformed]:
                raise ValueError(f'function inventory changed: {source}')
            for old, new in zip(original, transformed):
                name = old[1].decode()
                old_end = FUNCTION_END.search(raw, old.end())
                new_end = FUNCTION_END.search(localized, new.end())
                old_body = raw[old.end():old_end.end()]
                new_body = localized[new.end():new_end.end()]
                if plan.outcomes[name] not in ('rewritten', 'rewritten regions', 'rewritten reverb regions') and old_body != new_body:
                    raise ValueError(f'rejected body changed: {name}')
        mapping[source] = target
    receipt = {'version': PASS_VERSION, 'inputs_sha256': inputs,
               'tool_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
               'sources': len(mapping), 'bodies': dict(plan.stats) if plan else {},
               'modules': {m: dict(c) for m, c in modules.items()},
               'check': check}
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    (OUT_DIR / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    (OUT_DIR / 'outcomes.json').write_text(json.dumps(plan.outcomes if plan else {}, indent=0) + '\n')
    return mapping, receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--x87-check', action='store_true', help='Check all rewritten source inventories and rejected bodies')
    args = parser.parse_args()
    sources = [s for module in manifest() for s in module['sources']]
    mapping, receipt = rewrite_sources(sources, check=args.x87_check)
    print(json.dumps(receipt, indent=2))


if __name__ == '__main__':
    main()
