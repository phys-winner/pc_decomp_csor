"""Second half of tools/state_locals.py: rewrite the lifted bodies with the summaries of the analysis.

See state_locals.py for the model and android/runtime/guest_mode_locals.h for the macros the rewritten bodies use.
"""
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
import hashlib
from pathlib import Path
import pickle
import re

import call_facts
import guest_address
import state_locals as S

GPR_BITS = [(r, S.UNIT[r]) for r in S.GPR]
FLAG_BITS = [('_flag_k', 'g_flag_k', S.UNIT['_flag_k']), ('_flag_a', 'g_flag_a', S.UNIT['_flag_a']),
             ('_flag_b', 'g_flag_b', S.UNIT['_flag_b']), ('_cf', 'g_flag_cf', S.UNIT['_cf'])]
LIMIT = 0x10000         # largest displacement added on the host side (the guard beside the guest window)

ACCESS = re.compile(r'\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|xmm_ld|xmm_st|ADDR)\(')
RAW = {'MEM8': 'RC_M8', 'MEM16': 'RC_M16', 'MEM32': 'RC_M32', 'MEM64': 'RC_M64', 'MEMF': 'RC_MF', 'MEMD': 'RC_MD'}
DISPLACEMENT = re.compile(r'^(.*\S) \+ (\(-?(?:0x[0-9A-F]+|\d+)u?\)|(?:0x[0-9A-F]+|\d+)u?)$', re.S)
CONSTANT = re.compile(r'^\(?-?(?:0x[0-9A-F]+|\d+)u?\)?$')
FRAME_WRITE = re.compile(r'\bebp\b\s*(?:[-+*/&|^]|<<|>>)?=(?!=)|(?:\+\+|--)ebp\b|\bebp(?:\+\+|--)|\bSET_\w+\(ebp\b')
STACK_WRITE = re.compile(r'\besp\b\s*(?:[-+*/&|^]|<<|>>)?=(?!=)|(?:\+\+|--)esp\b|\besp(?:\+\+|--)|\bSET_\w+\(esp\b')
UNSUPPORTED = re.compile(r'\bPOP32\(|\bPUSH16\(|\bPOP16|\bPUSHAD|\bPOPAD|&(?:esp|ebp|_mm|_flag|_cf|_fpu_cmp)\b|_xmm\[_|_mm\[_')
RETURN = re.compile(r'RECOMP_FLAGS_OUT\(\); esp \+= (\d+); \{ RECOMP_REGS_OUT\(\); return; \}')
HEADER = re.compile(r'RECOMP_REGS_LOCALS')
ENTER = re.compile(r'RECOMP_ENTER\(0x([0-9A-F]{8})u\);')


CS_PUSH = re.compile(r'\bPUSH32\(esp, (ebx|ebp|esi|edi)\);')


class Keep(Exception):
    """This body keeps the globals."""


def number(text):
    text = text.strip('()').rstrip('u')
    return int(text, 0)


