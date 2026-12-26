"""Guest CPU state in C locals for the lifted bodies, with a masked call protocol (from the BioShock 2 port).

The short form (guest_address.py) keeps the x86 registers, flags, MMX and SSE file in one object that guest memory cannot name. Inside a
run without calls the compiler already keeps them in host registers; at every call, `ret` and yield all of them go to memory and come
back, whoever reads them. This pass reads the text of the bodies before that step (build/.../x87src_plain), computes over all bodies of
the linked modules which parts of the state a body may read on entry and which parts somebody reads after it returns, and rewrites:

  - registers, flags, compare result, MMX and SSE registers are C locals;
  - a call publishes only what the callee may read, `ret` only what a caller may read;
  - the guest stack pointer (and a frame's EBP) is a host pointer; a small displacement is added to the host address;
  - guest accesses are ordinary ones (the machine changes hands only inside calls, which clobber memory);
  - g_cur_func is written before calls through a pointer, calls to bodies the host replaces and yields, not at every entry and return.

The analysis works on the C text, not on a second decoding of the x86 code: the text is the program that is compiled.

State units. eax ecx edx are caller-saved, ebx ebp esi edi callee-saved, esp always crosses. The others (flags, _fpu_cmp, mm0-7, xmm0-7
in three lanes: bits 0-31, 32-63, 64-127) follow liveness. An unknown target (indirect call or jump) follows the MSVC ABI: ecx/edx/eax
in, eax/ecx/edx out, everything else dead, callee-saved kept; the x87 compare result may be read and changed.

Bodies that keep the short form: catch frames (setjmp), CPUID/PUSHAD bodies, anything with a form this pass does not know. Bodies with a
seam that reads or writes the guest state (OPAQUE) are unknown to the analysis: they read, write and hand back everything, and so do the
modules that are not analysed (SEPARATE). Bodies the host names (native replacements, call-backs by address) have a reader for every
unit after they return.

    python tools/state_locals.py --save build/state/summary.pickle      # analysis only
"""
import argparse
from collections import Counter, defaultdict, deque
from concurrent.futures import ProcessPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import pickle
import re
import sys
import time

import linked_modules
ROOT = Path(__file__).resolve().parents[1]
GENERATED = ROOT / 'generated'
SEPARATE = {'d3dx9', 'd3dx10'}       # not analysed: reached only through pointers (build_android.py SEPARATE_STATE)

# --- state units -------------------------------------------------------------
GPR = ('eax', 'ecx', 'edx', 'ebx', 'ebp', 'esi', 'edi')
UNIT = {name: 1 << i for i, name in enumerate(GPR)}
UNIT.update({'_flag_k': 1 << 7, '_flag_a': 1 << 8, '_flag_b': 1 << 9, '_cf': 1 << 10, '_fpu_cmp': 1 << 11})
MM = [1 << (12 + i) for i in range(8)]
XMM = [(1 << (20 + 3 * i), 1 << (21 + 3 * i), 1 << (22 + 3 * i)) for i in range(8)]
XMM_ALL = [a | b | c for a, b, c in XMM]
VOLATILE = UNIT['eax'] | UNIT['ecx'] | UNIT['edx']
CS_REGS = ('ebx', 'ebp', 'esi', 'edi')
CS_BITS = tuple(UNIT[r] for r in CS_REGS)
CS = UNIT['ebx'] | UNIT['ebp'] | UNIT['esi'] | UNIT['edi']
FLAGS = UNIT['_flag_k'] | UNIT['_flag_a'] | UNIT['_flag_b'] | UNIT['_cf']
FPU = UNIT['_fpu_cmp']
MM_ANY = sum(MM)
XMM_ANY = sum(XMM_ALL)
ALL = (1 << 44) - 1
NOCS = ALL & ~CS

# --- parsing -------------------------------------------------------------------
BODY_START = re.compile(r'^void (sub_([0-9A-F]{8}))\(void\) \{\r?$', re.M)
BODY_END = re.compile(r'\n\}\r?\n')
COMMENT = re.compile(r'/\*.*?\*/')
ADDRESS = re.compile(r'/\* 0x([0-9A-F]{8}): ')
LABEL = re.compile(r'^\s*(L_[0-9A-F]{8}|_ljump):\s*')
GOTO = re.compile(r'\bgoto (L_[0-9A-F]{8}|_ljump);')
CALL = re.compile(r'\bRECOMP_CALL\((sub_[0-9A-F]{8})\);')
ICALL = re.compile(r'\bRECOMP_ICALL\(')
ITAIL_CONST = re.compile(r'\bRECOMP_ITAIL\(0x([0-9A-F]{8})u\);')
SLOT = re.compile(r'^(?:MEM32\(0x([0-9A-F]{1,8})\)|0x([0-9A-F]{8})u?)$')      # an import slot, or the target itself
TOKEN = re.compile(r'\b(?:(eax|ecx|edx|ebx|ebp|esi|edi|_flag_k|_flag_a|_flag_b|_cf|_fpu_cmp)\b'
                   r'|_xmm\[(\w+)\](?:\.(\w)(\d+)\[(\w+)\])?|_mm\[(\w+)\]|(_xmm|_mm)\b)')
ASSIGN = re.compile(r'^(eax|ecx|edx|ebx|ebp|esi|edi|_flag_k|_flag_a|_flag_b|_cf|_fpu_cmp|'
                    r'_xmm\[\d\](?:\.\w+\[\d\])?|_mm\[\d\]) = (?!=)(.*)$', re.S)
PART_OF_UNIT = re.compile(r'\.(?:\w32\[[23]\]|\w(?:16|8)\[\w+\]|\w+\[_\w+\])$')     # writes only a piece of an XMM unit
PARTIAL = re.compile(r'^SET_(?:LO8|HI8|LO16)\((e[abcds][xpi]), (.*)\)$', re.S)
# A jump through a table of local targets (its index is range-checked): only the listed cases, never the default.
TABLE_JUMP = re.compile(r'_itail_tgt = \(uint32_t\)\(MEM32\(\w+ \* 4 \+ 0x[0-9A-F]+\)\); goto _ljump;')
XOR_SELF = re.compile(r'^\{ xmm_t _s = _xmm\[(\d)\]; for \(int _k = 0; _k < 4; _k\+\+\) '
                      r'_xmm\[(\d)\]\.u32\[_k\] = _xmm\[(\d)\]\.u32\[_k\] \^ _s\.u32\[_k\]; \}$')
ALWAYS = re.compile(r'\bif \((?:0x0*[1-9A-F][0-9A-F]*|[1-9]\d*)u?\) ')         # shift counts: `if (4u) _cf = ...`
CONDITIONAL = re.compile(r'^(?:if|else|while|for|do|switch|case|default)\b')
STATUS_HELPER = re.compile(r'\blift32_(?!imul\b|divide\b|shadow_sign\b|clear_c1\b)\w+\(')
WINDOW = re.compile(r'\b(?:fp_push|fp_pop|fp_xch|fp_push_i64|fp_occupy|fp_st\w*|fp_ld80|fp_to_int|_st|g_st_i64|X87_GPUSH|'
                    r'X87_GPOP|lift32_\w+|void_fpu_\w+|_fp_top|fp_round_cw)\b')
