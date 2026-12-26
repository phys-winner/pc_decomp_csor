"""Insert P2d's unequal-key scan in build copies; reject executable source drift."""
from pathlib import Path
import re

ANCHOR = 'L_004CEDD4:\n'
TAIL = 'L_004CEE1C:'
END = 'L_004CEE23:'
HEAD = """L_004CEDD4:
    _flag_a = (uint32_t)(MEM32(edx * 4 + 0x1B91F38)); _flag_b = (uint32_t)(edi);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    if (CMP_NE(_flag_a, _flag_b)) goto L_004CEE1C;
"""
SEAM = """    /* P2D_SEAM_BEGIN: integer scan only; no guest call or FP boundary. */
    {
        int _p2d_done;
        RECOMP_REGS_OUT();
        g_flag_k = _flag_k; g_flag_a = _flag_a;
        g_flag_b = _flag_b; g_flag_cf = _cf;
        _p2d_done = cryo_load_point_scan();
        RECOMP_REGS_IN();
        RECOMP_FLAGS_IN();
        if (_p2d_done && edx == esi) goto L_004CEE23;
    }
    /* P2D_SEAM_END */
"""


def executable(code):
    # x87_locals strips redundant explanatory CMP comments.
    return ' '.join(re.sub(r'/\*.*?\*/', '', code, flags=re.S).split())


def insert(text: bytes, root: Path) -> bytes:
    source = text.decode('utf-8').replace('\r\n', '\n')
    if any(source.count(label) != 1 for label in (ANCHOR, TAIL+'\n', END+'\n')):
        raise ValueError('P2d point scan seam missing or ambiguous')
    begin = source.index(ANCHOR)
    head_end = source.index('L_004CEDDD:', begin)
    tail_begin = source.index(TAIL, head_end)
    end = source.index(END, tail_begin)
    native = (root / 'android/native/load_point_scan.c').read_text(encoding='utf-8')
    oracle = native.split('/* P2D_ORACLE_BEGIN */\n')[1].split('/* P2D_ORACLE_END */')[0]
    if executable(source[begin:head_end]) != executable(HEAD) or executable(source[tail_begin:end]) != executable(oracle):
        raise ValueError('P2d point scan changed; re-prove the kernel')
    at = begin + len(ANCHOR)
    source = source[:at] + SEAM + source[at:]
    return ('int cryo_load_point_scan(void);\n' + source).encode('utf-8')