class BodyRewriter:
    def __init__(self, program, name, body):
        self.p, self.name, self.va = program, name, int(name[4:], 16)
        self.b = program.bodies[name]
        code = S.COMMENT.sub('', body)
        if UNSUPPORTED.search(code):
            raise Keep('form')
        self.touched = S.tokens(code)
        frame = [m.group(0) for m in FRAME_WRITE.finditer(code)]
        self.frame = 'ebp = esp;' in code and all(w == 'ebp =' for w in frame)
        if any(w not in ('esp =', 'esp +=', 'esp -=') for w in (m.group(0) for m in STACK_WRITE.finditer(code))):
            raise Keep('stack pointer form')
        self.x87 = bool(re.search(r'\bX87_', code))
        self.window = bool(S.WINDOW.search(re.sub(r'\bX87_G(?:PUSH|POP)\(|\blift32_(?:imul|divide|shadow_sign)\(|'
                                                   r'\bfp_(?:to_int|round_cw|st80|ld80)\(', '', code)))
        self.local_fpu = not self.window and (self.x87 or bool(self.touched & S.FPU))
        self.fs = 'FS_BASE' in code
        self.xmm = [i for i in range(8) if self.touched & S.XMM_ALL[i]]
        self.mm = [i for i in range(8) if self.touched & S.MM[i]]
        self.local = self.touched & (S.ALL & ~S.FPU) | (S.FPU if self.local_fpu else 0) | S.FLAGS
        self.out = program.out[name]
        self.must = program.must_def[name]
        self.plan()

    # --- masks -------------------------------------------------------------
    def plan(self):
        """What every call publishes and reloads, in text order, and what the exits publish."""
        p, name = self.p, self.name
        blocks = self.b.blocks
        live = p.live(name, self.out)
        self.call_plan = []
        dirty = 0
        for i, block in enumerate(blocks):
            if block.call is None:
                continue
            after = p.after(blocks, live, i, self.out)
            target = p.target(block.call)
            pre = post = 0
            if target:
                helper = p.helper.get(target)
                cs_in, cs_out = S.HELPERS[helper][:2] if helper else (p.cs_in[target], p.cs_out[target])
                may, must = p.may_write[target], p.must_def[target]
                pre = p.use_in[target] | (after & may & ~must) | cs_in | cs_out
                post = (after & may) | cs_out
            if not target or isinstance(block.call, tuple):
                pre |= S.VOLATILE | S.FPU       # msvcrt's _clearfp and _statusfp read the compare result
                post |= after & (S.VOLATILE | S.FPU)
            if target and (isinstance(block.call, tuple) or target in p.observed):
                pre |= after & may      # host code may answer instead and write less
            dirty |= (pre | post) & S.CS
            self.call_plan.append((block.call, pre, post, target in p.observed))
        self.exit_cs = (p.cs_out[name] | dirty) & S.CS
        if self.b.helper:
            self.exit_cs = S.HELPERS[self.b.helper][1]
        slot_tails = [b.end[1] for b in blocks if isinstance(b.end, tuple) and isinstance(b.end[1], tuple)]
        self.unknown_tail = S.VOLATILE | S.FPU | self.out | self.exit_cs
        for slot in slot_tails:
            target = p.tail(slot)
            if target:
                self.unknown_tail |= p.use_in[target] | p.cs_in[target] | p.cs_out[target]
        self.at_exit = (self.out & (self.b.writes | S.FLAGS)) | self.exit_cs
        self.entry = p.use_in[name] | (self.out & ~self.must)

    def tail_mask(self, target):
        p = self.p
        return p.use_in[target] | self.out | p.cs_in[target] | p.cs_out[target] | self.exit_cs

    def publish(self, mask):
        mask &= self.local
        out = ['g_%s = %s;' % (r, self.reg(r)) for r, bit in GPR_BITS if mask & bit]
        out += ['%s = %s;' % (g, l) for l, g, bit in FLAG_BITS if mask & bit]
        if mask & S.FPU:
            out.append('void_fpu_cmp = l_fpu;')
        out += ['g_mm[%d] = l_m%d;' % (i, i) for i in self.mm if mask & S.MM[i]]
        out += ['g_xmm[%d] = l_x%d;' % (i, i) for i in self.xmm if mask & S.XMM_ALL[i]]
        return ' '.join(out)

    def reload(self, mask):
        mask &= self.local
        out = []
        for r, bit in GPR_BITS:
            if mask & bit:
                out.append('RC_BP_SET(g_ebp);' if r == 'ebp' and self.frame else 'l_%s = g_%s;' % (r, r))
        out += ['%s = %s;' % (l, g) for l, g, bit in FLAG_BITS if mask & bit]
        if mask & S.FPU:
            out.append('l_fpu = void_fpu_cmp;')
        out += ['l_m%d = g_mm[%d];' % (i, i) for i in self.mm if mask & S.MM[i]]
        out += ['l_x%d = g_xmm[%d];' % (i, i) for i in self.xmm if mask & S.XMM_ALL[i]]
        return ' '.join(out)

    def reg(self, r):
        return 'RC_EBP' if r == 'ebp' and self.frame else r

    # --- text ---------------------------------------------------------------
    def address(self, arg):
        """(pointer, displacement) of a guest address expression, or None for the generic 32-bit form."""
        base, total = arg.strip(), 0
        while True:
            m = DISPLACEMENT.match(base)
            if not m or m[1].count('(') != m[1].count(')'):
                break
            base, total = m[1], total + number(m[2])
        if CONSTANT.match(base) or abs(total) >= LIMIT:
            return None
        if re.search(r'[|&^?<>=]', base):
            if total:
                return None
        if base == 'esp':
            return 'l_sp', total
        if base == 'RC_EBP':
            return 'l_bp', total
        if base == 'FS_BASE':
            return 'l_fsp', total
        return ('RC_PTR(%s)' if total else 'RC_PTR0(%s)') % base, total

    def fold(self, code):
        out, pos = [], 0
        while True:
            m = ACCESS.search(code, pos)
            if not m:
                break
            end = S.match_paren(code, m.end())
            inner = code[m.end():end - 1]
            kind = m[1]
            value = None
            if kind == 'xmm_st':
                depth = 0
                for i, c in enumerate(inner):
                    depth += (c == '(') - (c == ')')
                    if c == ',' and not depth:
                        inner, value = inner[:i], self.fold(inner[i + 1:].strip())
                        break
            inner = self.fold(inner)
            at = self.address(inner) if kind != 'ADDR' else None
            out.append(code[pos:m.start()])
            if kind == 'xmm_ld':
                out.append('rc_xmm_ld(%s + (%d))' % at if at else 'rc_xmm_ld(RC_PTR(%s))' % inner)
            elif kind == 'xmm_st':
                out.append('rc_xmm_st(%s + (%d), %s)' % (*at, value) if at else 'rc_xmm_st(RC_PTR(%s), %s)' % (inner, value))
            elif at:
                out.append('%s(%s, %d)' % (RAW[kind], *at))
            else:
                out.append('%s(%s)' % (kind, inner))
            pos = end
        out.append(code[pos:])
        return ''.join(out)

    def registers(self, code):
        if self.frame:
            code = re.sub(r'\bebp = esp;', 'l_bp = l_sp;', code)
            code = re.sub(r'\bebp = esp \+ (\([-0-9A-Fxu]+\)|[0-9A-Fxu]+);', r'l_bp = l_sp + \1;', code)
            code = re.sub(r'\bebp = ([^;]*);', r'RC_BP_SET(\1);', code)
            code = re.sub(r'\besp = ebp;', 'l_sp = l_bp;', code)
            code = re.sub(r'\besp = ebp \+ (\([-0-9A-Fxu]+\)|[0-9A-Fxu]+);', r'l_sp = l_bp + \1;', code)
            code = re.sub(r'\bebp\b', 'RC_EBP', code)
        if 'esp' in code:
            code = code.replace('POP32_VAL(esp)', 'RC_POP32()').replace('PUSH32(esp, ', 'RC_PUSH32(')
            code = re.sub(r'\besp = esp;', '(void)0;', code)
            code = re.sub(r'\besp (?:= esp \+|\+=) (\(-[0-9A-Fxu]+\)|0x[0-9A-F]+u?|\d+u?);', self.stack_add, code)
            code = re.sub(r'\besp (?:= esp -|-=) (0x[0-9A-F]+u?|\d+u?);', lambda m: self.stack_add(m, -1), code)
            code = re.sub(r'\besp = ([^;]*);', r'RC_SP_SET(\1);', code)
            if re.search(r'\besp\b\s*[-+]?=(?!=)', code):
                raise Keep('stack pointer form')
        if self.xmm:
            code = re.sub(r'\b_xmm\[(\d)\]', r'l_x\1', code)
        if self.mm:
            code = re.sub(r'\b_mm\[(\d)\]', r'l_m\1', code)
        if self.local_fpu:
            code = re.sub(r'\b_fpu_cmp\b', 'l_fpu', code)
        return code.replace('RECOMP_BACKEDGE_QUIET();', 'RC_BACKEDGE_QUIET();')

    def stack_add(self, m, sign=1):
        value = sign * number(m[1])
        if abs(value) >= 1 << 24:
            return m.group(0) if sign > 0 and 'esp =' in m.group(0) else 'RC_SP_SET(esp + 0x%Xu);' % (value & 0xFFFFFFFF)
        return 'l_sp += %d;' % value

    def declarations(self):
        lines = ['    enum { RC_SELF = 0x%08X };' % self.va, '    uint8_t *l_sp = RC_PTR(g_esp);']
        for r, bit in GPR_BITS:
            if not (self.touched | self.local) & bit:
                continue
            if r == 'ebp' and self.frame:
                lines.append('    uint8_t *l_bp = RC_PTR(g_ebp);')
            else:
                lines.append('    uint32_t l_%s = %s;' % (r, 'g_' + r if bit & S.CS or self.entry & bit else '0'))
        if self.local_fpu:
            lines.append('    int l_fpu = %s;' % ('void_fpu_cmp' if self.entry & S.FPU else '0'))
        for i in self.mm:
            lines.append('    uint64_t l_m%d = %s;' % (i, 'g_mm[%d]' % i if self.entry & S.MM[i] else '0'))
        for i in self.xmm:
            lines.append('    xmm_t l_x%d = %s;' % (i, 'g_xmm[%d]' % i if self.entry & S.XMM_ALL[i] else '{0}'))
        if self.fs:
            lines.append('    uint8_t *const l_fsp = RC_PTR(g_fs_base);')
        return '\n'.join(lines)

    def exit_text(self):
        return ('g_esp = esp; ' + self.publish(self.at_exit)).strip()

    def tail_text(self, target, constant):
        """A tail jump: to a body the text may name, or to `constant` (a C expression) through the dispatcher."""
        p = self.p
        if target and int(target[4:], 16) in p.near:
            return 'RC_TAIL(%s, %s%s); { return; }' % (target, 'g_cur_func = RC_SELF; ' if target in p.observed else '',
                                                       self.publish(self.tail_mask(target)))
        mask = self.unknown_tail | (self.tail_mask(target) if target in p.modules else 0)
        return 'RC_ITAIL(%s, 0x%08Xu, %s); { return; }' % (constant, self.va, self.publish(mask))

    def drop_saves(self, code):
        """A push that only saves a register nobody here reads and that never leaves this frame moves the stack only."""
        def one(m):
            if self.push_index is None:
                return m.group(0)
            save = self.saves[self.push_index]
            self.push_index += 1
            return 'RC_DROP32();' if save and not S.UNIT[m[1]] & self.must_save else m.group(0)
        return CS_PUSH.sub(one, code)

    def rewrite(self, body):
        body = guest_address.loops(body.encode('utf-8', 'surrogateescape')).decode('utf-8', 'surrogateescape')     # the hand-over of a loop without calls
        self.saves = self.p.saves(self.name)
        if self.b.helper:       # the pushes of a prolog helper are popped by the epilog helper, another body
            self.must_save = S.CS
        else:
            frame = S.UNIT['ebp'] if self.frame and re.search(r'\bMEM\w+\(ebp\)', body) else 0
            self.must_save = frame | self.p.cs_in[self.name] | self.exit_cs | self.p.cs_flow(self.name)[2]
        self.push_index = 0 if len(CS_PUSH.findall(S.COMMENT.sub('', body))) == len(self.saves) else None
        cr = '\r' if '\r\n' in body else ''
        lines = [line.rstrip('\r') for line in body.split('\n')]
        out, call_index, flags_after = [], 0, 0
        for line in lines:
            at = S.ADDRESS.search(line)
            code = S.COMMENT.sub('', line).rstrip()
            note = ' /* 0x%s */' % at[1] if at else ''
            code = self.drop_saves(code)
            if not code.strip():
                if line.strip() and not at:
                    continue
                if not line.strip():
                    out.append(line)
                continue
            if HEADER.search(code):
                out.append(self.declarations())
                continue
            m = ENTER.search(code)
            if m:
                flags = ' '.join('%s = %s;' % (l, g) for l, g, bit in FLAG_BITS if self.entry & bit)
                out.append('    ' + (flags or '(void)0;'))
                continue
            if 'RECOMP_FLAGS_IN();' in code:
                code = code.replace('RECOMP_FLAGS_IN();', self.reload(flags_after) or '')
                flags_after = 0
                if not code.strip():
                    continue
            call = S.CALL.search(code)
            icall = None if call else S.ICALL.search(code)
            if call or icall:
                target, pre, post, host = self.call_plan[call_index]
                pre_text, post_text = self.publish(pre), self.reload(post & ~S.FLAGS)
                call_index += 1
                flags_after = post & S.FLAGS
                if call:
                    if target != call[1]:
                        raise ValueError(f'{self.name}: call plan out of step at {line}')
                    before, after = code[:call.start()], code[call.end():]
                    text = 'RC_%sCALL(%s, %s, %s);' % ('H' if host else '', call[1], pre_text, post_text)
                else:
                    end = S.match_paren(code, icall.end())
                    before, after = code[:icall.start()], code[end:]
                    if not after.startswith(';'):
                        raise Keep('indirect call form')
                    expr = self.registers(self.fold_args(code[icall.end():end - 1]))
                    text = 'RC_%sCALL(%s, %s, %s);' % ('I', '%s, 0x%08Xu' % (expr, self.va), pre_text, post_text)
                    after = after[1:]
                out.append(self.statement(before) + text + self.statement(after) + note)
                continue
            m = RETURN.search(code)
            if m:
                text = 'l_sp += %s; { %s return; }' % (m[1], self.exit_text())
                out.append(self.statement(code[:m.start()]) + text + self.statement(code[m.end():]) + note)
                continue
            m = S.ITAIL_CONST.search(code)
            if m:
                target = 'sub_' + m[1]
                if '{ RECOMP_REGS_OUT(); return; }' not in code:
                    raise Keep('tail form')
                text = self.tail_text(target, '0x%su' % m[1])
                out.append(code[:m.start()] + text)
                continue
            if 'RECOMP_ITAIL(_itail_tgt);' in code:
                if '{ RECOMP_REGS_OUT(); return; }' not in code:
                    raise Keep('tail form')
                out.append('      default: ' + self.tail_text(None, '_itail_tgt'))
                continue
            if 'RECOMP_ITAIL' in code:
                raise Keep('tail form')
            if 'RECOMP_REGS_OUT();' in code:
                out.append(code.replace('RECOMP_REGS_OUT();', self.exit_text()))
                continue
            out.append(self.statement(code) + note)
        if call_index != len(self.call_plan):
            raise ValueError(f'{self.name}: {call_index} calls in the text, {len(self.call_plan)} in the plan')
        text = '\n'.join(out)
        return text.replace('\n', cr + '\n') if cr else text

    def fold_args(self, code):
        code = code.replace('*(float*)&MEM32(', 'MEMF(').replace('*(float*)ADDR(', 'MEMF(').replace('*(double*)ADDR(', 'MEMD(')
        if self.frame:
            code = re.sub(r'\bebp\b(?!\s*=[^=])', 'RC_EBP', code)
        return self.fold(code)

    def statement(self, code):
        return self.registers(self.fold_args(code)) if code.strip() else code