# A body with one of these keeps the globals.
EXCLUDE = re.compile(r'RECOMP_EH_ENTER|\bCPUID\(|\bPUSHAD\b|\bPOPAD\b|void_cmpxchg8b|recomp_int\(|RECOMP_RET_JUMP|'
                     r'RECOMP_SPIN_WAIT|recomp_set_seg|\bES_BASE\b|&_xmm|(?<!lift32_divide\()&eax|goto \*|lift32_env|void_fpu_state|RECOMP_REGS_IN\(|'
                     r'\bvoid_cryo_(?!aspect_map_2d_output\b)|\bcryo_fmod_|RECOMP_X87_LOCAL|L_004CEDD4:')      # the label: load_point_scan_seam.py
# Seams of the lifter (tools/fmod_seams.py) that work on the guest state in host code: nothing is assumed about such a body.
OPAQUE = re.compile(r'\bvoid_cryo_(?!aspect_map_2d_output\b)|\bcryo_fmod_|RECOMP_X87_LOCAL|RECOMP_EH_ENTER|L_native_|L_004CEDD4:')

UNSUPPORTED = re.compile(r'\bPOP32\(|\bPUSH16\(|\bPOP16|&(?:esp|ebp|_mm|_flag|_cf|_fpu_cmp)\b|_xmm\[_|_mm\[_')
STACK_WRITE = re.compile(r'\besp\b\s*(?:[-+*/&|^]|<<|>>)?=(?!=)|(?:\+\+|--)esp\b|\besp(?:\+\+|--)|\bSET_\w+\(esp\b')


def rewritable(code):
    """Has the text of a body (without comments) only the forms tools/state_rewrite.py knows?"""
    return not UNSUPPORTED.search(code) and all(m.group(0) in ('esp =', 'esp +=', 'esp -=') for m in STACK_WRITE.finditer(code))


E_USE, E_WRITE, E_PUSH, E_POP = 0, 1, 2, 3


def xmm_mask(index, kind, width, lane):
    if not index.isdigit():
        return XMM_ANY
    a, b, c = XMM[int(index)]
    if kind is None or not lane.isdigit():
        return a | b | c
    lane, width = int(lane), int(width)
    if width == 64:
        return a | b if lane == 0 else c
    if width == 32:
        return (a, b, c, c)[lane]
    return a | b | c


def tokens(text):
    mask = 0
    for m in TOKEN.finditer(text):
        if m[1]:
            mask |= UNIT[m[1]]
        elif m[2]:
            mask |= xmm_mask(m[2], m[3], m[4], m[5])
        elif m[6]:
            mask |= MM[int(m[6])] if m[6].isdigit() else MM_ANY
        else:
            mask |= XMM_ANY if m[7] == '_xmm' else MM_ANY
    return mask


def split_statements(text):
    """Top-level statements of one logical line: [(statement, unconditional)]."""
    out, depth, start, conditional, i, n = [], 0, 0, 0, 0, len(text)
    paren = 0
    stack = []
    while i < n:
        c = text[i]
        if c == '(':
            paren += 1
        elif c == ')':
            paren -= 1
        elif not paren and c == '{':
            head = text[start:i].strip()
            nested = conditional or bool(CONDITIONAL.match(head)) or head.endswith(')') or head == 'else'
            if head:
                out.append((head, not conditional))
            stack.append(conditional)
            conditional = nested
            start = i + 1
        elif not paren and c == '}':
            rest = text[start:i].strip()
            if rest:
                out.append((rest, not conditional))
            conditional = stack.pop() if stack else 0
            start = i + 1
        elif not paren and c == ';':
            stmt = text[start:i].strip()
            if stmt:
                out.append((stmt, not conditional))
            start = i + 1
        i += 1
    rest = text[start:].strip()
    if rest:
        out.append((rest, not conditional))
    return out


# Reads and writes both registers through pointers; the trap behind a wrong divisor does not return.
DIVIDE = re.compile(r'lift32_divide\(&eax, &edx, .*, 4, [01], 0x[0-9A-F]+u\)$')
DIVIDED = UNIT['eax'] | UNIT['edx']


def line_effect(text):
    """(uses, kills, cs events) of one logical line without labels, comments and control transfer."""
    uses = kills = 0
    events = []
    m = XOR_SELF.match(text)
    if m and m[1] == m[2] == m[3]:
        return 0, XMM_ALL[int(m[1])], ()
    if STATUS_HELPER.search(text):
        uses |= FPU
    for stmt, sure in split_statements(text):
        if CONDITIONAL.match(stmt):
            sure = False
        if stmt.startswith('PUSH32(esp, ') and stmt[12:-1] in CS_REGS:
            events.append((E_PUSH, UNIT[stmt[12:-1]]))
            continue
        m = ASSIGN.match(stmt)
        if m:
            left, right = m[1], m[2]
            if right == 'POP32_VAL(esp)' and left in CS_REGS and sure:
                events.append((E_POP, UNIT[left]))
                continue
            used = tokens(right)
            target = tokens(left)
            uses |= used & ~kills & NOCS
            if used & CS:
                events.append((E_USE, used & CS))
            if target & CS:
                events.append((E_WRITE if sure else E_USE, target))
            elif sure and not PART_OF_UNIT.search(left):
                kills |= target
            continue
        m = PARTIAL.match(stmt)
        if m:
            used = tokens(m[2])
            uses |= used & ~kills & NOCS
            if used & CS:
                events.append((E_USE, used & CS))
            if m[1] in CS_REGS:
                events.append((E_USE, UNIT[m[1]]))
            continue
        used = tokens(stmt)
        uses |= used & ~kills & NOCS
        if sure and DIVIDE.match(stmt):
            kills |= DIVIDED
        if used & CS:
            events.append((E_USE, used & CS))
            if re.search(r'\b(?:ebx|ebp|esi|edi)\b\s*(?:[-+*/&|^]|<<|>>)?=(?!=)|(?:\+\+|--)(?:ebx|ebp|esi|edi)|'
                         r'\b(?:ebx|ebp|esi|edi)(?:\+\+|--)', stmt):
                events.append((E_WRITE, used & CS))   # used first, so a write never hides the use
    return uses, kills, tuple(events)


class Block:
    """One basic block: composite use/kill, callee-saved events, then at most one transfer."""
    __slots__ = ('use', 'kill', 'events', 'succ', 'end', 'call')

    def __init__(self):
        self.use = self.kill = 0
        self.events = []
        self.succ = []
        self.end = None     # None, 'ret', ('tail', target name | None)
        self.call = None    # None, name, '' (unknown)

    def add(self, effect):
        use, kill, events = effect
        self.use |= use & ~self.kill
        self.kill |= kill
        self.events.extend(events)


class Body:
    __slots__ = ('name', 'va', 'module', 'blocks', 'excluded', 'touched', 'writes', 'window', 'calls', 'taken', 'helper', 'seam', 'record', 'opaque')


def match_paren(text, start):
    """Index just past the parenthesis closing the one before `start`."""
    depth = 1
    for i in range(start, len(text)):
        c = text[i]
        if c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
            if not depth:
                return i + 1
    raise ValueError('unbalanced: ' + text[:200])


