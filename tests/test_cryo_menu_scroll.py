import os
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
ZIG = os.environ.get("ZIG", "zig")

host = (ROOT / "android/host/cryo_cheats.c").read_text(encoding="utf-8")
assert 'script_float("map_loaded", &menu_map_loaded_index, &map_loaded)' in host
assert "menu_scroll_snapshot(page," in host
assert "if (page == CRYO_MENU_PAGE_SAVE) menu_scroll_write(4, 0.f);" in host
assert "cryo_menu_scroll_maximum(page, menu_scroll_route" in host
assert "menu_scroll_value_index" not in host
print("PASS host wiring resolves page once and keeps route caches separate")
with tempfile.TemporaryDirectory(prefix="cryo-menu-scroll-") as temp:
    exe = pathlib.Path(temp) / "menu_scroll_test.exe"
    subprocess.run([
        ZIG, "cc", "-target", "x86_64-windows-gnu", "-std=c11", "-O2",
        "-I", str(ROOT / "android/host"),
        str(ROOT / "android/host/cryo_menu_scroll.c"),
        str(ROOT / "tests/cryo_menu_scroll_test.c"), "-lm", "-o", str(exe),
    ], check=True, cwd=ROOT)
    subprocess.run([str(exe)], check=True, cwd=ROOT)
