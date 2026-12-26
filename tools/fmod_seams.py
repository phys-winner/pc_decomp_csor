"""Preserve FMOD's AAudio output and six native kernels (twelve exact insertions).

Each seam records pristine lifted text and its replacement, including the
original fallback. No fuzzy matching: generator drift must be reviewed.
Both LF and CRLF files are supported without rewriting other bytes. All
anchors are validated before applying anything; an already applied tree is
not written, preserving mtimes and the build's content-based object cache.

Usage: python tools/fmod_seams.py --apply [generated/fmodex]
       python tools/fmod_seams.py --check [generated/fmodex]
"""
import argparse
from dataclasses import dataclass
from pathlib import Path
import sys

DEFAULT_DIR = Path(__file__).resolve().parents[1] / "generated/fmodex"


@dataclass(frozen=True)
class Seam:
    name: str
    filename: str
    original: str
    replacement: str


SEAMS = (
    Seam("whole-loop reverb entry (sub_0A020CE9)", "functions_0009.c",
         "L_0A02104F:\n", '    { extern int void_cryo_fmod_revfull(uint32_t*);\n      uint32_t r[12]={eax,ecx,edx,ebx,esp,esi,edi,ebp,0,0,0,0};\n      if (void_cryo_fmod_revfull(r)) {\n        eax=r[0]; ecx=r[1]; edx=r[2]; ebx=r[3]; esp=r[4]; esi=r[5]; edi=r[6]; ebp=r[7];\n        _flag_k=r[8]; _flag_a=r[9]; _flag_b=r[10]; _cf=r[11];\n        goto L_0A021831;\n      } }\nL_0A02104F:\n'),
    Seam("stereo PCM16 interpolation batch (sub_0A081614)", "functions_0027.c",
         'L_0A081670:\n',
         '    { extern int void_cryo_fmod_ssemix(uint32_t*, uint32_t*, uint32_t*, uint32_t*, uint32_t, uint32_t, uint32_t);\n      void_cryo_fmod_ssemix(&eax, &esi, &edi, &ecx, ebx, edx, esp); }\nL_0A081670:\n'),
    Seam(
        "scoped final PCM16 headroom probe (sub_0A026123)", "functions_0010.c",
        """void sub_0A026123(void) {
    uint32_t _cf = 0;
""",
        """void sub_0A026123(void) {
    extern void void_cryo_fmod_prepack(void);
    void_cryo_fmod_prepack();
    uint32_t _cf = 0;
""",
    ),
    # The host implementation documents this pre-existing output seam. Keep
    # its insertion here so production lifts and checks share one source.
    Seam(
        "AAudio output description (sub_0A00B7A2)", "functions_0002.c",
        """L_0A00B7A2:
    PUSH32(esp, esi); /* 0x0A00B7A2: push esi */
""",
        """L_0A00B7A2:
    /* Native AAudio output (android/host/cryo_fmod_output.c). CRYO_FMOD_OUTPUT=dsound runs the body below. */
    { extern int void_cryo_fmod_output_description(void); RECOMP_REGS_OUT();
      if (void_cryo_fmod_output_description()) { RECOMP_REGS_IN(); { RECOMP_REGS_OUT(); return; } } }
    PUSH32(esp, esi); /* 0x0A00B7A2: push esi */
""",
    ),
    Seam(
        'allpass entry (sub_0A020CE9)', "functions_0009.c",
        """L_0A021244:
    ecx = MEM32(eax + 0x8); /* 0x0A021244: mov ecx, dword ptr [eax + 8] */
""",
        """L_0A021244:
    extern int cryo_fmod_reverb_mode;
    extern int void_cryo_fmod_reverb(uint32_t, uint32_t, uint32_t*, uint32_t*, uint32_t*, uint32_t*);
    extern void void_cryo_fmod_reverb_check(uint32_t, uint32_t, uint32_t, uint32_t);
    if (cryo_fmod_reverb_mode && void_cryo_fmod_reverb(esi, ebp, &eax, &ecx, &edx, &ebx)) {
        _flag_a = 1; _flag_b = 1; _flag_k = FK_DEC; _cf = 0;
        goto L_native_after_allpass;
    }
    ecx = MEM32(eax + 0x8); /* 0x0A021244: mov ecx, dword ptr [eax + 8] */
""",
    ),
    Seam(
        'allpass continuation (sub_0A020CE9)', "functions_0009.c",
        """L_0A021281:
    eax = MEM32(esi + 0x550); /* 0x0A021281: mov eax, dword ptr [esi + 0x550] */
""",
        """    if (cryo_fmod_reverb_mode) void_cryo_fmod_reverb_check(eax, ecx, edx, ebx);
L_native_after_allpass:
L_0A021281:
    eax = MEM32(esi + 0x550); /* 0x0A021281: mov eax, dword ptr [esi + 0x550] */
""",
    ),
    Seam(
        "butterfly entry (sub_0A020CE9)", "functions_0009.c",
        """L_0A0214C9:
    eax = MEM32(esi + 0x1F0); /* 0x0A0214C9: mov eax, dword ptr [esi + 0x1f0] */
""",
        """L_0A0214C9:
    extern int void_cryo_fmod_butterfly(uint32_t state);
    extern void void_cryo_fmod_butterfly_check(void);
    if (void_cryo_fmod_butterfly(esi)) goto L_native_after_butterfly;
    eax = MEM32(esi + 0x1F0); /* 0x0A0214C9: mov eax, dword ptr [esi + 0x1f0] */
""",
    ),
    Seam(
        "butterfly verification/continuation (sub_0A020CE9)", "functions_0009.c",
        """    { float _v = (float)fp_pop(); *(float*)ADDR(eax + 0x5C) = _v; } /* 0x0A021689: fstp dword ptr [eax + 0x5c] */
    eax = MEM32(esi + 0x1F4); /* 0x0A02168C: mov eax, dword ptr [esi + 0x1f4] */
""",
        """    { float _v = (float)fp_pop(); *(float*)ADDR(eax + 0x5C) = _v; } /* 0x0A021689: fstp dword ptr [eax + 0x5c] */
    void_cryo_fmod_butterfly_check();
L_native_after_butterfly:
    eax = MEM32(esi + 0x1F4); /* 0x0A02168C: mov eax, dword ptr [esi + 0x1f4] */
""",
    ),
    Seam(
        "stereo biquad entry (sub_0A029651)", "functions_0011.c",
        """L_0A029861:
    edi = MEM32(ebp + 0xC); /* 0x0A029861: mov edi, dword ptr [ebp + 0xc] */
""",
        """L_0A029861:
    extern int void_cryo_fmod_biquad(uint32_t, uint32_t, uint32_t, uint32_t);
    extern void void_cryo_fmod_biquad_check(void);
    if (void_cryo_fmod_biquad(esi, ebx, MEM32(ebp + 0xC), MEM32(ebp + 0x10))) {
        ecx = MEM32(ebp + 0x10);
        edx = ebx - MEM32(ebp + 0xC);
        eax = MEM32(ebp + 0xC) + 4u + ecx * 8u;
        _flag_a = ecx; _flag_b = ecx; _flag_k = FK_CMP; _cf = 0;
        goto L_0A029987;
    }
    edi = MEM32(ebp + 0xC); /* 0x0A029861: mov edi, dword ptr [ebp + 0xc] */
""",
    ),
    Seam(
        "stereo biquad verification (sub_0A029651)", "functions_0011.c",
        """    if (CMP_B(_flag_a, _flag_b)) goto L_0A02986B; /* 0x0A029981: jb 0xa02986b */
L_0A029987:
""",
        """    if (CMP_B(_flag_a, _flag_b)) goto L_0A02986B; /* 0x0A029981: jb 0xa02986b */
    void_cryo_fmod_biquad_check();
L_0A029987:
""",
    ),
    Seam(
        "stereo lowpass entry (sub_0A02CEEB)", "functions_0011.c",
        """L_0A02D044:
    eax = MEM32(esi + 0x124); /* 0x0A02D044: mov eax, dword ptr [esi + 0x124] */
""",
        """L_0A02D044:
    extern int void_cryo_fmod_lowpass(uint32_t, uint32_t, uint32_t, uint32_t);
    extern void void_cryo_fmod_lowpass_check(void);
    if (void_cryo_fmod_lowpass(esi, edi, MEM32(ebp + 0xC), MEM32(ebp + 0x10))) {
        eax = MEM32(esi + 0x12C); edx = MEM32(esi + 0x128); ecx = 0;
        _flag_a = 1; _flag_b = 1; _flag_k = FK_DEC; _cf = 0;
        goto L_0A02D86A;
    }
    eax = MEM32(esi + 0x124); /* 0x0A02D044: mov eax, dword ptr [esi + 0x124] */
""",
    ),
    Seam(
        "stereo lowpass verification (sub_0A02CEEB)", "functions_0011.c",
        """    MEM32(esi + 0x12C) = eax; /* 0x0A02D122: mov dword ptr [esi + 0x12c], eax */
    goto L_0A02D86A; /* 0x0A02D128: jmp 0xa02d86a */
""",
        """    MEM32(esi + 0x12C) = eax; /* 0x0A02D122: mov dword ptr [esi + 0x12c], eax */
    void_cryo_fmod_lowpass_check();
    goto L_0A02D86A; /* 0x0A02D128: jmp 0xa02d86a */
""",
    ),
    Seam(
        "DCT entry (sub_0A04DC08)", "functions_0015.c",
        """void sub_0A04DC08(void) {
    uint32_t _cf = 0;
""",
        """void sub_0A04DC08(void) {
    extern int void_cryo_fmod_dct(void);
    if (void_cryo_fmod_dct()) return;
    uint32_t _cf = 0;
""",
    ),
    Seam(
        "synthesis entry (sub_0A04E656)", "functions_0015.c",
        """void sub_0A04E656(void) {
    uint32_t _cf = 0;
""",
        """void sub_0A04E656(void) {
    extern int void_cryo_fmod_synth(void);
    if (void_cryo_fmod_synth()) return;
    uint32_t _cf = 0;
""",
    ),
    Seam(
        "MP3 dequantisation entry (sub_0A0506B0)", "functions_0016.c",
        """void sub_0A0506B0(void) {
    uint32_t _cf = 0;
""",
        """void sub_0A0506B0(void) {
    extern int void_cryo_fmod_mp3_dequantize(void);
    if (void_cryo_fmod_mp3_dequantize()) return;
    uint32_t _cf = 0;
""",
    ),
    Seam(
        "MP3 antialias entry (sub_0A0520F6)", "functions_0016.c",
        """void sub_0A0520F6(void) {
    uint32_t _cf = 0;
""",
        """void sub_0A0520F6(void) {
    extern int void_cryo_fmod_mp3_antialias(void);
    if (void_cryo_fmod_mp3_antialias()) return;
    uint32_t _cf = 0;
""",
    ),
    Seam(
        "MP3 hybrid filter bank entry (sub_0A052B79)", "functions_0016.c",
        """void sub_0A052B79(void) {
    uint32_t _cf = 0;
""",
        """void sub_0A052B79(void) {
    extern int void_cryo_fmod_mp3_hybrid(void);
    if (void_cryo_fmod_mp3_hybrid()) return;
    uint32_t _cf = 0;
""",
    ),
)


