"""Offline build-copy tests; all source inputs and PE images remain read-only."""
from pathlib import Path
import argparse
import re
import sys
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import loadw_sites as lw


def main():
    global ROOT
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    ROOT = parser.parse_args().root.resolve()
    cases = {"ffd0": 2, "ff15f44a8608": 6, "ff542404": 4,
             "ff94b578563412": 7, "ff14b578563412": 7,
             "ff10": 2, "ff5008": 3, "ff9078563412": 6,
             "67ff16ffff": 5, "66e8ffff": 4, "e800000000": 5}
    for data, expected in cases.items():
        assert lw.call_length(bytes.fromhex(data)) == expected
    for data in ("90", "ffe0", "ff1578"):
        try:
            lw.call_length(bytes.fromhex(data))
        except (ValueError, IndexError):
            pass
        else:
            raise AssertionError("accepted invalid CALL: " + data)
    import capstone
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    total = units = 0
    for source in sorted((ROOT / "generated").glob("*/functions_*.c")):
        image, iats = lw.module_image(str(ROOT.resolve()), source.parent.name)
        text = source.read_text()
        changed, count = lw.annotate(text, image, iats)
        if not count:
            assert changed == text
            continue
        units += 1; total += count
        assert changed.startswith('#include "cryo_loadw_site.h"\n')
        # Removing only wrappers/header must recover byte-identical input text.
        recovered = changed.split("\n", 1)[1]
        recovered = re.sub(r"CRYO_LW_CALL\((RECOMP_ICALL(?:_P)?\(.*\)), 0x[0-9A-F]{8}u\);", r"\1;", recovered)
        assert recovered == text, source
        for match in re.finditer(r"CRYO_LW_CALL\(.*?, 0x([0-9A-F]{8})u\); /\* 0x([0-9A-Fa-f]+): call", changed):
            ret, va = (int(match.group(i), 16) for i in (1, 2))
            off = image.offset(va - image.base)
            instruction = next(md.disasm(image.data[off:off+16], va, count=1))
            assert instruction.mnemonic == "call" and va + instruction.size == ret, (source, match.group())
    image, iats = lw.module_image(str(ROOT.resolve()), "cryostasis")
    assert {0x08864AF4, 0x08864AEC} <= iats
    sample = (ROOT / "generated/cryostasis/functions_0000.c").read_text()
    changed, _ = lw.annotate(sample, image, iats)
    assert "CRYO_LW_CALL(RECOMP_ICALL(edi), 0x004F350Cu)" in changed
    assert "CRYO_LW_CALL(RECOMP_ICALL(ebx), 0x004F3514u)" in changed
    assert lw.annotate(changed, image, iats) == (changed, 0)
    print("PASS loadW build copies:", total, "CALL sites in", units,
          "units; original operations recovered exactly; all lengths independently checked with Capstone")


if __name__ == "__main__":
    main()
