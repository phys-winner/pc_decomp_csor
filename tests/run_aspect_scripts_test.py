#!/usr/bin/env python3
"""Run production script-view patches against the PC Cryostasis scripts."""
import difflib
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
GAME_SCRIPTS = Path(os.environ.get("CRYO_GAME_SCRIPTS", "C:/Games/Cryostasis/Data/Scripts"))
OUTPUT_ROOT = Path(os.environ.get("CRYO_SCRIPT_PREVIEWS", ROOT / "build/cryo-menu-aspect-script-previews"))
ASPECTS = {
    "4_3": (1600, 1200),
    "16_10": (1920, 1200),
    "16_9": (1920, 1080),
    "2_198": (2198, 1000),
    "2_4": (2400, 1000),
    "5_4": (1500, 1200),
}
SCRIPTS = [
    ("game/thermodynamic.s", "Data/Scripts/game/thermodynamic.s", "aspect"),
    ("description/weapon.cfg", "Data/Scripts/description/weapon.cfg", "aspect"),
    ("game/indicator.s", "Data/Scripts/game/indicator.s", "aspect"),
    ("menu/menu_options.s", "Data/Scripts/menu/menu_options.s", "aspect"),
    ("menu/menu_credits.s", "Data/Scripts/menu/menu_credits.s", "aspect"),
    ("gui/gui.cfg", "Data/Scripts/gui/gui.cfg", "aspect"),
    ("menu/menu.s", "Data/Scripts/menu/menu.s", "aspect"),
    ("menu/menu_saveload.s", "Data/Scripts/menu/menu_saveload.s", "aspect"),
    ("gui/video.cfg", "Data/Scripts/gui/video.cfg", "aspect"),
    ("init.cfg", "Data/Scripts/init.cfg", "init"),
    ("gfx/shells.gfx", "Data/Scripts/gfx/shells.gfx", "gfx"),
]
ALWAYS_GAUGE_STATEMENT_DELTAS = {"game/indicator.s": 32}
ALWAYS_GAUGE_EDITS = {
    "game/thermodynamic.s": 4,
    "description/weapon.cfg": 2,
    "game/indicator.s": 2,
}
EXPECTED_EDIT_COUNTS = {
    "game/thermodynamic.s": 4,
    "description/weapon.cfg": 2,
    "game/indicator.s": 2,
    "menu/menu_options.s": 0,
    "menu/menu_credits.s": 0,
    "gui/gui.cfg": 9,
    "menu/menu.s": 5,
    "menu/menu_saveload.s": 1,
    "gui/video.cfg": 2,
}
# Pages whose one-draw background shader becomes a bound texture (wider than 4:3 only).
BACKGROUND_PAGES = {"menu/menu.s": 7, "menu/menu_saveload.s": 2, "menu/menu_options.s": 7, "menu/menu_credits.s": 1}
EXPECTED_STATEMENT_DELTAS = {
    "game/indicator.s": 32,
    "gui/gui.cfg": 16,
    "menu/menu.s": 36,
    "menu/menu_saveload.s": 4,
    "gui/video.cfg": 10,
}
EXPECTED_ADDED_WHITE_SIMPLETEXTURES = {
    "gui/gui.cfg": 2,
    "menu/menu.s": 3,
    "menu/menu_saveload.s": 1,
    "gui/video.cfg": 1,
}


def linux_path(path):
    path = Path(path).resolve()
    if os.name != "nt":
        return str(path)
    if path.drive.lower() == "c:":
        return "/mnt/c/" + path.as_posix()[3:]
    if path.drive.lower() == "d:" and Path("C:/disk_d").is_dir():
        return "/mnt/c/disk_d/" + path.as_posix()[3:]
    return "/mnt/" + path.drive[0].lower() + "/" + path.as_posix()[3:]


def statement_count(data):
    count = 0
    for raw in data.decode("latin1").splitlines():
        line = raw.strip()
        if not line or line.startswith("//") or line.startswith("/*") or line.startswith("*"):
            continue
        line = re.sub(r"//.*$", "", line).strip()
        if not line or line in ("{", "}", "};"):
            continue
        count += line.count(";") if ";" in line else 1
    return count


