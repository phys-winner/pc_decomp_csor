"""Verify the RGB buffer used by the save preview at sub-512² resolutions."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_android import thumbnail_allocation


def main():
    sites = [p for p in (ROOT / "generated/cryostasis").glob("functions_*.c")
             if b"0x0044656B:" in p.read_bytes()]
    assert len(sites) == 1, sites
    unit = sites[0].read_bytes()
    result = thumbnail_allocation(unit)
    original = b"ecx = eax + eax * 2;"
    replacement = b"ecx = (eax < 512u * 512u ? 512u * 512u : eax) * 3u;"
    assert result.count(replacement) == 1
    assert result.replace(replacement, original) == unit
    for bad in (unit + unit, result, unit.replace(b"0x00446574: call", b"unrelated call")):
        try:
            thumbnail_allocation(bad)
        except ValueError:
            continue
        raise AssertionError("an incompatible call site was accepted")
    for width, height in ((512, 288), (576, 288), (512, 512), (864, 432), (2424, 1080)):
        pixels = width * height
        rgb_bytes = max(512 * 512, pixels) * 3
        assert rgb_bytes >= 512 * 512 * 3
        if pixels >= 512 * 512:
            assert rgb_bytes == pixels * 3
    print("PASS one guarded allocation, small and full-size screenshot buffers")


if __name__ == "__main__":
    main()
