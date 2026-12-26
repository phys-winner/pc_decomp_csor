"""Compare original and transformed lifted x87 bodies on the PC (no adb).

Uses the shipped scalar runtime and CRT, via the same platform-guard adapter
as run_host_runtime_test.py. The real game bodies use the analysis plan;
synthetic emitter-shaped bodies cover call boundaries, integer shadows and
CW-sensitive operations that are inconvenient to invoke in isolation.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import x87_locals as x87

GAME = {
    'sub_00418D40': 'functions_0044.c',  # float result in ST0
    'sub_00547F40': 'functions_0052.c',  # vector addition/stores
    'sub_0054D6A0': 'functions_0053.c',  # multiply/add, nested pushes and FXCH
    'sub_00562920': 'functions_0054.c',  # stack temporaries, multiply and FXCH
}

# Actual instruction sequences from each hot rejected body. Keep the original
# source text, including multi-line FCOMP pops and integer-shadow assignments.
HOT_REGIONS = [
    ('sub_005B6C20', 'functions_0062.c', 0x005B6E13, 0x005B6E20),
    ('sub_005C9370', 'functions_0063.c', 0x005CB489, 0x005CB4B4),
    ('sub_005ED520', 'functions_0065.c', 0x005ED56B, 0x005ED625),
    ('sub_005F1080', 'functions_0065.c', 0x005F16D9, 0x005F17C4),
    ('sub_004013C5', 'functions_0001.c', 0x004C90D1, 0x004C9185),
    ('sub_00401B2C', 'functions_0002.c', 0x0041C645, 0x0041C697),
    ('sub_00405628', 'functions_0017.c', 0x0049B179, 0x0049B1A7),
    ('sub_00508B13', 'functions_0045.c', 0x00508543, 0x005086E5),
    ('sub_005E52F0', 'functions_0065.c', 0x005E542C, 0x005E54CD),
    ('sub_0060E04D', 'functions_0068.c', 0x0060E0BE, 0x0060E0CB),
]


def synthetic(name, ops, c=0, p=0, calls=None):
    address = int(name[4:], 16)
    depth, depths, deltas = 0, {}, {}
    lines = [b'\n    uint32_t _cf=0, _flag_k=FK_NONE, _flag_a=0, _flag_b=0;',
             b'    RECOMP_REGS_LOCALS', b'    RECOMP_ENTER(0x%08Xu);' % address]
    call_map = {}
    for i, (code, mnemonic, delta) in enumerate(ops):
        at = address + i
        depths[f'{at:08X}'] = depth
        if calls and i in calls:
            call_map[f'{at:08X}'] = calls[i]
        else:
            deltas[f'{at:08X}'] = delta
        lines.append(b'    ' + code.encode() + b' /* 0x%08X: ' % at + mnemonic.encode() + b' */')
        depth += delta
    at = address + len(ops)
    depths[f'{at:08X}'] = depth
    lines.append(b'    RECOMP_FLAGS_OUT(); esp += 4; return; /* 0x%08X: ret  */\n}\n' % at)
    return b'\n'.join(lines), dict(c=c, p=p, depth=depths, delta=deltas, calls=call_map)


def status_fixtures():
    """Emitter-shaped compare/status chains, including demanded/full AX.

    The seed in MM0 selects +/-0, equality, both orderings, infinities and
    unordered NaN. Sticky bits and exception masks vary independently of the
    harness CW sweep. Reset lazy flags after observation so comparisons check
    architectural flags rather than an equivalent lazy operand encoding.
    """
    cases = {}
    comparisons = [('fcom', 0, 'st'), ('fcomp', 1, 'st'), ('fcompp', 2, 'st'),
                   ('fucom', 0, 'st'), ('fucomp', 1, 'st'), ('fucompp', 2, 'st'),
                   ('ftst', 0, 'zero'), ('ficom', 0, 'i32'), ('ficomp', 1, 'i32'),
                   ('fcom', 0, 'f32'), ('fcom', 0, 'f64'),
                   ('fcomp', 1, 'f32'), ('fcomp', 1, 'f64'),
                   ('ficom', 0, 'i16'), ('ficomp', 1, 'i16')]
    consumers = [('test', mask) for mask in (0x41, 0x05, 0x45, 0x01, 0x40, 0x44, 0x02)]
    consumers += [('sahf', cc) for cc in ('A', 'AE', 'B', 'BE', 'E', 'NE', 'P', 'NP')]
    consumers += [('full', 0), ('full-test', 0x41)]
    for mnemonic, pops, source_kind in comparisons:
        for kind, arg in consumers:
            address = 0x00F10000 + len(cases) * 0x100
            name = f'sub_{address:08X}'
            ops = [
                ('lift32_set_sw((unsigned)(g_mm[0] >> 32) * 73u & 0x7fu);', 'mov ebx, ebx', 0),
                ('fp_set_cw(_fpu_cw & ~((unsigned)(g_mm[0] >> 32) & 63u));', 'fldcw word ptr [edx]', 0),
                ('fp_push(0.0);', 'fldz', 1),
                ('static const double values[] = {0.0,-0.0,1.0,-1.0,NAN,INFINITY,-INFINITY,0.5}; fp_push(values[(g_mm[0] >> 32) & 7]);', 'fld qword ptr [edx]', 1),
            ]
            source = {'st': '_st[1]', 'zero': '0.0', 'i32': '(double)(int32_t)MEM32(edx + 16)',
                      'i16': '(double)(int16_t)MEM16(edx + 16)',
                      'f32': '*(float*)ADDR(edx + 16)', 'f64': '*(double*)ADDR(edx + 16)'}[source_kind]
            if source_kind.startswith('i'):
                ops.append(('MEM32(edx + 16) = 0;', 'mov dword ptr [edx + 16], 0', 0))
            if source_kind in ('f32', 'f64'):
                # Exercise exceptional values on the memory side as well.
                ops[3] = (ops[3][0].replace('fp_push(values[(g_mm[0] >> 32) & 7]);', 'fp_push(0.0);'), ops[3][1], 1)
                ctype = 'float' if source_kind == 'f32' else 'double'
                ops.append((f'*({ctype}*)ADDR(edx + 16) = ({ctype})values[(g_mm[0] >> 32) & 7];', 'mov dword ptr [edx], ebx', 0))
            ops.append((f'_fpu_cmp = FPU_CMP(_st[0], {source});' + ' (void)fp_pop();' * pops,
                        mnemonic + (' st(1)' if not mnemonic.startswith(('ft', 'fi')) else ''), -pops))
            ops.append(('SET_LO16(eax, lift32_status());', 'fnstsw ax', 0))
            if kind in ('test', 'full-test'):
                ops += [(f'_flag_a = (uint32_t)(HI8(eax)) << 24; _flag_b = (uint32_t)({arg}) << 24;', f'test ah, {arg}', 0),
                        ('_cf = 0; _flag_k = FK_NARROW(FK_TEST, 24);', 'nop', 0)]
                cc = 'P' if arg in (0x05, 0x45) else 'NE'
            elif kind == 'sahf':
                ops.append(('_flag_a = (eax >> 8) & 0xD5u; _flag_b = 0; _cf = _flag_a & 1u; _flag_k = FK_EFLAGS;', 'sahf', 0))
                cc = arg
            else:
                ops.append(('MEM32(ecx + 8) = eax;', 'mov dword ptr [ecx + 8], eax', 0))
            label = None
            if kind != 'full':
                label = address + len(ops) + 2
                ops += [(f'if (recomp_cond_cf(_flag_k, _flag_a, _flag_b, CC_{cc}, _cf)) goto L_{label:08X};', f'j{cc.lower()} 0x{label:x}', 0),
                        ('MEM32(ecx) = 0x1234;', 'mov dword ptr [ecx], 0x1234', 0),
                        ('MEM32(ecx + 4) = 0x5678;', 'mov dword ptr [ecx + 4], 0x5678', 0)]
            if kind == 'full-test':
                ops.append(('MEM32(ecx + 8) = eax;', 'mov dword ptr [ecx + 8], eax', 0))
            if kind == 'test':
                # MOV kills AX without changing the TEST flags. Observe the
                # complete architectural flags before normalizing lazy state.
                ops.append(('eax = 0x12345678u;', 'mov eax, 0x12345678', 0))
            if kind in ('test', 'full-test'):
                ops.append(('MEM32(ecx + 12) = recomp_eflags(_flag_k, _flag_a, _flag_b, _cf, 1);',
                            'pushfd / pop dword ptr [ecx + 12]', 0))
            ops += [('_flag_a = 0; _flag_b = 0; _cf = 0; _flag_k = FK_NONE;', 'nop', 0)]
            if kind not in ('full', 'full-test'):
                ops.append(('eax = 0x12345678u;', 'mov eax, 0x12345678', 0))
            for unused in range(2 - pops):
                ops.append(('(void)fp_pop();', 'fstp st(0)', -1))
            body, summary = synthetic(name, ops)
            if label is not None:
                body = body.replace(b'    MEM32(ecx + 4)', f'L_{label:08X}:\n    MEM32(ecx + 4)'.encode())
            rewritten = x87.transform_function(name, body, summary)
            assert (b'_x87_cc' in rewritten) == (kind not in ('full', 'full-test')), (mnemonic, kind)
            assert b'_x87_sw' in rewritten if kind in ('full', 'full-test') else True
            cases[name] = (body, summary)
    # Two full observations in one span must share metadata; modifying sticky
    # exceptions / CW between observations must force a fresh cache span.
    for helper in ('', 'lift32_fnclex();', '_st[0] = lift32_fscale(0.0, INFINITY);',
                   'fp_set_cw(_fpu_cw ^ 1u);'):
        name = f'sub_{0x00F20000 + len(cases) * 0x100:08X}'
        sw = 0 if 'fscale' in helper else 1
        cw = '_fpu_cw | 1u' if 'fp_set_cw' in helper else '_fpu_cw & ~1u'
        ops = [(f'lift32_set_sw({sw}); fp_set_cw({cw});', 'fldcw word ptr [edx]', 0),
               ('fp_push(1.0);', 'fld1', 1),
               ('SET_LO16(eax, lift32_status());', 'fnstsw ax', 0),
               ('MEM32(ecx) = eax;', 'mov dword ptr [ecx], eax', 0)]
        if helper:
            ops.append((helper, 'nop', 0))
        ops += [('SET_LO16(eax, lift32_status());', 'fnstsw ax', 0),
                ('MEM32(ecx + 4) = eax;', 'mov dword ptr [ecx + 4], eax', 0),
                ('(void)fp_pop();', 'fstp st(0)', -1)]
        cases[name] = synthetic(name, ops)
    print(f'status demand fixtures: {len(cases)} (15 compare/source forms x 17 consumers + 4 metadata spans)')
    return cases


def region_depth_bounds(chunk, localized):
    imported = re.search(rb'lift32_x87_import\((\d+)', localized)
    need = int(imported[1]) if imported else 0
    depth, lower, upper = 0, need, 8
    for source_line in chunk.split(b'\n'):
        insn = x87.INSN_RE.search(source_line)
        if not insn:
            continue
        text = insn[2].decode().strip().split(None, 1)
        decoded = type('Insn', (), {})()
        decoded.mnemonic = text[0]
        decoded.op_str = text[1] if len(text) > 1 else ''
        effect = x87.x87_effect(decoded)
        if effect is None:
            continue
        delta, high = effect
        lower = max(lower, high + 1 - depth, -(depth + delta))
        # ST(high) requires an entry depth, already represented in lower.
        # Only pushes constrain the maximum stack depth.
        upper = min(upper, 8 - depth - delta)
        depth += delta
    lower = max(lower, -depth)
    upper = min(upper, 8 - depth)
    return lower, upper


def scaled_index_mask(chunk):
    mask = 0
    registers = {'eax': 0, 'ecx': 1, 'edx': 2, 'ebx': 3, 'esi': 4, 'edi': 5, 'ebp': 6}
    for line in chunk.split(b'\n'):
        insn = x87.INSN_RE.search(line)
        if not insn:
            continue
        for register in re.findall(rb'\b(eax|ecx|edx|ebx|esi|edi|ebp)\s*\*\s*[248]\b', insn[2].lower()):
            mask |= 1 << registers[register.decode()]
    return mask


def discover_extra_004012A3():
    """Select one executable localized span from this non-rollout function."""
    path = ROOT / 'generated/cryostasis/functions_0000.c'
    raw = path.read_bytes()
    match = next(m for m in x87.FUNCTION_START.finditer(raw) if m[1] == b'sub_004012A3')
    end = x87.FUNCTION_END.search(raw, match.end())
    body = raw[match.end():end.end()]
    prefix = body[:body.find(b'RECOMP_REGS_LOCALS')]
    boundary = re.compile(rb'\b(?:if|goto|return)\b|\bRECOMP_\w+\s*\(')
    region = []
    for line in body.split(b'\n'):
        code = re.sub(rb'/\*.*?\*/', b'', line)
        if x87.LABEL_LINE.match(line) or boundary.search(code) or b'RECOMP_REGS_' in code:
            chunk = b'\n'.join(region)
            region.clear()
            localized = x87.transform_regions('sub_004012A3', chunk) if chunk else None
            if localized and b'x87 straight-line region' in localized:
                addresses = [int(m, 16) for m in x87.COMMENT_ADDR.findall(chunk)]
                if addresses:
                    lower, upper = region_depth_bounds(chunk, localized)
                    if lower <= upper:
                        return ('sub_004012A3', path.name, prefix, chunk,
                                min(addresses), max(addresses), lower, upper)
        else:
            region.append(line)
    raise RuntimeError('sub_004012A3 has no executable localized span')


def discover_region_fixtures(part=None):
    """Return each eligible straight-line source region in the rollout set, or
    in part K of N of the other region bodies of x87.REGION_MODULES."""
    wanted = set(x87.REGION_BODIES)
    sources = {}
    if part:
        plan = x87.Plan()
        paths = [p for m in x87.REGION_MODULES for p in sorted((ROOT / 'generated' / m).glob('functions_*.c'))]
    else:
        paths = sorted((ROOT / 'generated/cryostasis').glob('functions_*.c'))
    for path in paths:
        raw = path.read_bytes()
        if part:
            x87.apply_x87(raw, plan, regions=True)
        for match in x87.FUNCTION_START.finditer(raw):
            name = match[1].decode()
            if name in sources or (plan.outcomes.get(name) != 'rewritten regions' or name in wanted if part else name not in wanted):
                continue
            end = x87.FUNCTION_END.search(raw, match.end())
            if end:
                sources[name] = (path.name, raw[match.end():end.end()])
        if not part and len(sources) == len(wanted):
            break
    if part:
        by_size = sorted(sources, key=lambda n: (-len(sources[n][1]), n))
        wanted = set(by_size[part[0] - 1::part[1]])
        print(f'part {part[0]} of {part[1]}: {len(wanted)} of {len(sources)} bodies', flush=True)
    missing = sorted(wanted - set(sources))
    if missing:
        raise RuntimeError('region source bodies missing: ' + ', '.join(missing))

    boundary = __import__('re').compile(rb'\b(?:if|goto|return)\b|\bRECOMP_\w+\s*\(')
    found, unexecutable = [], []
    for name in sorted(wanted):
        filename, body = sources[name]
        prefix = body[:body.find(b'RECOMP_REGS_LOCALS')]
        lines, region = [], []

        def flush():
            if not region:
                return
            chunk = b'\n'.join(region)
            region.clear()
            localized = x87.transform_regions(name, chunk)
            if localized and b'x87 straight-line region' in localized:
                addresses = [int(m, 16) for m in x87.COMMENT_ADDR.findall(chunk)]
                if addresses:
                    lower, upper = region_depth_bounds(chunk, localized)
                    if lower > upper:
                        unexecutable.append(f'{name} 0x{min(addresses):08X}-0x{max(addresses):08X}: '
                                             f'no legal entry depth (required >= {lower}, maximum {upper})')
                    else:
                        found.append((name, filename, prefix, chunk, min(addresses), max(addresses), lower, upper))

        for line in body.split(b'\n'):
            code = __import__('re').sub(rb'/\*.*?\*/', b'', line)
            if x87.LABEL_LINE.match(line) or boundary.search(code) or b'RECOMP_REGS_' in code:
                flush()
            else:
                region.append(line)
        flush()
    return found, unexecutable


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reverb-native', action='store_true', help='Compare native allpass seam against pristine fixture')
    parser.add_argument('--scratch', type=Path, default=ROOT / 'build/x87/differential')
    parser.add_argument('--wsl-distro', default='Ubuntu-22.04')
    parser.add_argument('--all-regions', metavar='K/N', help='Part K of N of the bodies that REGION_MODULES adds, instead of REGION_BODIES')
    parser.add_argument('--jobs', type=int, default=5, help='Compilers at a time')
    args = parser.parse_args()
    scratch = args.scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / 'android/runtime/recomp_types.h').read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise RuntimeError('runtime platform guard changed')
    (scratch / 'recomp_types.h').write_text(header.replace(guard, '/* PC scalar backend test. */'))
    info = json.loads(x87.X87_JSON.read_text())
    bodies = {}
    for name, filename in GAME.items():
        raw = (ROOT / 'generated/cryostasis' / filename).read_bytes()
        match = next(m for m in x87.FUNCTION_START.finditer(raw) if m[1].decode() == name)
        end = x87.FUNCTION_END.search(raw, match.end())
        bodies[name] = (raw[match.end():end.end()], info[name])
    bodies['sub_00F00000'] = synthetic('sub_00F00000', [
        ('fp_push_i64(*(int64_t*)ADDR(edx));', 'fild qword ptr [edx]', 1),
        ('RECOMP_CALL(test_ftol);', 'call _ftol', -1),
    ], calls={1: (1, 0)})
    bodies['sub_00F00100'] = synthetic('sub_00F00100', [
        ('_st[0] = fp_pc(_st[0] * 1.0000000596046448);', 'fmul qword ptr [edx]', 0),
        ('_st[0] = fp_round_cw(_st[0], _fpu_cw);', 'frndint', 0),
    ], c=1, p=1)
    bodies['sub_00F00200'] = synthetic('sub_00F00200', [
        ('fp_push(*(double*)ADDR(edx));', 'fld qword ptr [edx]', 1),
        ('fp_set_cw(MEM16(edx + 16));', 'fldcw word ptr [edx + 16]', 0),
        ('RECOMP_CALL(test_controlfp);', 'call _controlfp', 0),
        ('_st[0] = fp_pc(_st[0] + 0x1p-25);', 'fadd qword ptr [edx + 8]', 0),
        ('*(float*)ADDR(ecx) = fp_f32(fp_pop());', 'fstp dword ptr [ecx]', -1),
    ], calls={2: (0, 0)})
    bodies['sub_00F00300'] = synthetic('sub_00F00300', [
        ('fp_push(*(double*)ADDR(edx));', 'fld qword ptr [edx]', 1),
        ('fp_push(2.0);', 'fld qword ptr [edx]', 1),
        ('fp_push(3.0);', 'fld qword ptr [edx]', 1),
        ('RECOMP_CALL(test_cipow);', 'call _CIpow', -1),
        ('{ double v = fp_pop(); _st[0] += v; }', 'faddp st(1)', -1),
    ], p=1, calls={3: (2, 1)})
    bodies['sub_00F00400'] = synthetic('sub_00F00400', [
        ('*(int64_t*)ADDR(ecx) = fp_st0_to_i64(_st[0], g_st_i64[0], _fpu_cw); fp_pop();',
         'fistp qword ptr [ecx]', -1),
    ], c=1)
    for i, (name, filename, first, stop) in enumerate(HOT_REGIONS):
        raw = (ROOT / 'generated/cryostasis' / filename).read_bytes()
        lines, selected = [], False
        for line in raw.split(b'\n'):
            cm = x87.COMMENT_ADDR.search(line)
            address = int(cm[1], 16) if cm else None
            if address == first:
                selected = True
            if address == stop:
                break
            if selected:
                lines.append(line)
        assert lines, name
        fixture = f'sub_{0x00F00500 + i * 0x100:08X}'
        body = (b'\n    uint32_t _cf=0, _flag_k=FK_NONE, _flag_a=0, _flag_b=0;\n'
                b'    RECOMP_REGS_LOCALS\n    RECOMP_ENTER(0);\n' + b'\n'.join(lines) +
                b'\n    RECOMP_FLAGS_OUT(); esp += 4; return;\n}\n')
        bodies[fixture] = (body, dict(region=True, source=name))
    # Live operands across an unknown call, and comparison flags across labels.
    body, unused = synthetic('sub_00F00800', [
        ('fp_push(*(double*)ADDR(edx));', 'fld qword ptr [edx]', 1),
        ('RECOMP_CALL(test_region_boundary);', 'call unknown', 0),
        ('_fpu_cmp = FPU_CMP(_st[0], 0.0);', 'fcom dword ptr [edx]', 0),
        ('if (_fpu_cmp == 0) goto L_00F00806;', 'je 0xf00806', 0),
        ('_st[0] = fabs(_st[0]);', 'fabs', 0),
        ('goto L_00F00807;', 'jmp 0xf00807', 0),
        ('fp_xch(1);', 'fxch st(1)', 0),
        ('{ double v = fp_pop(); _st[0] += v; }', 'faddp st(1)', -1),
    ])
    body = body.replace(b'    fp_xch(1); /* 0x00F00806', b'L_00F00806:\n    fp_xch(1); /* 0x00F00806')
    body = body.replace(b'    { double v = fp_pop();', b'L_00F00807:\n    { double v = fp_pop();')
    bodies['sub_00F00800'] = (body, dict(region=True))
    raw = (ROOT / 'generated/cryostasis/functions_0062.c').read_bytes().replace(b'\r\n', b'\n')
    first = raw.index(b'L_005B6FB2:\n')
    stop = raw.index(b'L_005B6FDE:\n', first)
    body = (b'\n    uint32_t _cf=0, _flag_k=FK_NONE, _flag_a=0, _flag_b=0;\n'
            b'    RECOMP_REGS_LOCALS\n    RECOMP_ENTER(0);\n' + raw[first:stop] +
            b'L_005B7092:\n    RECOMP_FLAGS_OUT(); esp += 4; return;\n}\n')
    bodies['sub_00F00900'] = (body, dict(region=True, source='sub_005B6C20 fnstsw/parity paths'))
    # Real FMOD regions: coefficient interpolation, two allpass ring iterations,
    # eight delay-line writes, and the modulated delay arithmetic. Test original guest instructions directly.
    raw = (ROOT / 'generated/fmodex/functions_0009.c').read_bytes().replace(b'\r\n', b'\n')
    start = raw.index(b'void sub_0A020CE9(void) {')
    end = x87.FUNCTION_END.search(raw, start)
    complete = raw[start: end.end()]
    rewritten = x87.transform_reverb_regions('sub_0A020CE9', complete)
    assert rewritten.count(b'x87 straight-line region') >= 15
    allpass_start = rewritten.index(b'L_0A021244:')
    allpass_stop = rewritten.index(b'L_native_after_allpass:')
    assert b'x87 straight-line region' in rewritten[allpass_start:allpass_stop]
    assert x87.transform_reverb_regions('sub_0A020CE9', complete.replace(b'\n', b'\r\n')).replace(b'\r\n', b'\n') == rewritten
    try:
        x87.transform_reverb_regions('sub_0A020CE9', complete.replace(b'void_cryo_fmod_reverb(esi, ebp', b'void_cryo_fmod_reverb(edi, ebp'))
    except x87.Unsupported:
        pass
    else:
        raise AssertionError('drifted reverb allpass seam accepted')
    first, last = complete.index(b'L_0A0214C9:'), complete.index(b'L_native_after_butterfly:')
    assert complete[first:last] in rewritten  # Entire seam/fallback is opaque.
    try:
        x87.transform_reverb_regions('sub_0A020CE9', complete.replace(b'butterfly(esi)', b'butterfly(edi)'))
    except x87.Unsupported:
        pass
    else:
        raise AssertionError('drifted reverb seam accepted')
    from fmod_seams import SEAMS
    for seam in SEAMS:
        if 'allpass' in seam.name:
            complete = complete.replace(seam.replacement.encode(), seam.original.encode())
    for i, (first, stop) in enumerate([(0x0A021076, 0x0A02109E),
                                      (0x0A021244, 0x0A021281),
                                      (0x0A02168C, 0x0A021753),
                                      (0x0A02132F, 0x0A021365),
                                      (0x0A02136E, 0x0A021397),
                                      (0x0A0213BE, 0x0A021409)]):
        begin = complete.index(f'/* 0x{first:08X}:'.encode())
        begin = complete.rfind(b'\n', 0, begin) + 1
        # First lines in these regions have no preceding flag scaffolding.
        finish = complete.index(f'/* 0x{stop:08X}:'.encode(), begin)
        finish = complete.rfind(b'\n', 0, finish) + 1
        region = complete[begin:finish]
        if i == 1:
            region = b'L_0A021244:\n' + region
        name = f'sub_{0x00F00A00 + i * 0x100:08X}'
        body = (b'\n    uint32_t _cf=0, _flag_k=FK_NONE, _flag_a=0, _flag_b=0;\n'
                b'    RECOMP_REGS_LOCALS\n    RECOMP_ENTER(0);\n' + region +
                b'\n    RECOMP_FLAGS_OUT(); esp += 4; return;\n}\n')
        bodies[name] = (body, dict(region=True, reverb=True, source='sub_0A020CE9'))
    # The copy-only branch must stay byte-identical, including sNaN transfers.
    raw_hot = (ROOT / 'generated/cryostasis/functions_0007.c').read_bytes()
    start_hot = next(m for m in x87.FUNCTION_START.finditer(raw_hot)
                     if m[1] == b'sub_00402D60')
    body_hot = raw_hot[start_hot.end():x87.FUNCTION_END.search(raw_hot, start_hot.end()).end()]
    new_hot = x87.transform_regions('sub_00402D60', body_hot, arithmetic_only=True)
    assert new_hot.count(b'x87 straight-line region') == 2
    copy_start = body_hot.index(b'L_004BD19C:')
    copy_stop = body_hot.index(b'L_004BD1BA:')
    assert body_hot[copy_start:copy_stop] in new_hot
    # Two complete arithmetic windows from the hot distance/normalization body.
    raw = (ROOT / 'generated/cryostasis/functions_0007.c').read_bytes()
    for i, (first, stop) in enumerate([(0x004BD139, 0x004BD17C),
                                      (0x004BD1BA, 0x004BD247)]):
        begin = raw.index(f'/* 0x{first:08X}:'.encode())
        begin = raw.rfind(b'\n', 0, begin) + 1
        finish = raw.index(f'/* 0x{stop:08X}:'.encode(), begin)
        finish = raw.rfind(b'\n', 0, finish) + 1
        body = (b'\n    uint32_t _cf=0, _flag_k=FK_NONE, _flag_a=0, _flag_b=0;\n'
                b'    RECOMP_REGS_LOCALS\n    RECOMP_ENTER(0);\n' + raw[begin:finish] +
                b'\n    RECOMP_FLAGS_OUT(); esp += 4; return;\n}\n')
        bodies[f'sub_{0x00F01000 + i * 0x100:08X}'] = (
            body, dict(region=True, reverb=True, source='sub_00402D60'))
    bodies['sub_00F02000'] = synthetic('sub_00F02000', [
        ('SET_LO16(eax, lift32_status());', 'fnstsw ax', 0),
        ('{ lift32_shadow_sign(&g_st_i64[0], 0); _st[0] = -_st[0]; }', 'fchs', 0),
        ('{ _st[1] = _st[0]; g_st_i64[1] = g_st_i64[0]; fp_occupy(1); }', 'fst st(1)', 0),
        ('SET_LO16(ebx, lift32_status());', 'fnstsw ax', 0),
        ('{ uint64_t q = lift32_fist_status(_st[0], g_st_i64[0], 64, _fpu_cw, 0); lift32_write(ADDR(ecx), q, 8); (void)fp_pop(); }', 'fistp qword ptr [ecx]', -1),
        ('SET_LO16(edx, lift32_status());', 'fnstsw ax', 0),
    ], c=2, p=1)
    bodies['sub_00F02100'] = synthetic('sub_00F02100', [
        ('fp_push(1.25);', 'fld1', 1),
        ('{ uint32_t ov; uint64_t q = lift32_imul(123, 456, 32, &ov); lift32_write(ADDR(ecx), q, 8); }', 'imul eax, ebx', 0),
        ('{ uint32_t a = 100, d = 0; lift32_divide(&a, &d, 7, 4, 0, 0); lift32_write(ADDR(ecx + 8), lift32_read(ADDR(ecx), 8) + a + d, 8); }', 'div ebx', 0),
        ('{ _st[0] = _st[0]; g_st_i64[0] = g_st_i64[0]; fp_occupy(0); (void)fp_pop(); }', 'fstp st(0)', -1),
    ])
    bodies['sub_00F02200'] = synthetic('sub_00F02200', [
        ('fp_push(2.0);', 'fld1', 1),
        ('SET_LO16(eax, lift32_status());', 'fnstsw ax', 0),
        ('{ lift32_shadow_sign(&g_st_i64[0], 1); _st[0] = fabs(_st[0]); }', 'fabs', 0),
        ('_st[0] = lift32_fscale(_st[0], 1.0);', 'fscale', 0),
        ('{ _st[0] = _st[0]; g_st_i64[0] = g_st_i64[0]; fp_occupy(0); }', 'fst st(0)', 0),
        ('lift32_fnclex();', 'fnclex', 0),
        ('{ uint64_t q = lift32_fist_status(_st[0], g_st_i64[0], 32, _fpu_cw, 1); lift32_write(ADDR(ecx), q, 4); (void)fp_pop(); }', 'fistp dword ptr [ecx]', -1),
        ('g_mm[0] = lift32_mmx_pmaxsw(g_mm[0], g_mm[1]);', 'pmaxsw mm0, mm1', 0),
    ])
    region_body, _ = synthetic('sub_00F02300', [
        ('fp_push(2.0);', 'fld1', 1),
        ('SET_LO16(eax, lift32_status());', 'fnstsw ax', 0),
        ('{ lift32_shadow_sign(&g_st_i64[0], 0); _st[0] = -_st[0]; }', 'fchs', 0),
        ('{ _st[0] = _st[0]; g_st_i64[0] = g_st_i64[0]; fp_occupy(0); }', 'fst st(0)', 0),
        ('{ uint64_t q = lift32_fist_status(_st[0], g_st_i64[0], 32, _fpu_cw, 0); lift32_write(ADDR(ecx), q, 4); (void)fp_pop(); }', 'fistp dword ptr [ecx]', -1),
    ])
    bodies['sub_00F02300'] = (region_body, dict(region=True))
    bodies.update(status_fixtures())
    region_fixture_names, region_min_depths, region_max_depths, region_index_masks = [], [], [], []
    region_fixture_labels = {}
    region_fixtures, unexecutable_regions = discover_region_fixtures(
        tuple(map(int, args.all_regions.split('/'))) if args.all_regions else None)
    for i, (owner, filename, prefix, region, first, last, min_depth, max_depth) in enumerate(region_fixtures):
        fixture = f'sub_{0x00F10000 + i * 0x100:08X}'
        va = int(owner[4:], 16)
        wrapper = (prefix + b'    RECOMP_REGS_LOCALS\n'
                   + f'    RECOMP_ENTER(0x{va:08X}u);\n'.encode()
                   + region + b'\n    RECOMP_FLAGS_OUT(); esp += 4; RECOMP_REGS_OUT(); return;\n}\n')
        bodies[fixture] = (wrapper, dict(region=True, source=owner))
        region_fixture_labels[fixture] = f'{owner} 0x{first:08X}-0x{last:08X}'
        region_fixture_names.append(fixture)
        region_min_depths.append(min_depth)
        region_max_depths.append(max_depth)
        region_index_masks.append(scaled_index_mask(region))
    extra = discover_extra_004012A3()
    owner, filename, prefix, region, first, last, min_depth, max_depth = extra
    fixture = f'sub_{0x00F10000 + len(region_fixture_names) * 0x100:08X}'
    wrapper = (prefix + b'    RECOMP_REGS_LOCALS\n'
               + b'    RECOMP_ENTER(0x004012A3u);\n' + region
               + b'\n    RECOMP_FLAGS_OUT(); esp += 4; RECOMP_REGS_OUT(); return;\n}\n')
    bodies[fixture] = (wrapper, dict(region=True, source=owner, extra=True))
    region_fixture_labels[fixture] = f'{owner} 0x{first:08X}-0x{last:08X} (extra)'
    region_fixture_names.append(fixture)
    region_min_depths.append(min_depth)
    region_max_depths.append(max_depth)
    region_index_masks.append(scaled_index_mask(region))
    mutation_region_index = None
    for i, (fixture, (wrapper, unused_summary)) in enumerate(
            (x for x in bodies.items() if x[0] in region_fixture_names)):
        localized = x87.transform_regions(fixture, wrapper)
        if localized and re.search(rb'lift32_x87_publish\(\s*[2-8],', localized):
            mutation_region_index = region_fixture_names.index(fixture)
            mutation_fixture = 'sub_00FF0000'
            bodies[mutation_fixture] = (wrapper, dict(region=True, mutation=True))
            break
    if mutation_region_index is None:
        raise RuntimeError('no executable region publishes two or more values for mutation test')
    source = [b'#define RECOMP_GENERATED_CODE\n#include "recomp_types.h"\n',
              b'void test_ftol(void); void test_controlfp(void); void test_cipow(void); void test_region_boundary(void);\n']
    if args.reverb_native:
        source.append(b'#include <stdlib.h>\n#include <stdio.h>\n#include <string.h>\n#define void_log(...) ((void)0)\n#include "cryo_fmod_reverb.inc"\n')
    if args.reverb_native:
        source.append(b'__attribute__((destructor)) static void test_reverb_verify(void) { if (reverb_mismatches || (cryo_fmod_reverb_mode && !reverb_test_eligible)) abort(); fprintf(stderr, "allpass attempts=%u eligible=%u verify checked=%u mismatches=%u\\n", reverb_test_attempts, reverb_test_eligible, reverb_checked, reverb_mismatches); }\n')
    declarations, pairs = [], []
    for i, (name, (body, summary)) in enumerate(bodies.items()):
        rewritten = (x87.localize_reverb_part(name, body) if summary.get('reverb') else x87.transform_regions(name, body) if summary.get('region')
                     else x87.transform_function(name, body, summary))
        if summary.get('mutation'):
            publish = re.search(rb'(lift32_x87_publish\(\s*\d+,\s*\(double\[\]\)\{)([^}]+)(\},\s*\(int64_t\[\]\)\{)([^}]+)(\}\))', rewritten)
            if not publish:
                raise RuntimeError('mutation fixture publish call changed')
            arrays = []
            for array in (publish[2], publish[4]):
                items = array.split(b', ')
                if len(items) < 2:
                    raise RuntimeError('mutation fixture has fewer than two published slots')
                items[0], items[1] = items[1], items[0]
                arrays.append(b', '.join(items))
            rewritten = (rewritten[:publish.start()] + publish[1] + arrays[0] + publish[3] + arrays[1] +
                         publish[5] + rewritten[publish.end():])
        if args.reverb_native and name == 'sub_00F00B00':
            source.append(b'void baseline_allpass(void) {' + rewritten)
            rewritten = body
            entry = next(s for s in SEAMS if 'allpass entry' in s.name)
            # Fixture stops just before the continuation instruction.
            rewritten = rewritten.replace(entry.original.encode(), entry.replacement.encode())
            rewritten = rewritten.replace(b'    RECOMP_FLAGS_OUT();',
                b'    if (cryo_fmod_reverb_mode) void_cryo_fmod_reverb_check(eax, ecx, edx, ebx);\nL_native_after_allpass:\n    RECOMP_FLAGS_OUT();')
            # Match the production rewriter: keep the seams intact and
            # localize the original arithmetic fallback between them.
            a = rewritten.index(entry.replacement.encode()) + len(entry.replacement.encode())
            b = rewritten.index(b'    if (cryo_fmod_reverb_mode) void_cryo_fmod_reverb_check(eax, ecx, edx, ebx);')
            rewritten = rewritten[:a] + x87.localize_reverb_part(name, rewritten[a:b]) + rewritten[b:]
        if rewritten is None:
            raise RuntimeError(f'test body was not rewritten: {name}')
        for variant, content in [('original', body), ('locals', rewritten)]:
            target = f'{variant}_{name}'
            source.append(f'void {target}(void) {{'.encode() + content)
            declarations.append(f'void {target}(void);')
        test_kind = i
        mutation = int(bool(summary.get('mutation')))
        region_index = (mutation_region_index if mutation else
                        region_fixture_names.index(name) if name in region_fixture_names else -1)
        label = region_fixture_labels.get(name, name)
        pairs.append(f'{{"{label}", original_{name}, locals_{name}, {test_kind}, {region_index}, {mutation}}}')
    # Rejection must preserve opaque/native-seam bodies, including CRLF input.
    for marker in (b'extern void native_seam(void);', b'RECOMP_EH_ENTER();',
                   b'void_fpu_state();', b'g_st_win[0] = 0;', b'lift32_env(0,0,0,0,0);',
                   b'lift32_unknown();', b'g_fpu_tw = 0;', b'g_fpu_top_bias = 0;',
                   b'g_fp_top = 0;', b'fp_occupy(7);'):
        body, summary = bodies['sub_00F00000']
        opaque = body.replace(b'    RECOMP_REGS_LOCALS', marker + b'\n    RECOMP_REGS_LOCALS')
        try:
            x87.transform_function('sub_00F00000', opaque, summary)
        except x87.Unsupported:
            pass
        else:
            raise AssertionError(f'opaque body accepted: {marker!r}')
        region_opaque = body.replace(b'    fp_push_i64(', marker + b'\n    fp_push_i64(')
        try:
            result = x87.transform_regions('sub_00F00000', region_opaque)
        except x87.Unsupported:
            pass
        else:
            if result is not None:
                raise AssertionError(f'opaque region accepted: {marker!r}')
    (scratch / 'lifted.c').write_bytes(b'\n'.join(source))
    (scratch / 'cases.inc').write_text('\n'.join(declarations) + '\nstruct test_pair pairs[] = {\n' + ',\n'.join(pairs) + '\n};\n'
                                      'static const unsigned char region_min_depths[] = {' +
                                      ','.join(map(str, region_min_depths)) + '};\n'
                                      'static const unsigned char region_max_depths[] = {' +
                                      ','.join(map(str, region_max_depths)) + '};\n'
                                      'static const unsigned char region_index_masks[] = {' +
                                      ','.join(map(str, region_index_masks)) + '};\n'
                                      f'static const unsigned mutation_region_index = {mutation_region_index};\n')
    # Compile the large lifted fixture set in at most five independent C units.
    common_count = 4 if args.reverb_native else 2
    common = b'\n'.join(source[:common_count]) + b'\n'
    functions = source[common_count:]
    (scratch / 'lifted.c').write_bytes(common + b'\n'.join(functions))
    chunk_count = min(5, max(1, len(functions)))
    chunk_size = (len(functions) + chunk_count - 1) // chunk_count
    chunk_paths, object_paths = [], []
    for i in range(chunk_count):
        chunk = functions[i * chunk_size:(i + 1) * chunk_size]
        if not chunk:
            continue
        c_path = scratch / f'lifted_chunk_{i}.c'
        o_path = scratch / f'lifted_chunk_{i}.o'
        c_path.write_bytes(common + b'\n'.join(chunk))
        chunk_paths.append(c_path)
        object_paths.append(o_path)
    distro = args.wsl_distro
    if os.name == 'nt' and distro == 'Ubuntu-22.04':
        available = subprocess.check_output(['wsl', '--list', '--quiet']).decode('utf-16le').splitlines()
        available = [s.strip('\x00\r ') for s in available if s.strip('\x00\r ') ]
        if distro not in available and available:
            distro = available[0]
    prefix = ['wsl', '-d', distro, '--cd', '/tmp', '--'] if os.name == 'nt' else []
    output = scratch / 'x87_differential'
    compiler_flags = ['-std=gnu11', '-O2', '-fno-strict-aliasing', '-fwrapv',
        '-ffp-contract=off', '-fno-math-errno', '-fsignaling-nans', '-DRECOMP_X87_WINDOW',
        '-DRECOMP_PROTOCOL_CHECK', '-ffunction-sections', '-fdata-sections', '-Wno-attributes',
        '-I' + linux_path(scratch), '-I' + linux_path(ROOT / 'android/host'),
        '-I' + linux_path(ROOT / 'android/runtime')]
    if args.reverb_native:
        compiler_flags.append('-DREVERB_NATIVE_TEST')
    def compile_chunk(item):
        c_path, o_path = item
        subprocess.run(prefix + ['gcc', *compiler_flags, '-c', linux_path(c_path),
            '-o', linux_path(o_path)], check=True, cwd=scratch)
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(max_workers=min(args.jobs, len(chunk_paths))) as pool:
        list(pool.map(compile_chunk, zip(chunk_paths, object_paths)))
    harness_object = scratch / 'x87_differential_test.o'
    subprocess.run(prefix + ['gcc', *compiler_flags, '-c',
        linux_path(ROOT / 'tests/x87_differential_test.c'), '-o', linux_path(harness_object)],
        check=True, cwd=scratch)
    link_command = ['gcc', *compiler_flags, *[linux_path(p) for p in object_paths],
        linux_path(harness_object), '-Wl,--gc-sections', '-lm', '-o', linux_path(output)]
    subprocess.run(prefix + link_command, check=True, cwd=scratch)
    env = dict(os.environ)
    if args.reverb_native:
        env['CRYO_FMOD_REVERB_NATIVE'] = '1'
    run_env = ['env', 'CRYO_FMOD_REVERB_NATIVE=1'] if args.reverb_native else []
    if args.reverb_native and env.get('CRYO_FMOD_VERIFY'):
        run_env.append('CRYO_FMOD_VERIFY=' + env['CRYO_FMOD_VERIFY'])
    subprocess.run(prefix + run_env + [linux_path(output)], check=True, cwd=scratch, env=env)
    print(f'auto-discovered localized regions: {len(region_fixture_names)} executable; '
          f'{len(unexecutable_regions)} unexecutable across {len(x87.REGION_BODIES)} rollout bodies', flush=True)
    for reason in unexecutable_regions:
        print('UNEXECUTABLE ' + reason, flush=True)
    # R5 proof gates: no global metadata, observer, producer, unknown call or
    # conditional execution may establish the reusable C1=0 fact.
    clear_pair = b'X87_SET(a, ai, 1.0); X87_XCH(a, ai, b, bi);'
    assert x87.coalesce_local_c1(clear_pair).count(b'_C1_ZERO(') == 1
    comment_pair = b'/* X87_SET(fake, fake, 0); */ ' + clear_pair
    comment_result = x87.coalesce_local_c1(comment_pair)
    assert comment_result.startswith(b'/* X87_SET(fake, fake, 0); */ X87_SET(')
    assert comment_result.count(b'_C1_ZERO(') == 1
    quoted_pair = b'const char *name = "X87_SET(fake)"; ' + clear_pair
    assert x87.coalesce_local_c1(quoted_pair) == quoted_pair
    for barrier in (b'unknown();', b'lift32_status_depth(0);', b'g_fpu_c1 = 1;',
                    b'lift32_fist_status_depth(a, ai, 64, 0x37f, 0, 0);',
                    b'FPU_CMP(a, b);', b'lift32_set_cmp(0);', b'lift32_import_legacy_cmp();',
                    b'if (a) ', b'a ? ', b'a && ', b'label: ', b'fp_set_cw(0x37f);'):
        probe = clear_pair[:clear_pair.index(b'X87_XCH')] + barrier + clear_pair[clear_pair.index(b'X87_XCH'):]
        assert x87.coalesce_local_c1(probe) == probe, barrier
    # Full measured body, with an opaque wrapper which observes every slot and
    # can change CW/SW/TW/C1 and occupancy before the second region imports it.
    raw_af47 = (ROOT / 'generated/cryostasis/functions_0040.c').read_bytes()
    start_af47 = next(m for m in x87.FUNCTION_START.finditer(raw_af47) if m[1] == b'sub_0040AF47')
    body_af47 = raw_af47[start_af47.end():x87.FUNCTION_END.search(raw_af47, start_af47.end()).end()]
    local_af47 = x87.transform_regions('sub_0040AF47', body_af47, exact_window=True)
    assert local_af47.count(b'x87 exact-window region') == 2
    assert local_af47.count(b'_C1_ZERO(') == 12
    assert local_af47.count(b'RECOMP_CALL(sub_0060E030)') == 1
    assert x87.transform_regions('sub_0040AF47', body_af47.replace(b'\r\n', b'\n'),
                                 exact_window=True).replace(b'\r\n', b'\n') == local_af47.replace(b'\r\n', b'\n')
    (scratch / 'af47.inc').write_bytes(b'void sub_0060E030(void);\n' +
        b'void original_af47(void) {' + body_af47 + b'\nvoid local_af47(void) {' + local_af47)
    # A balanced region may still overflow between its entry and exit. It
    # must never emit a negative unsigned capacity bound such as <= -1u.
    overflow_region, _ = synthetic('sub_00FE0000',
        [('fp_push(0.0);', 'fldz', 1)] * 9 + [('(void)fp_pop();', 'fstp st(0)', -1)] * 9)
    assert x87.transform_regions('sub_00FE0000', overflow_region, exact_window=True) is None
    # An unrecognized ordinary C callee must leave the entire region opaque.
    opaque_af47 = body_af47.replace(b'    fp_push(', b'    unknown_observer(); fp_push(', 1)
    opaque_local = x87.transform_regions('sub_0040AF47', opaque_af47, exact_window=True)
    assert opaque_local.count(b'x87 exact-window region') == 1
    # New paths compare the complete backing window against scalar transfers.
    boundary_output = scratch / 'x87_boundaries'
    boundary_command = ['gcc', '-std=gnu11', '-O2', '-fno-strict-aliasing', '-fwrapv',
                        '-ffp-contract=off', '-fsignaling-nans', '-DRECOMP_X87_WINDOW',
                        '-ffunction-sections', '-fdata-sections', '-Wno-attributes',
                        '-I' + linux_path(scratch), '-I' + linux_path(ROOT / 'android/runtime'),
                        linux_path(ROOT / 'tests/x87_boundaries_test.c'),
                        '-Wl,--gc-sections', '-lm', '-o', linux_path(boundary_output)]
    switches = ['RECOMP_X87_BATCH_BOUNDARIES', 'RECOMP_X87_BATCH_DAMAGE',
                'RECOMP_X87_LOCAL_AF47', 'RECOMP_X87_COALESCE_C1']
    for disabled in ([], *[[switch] for switch in switches], switches):
        defines = ['-D' + switch + '=0' for switch in disabled]
        subprocess.run(prefix + boundary_command[:1] + defines + boundary_command[1:], check=True, cwd=scratch)
        subprocess.run(prefix + [linux_path(boundary_output)], check=True, cwd=scratch)
        print('PASS switch configuration: disabled=' + ','.join(disabled), flush=True)
    print('PASS opaque rejection, seam drift, LF helpers and region fixtures; 4 real bodies, 5 boundary/CW fixtures, 10 game regions, 6 FMOD fixtures, 2 hot normalization windows, call/branch and fnstsw/parity edges')


if __name__ == '__main__':
    main()