from fmod_loopnat_regions import SHIPPED_GAIN, gain_seam, decode_seam, route_seam
SEAMS += tuple(Seam(f'whole-loop gain {path} (sub_0A02352E)', 'functions_0010.c',
                    *gain_seam(path,start,end)) for path,start,end in SHIPPED_GAIN)
SEAMS += (Seam('whole-loop decode (sub_0A0506B0)', 'functions_0016.c', *decode_seam()),)
SEAMS += (Seam('whole-loop route (sub_0A0287C8)', 'functions_0010.c', *route_seam()),)


class SeamError(ValueError):
    """Missing or ambiguous seam; no changes have been written."""


def _plan(directory, *, checking):
    directory = Path(directory)
    contents, changed, errors = {}, set(), []
    for filename in dict.fromkeys(seam.filename for seam in SEAMS):
        try:
            contents[filename] = (directory / filename).read_bytes()
        except OSError as error:
            errors.append(f"{filename}: cannot read file: {error}")
    for seam in SEAMS:
        if seam.filename not in contents:
            errors.append(f"{seam.filename}: missing seam: {seam.name} (file unavailable)")
            continue
        raw = contents[seam.filename]
        newline = b"\r\n" if b"\r\n" in raw else b"\n"
        original = seam.original.encode("utf-8").replace(b"\n", newline)
        replacement = seam.replacement.encode("utf-8").replace(b"\n", newline)
        applied = raw.count(replacement)
        # A replacement may contain its original anchor. Count only originals
        # outside complete replacements, so duplicate/mixed copies are rejected.
        pristine = raw.replace(replacement, b"").count(original)
        if applied == 1 and pristine == 0:
            continue
        if applied == 0 and pristine == 1:
            if checking:
                errors.append(f"{seam.filename}: missing seam: {seam.name} (pristine anchor)")
            else:
                contents[seam.filename] = raw.replace(original, replacement, 1)
                changed.add(seam.filename)
            continue
        reason = "missing anchor" if applied == 0 and pristine == 0 else "ambiguous anchor"
        errors.append(f"{seam.filename}: {seam.name}: {reason} "
                      f"({pristine} pristine, {applied} applied matches)")
    if errors:
        raise SeamError(f"FMOD native seams failed in {directory}:\n  " + "\n  ".join(errors))
    return contents, changed


def check(directory=DEFAULT_DIR):
    """Read-only validation of every replacement, including verification tails."""
    _plan(directory, checking=True)


def apply(directory=DEFAULT_DIR):
    """Validate the entire plan, then write only files with unapplied seams."""
    contents, changed = _plan(directory, checking=False)
    paths = []
    for filename in sorted(changed):
        path = Path(directory) / filename
        path.write_bytes(contents[filename])
        paths.append(path)
    return paths


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--apply", nargs="?", type=Path, const=DEFAULT_DIR, metavar="DIR")
    mode.add_argument("--check", nargs="?", type=Path, const=DEFAULT_DIR, metavar="DIR")
    args = parser.parse_args(argv)
    try:
        if args.check is not None:
            check(args.check)
            print(f"FMOD native seams OK: {len(SEAMS)} anchors in {args.check}")
        else:
            changed = apply(args.apply)
            print(f"FMOD native seams applied: {len(changed)} files changed in {args.apply}")
    except (SeamError, OSError) as error:
        print(str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