MODE_GLOBALS = '#include "guest_mode_globals.h"\n'
MODE_LOCALS = '#include "guest_mode_locals.h"\n'


def bodies_of(text):
    """[(name, start, body start, end)] of every lifted body in one source."""
    out = []
    for m in S.BODY_START.finditer(text):
        out.append((m[1], m.start(), m.end(), S.BODY_END.search(text, m.end()).end()))
    return out


def rewrite_source(text, program, stats, facts, original=None):
    """One source (after the seams): every body rewritten or enclosed in the globals mode.

    original: the text before the seams. A body a seam changed keeps the globals: the seam's host code reads them."""
    program.near = facts['bodies'] if facts else ()      # constant jumps to these need no dispatcher (guest_address.fold has the same rule)
    before = {name: original[a:b] for name, _, a, b in bodies_of(original)} if original is not None else None
    parts, pos = [], 0
    first = None
    for name, start, a, end in bodies_of(text):
        first = start if first is None else first
        body, new = text[a:end], None
        if facts and int(name[4:], 16) in facts['jumps']:
            stats['kept: one jump'] += 1                    # it has no state to keep: the short form passes everything on as it is
        elif program.bodies[name].excluded:
            stats['kept: excluded'] += 1
        elif before is not None and before[name] != body:
            stats['kept: seam'] += 1
        else:
            try:
                new = BodyRewriter(program, name, body).rewrite(body)
                stats['rewritten'] += 1
            except Keep as reason:
                stats['kept: ' + str(reason)] += 1
        parts.append(text[pos:start])
        head, old = text[start:a], text[start:end]
        if new is None:
            old = guest_address.fold(old.encode('utf-8', 'surrogateescape'), facts).decode('utf-8', 'surrogateescape')
        parts.append(MODE_GLOBALS + old + MODE_LOCALS if new is None else head + new)
        pos = end
    result = ''.join(parts) + text[pos:]
    # A call behind a jump or a direct tail call may name a body that was lifted later than this source's header.
    names = sorted(set(BODY_NAME.findall(S.COMMENT.sub('', result))))
    if names:
        result = result[:first] + ''.join('void %s(void);\n' % name for name in names) + result[first:]
    return result