_effects = {}


def effect_of(text):
    found = _effects.get(text)
    if found is None:
        found = _effects[text] = line_effect(ALWAYS.sub('', text))
    return found


def logical_lines(body):
    """Physical lines joined until their braces balance: [(text without comments, address or None)]."""
    pending, depth, address = '', 0, None
    for line in body.split('\n'):
        at = ADDRESS.search(line)
        text = COMMENT.sub('', line).strip()
        if at:
            address = int(at[1], 16)
        if not text:
            continue
        depth += text.count('{') - text.count('}')
        pending = pending + ' ' + text if pending else text
        if depth > 0 and not pending.startswith('switch') and 'switch (_itail_tgt) {' not in pending:
            continue
        depth = 0
        yield pending, address
        pending, address = '', None
    if pending:
        yield pending, address


def helper_kind(body):
    """MSVC's frame helpers save and restore the callee-saved registers on their caller's behalf."""
    if len(body) > 6000 or 'RECOMP_CALL(' in body or 'RECOMP_ICALL(' in body:
        return None
    pushes = [r for r in ('ebx', 'esi', 'edi') if 'PUSH32(esp, %s);' % r in body]
    pops = [r for r in ('ebx', 'esi', 'edi') if '%s = POP32_VAL(esp);' % r in body]
    if len(pushes) == 3 and not pops and 'MEM32(esp + 0x10) = ebp;' in body and 'ebp = esp + 0x10;' in body:
        return 'prolog'
    if len(pushes) == 3 and not pops and 'MEM32(eax) = ebp;' in body and 'ebp = eax;' in body:
        return 'prolog'         # _EH_prolog3
    if len(pops) == 3 and not pushes and 'ecx = POP32_VAL(esp);' in body and 'PUSH32(esp, ecx);' in body \
            and 'esp = ebp;' in body and 'ebp = POP32_VAL(esp);' in body:
        return 'epilog'
    if not pushes and not pops and 'MEM32(esp + 0xC) = ebp;' in body and 'ebp = esp + 0xC;' in body:
        return 'prolog_ebp'
    return None


# (callee-saved read on entry, changed at exit, restored for the caller)
HELPERS = {'prolog': (0, UNIT['ebp'], 0), 'prolog_ebp': (0, UNIT['ebp'], 0), 'epilog': (UNIT['ebp'], CS, CS)}
# Not RaiseException: android/host/eh.c returns from it when a thread is named. TerminateProcess returns for a foreign handle: it is an end only
# when the call before it is GetCurrentProcess (all 16 calls in the images are of that form).
NORETURN_IMPORTS = {'ExitProcess', 'ExitThread', 'FatalAppExitA', 'FatalAppExitW',
                    'abort', 'exit', '_exit', '_amsg_exit', '_CxxThrowException', 'longjmp', '__report_gsfailure', 'FatalExit'}


def parse_body(name, va, module, body, extra_uses=None):
    """CFG of one lifted body from its C text."""
    b = Body()
    b.name, b.va, b.module = name, va, module
    b.excluded = bool(EXCLUDE.search(body)) or not rewritable(COMMENT.sub('', body))
    b.opaque = bool(OPAQUE.search(COMMENT.sub('', body)))
    b.seam = any('/* 0x%08X:' % a in body for a in extra_uses or ())
    b.window = bool(WINDOW.search(body))
    b.calls = set()
    b.taken = ()
    b.helper = helper_kind(body)
    b.record = '0xC0000409u' in body      # /GS failure: __report_gsfailure, alone or behind __security_check_cookie
    blocks, labels, pending, cases = [], {}, [], []
    block = Block()
    blocks.append(block)

    def start():
        nonlocal block
        fresh = Block()
        blocks.append(fresh)
        block = fresh
        return len(blocks) - 1

    entered = False
    live = True         # the current position is reachable by fall-through
    for text, address in logical_lines(body):
        if not entered:
            if text.startswith('RECOMP_ENTER('):
                entered = True
            continue
        while True:
            m = LABEL.match(text)
            if not m:
                break
            previous, index = len(blocks) - 1, start()
            if live:
                blocks[previous].succ.append(index)
            labels[m[1]] = index
            live = True
            text = text[m.end():]
        if not text or text == '}':
            continue
        if not live:
            start()             # unreachable text still gets a block of its own
            live = True
        if extra_uses and address in extra_uses:
            block.add((extra_uses[address] & NOCS, 0, ((E_USE, extra_uses[address] & CS),)))
        if text.startswith('switch (_itail_tgt)'):
            continue
        call = CALL.search(text)
        icall = None if call else ICALL.search(text)
        if call or icall:
            # Text around the call on one line belongs to x87 spills (tools/x87_locals.py): no unit of ours but FPU.
            if call:
                before, after = text[:call.start()], text[call.end():]
                target = call[1]
            else:
                end = match_paren(text, icall.end())
                expr = text[icall.end():end - 1]
                before = text[:icall.start()] + '; (void)(' + expr + ');'
                after = text[end:].lstrip(';')
                slot = SLOT.match(expr.strip())
                target = ('slot', int(slot[1] or slot[2], 16)) if slot else ''
            if CONDITIONAL.match(text) or text.startswith('{'):
                raise ValueError(f'{name}: call inside a construct: {text[:120]}')
            block.add(effect_of(before.strip()))
            block.call = target
            b.calls.add(target)
            previous, index = len(blocks) - 1, start()
            blocks[previous].succ.append(index)
            if after.strip():
                rest = after.strip()
                jump = GOTO.search(rest)
                rest = GOTO.sub('', rest).strip()
                if rest and rest != ';':
                    block.add(effect_of(rest))
                if jump:
                    pending.append((len(blocks) - 1, jump[1]))
                    live = False
            continue
        jumps = GOTO.findall(text)
        tail = 'RECOMP_ITAIL(' in text
        returns = 'return;' in text or tail
        if not jumps and not returns:
            if 'void_lift_trap(' in text:
                live = False
                continue
            if text.startswith('RECOMP_BACKEDGE') or text.startswith('RECOMP_FLAGS_IN'):
                continue
            block.add(effect_of(text))
            continue
        conditional = bool(re.match(r'(?:if|else|case)\b|\{.*\bif \(', text))      # braces: the text of a seam
        plain = GOTO.sub('', text)
        plain = plain.replace('return;', '')
        m = ITAIL_CONST.search(plain)
        plain = re.sub(r'RECOMP_ITAIL\([^;]*\);|RECOMP_\w+\(\);|esp \+= \d+;|^default:|^case 0x[0-9A-F]+u?:', '', plain).strip()
        if plain and plain.strip('{}; '):
            block.add(effect_of(plain))
        if TABLE_JUMP.search(text):
            jumps = ['cases']
        elif text.startswith('case'):
            cases.extend(jumps)
        for target in jumps:
            pending.append((len(blocks) - 1, target))
        if returns:
            block.end = ('tail', 'sub_' + m[1] if m else None) if tail else 'ret'
        if conditional or (text.startswith('default') and jumps):
            previous, index = len(blocks) - 1, start()
            blocks[previous].succ.append(index)
            live = True
        else:
            live = False
    if live and block.end is None and not block.succ and block.call is None:
        block.end = 'ret'       # the closing RECOMP_REGS_OUT() of the body
    for index, target in pending:
        if target == 'cases':
            if not cases:
                raise ValueError(f'{name}: table jump without cases')
            blocks[index].succ.extend(dict.fromkeys(labels[case] for case in cases))
            continue
        if target not in labels:
            raise ValueError(f'{name}: jump to missing label {target}')
        blocks[index].succ.append(labels[target])
    b.blocks = blocks
    b.touched = tokens(COMMENT.sub('', body))
    b.writes = writes_of(body)
    return b


