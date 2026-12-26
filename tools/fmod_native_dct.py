"""Specialize FMOD's call-free 32-point DCT to native scalar temporaries.

No algebraic simplification: retain every double operation and float store.
Reject calls, branches, integer x87 operations and incoming x87 operands.
Only functions_0015.c is affected; never relift or rebuild all guest code.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def generate():
    source = (ROOT / 'generated/fmodex/functions_0015.c').read_text()
    body = source.split('void sub_0A04DC08(void) {', 1)[1].split('\nvoid ', 1)[0]
    assert not re.search(r'RECOMP_CALL|ICALL|goto |fp_push_i64|fp_to_int', body)
    lines = ['/* Produced by tools/fmod_native_dct.py; operation order is intentional. */',
             'static void native_dct(void)', '{',
             '    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx;',
             '    uint32_t _flag_a = 0, _flag_b = 0, _flag_k = FK_NONE, _cf = 0;',
             '    union { float f; uint32_t u; } temp[64];',
             '    double x0, x1, x2, x3, x4, x5, x6, x7;']
    depth = 0

    def slots(s):
        def slot(m):
            i = depth - 1 - int(m[1])
            assert 0 <= i < 8, (s, depth)
            return f'x{i}'
        return re.sub(r'_st\[(\d+)\]', slot, s)

    for raw in body.splitlines():
        s = raw.split('/*', 1)[0].strip()
        if not s or s == '}' or s.startswith(('uint32_t ', 'int ', 'RECOMP_', 'L_', 'PUSH32(', 'ebp =', 'esp =')):
            continue
        if s.startswith('extern ') or 'void_cryo_fmod_dct' in s:
            continue
        if s.startswith('fp_push('):
            expr = slots(s[len('fp_push('):-2])
            s = f'x{depth} = (double)({expr});'
            depth += 1
            assert depth <= 8
        elif 'fp_pop()' in s:
            if 'g_st_i64' in s:
                s = s.split('; g_st_i64', 1)[0].lstrip('{ ') + ';'
                s = slots(s)
                depth -= 1
            else:
                top = f'x{depth-1}'
                depth -= 1
                assert depth >= 0
                s = slots(s.replace('fp_pop()', top))
        elif s.startswith('fp_xch('):
            i = int(s[len('fp_xch('):-2])
            s = f'{{ double swap = {slots("_st[0]")}; {slots("_st[0]")} = {slots(f"_st[{i}]")}; {slots(f"_st[{i}]")} = swap; }}'
        else:
            s = slots(s)
        s = re.sub(r'\*\(float\*\)ADDR\(ebp \+ \(-0x([0-9A-Fa-f]+)\)\)', lambda m: f'temp[{int(m[1],16)//4-1}].f', s)
        s = re.sub(r'\*\(float\*\)&MEM32\(ebp \+ \(-0x([0-9A-Fa-f]+)\)\)', lambda m: f'temp[{int(m[1],16)//4-1}].f', s)
        s = re.sub(r'MEM32\(ebp \+ \(-0x([0-9A-Fa-f]+)\)\)', lambda m: f'temp[{int(m[1],16)//4-1}].u', s)
        s = re.sub(r'MEM32\(ebp \+ (0x[0-9A-Fa-f]+)\)', lambda m: f'ARG({int(m[1],16)//4-2})', s)
        s = re.sub(r'\besp\b', '(g_esp - 4u)', s)
        assert not re.search(r'\bebp\b|\besp\b|fp_|_st|g_st_i64', s), s
        if not re.fullmatch(r'x(\d+) = x\1;', s):
            lines.append('    ' + s)
    assert depth == 0
    lines += ['    g_eax = eax; g_ecx = ecx; g_edx = edx;',
              '    g_flag_a = _flag_a; g_flag_b = _flag_b; g_flag_k = _flag_k; g_flag_cf = _cf;',
              '    g_esp += 4;', '}']
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    target = ROOT / 'android/host/cryo_fmod_dct.inc'
    target.write_text(generate())
    print(target)