BODY_NAME = re.compile(r'\bsub_[0-9A-F]{8}\b')

_tables = {}


def rewrite_file(args):
    """Worker: (module, analysed path, final path, target, table pickle, parse cache, seam uses)."""
    module, analysed, final, target, tables, cache, extra = args
    if tables not in _tables:
        _tables.clear()
        _tables[tables] = pickle.loads(Path(tables).read_bytes())
    program = S.Program.of_tables(_tables[tables])
    _, bodies = S.parse_with_seams(((module, analysed, None, cache), extra))
    for b in bodies:
        program.cut(b)
        program.bodies[b.name] = b
    text = Path(final).read_text(errors='surrogateescape')
    original = None if final == analysed else Path(analysed).read_text(errors='surrogateescape')
    stats = Counter()
    new = rewrite_source(text, program, stats, call_facts.load().get(module), original)
    new = new.encode(errors='surrogateescape')
    target = Path(target)
    if not target.is_file() or target.read_bytes() != new:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(new)
    return stats


def rewrite_sources(sources, seams, host_folders, folder, work, generated, jobs, log=print):
    """sources: [(module, original path, path before the seams, path after them)]. Returns ({original: copy}, receipt)."""
    S.GENERATED = generated
    S.ROOT = generated.parent
    work.mkdir(parents=True, exist_ok=True)
    # image_facts, host_names and native_contracts read these
    natives = b''.join(path.read_bytes() for path in [S.ROOT / 'config/native_overrides.json', *sorted((S.ROOT / 'android/native').glob('*.c'))])
    digest = hashlib.sha256(natives + (S.PARSE_VERSION + repr(sorted(S.host_names(host_folders))) + repr(S.seam_uses(seams))).encode())
    for module, _, analysed, _ in sources:
        digest.update(module.encode() + hashlib.sha256(Path(analysed).read_bytes()).digest())
    key = digest.hexdigest()
    tables, cache = work / ('tables-%s.pickle' % key[:32]), work / 'parse'
    if not tables.is_file():
        program = S.analyse([(module, analysed, None) for module, _, analysed, _ in sources], seams, host_folders, jobs,
                            log=log, cache=cache)
        S.report(program, log)
        for old in work.glob('tables-*.pickle'):
            old.unlink()
        partial = tables.with_suffix('.partial')
        partial.write_bytes(pickle.dumps(program.tables(), protocol=4))
        partial.replace(tables)
    extra = dict(S.seam_uses(seams))
    mapping, tasks = {}, []
    for module, source, analysed, final in sources:
        mapping[source] = folder / Path(source).relative_to(generated)
        tasks.append((module, str(analysed), str(final), str(mapping[source]), str(tables), str(cache), extra))
    stats = Counter()
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        for one in pool.map(rewrite_file, tasks, chunksize=4):
            stats += one
    return mapping, {'analysis': key, 'tables': tables.as_posix(), 'bodies': dict(sorted(stats.items())),
                     'tool_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest()}


JUMP_CALL = re.compile(rb'\bRECOMP_CALL\(sub_([0-9A-F]{8})\)')
JUMP_TAIL = re.compile(rb'\bRECOMP_ITAIL\(0x([0-9A-F]{8})u\)')


def straight(text, facts):
    """Calls to a body that is one jump go to its target, as guest_address.shorten_calls does it."""
    if not facts:
        return text
    jumps = facts['jumps']

    def call(m):
        target = jumps.get(int(m[1], 16))
        return m[0] if target is None else b'RECOMP_CALL(sub_%08X)' % target

    def tail(m):
        target = jumps.get(int(m[1], 16))
        return m[0] if target is None or target not in facts['bodies'] else b'RECOMP_ITAIL(0x%08Xu)' % target
    return JUMP_TAIL.sub(tail, JUMP_CALL.sub(call, text))