WRITTEN = re.compile(r'\b(eax|ecx|edx|_flag_k|_flag_a|_flag_b|_cf|_fpu_cmp)\b\s*(?:[-+*/&|^]|<<|>>)?=(?!=)|'
                     r'(?:\+\+|--)(eax|ecx|edx)\b|\b(eax|ecx|edx)(?:\+\+|--)|\bSET_(?:LO8|HI8|LO16)\((eax|ecx|edx),|'
                     r'_xmm\[(\w+)\][.\w\[\]]*\s*[-+*/&|^]?=(?!=)|_mm\[(\w+)\]\s*[-+*/&|^]?=(?!=)')


def writes_of(body):
    # Every x87 operation clears C1 of the status word: the compare result passes through it.
    mask = FPU if re.search(r'\bX87_(?:SET|XCH|GPUSH|GPOP)|\bfp_\w+\(|\blift32_\w+\(', body) else 0
    if 'lift32_divide(' in body:
        mask |= DIVIDED
    for m in WRITTEN.finditer(COMMENT.sub('', body)):
        name = m[1] or m[2] or m[3] or m[4]
        if name:
            mask |= UNIT[name]
        elif m[5]:
            mask |= XMM_ALL[int(m[5])] if m[5].isdigit() else XMM_ANY
        else:
            mask |= MM[int(m[6])] if m[6].isdigit() else MM_ANY
    return mask



# --- replacements in android/native ------------------------------------------------
# A native body may look at its caller's ebx, ebp, esi or edi, or change them, where the lifted text it replaces does not: 0040BD34 moves the
# loop of its caller to the end. The summaries come from the lifted text, so what a replacement does beyond it is read from its source.
C_COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"', re.S)
C_FUNCTION = re.compile(r'^(?![\s#}/])[^\n;={}]*?\b(\w+)\s*\([^;{}]*\)\s*\{', re.M)


def register_contract(body):
    """(read, changed, put back) callee-saved registers of one C function, by its text. Copies that only save and restore do not count; a
    register whose first access is a write is the function's own. In doubt a register counts."""
    read = changed = restored = 0
    for r in CS_REGS:
        g = r'\bg_%s\b' % r
        text, copies = body, []
        for copy in re.findall(r'\b(\w+)\s*=\s*g_%s\s*[,;]' % r, body):
            uses = re.sub(r'\b%s\s*=\s*%s|%s\s*=\s*%s\s*;|MEM32\([^;]*\)\s*=\s*%s\s*;' % (copy, g, g, copy, copy), '', body)
            uses = re.sub(r'\buint32_t [^;()]*;', lambda m: re.sub(r',\s*%s(?=\s*[,;])' % copy, '', m[0]), uses)     # its declaration
            copies.append(copy)
            if not re.search(r'\b%s\b' % copy, uses):
                text = re.sub(r'\b%s\s*=\s*%s' % (copy, g), '', text)
        text = re.sub(r'MEM32\([^;]*\)\s*=\s*%s\s*;' % g, '', text)          # an emulated push
        first = re.search(g, text)
        writes = list(re.finditer(g + r'\s*(?:=(?!=)\s*([^;]*)|(?:[-+*/|&^]|<<|>>)=|\+\+|--)|\bSET_\w+\(' + g, text))
        if first and not (writes and writes[0].start() == first.start() and writes[0][1] is not None and not re.search(g, writes[0][1])):
            read |= UNIT[r]
        back = [bool(re.fullmatch(r'%s|MEM32\([^;]*\)' % '|'.join([r'(?!)', *copies]), (m[1] or '').strip())) for m in writes]
        if any(back):
            restored |= UNIT[r]
        if writes and not back[-1]:
            changed |= UNIT[r]
    return read, changed, restored


def native_contracts(root):
    """{lifted name: (read, changed)} over the replacements of config/native_overrides.json, with the helpers of the same file they call."""
    out, sources = {}, defaultdict(list)
    for entry in json.loads((root / 'config/native_overrides.json').read_text(encoding='utf-8'))['overrides']:
        sources[entry['source']].append(entry['symbol'])
    for source, symbols in sources.items():
        text = C_COMMENT.sub(lambda m: '""' if m[0][0] == '"' else ' ', (root / source).read_text(encoding='utf-8', errors='replace'))
        bodies = {}
        for m in C_FUNCTION.finditer(text):
            end = text.find('\n}', m.end())
            line = text.find('\n', m.end())
            if '}' in text[m.end():line] and text[m.start():line].count('{') == text[m.start():line].count('}'):
                end = line
            bodies.setdefault(m[1], text[m.end():end])
        own = {name: register_contract(body) for name, body in bodies.items()}
        for symbol in symbols:
            if symbol not in bodies:
                raise ValueError(f'{source}: no definition of {symbol} found')
            def closure(name, above=()):
                read, changed, restored = own[name]
                for n in set(re.findall(r'\b\w+\b', bodies[name])):
                    # verify_*: runs both forms and compares the globals before and after, whatever they hold
                    if n in bodies and n not in above and n != name and not n.startswith(('sub_', 'verify_')):
                        deeper = closure(n, (*above, name))
                        read, changed = read | deeper[0], changed | deeper[1]
                return read, changed & ~restored
            read, changed = closure(symbol)
            if read or changed:
                out[symbol] = read, changed
    return out


# --- whole-program analysis -------------------------------------------------------
ST_NONE, ST_E, ST_S, ST_X = 0, 1, 2, 3