def validate_output(relative, original, output, changed, edits, aspect_name):
    if b"\0" in output or b"%s" in output or b"\\n   color 0,0,0" in output:
        raise AssertionError(f"{aspect_name}/{relative}: NUL, unexpanded format or malformed injected clear")
    for number, line in enumerate(output.splitlines(), 1):
        stripped = line.strip()
        if stripped in {"r", "w"}:
            raise AssertionError(f"{aspect_name}/{relative}:{number}: stray token {stripped!r}")
    if output.count(b'"') % 2:
        raise AssertionError(f"{aspect_name}/{relative}: unbalanced quote after editing")
    is_aspect_script = relative in EXPECTED_EDIT_COUNTS
    if is_aspect_script:
        width, height = ASPECTS[aspect_name]
        expected = (EXPECTED_EDIT_COUNTS[relative] if width * 3 != height * 4
                    else ALWAYS_GAUGE_EDITS.get(relative, 0))
        if width * 3 > height * 4:
            expected += BACKGROUND_PAGES.get(relative, 0)
        if edits != expected:
            raise AssertionError(f"{aspect_name}/{relative}: got {edits} aspect edits; expected {expected}")
    width, height = ASPECTS[aspect_name]
    if width * 3 != height * 4:
        added_lines = [line[2:] for line in difflib.ndiff(
            original.decode("latin1").splitlines(), output.decode("latin1").splitlines())
            if line.startswith("+ ")]
        if any(line.strip() == 'texture "gfx\\white.bmp"' for line in added_lines):
            raise AssertionError(f"{aspect_name}/{relative}: injected black fill uses texture, not simpletexture")
        expected_white = EXPECTED_ADDED_WHITE_SIMPLETEXTURES.get(relative, 0)
        added_white = sum(line.strip() == 'simpletexture "gfx\\white.bmp"' for line in added_lines)
        if added_white != expected_white:
            raise AssertionError(f"{aspect_name}/{relative}: added {added_white} white simpletextures, expected {expected_white}")
        if relative in ("menu/menu.s", "menu/menu_saveload.s"):
            original_clear = (
                b'color_rgba 0, 0, 0, 255\r\n'
                b'   texture "gfx\\white.bmp"\r\n'
                b'   2drect 0, 0, 1024, 768\r\n   render_pic')
            if output.count(original_clear) != original.count(original_clear):
                raise AssertionError(f"{aspect_name}/{relative}: widened original clear was not restored byte-for-byte")
    delta = statement_count(output) - statement_count(original)
    expected_delta = (EXPECTED_STATEMENT_DELTAS.get(relative, 0) if width * 3 != height * 4
                      else ALWAYS_GAUGE_STATEMENT_DELTAS.get(relative, 0))
    if relative == "menu/menu.s" and width * 3 < height * 4:
        expected_delta = 18
    # Script substitutions and the separate QA replacements must not add/remove statements.
    if delta != expected_delta:
        raise AssertionError(f"{aspect_name}/{relative}: statement count delta {delta}, expected {expected_delta}")
    if relative == "menu/menu.s" and width > height * 4 / 3:
        section = re.search(rb'procedure RenderMenu_Background\s*\{(.*?)\}', output, re.S)
        if not section:
            raise AssertionError(f"{aspect_name}/{relative}: background procedure missing")
        body = section.group(1)
        if b"current_shader \"Background_" in output:
            raise AssertionError(f"{aspect_name}/{relative}: a one-draw shader would leave the book white")
        if body.count(b"render_pic") != 3:
            raise AssertionError(f"{aspect_name}/{relative}: expected two bands and the book")
        if b"tx_mapping.x1 = 0.984375" not in body or b"tx_mapping.x2 = 0.984375" not in body or b"2drect 0, 0, 1024, 768" not in body:
            raise AssertionError(f"{aspect_name}/{relative}: centered book or edge-surface side bands missing")
    if changed != (output != original):
        raise AssertionError(f"{aspect_name}/{relative}: changed flag mismatch")


