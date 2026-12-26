"""Test in-memory menu patches against the PC and CRYO_GAME_SCRIPTS copies."""
import argparse
import os
import re
from pathlib import Path
import shutil
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_GAME = Path("C:/Games/Cryostasis")
DEFAULT_PHONE = ROOT/'build/test-tmp/cryo128/devscripts/Scripts'


def scripts_root(path):
    path = Path(path)
    if (path / "menu/menu_options.s").is_file():
        return path
    if (path / "Data/Scripts/menu/menu_options.s").is_file():
        return path / "Data/Scripts"
    raise FileNotFoundError(f"menu scripts not found under {path}")


def stage(root, destination):
    target = destination / "Data/Scripts"
    shutil.copytree(root, target)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--phone-scripts", type=Path,
                        default=Path(os.environ.get("CRYO_GAME_SCRIPTS", DEFAULT_PHONE)))
    args = parser.parse_args()
    pc = scripts_root(args.game)
    phone = scripts_root(args.phone_scripts)
    config_source = (ROOT / "android/host/cryo_config.c").read_text(encoding="utf-8")
    config_keys = re.findall(r'^        \{ "(port_\w+)", ', config_source, re.M)
    if len(config_keys) != 13 or len(set(config_keys)) != 13:
        parser.error(f"config.cfg defaults: expected 13 different port settings, found {config_keys}")
    ru_menu = phone / "text/RU/interface/menu.cfg"
    if not ru_menu.is_file():
        parser.error(f"Russian menu.cfg not found: {ru_menu}")
    anchors = {
        "game/loadsave.s": (
            b'   if (saveitem < 0)\n   {\n      str_ax = "quicksave"\n'
            b'      if (saveitem < -2)\n         str_ax = "autosave"\n   }\n'
            b'   if (saveitem >= 0)\n   {\n      if (saveitem > 19) exit\n',
        ),
        "menu/menu_saveload.s": (
            b"   menu_state_max = 0.5\n   call GetAutosaveSpace\n   ax = AutosavesCount - 7\n",
        ),
        "menu/menu.s": (
            b'main_logo.tga"\n   render_pic\n   simpletexture "TEXTURE_TEXT_PATH\\diary.tga"',
            b'main_logo.tga"\n   render_pic\n   color_rgba _color_black_faded',
            b"      //_call AudioStop\n      call Reset_System_Settings\n"),
        "game/thermodynamic.s": (
            b"SetRenderParams(gui_name,-12.9,-9,-40,45,0.24,-0.23,0.01)",
            b"SetRenderParams(gui_name,-13.9,-9.4,-40,45,0.24,-0.23,0.01)",
            b"indicator_transform(-13.9,-9.4,0.6,2)",
            b"indicator_transform(-12.9,-9,0.8,2)"),
        "description/weapon.cfg": (b"wp_movex = -13.9", b"wp_movey = -9.4"),
    }
    for relative, needles in anchors.items():
        pc_text = (pc / relative).read_bytes().replace(b"\r\n", b"\n")
        phone_text = (phone / relative).read_bytes().replace(b"\r\n", b"\n")
        for needle in needles:
            if pc_text.count(needle) != 1 or phone_text.count(needle) != 1:
                raise AssertionError(f"script anchor mismatch: {relative}: {needle!r}")
    print("PC and phone script patch anchors match")
    # The script source trees are read-only; tests run against isolated copies.
    with tempfile.TemporaryDirectory(prefix="cryo-menu-patch-") as temporary:
        temp = Path(temporary)
        exe = temp / "cryo_menu_patch_test.exe"
        fragments = temp / "fragments"
        fragments.mkdir()
        zig = shutil.which("zig")
        if not zig:
            parser.error("zig is required for the native PC patch test")
        command = [zig, "cc", "-target", "x86_64-windows-gnu", "-std=gnu11", "-O2", "-Wall", "-Wextra",
                   "-I" + str(ROOT / "android/host"), str(ROOT / "tests/cryo_menu_patch_test.c"),
                   str(ROOT / "android/host/cryo_menu_patch.c"),
                   str(ROOT / "android/host/cryo_menu_back.c"), "-o", str(exe)]
        subprocess.run(command, check=True)
        for label, source in (("PC", pc), ("phone", phone)):
            game = temp / label
            stage(source, game)
            print(f"Testing {label} script copy: {source}", flush=True)
            subprocess.run([str(exe), str(game), str(fragments), str(ru_menu)], check=True)
    print("PASS Video rows: light and FPS together in RU/EN, distinct script variables and SaveConfig")
    print("PASS menu script patch anchors, RU/EN gyro and touch rows, LF/CRLF round-trip and both script copies")


if __name__ == "__main__":
    main()