class Program:
    """Summaries per body. For all units except the callee-saved registers:

      use_in    the body (or a callee) may read the entry value,
      must_def  every path to a return writes the unit,
      may_write some path writes it,
      out       some caller reads the unit after the call and the body may write it.

    A caller that needs a unit after a call the callee may not write keeps its own copy; one the callee may but need
    not write is published before and reloaded after the call.
    """

    def __init__(self, bodies, slots, observed, taken, noreturn_slots, contracts=None):
        # The compare result of the x87 is no register of the calling convention: _clearfp reads and changes it, so unknown code may do both.
        self.unknown = VOLATILE | FPU
        self.noreturn_slots = noreturn_slots
        self.noreturn = set()
        self.bodies = bodies                # name -> Body
        self.modules = {name: b.module for name, b in bodies.items()}
        self.slots = slots                  # IAT slot -> lifted export name
        self.observed = observed            # names with an unknown reader of everything after they return
        self.taken = taken                  # names reachable from an unknown caller
        self.use_in = dict.fromkeys(bodies, 0)
        self.must_def = dict.fromkeys(bodies, NOCS)
        self.may_write = dict.fromkeys(bodies, 0)
        self.out = {}
        self.cs_in = dict.fromkeys(bodies, 0)
        self.cs_out = dict.fromkeys(bodies, 0)
        self.helper = {name: b.helper for name, b in bodies.items() if b.helper}
        self.callers = defaultdict(set)
        self.lost = defaultdict(int)        # units live after an unknown call, for the report
        self.opaque = {name for name, b in bodies.items() if b.opaque}
        self.inner = set()                  # inner_entries()
        for name in self.opaque:
            self.use_in[name] = self.may_write[name] = NOCS
            self.must_def[name] = 0
            self.cs_in[name] = self.cs_out[name] = CS
        for name, (read, changed) in (contracts or {}).items():     # start values: the evaluation only adds to them
            if name in bodies:
                self.cs_in[name] |= read
                self.cs_out[name] |= changed
        behind = {self.target(t) for name in self.opaque for t in bodies[name].calls}
        behind |= {self.tail(block.end[1]) for name in self.opaque for block in bodies[name].blocks if isinstance(block.end, tuple)}
        everything = self.opaque | (behind - {None})
        observed = self.observed = observed | everything
        for name in observed & set(bodies):
            self.must_def[name] = 0             # the host may answer instead and write less
        for name, b in bodies.items():
            # No host code looks at flags, compare result, MMX or XMM state that a body left behind (grep for g_flag_, void_fpu_cmp, g_mm, g_xmm).
            self.out[name] = NOCS if name in everything else self.unknown if name in observed or name in taken else 0
            for target in b.calls:
                target = self.target(target)
                if target:
                    self.callers[target].add(name)
            for block in b.blocks:
                if isinstance(block.end, tuple):
                    target = self.tail(block.end[1])
                    if target:
                        self.callers[target].add(name)

    def target(self, call):
        """The lifted body behind a call, or None."""
        if isinstance(call, tuple):
            call = self.slots.get(call[1])
        return call if call in self.modules else None

    def tail(self, name):
        return name if name in self.modules else None

    TABLES = ('use_in', 'must_def', 'may_write', 'out', 'cs_in', 'cs_out', 'helper', 'modules', 'slots', 'noreturn_slots',
              'noreturn', 'observed', 'opaque', 'unknown', 'inner')

    def tables(self):
        return {name: getattr(self, name) for name in self.TABLES}

    @classmethod
    def of_tables(cls, tables):
        self = cls.__new__(cls)
        self.__dict__.update(tables)
        self.bodies = {}
        return self

    def _fixpoint(self, evaluate):
        work, queued = deque(self.bodies), set(self.bodies)
        rounds = 0
        while work:
            name = work.popleft()
            queued.discard(name)
            rounds += 1
            for other in evaluate(name):
                if other not in queued:
                    queued.add(other)
                    work.append(other)
        return rounds

    def cut(self, b):
        """Cut the fall-through after calls that never come back."""
        before = None           # the import that the block before called, if it leads here only
        for i, block in enumerate(b.blocks):
            slot = self.noreturn_slots.get(block.call[1]) if isinstance(block.call, tuple) else None
            gone = slot in NORETURN_IMPORTS or slot == 'TerminateProcess' and before == 'GetCurrentProcess'
            before = slot if block.succ == [i + 1] else None
            if block.call is not None and (gone or self.target(block.call) in self.noreturn):
                block.succ, block.end = [], None
            elif isinstance(block.end, tuple) and self.tail(block.end[1]) in self.noreturn:
                block.end = None

    def mark_noreturn(self):
        for b in self.bodies.values():
            self.cut(b)

        def evaluate(name):
            if name in self.noreturn:
                return ()
            blocks = self.bodies[name].blocks
            seen, work = {0}, [0]
            while work:
                block = blocks[work.pop()]
                target = self.target(block.call) if block.call is not None else None
                if target in self.noreturn:
                    continue
                if block.end is not None and not (block.end != 'ret' and self.tail(block.end[1]) in self.noreturn):
                    return ()
                for s in block.succ:
                    if s not in seen:
                        seen.add(s)
                        work.append(s)
            self.noreturn.add(name)
            return self.callers[name]
        rounds = self._fixpoint(evaluate)
        for b in self.bodies.values():
            self.cut(b)
            if b.record:
                self.forget_record(b)
        return rounds

    @staticmethod
    def forget_record(b):
        """A stack overrun ends the process; the registers its record saves are an input of nobody's code."""
        ends = {i for i, block in enumerate(b.blocks) if block.end is not None}
        grown = True
        while grown:
            new = {i for i, block in enumerate(b.blocks) if i not in ends and ends.intersection(block.succ)}
            ends |= new
            grown = bool(new)
        for i, block in enumerate(b.blocks):
            if i not in ends:
                block.use = 0
                block.events = [e for e in block.events if e[0] not in (E_USE, E_PUSH)]

    def run_writes(self):
        def evaluate(name):
            if name in self.opaque:
                return ()
            b = self.bodies[name]
            blocks = b.blocks
            may = b.writes & NOCS
            for block in blocks:
                if block.call is not None:
                    target = self.target(block.call)
                    may |= self.may_write[target] if target else VOLATILE | FPU
                if isinstance(block.end, tuple):
                    target = self.tail(block.end[1])
                    may |= self.may_write[target] if target else VOLATILE | FPU
            if may == self.may_write[name]:
                return ()
            self.may_write[name] = may
            return self.callers[name]
        return self._fixpoint(evaluate)

    def call_must(self, call):
        target = self.target(call)
        return self.must_def[target] if target else NOCS & ~FPU     # registers and flags that an unknown callee leaves are nobody's value

    def run_must(self):
        def evaluate(name):
            if name in self.opaque or name in self.observed:
                return ()
            blocks = self.bodies[name].blocks
            n = len(blocks)
            # done[i]: units written on every path from the entry to the start of block i
            done = [None] * n
            done[0] = 0
            work = [0]
            result = NOCS
            ends = {}
            while work:
                i = work.pop()
                block = blocks[i]
                now = done[i] | (block.kill & NOCS)
                if block.call is not None:
                    now |= self.call_must(block.call)
                if block.end is not None:
                    ends[i] = now | (self.call_must(block.end[1]) if block.end != 'ret' else 0)
                for s in block.succ:
                    new = now if done[s] is None else done[s] & now
                    if new != done[s]:
                        done[s] = new
                        work.append(s)
            for value in ends.values():
                result &= value
            if result == self.must_def[name]:
                return ()
            self.must_def[name] = result
            return self.callers[name]
        return self._fixpoint(evaluate)

    def live(self, name, at_return):
        """Live units at the start of every block, with `at_return` live after the body."""
        blocks = self.bodies[name].blocks
        n = len(blocks)
        live = [0] * n
        dirty = True
        while dirty:
            dirty = False
            for i in range(n - 1, -1, -1):
                block = blocks[i]
                value = self.after(blocks, live, i, at_return)
                if block.call is not None:
                    target = self.target(block.call)
                    value = self.use_in[target] | (value & ~self.must_def[target]) if target else value & FPU
                    if not target or isinstance(block.call, tuple):     # the host may answer an import instead
                        value |= self.unknown
                value = block.use | (value & ~block.kill)
                if value != live[i]:
                    live[i] = value
                    dirty = True
        return live

    def after(self, blocks, live, i, at_return):
        """Live units at the end of block i, after its call."""
        block = blocks[i]
        value = 0
        for s in block.succ:
            value |= live[s]
        if block.end is not None:
            if block.end == 'ret':
                value |= at_return
            else:
                target = self.tail(block.end[1])
                value |= (self.use_in[target] | (at_return & ~self.must_def[target])) if target else VOLATILE | FPU
        return value

    def run_uses(self):
        def evaluate(name):
            if name in self.opaque:
                return ()
            value = self.live(name, 0)[0] & NOCS
            if value == self.use_in[name]:
                return ()
            self.use_in[name] = value
            return self.callers[name]
        return self._fixpoint(evaluate)

    def run_out(self):
        def evaluate(name):
            b = self.bodies[name]
            need = self.out[name]
            live = self.live(name, need)
            grown = []
            for i, block in enumerate(b.blocks):
                if block.call is not None:
                    after = self.after(b.blocks, live, i, need)
                    target = self.target(block.call)
                    if target:
                        new = after & self.may_write[target] & ~self.out[target]
                        if new:
                            self.out[target] |= new
                            grown.append(target)
                    elif after & ~(VOLATILE | FPU):
                        self.lost[name] |= after & ~(VOLATILE | FPU)
                if isinstance(block.end, tuple):
                    target = self.tail(block.end[1])
                    if target:
                        new = need & self.may_write[target] & ~self.out[target]
                        if new:
                            self.out[target] |= new
                            grown.append(target)
            return grown
        return self._fixpoint(evaluate)

    def run_units(self):
        rounds = [self.mark_noreturn(), self.run_writes(), self.run_must(), self.run_uses()]
        rounds.append(self.run_out())
        return rounds

    # Callee-saved registers (UT3 tools/call_protocol.py): E holds the entry value, S saved on the stack, X changed.
    def states(self, b):
        blocks = b.blocks
        state = [None] * len(blocks)
        state[0] = (ST_X if b.name in self.inner else ST_E,) * 4
        work = [0]
        while work:
            i = work.pop()
            cur = self.step(blocks[i], state[i])
            for s in blocks[i].succ:
                old = state[s]
                new = cur if old is None else tuple(x if x == y else ST_X for x, y in zip(old, cur))
                if new != old:
                    state[s] = new
                    work.append(s)
        return state

    def step(self, block, state):
        cur = list(state)
        for kind, mask in block.events:
            if kind == E_USE:
                continue
            for k, bit in enumerate(CS_BITS):
                if mask & bit:
                    if kind == E_PUSH:
                        if cur[k] == ST_E:
                            cur[k] = ST_S
                    elif kind == E_POP:
                        cur[k] = ST_E if cur[k] == ST_S else ST_X
                    elif cur[k] == ST_E:
                        cur[k] = ST_X
        if block.call is not None:
            target = self.target(block.call)
            helper = self.helper.get(target)
            if helper:
                for k, bit in enumerate(CS_BITS):
                    if helper == 'epilog':
                        cur[k] = ST_E if cur[k] == ST_S else ST_X
                    elif cur[k] == ST_E and (helper == 'prolog' or bit == UNIT['ebp']):
                        cur[k] = ST_S
                return tuple(cur)
            changed = self.cs_out[target] if target else 0
            for k, bit in enumerate(CS_BITS):
                if changed & bit and cur[k] == ST_E:
                    cur[k] = ST_X
        return tuple(cur)

    def saves(self, name):
        """For every `PUSH32(esp, <callee-saved register>);` in text order: does it only save the entry value?"""
        b = self.bodies[name]
        state = self.states(b)
        out = []
        for i, block in enumerate(b.blocks):
            now = list(state[i]) if state[i] is not None else None
            for kind, mask in block.events:
                if kind == E_USE:
                    continue
                for k, bit in enumerate(CS_BITS):
                    if not mask & bit:
                        continue
                    if kind == E_PUSH:
                        save = now is not None and now[k] == ST_E
                        out.append(save)
                        if save:
                            now[k] = ST_S
                    elif now is not None:
                        if kind == E_POP:
                            now[k] = ST_E if now[k] == ST_S else ST_X
                        elif now[k] == ST_E:
                            now[k] = ST_X
        return out

    def cs_body(self, name):
        if name in self.opaque:
            return CS, CS
        return HELPERS[self.helper[name]][:2] if name in self.helper else self.cs_flow(name)[:2]

    def cs_flow(self, name):
        """(live at entry, changed at exit, registers whose entry value is read again after a pop restored it)."""
        b = self.bodies[name]
        blocks = b.blocks
        state = self.states(b)
        out = self.cs_out[name]
        for i, block in enumerate(blocks):
            if block.end is None or state[i] is None:
                continue
            final = self.step(block, state[i])
            for k, bit in enumerate(CS_BITS):
                if final[k] != ST_E:
                    out |= bit
            if block.end != 'ret':
                target = self.tail(block.end[1])
                if target:
                    out |= self.cs_out[target]
        n = len(blocks)
        live = [0] * n
        reused = 0
        dirty = True
        while dirty:
            dirty = False
            for i in range(n - 1, -1, -1):
                block = blocks[i]
                value = 0
                for s in block.succ:
                    value |= live[s]
                if block.end is not None:
                    value |= out
                    if block.end != 'ret':
                        target = self.tail(block.end[1])
                        if target:
                            value |= self.cs_in[target] | self.cs_out[target]
                if block.call is not None:
                    target = self.target(block.call)
                    if target in self.helper:
                        reads, changes, _ = HELPERS[self.helper[target]]
                        value = (value & ~changes) | reads
                    elif target:
                        value |= self.cs_in[target] | self.cs_out[target]
                if block.events:
                    # Backward over the events; a push that saves the entry value is not a use.
                    cur = state[i]
                    saves = []
                    if cur is not None:
                        now = list(cur)
                        for kind, mask in block.events:
                            save = 0
                            if kind != E_USE:
                                for k, bit in enumerate(CS_BITS):
                                    if mask & bit:
                                        if kind == E_PUSH:
                                            if now[k] == ST_E:
                                                now[k] = ST_S
                                                save = bit
                                        elif kind == E_POP:
                                            save |= bit if now[k] == ST_S else 0
                                            now[k] = ST_E if now[k] == ST_S else ST_X
                                        elif now[k] == ST_E:
                                            now[k] = ST_X
                            saves.append(save)
                    else:
                        saves = [0] * len(block.events)
                    for (kind, mask), save in zip(reversed(block.events), reversed(saves)):
                        if kind == E_USE or (kind == E_PUSH and not save):
                            value |= mask
                        elif kind in (E_WRITE, E_POP):
                            if kind == E_POP:
                                reused |= value & save
                            value &= ~mask
                if value != live[i]:
                    live[i] = value
                    dirty = True
        return live[0] | reused | self.cs_in[name], out, reused

    def run_cs(self):
        work, queued = deque(self.bodies), set(self.bodies)
        rounds = 0
        while work:
            name = work.popleft()
            queued.discard(name)
            rounds += 1
            new_in, new_out = self.cs_body(name)
            if new_in != self.cs_in[name] or new_out != self.cs_out[name]:
                self.cs_in[name], self.cs_out[name] = new_in, new_out
                for caller in self.callers[name] | {name}:
                    if caller not in queued:
                        queued.add(caller)
                        work.append(caller)
        return rounds