def main():
    OUTPUT_ROOT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cryo-aspect-scripts-") as temp:
        temp = Path(temp)
        exe = temp / "aspect_script_test"
        prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
        compiler = "gcc" if os.name == "nt" else "cc"
        subprocess.run(prefix + [
            compiler, "-std=c11", "-D_GNU_SOURCE", "-O2", "-Wall", "-Wextra", "-Werror",
            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
            linux_path(ROOT / "tests/aspect_script_test.c"), "-lm", "-o", linux_path(exe),
        ], check=True)
        for aspect_name, (width, height) in ASPECTS.items():
            run_env = os.environ.copy()
            run_env["CRYO_MENU_BG"] = "sides"
            out_root = OUTPUT_ROOT / aspect_name
            out_root.mkdir(parents=True, exist_ok=True)
            for short, relative, mode in SCRIPTS:
                source = GAME_SCRIPTS / short
                original = source.read_bytes()
                input_path = temp / "input.script"
                output_path = temp / "output.script"
                input_path.write_bytes(original)
                result = subprocess.run(prefix + [
                    linux_path(exe), str(width), str(height), linux_path(input_path), relative,
                    linux_path(output_path), mode,
                ], check=True, capture_output=True, text=True, env=run_env)
                edit_counts = [int(value) for value in result.stdout.strip().split()]
                if len(edit_counts) != 2:
                    raise AssertionError(f"{aspect_name}/{relative}: malformed harness result {result.stdout!r}")
                output = output_path.read_bytes()
                validate_output(short, original, output, output != original, edit_counts[1], aspect_name)
                if output != original:
                    dest = out_root / "Data/Scripts" / short
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    dest.write_bytes(output)
                    diff_path = out_root / (short.replace("/", "__") + ".diff")
                    before = original.decode("latin1").splitlines(keepends=True)
                    after = output.decode("latin1").splitlines(keepends=True)
                    diff = difflib.unified_diff(before, after,
                        fromfile=f"original/Data/Scripts/{short}",
                        tofile=f"edited/Data/Scripts/{short}")
                    diff_path.write_text("".join(diff), encoding="latin1", newline="")
            print(f"{aspect_name} ({width}x{height}): script patch output validated")

        thermo = GAME_SCRIPTS / "game/thermodynamic.s"
        original = thermo.read_bytes()
        input_path, output_path = temp / "gauge-input.script", temp / "gauge-output.script"
        input_path.write_bytes(original)
        command = prefix + [linux_path(exe), "1920", "1080", linux_path(input_path),
                           "Data/Scripts/game/thermodynamic.s", linux_path(output_path), "aspect"]
        default_env = os.environ.copy()
        default_env.pop("PORT_OPTION_GAUGE_Y", None)
        default_env.pop("CRYO_GAUGE_POS", None)
        subprocess.run(command, check=True, capture_output=True, text=True, env=default_env)
        default_text = output_path.read_bytes()
        # 16:9: half width 12.4264*16/9 = 22.0914; dial flush left = 2.40 units inside.
        def numbers(pattern, text):
            found = re.findall(pattern, text)
            if len(found) != 1:
                raise AssertionError(f"{pattern!r}: {len(found)} matches")
            return [float(v) for v in (found[0] if isinstance(found[0], tuple) else (found[0],))]

        def close(got, want, what):
            if len(got) != len(want) or any(abs(g - w) > 2e-3 for g, w in zip(got, want)):
                raise AssertionError(f"{what}: {got} != {want}")

        num = rb"(-?[0-9.]+)"
        indicator = GAME_SCRIPTS / "game/indicator.s"
        weapon = GAME_SCRIPTS / "description/weapon.cfg"

        def gauge(setting, x, y, large_dy):
            outputs = {}
            for name, path in (("game/thermodynamic.s", thermo), ("game/indicator.s", indicator),
                               ("description/weapon.cfg", weapon)):
                input_path.write_bytes(path.read_bytes())
                subprocess.run(prefix + ["env", *setting, linux_path(exe), "1920", "1080", linux_path(input_path),
                                         "Data/Scripts/" + name, linux_path(output_path), "aspect"],
                               check=True, capture_output=True, text=True, env=default_env)
                outputs[name] = output_path.read_bytes()
            text = outputs["game/thermodynamic.s"]
            if (b"indicator_transform(port_gauge_x,port_gauge_model_y,0.6,2)" not in text or
                b"indicator_transform(port_gauge_large_x,port_gauge_large_y,0.8,2)" not in text or
                b"SetRenderParams(gui_name,port_gauge_x,port_gauge_model_y" not in text or
                b"SetRenderParams(gui_name,port_gauge_large_x,port_gauge_large_y" not in text):
                raise AssertionError(f"{setting}: temperature gauge anchors are not live script variables")
            text = outputs["game/indicator.s"]
            close(numbers(rb"port_gauge_x = " + num, text), [x], f"{setting} frame x")
            close(numbers(rb"port_gauge_large_x = " + num, text), [x + 1], f"{setting} frame large x")
            if setting and setting[0].startswith("CRYO_GAUGE_POS="):
                close(numbers(rb"port_gauge_model_y = " + num, text), [y], f"{setting} QA y")
                close(numbers(rb"port_gauge_large_y = " + num, text), [y + large_dy], f"{setting} QA large y")
            elif (b"port_gauge_model_y = port_gauge_y / 50" not in text or
                  b"port_gauge_model_y *= 12.4264" not in text or
                  b"port_gauge_large_y += port_gauge_model_y" not in text):
                raise AssertionError(f"{setting}: slider cvar is not used for per-frame gauge placement")
            if len(re.findall(rb"call indicator_size\r?\n  call port_gauge_place", text)) != 1:
                raise AssertionError("the dial is not placed every frame")
            text = outputs["description/weapon.cfg"].replace(b"\r\n", b"\n")
            if f"   wp_movex = {x:.6f}\n   wp_movey = {y:.6f}\n   wp_movez = -40\n".encode() not in text:
                raise AssertionError(f"{setting}: weapon.cfg does not start at the selected position")

        subprocess.run(command, check=True, capture_output=True, text=True, env=default_env)
        edge = -(12.4264 * 1920 / 1080 - 2.40)
        gauge([], edge, -9.4, 0.4)
        gauge(["CRYO_GAUGE_POS=-14,-8.25"], -14.0, -8.25, 0.3511)

        missing_source = thermo.read_bytes()
        missing_anchor = b"indicator_transform(-13.9,-9.4,0.6,2)"
        if missing_source.count(missing_anchor) != 1:
            raise AssertionError("thermodynamic missing-anchor test anchor is not unique")
        missing_source = missing_source.replace(missing_anchor, b"indicator_transform(-13.9,-9.3,0.6,2)")
        missing_input, missing_output = temp / "gauge-missing-input.script", temp / "gauge-missing-output.script"
        missing_input.write_bytes(missing_source)
        missing_result = subprocess.run(prefix + [linux_path(exe), "1920", "1080", linux_path(missing_input),
            "Data/Scripts/game/thermodynamic.s", linux_path(missing_output), "missing"],
            check=True, capture_output=True, text=True, env=default_env)
        if missing_output.read_bytes() != missing_source:
            raise AssertionError("missing gauge anchor did not serve the original script bytes")
        warnings = [line for line in missing_result.stderr.splitlines()
                    if line.startswith("[gauge] script anchor missing; original served:")]
        if len(warnings) != 1:
            raise AssertionError(f"missing gauge anchor emitted {len(warnings)} warning lines")

        menu = GAME_SCRIPTS / "menu/menu.s"
        menu_input = temp / "bg-input.script"
        menu_output = temp / "bg-output.script"
        menu_input.write_bytes(menu.read_bytes())
        subprocess.run(prefix + ["env", "CRYO_MENU_BG=stretch", linux_path(exe), "2400", "1000", linux_path(menu_input),
                           "Data/Scripts/menu/menu.s", linux_path(menu_output), "aspect"],
                       check=True, capture_output=True, text=True)
        bg_text = menu_output.read_bytes()
        if (b"2drect -409.6000, 0.0000, 1843.2000, 768.0000" not in bg_text or
            b"tx_mapping.x1 = 0.984375" in bg_text):
            raise AssertionError("CRYO_MENU_BG=stretch did not preserve the legacy stretched rectangle")
        print("Gauge percent/default/override and CRYO_MENU_BG stretch/sides checks passed")
    print(f"Script outputs/diffs: {OUTPUT_ROOT}")


if __name__ == "__main__":
    main()