# --- inputs ----------------------------------------------------------------------
def modules():
    return linked_modules.linked()                   # in the order of the link


def image_facts(specs):
    """(IAT slot -> lifted export name, dwords found in the images, export and entry VAs, imports that matter to cut(),
    test whether code ends in front of an address)."""
    import pefile
    import numpy
    exports, imports, found, entries, images = {}, [], set(), set(), []
    for spec in specs:
        pe = pefile.PE(str(GENERATED / 'input' / spec['file']), fast_load=True)
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXPORT'],
                                               pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
        base = pe.OPTIONAL_HEADER.ImageBase
        entries.add(base + pe.OPTIONAL_HEADER.AddressOfEntryPoint)
        table = exports[spec['file'].lower()] = {}
        for symbol in getattr(getattr(pe, 'DIRECTORY_ENTRY_EXPORT', None), 'symbols', []) or []:
            if symbol.address and not symbol.forwarder:
                entries.add(base + symbol.address)
                name = 'sub_%08X' % (base + symbol.address)
                if symbol.name:
                    table[symbol.name.decode(errors='replace')] = name
                table['#%d' % symbol.ordinal] = name
        for entry in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', []) or []:
            for imp in entry.imports:
                key = imp.name.decode(errors='replace') if imp.name else '#%d' % imp.ordinal
                imports.append((entry.dll.decode(errors='replace').lower(), imp.address, key))
        data = pe.get_memory_mapped_image()
        images.append((base, data))
        for offset in range(4):
            part = data[offset:offset + ((len(data) - offset) & ~3)]
            values = numpy.unique(numpy.frombuffer(part, dtype='<u4'))
            found.update(int(v) for v in values[(values >= 0x00400000) & (values < 0x40000000)])
        pe.close()
    slots = {address: exports[dll][key] for dll, address, key in imports if key in exports.get(dll, {})}
    noreturn = {address: key for _, address, key in imports if key in NORETURN_IMPORTS or key in ('TerminateProcess', 'GetCurrentProcess')}

    def starts(va):
        """Does the code in front of `va` end there: padding, a return or a jump?"""
        for base, data in images:
            if base + 6 <= va < base + len(data):
                b = data[va - base - 6:va - base]
                return b[5] in (0xCC, 0x90, 0xC3) or b[3] == 0xC2 or b[1] == 0xE9 or b[4] == 0xEB or b[:2] == b'\xFF\x25'
        return False

    return slots, found, entries, noreturn, starts


HOST_NAME = re.compile(r'(?<![0-9A-Za-z])(?:sub_|0x|L_)?([0-9A-Fa-f]{6,8})(?![0-9A-Fa-f])')


def host_names(folders):
    """Every guest address the host sources name."""
    found = set()
    for folder in folders:
        for path in sorted(Path(folder).rglob('*')):
            if path.suffix in ('.c', '.h', '.inc'):
                for m in HOST_NAME.finditer(path.read_text(errors='replace')):
                    found.add(int(m[1], 16))
    return found


STATE = re.compile(r'\bg_(?:eax|ebx|ecx|edx|esi|edi|ebp|esp|flag|cf|cur|mm|xmm|mxcsr|fp|st|fs_base|backedges)\w*|'
                   r'\b(?:eax|ebx|ecx|edx|esi|edi|ebp|esp)\b|\b(?:sub_[0-9A-F]{8}|void_guest|void_fn|recomp_func_t|setjmp|longjmp)\b|'
                   r'\b(?:RECOMP_(?!TRACE)|recomp_|void_(?:call|resolve|yield|dispatch|machine|com_host)|X87_|FS_BASE)\w*')
HOST_DEFINITION = re.compile(r'^(?:[A-Za-z_][\w \t*]*?[ \t*])?(\w+)\([^;{}#]*?\)\s*\{', re.M)
HOST_MACRO = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)((?:[^\n]*\\\r?\n)*[^\n]*)', re.M)


def host_definitions(folders):
    """(name -> [body] of every function and macro in the host sources, names of the macros)."""
    found, macros = defaultdict(list), set()
    for folder in folders:
        for path in sorted(Path(folder).rglob('*')):
            if path.suffix not in ('.c', '.h', '.inc'):
                continue
            text = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:[^"\\\n]|\\.)*"', ' ', path.read_text(errors='replace'), flags=re.S)
            for m in HOST_MACRO.finditer(text):
                found[m[1]].append(m[2])
                macros.add(m[1])
            for m in HOST_DEFINITION.finditer(text):
                depth, at = 1, m.end()
                while depth and at < len(text):
                    depth += {'{': 1, '}': -1}.get(text[at], 0)
                    at += 1
                found[m[1]].append(text[m.end():at])
    return found, macros


def argument_only_seams(seams, host_folders):
    """Addresses whose seams only pass C arguments to host functions that cannot reach the guest state.

    Such text is ordinary code of its body. Anything unknown is refused: the body then keeps the globals."""
    definitions, macros = host_definitions(host_folders)

    def reaches_state(name):
        seen, work = set(), [name]
        while work:
            name = work.pop()
            if name in seen:
                continue
            seen.add(name)
            for body in definitions.get(name, ()):
                if STATE.search(body):
                    return True
                work += [word for word, call in re.findall(r'\b([A-Za-z_]\w*)\b[ \t]*(\(?)', body)
                         if word in definitions and (call or word in macros)]
        return False

    good, refused = {}, set()
    for seam in seams:
        address, before, after = seam[:3]
        added = COMMENT.sub('', after.replace(before, ''))
        lead = after.partition(before)[0]
        names = set(re.findall(r'\b(\w+)\(', re.sub(r'\bextern\b[^;]*;', '', added))) - {'if', 'uint32_t', 'int32_t'}
        names = {name for name in names if not re.fullmatch(r'MEM\w*', name)}
        if (re.search(r'\bg_\w+|\b(?:RECOMP|PUSH|POP|FS_BASE|return|esp =|esp \+=|esp -=)|_flag_|\b_cf\b|xmm|_ST\b|fp_', added)
                or lead.count('{') != lead.count('}') or not names or any(name not in definitions or reaches_state(name) for name in names)):
            refused.add(address)
        else:
            good[address] = names
    return {address for address in good if address not in refused}


def seam_uses(seams, after_only=True):
    """{address: units} read by the text a seam adds."""
    out = defaultdict(int)
    for seam in seams:
        address, before, after = seam[:3]
        out[address] |= tokens(COMMENT.sub('', after.replace(before, '')))
    return out


def inner_entries(program, starts):
    """Bodies that begin inside a function: a constant that looks like a code address, a block that is jumped to. There a push of ebx, esi,
    edi or ebp need not save it, it may as well be an argument, and the pops at the end belong to pushes in front of the entry."""
    bodies = program.bodies
    called = {program.target(t) for b in bodies.values() for t in b.calls}
    jumped = {program.tail(block.end[1]) for b in bodies.values() for block in b.blocks if isinstance(block.end, tuple)}
    found = set()
    for name, b in bodies.items():
        if name in called or b.helper:
            continue
        pushed = popped = 0
        for block in b.blocks:
            for kind, mask in block.events:
                pushed |= mask if kind == E_PUSH else 0
                popped |= mask if kind == E_POP else 0
        if popped & ~pushed or not starts(b.va) or name in jumped and b.va % 16:
            found.add(name)
    return found


def analyse(sources, seams, host_folders, jobs=4, log=print, cache=None):
    """sources: [(module name, path, text or None)]. Returns the Program."""
    start = time.time()
    extra_by_address = seam_uses(seams)
    slots, dwords, entries, noreturn, starts = image_facts(modules())
    tasks = []
    for module, path, text in sources:
        tasks.append((module, str(path), text, str(cache or CACHE)))
    bodies = {}
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        for path, found in pool.map(parse_with_seams, [(t, dict(extra_by_address)) for t in tasks], chunksize=8):
            for b in found:
                if b.name in bodies:
                    raise ValueError('duplicate body ' + b.name)
                bodies[b.name] = b
    log(f'state: parsed {len(bodies)} bodies in {time.time() - start:.1f}s')
    # A constant target in an indirect call (bodies lifted later, "not lifted" at that time) is as known as an import slot.
    by_address = {b.va: name for name, b in bodies.items()}
    slots = dict(slots)
    for b in bodies.values():
        for target in b.calls:
            if isinstance(target, tuple) and target[1] in by_address:
                slots[target[1]] = by_address[target[1]]
    named = host_names(host_folders)
    replaced = json.loads((Path(__file__).resolve().parents[1] / 'config/native_overrides.json').read_text(encoding='utf-8'))['overrides']
    named |= {int(entry['symbol'][4:], 16) for entry in replaced}
    observed = {name for name, b in bodies.items() if b.va in named}
    taken = {name for name, b in bodies.items() if b.va in dwords or b.va in entries or b.va in named}
    for b in bodies.values():
        b.taken = ()
    contracts = native_contracts(Path(__file__).resolve().parents[1])
    for name, (read, changed) in sorted(contracts.items()):
        log(f'state: the replacement of {name} reads {describe(read) or "-"} and changes {describe(changed) or "-"} of its caller')
    program = Program(bodies, slots, observed, taken, noreturn, contracts)
    program.inner = inner_entries(program, starts)
    log(f'state: {len(program.inner)} bodies begin inside a function')
    r1 = program.run_units()
    log(f'state: units {r1} evaluations ({time.time() - start:.1f}s)')
    r2 = program.run_cs()
    log(f'state: callee-saved {r2} evaluations ({time.time() - start:.1f}s)')
    return program


PARSE_VERSION = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()[:16]
CACHE = ROOT / 'build/state/parse'


def parse_with_seams(args):
    (module, path, text, cache), extra = args
    if text is None:
        text = Path(path).read_text(errors='surrogateescape')
    here = {a: u for a, u in extra.items() if '/* 0x%08X:' % a in text}
    key = hashlib.sha256((PARSE_VERSION + module + repr(sorted(here.items()))).encode()
                         + text.encode(errors='surrogateescape')).hexdigest()
    stored = Path(cache) / (key[:32] + '.pickle')
    if stored.is_file():
        return path, pickle.loads(stored.read_bytes())
    extra = here
    out = []
    for m in BODY_START.finditer(text):
        end = BODY_END.search(text, m.end())
        body = text[m.end():end.end()]
        out.append(parse_body(m[1], int(m[2], 16), module, body, extra))
    stored.parent.mkdir(parents=True, exist_ok=True)
    partial = stored.with_suffix('.%d' % os.getpid())
    partial.write_bytes(pickle.dumps(out, protocol=4))
    os.replace(partial, stored)
    return path, out


def default_sources(x87_folder=None):
    out = []
    for spec in modules():
        if spec['name'] in SEPARATE:
            continue
        folder = GENERATED / spec['name']
        for source in json.loads((folder / 'report.json').read_text())['sources']:
            path = folder / source
            copy = Path(x87_folder) / spec['name'] / source if x87_folder else None
            out.append((spec['name'], copy if copy and copy.is_file() else path, None))
    return out


def describe(mask):
    names = [name for name, bit in UNIT.items() if mask & bit]
    names += ['mm%d' % i for i in range(8) if mask & MM[i]]
    names += ['xmm%d.%s' % (i, ''.join(l for l, bit in zip('abc', XMM[i]) if mask & bit)) for i in range(8) if mask & XMM_ALL[i]]
    return ' '.join(names)


def report(program, log=print):
    p = program
    n = len(p.bodies)
    log(f'bodies {n}, excluded {sum(b.excluded for b in p.bodies.values())}, observed {len(p.observed)}, taken {len(p.taken)}')
    for title, table in (('live in', p.use_in), ('read after return', p.out), ('callee-saved in', p.cs_in), ('callee-saved out', p.cs_out)):
        c = Counter()
        for name, mask in table.items():
            if name in p.observed and title == 'read after return':
                continue
            for key, bits in (('eax', 1), ('ecx', 2), ('edx', 4), ('ebx', 8), ('ebp', 16), ('esi', 32), ('edi', 64),
                              ('flags', FLAGS), ('fpu_cmp', FPU), ('mm', MM_ANY), ('xmm', XMM_ANY)):
                if mask & bits:
                    c[key] += 1
        log(f'  {title}: ' + ', '.join(f'{k} {v}' for k, v in c.items()))
    lost = Counter()
    for name, mask in p.lost.items():
        for key, bits in (('flags', FLAGS), ('fpu_cmp', FPU), ('mm', MM_ANY), ('xmm', XMM_ANY)):
            if mask & bits:
                lost[key] += 1
    log(f'  noreturn {len(p.noreturn)}, frame helpers {sorted(p.helper.items())}')
    log(f'  bodies with units live after an unknown call: {dict(lost)}')
    odd = [name for name in p.taken if (p.use_in[name] & ~VOLATILE) or p.cs_in[name]]
    log(f'  address-taken bodies that read more than the ABI on entry: {len(odd)}')
    return odd


def main():
    global ROOT, GENERATED, CACHE
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--x87-folder')
    parser.add_argument('--generated', type=Path)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--save', type=Path)
    args = parser.parse_args()
    if args.generated:
        ROOT, GENERATED = args.generated.parent, args.generated
    program = analyse(default_sources(args.x87_folder), [], [ROOT / 'android/host', ROOT / 'android/render10', ROOT / 'android/native'], args.jobs,
                      cache=(args.save.parent / 'parse') if args.save else None)
    odd = report(program)
    for name in odd[:10]:
        print('   ', name, 'in:', describe(program.use_in[name] | program.cs_in[name]))
    if args.save:
        args.save.parent.mkdir(parents=True, exist_ok=True)
        args.save.write_bytes(pickle.dumps(dict(use_in=program.use_in, must_def=program.must_def, may_write=program.may_write,
                                                out=program.out, cs_in=program.cs_in, cs_out=program.cs_out,
                                                lost=dict(program.lost), observed=program.observed, taken=program.taken), protocol=4))


if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import state_locals
    state_locals.main()       # under its module name, so that the pool's pickles name it
