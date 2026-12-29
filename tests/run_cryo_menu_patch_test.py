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


def check_ppsh_smoke(root, fragments):
    """Execute the new conditional blocks from the actual patched PPSh script."""
    original = (root / "gfx/Shots/ppsh.gfx").read_text(encoding="latin1")
    original = original[original.index("procedure GFX_Player_PPSH_Smokes"):original.index("procedure GFX_PPSH_Heat.Run")]
    script = (fragments / "ppsh_smoke.txt").read_text(encoding="latin1")

    def commands(block, quality, counter=1, spin=6):
        variables = {"port_haze": quality, "cx": counter, "gfxobj.aspeed.z": spin}
        active = [True]
        for line in block.replace("\\\n", " ").splitlines():
            line = line.strip()
            if line == "}":
                active.pop()
                continue
            if not line or line == "{":
                continue
            match = re.fullmatch(r"if \((\S+) (\S+) (\S+)\)(.*)", line)
            if match:
                name, op, rhs, line = match.groups()
                a, b = variables[name], float(rhs)
                enabled = active[-1] and {"<": a < b, ">=": a >= b, "=": a == b, "&": int(a) & int(b)}[op]
                line = line.strip()
                if not line:
                    active.append(enabled)
                    continue
                if not enabled:
                    continue
            if active[-1]:
                yield line
        assert active == [True]

    # Only the two emission sites and their opacity curves may change. In
    # particular keep every loop, velocity calculation and random draw.
    blocks = []
    restored = script
    for start, end in (('str "gfx_ppsh_smoke"', '_call AddGFXObject'),
                       ('str "gfx_ppsh_heat"', 'loop L'),
                       ('procedure GFX_PPSH_Smoke.Draw', '2dscale'),
                       ('procedure GFX_PPSH_Heat.Draw', '2dscale')):
        old = original.split(start)[1].split(end)[0]
        new = script.split(start)[1].split(end)[0]
        restored = restored.replace(start + new + end, start + old + end, 1)
        blocks.append(new)
    assert restored.rstrip() == original.rstrip()
    smoke, heat, *waves = blocks
    assert heat.strip().endswith("_call AddGFXObject\n      NEXT_HEAT:")
    for quality, ratio in enumerate((1, 2, 4, 4)):
        emitted = sum("exit" not in commands(smoke, quality, i) for i in range(16, 0, -1))
        assert 3 * emitted == 48 // ratio
        emitted = sum("goto NEXT_HEAT" not in commands(heat, quality, i, spin)
                      for spin in (3, 9) for i in range(6, 0, -1))
        assert emitted == 12 // ratio
        for wave, endpoints in zip(waves, ((32, 112), (0, 32))):
            curve, = (line for line in commands(wave, quality) if "triangle" in line)
            low, delta = map(int, re.search(r"triangle[ (](\d+), (\d+), -1, 0", curve).groups())
            expected = [round(255 * (1 - (1 - a / 255) ** ratio)) for a in endpoints]
            assert [low, low + delta] == expected


def check_video_presets(fragments):
    """Check the localized buttons, all three value sets and persistence."""
    saved = (fragments / "saveconfig.s").read_text(encoding="cp866")
    scripts = [(fragments / f"options_{lang}.s").read_text(encoding="cp866") for lang in ("en", "ru")]
    expected = (("Default", "Minimum", "Maximum"), ("По умолчанию", "Минимум", "Максимум"))
    for menu, labels in zip(scripts, expected):
        body = menu.split("procedure Port_VideoPreset(float preset)\n{")[1].split("\n}")[0]
        button = menu.split("procedure Port_VideoButton(")[1].split("\n}")[0]
        assert "if (SubMenu = 0)" in button and "mouse_keys & 128" in button
        assert button.index("mouse_keys = 0") < button.index("call Port_VideoPreset(preset)")
        video = menu.split("procedure Menu_Options_Video\n{")[1].split("\n}")[0]
        calls = re.findall(r'str_ax = "([^"]+)"\s+call Port_VideoButton\((\d+), (\d+), (\d+)\)', video)
        assert tuple(label for label, *_ in calls) == labels, calls
        last = 0
        for i, (_, x, w, preset) in enumerate(calls):
            assert int(preset) == i and int(x) > last and int(w) > 0
            last = int(x) + int(w)
        assert last < 1024
        maximum = int(re.search(r'menu_state_max = (\d+)\s+state_cmd = "@_sys_shadows"', video)[1])
        keys = "_sys_vdiffuse _sys_vnormal _sys_vspecular _sys_shadows _sys_anisotropy port_haze port_light_half".split()
        profiles = [(1, 0, 1, 1, 0, 1, 1), (2, 2, 2, 0, 0, 3, 2), (0, 0, 0, maximum, 1, 0, 0)]
        for index, values in enumerate(profiles):
            actions = re.search(rf'if \(preset = {index}\)\s*\{{([^}}]+)\}}', body)[1]
            assert dict(re.findall(r"(\w+) = (\d+)", actions)) == dict(zip(keys, map(str, values)))
        assert "bx = 1\n   if (preset = 1) bx = 0" in body
        written = {k: v for v, k in re.findall(r'ax = (\w+)\s+set_value "@([\w.]+)"', body)}
        targets = dict(zip(("r.diffusemap", "r.normalmap", "r.specularmap", "r.anisotropy"),
                           ("_sys_vdiffuse", "_sys_vnormal", "_sys_vspecular", "_sys_anisotropy")))
        targets.update(dict.fromkeys("r.waterreflection r.waterenvreflection r.caustic r.postglow r.fur audio_reverb".split(), "bx"))
        targets.update(dict.fromkeys("p.hardware p.fluids p.cloth r.motionblur r.cameramotionblur r.antialiasing".split(), "0"))
        targets["r.shadermodel"] = "4"
        assert written == targets and body.count("set_value") == len(targets), written
        assert body.index("call Apply_Shadow_Settings") < body.index("call Reset_System_Settings")
        assert body.index('set_value "@audio_reverb"') < body.index("call Reset_System_Settings") < body.index("call SaveConfig")
        assert body.index("call SaveConfig") < body.index('if (bx) command "v.restart"')
        assert not re.search(r"\b(?:port_fps_limit|port_aim_assist|port_gamepad_speed|port_gamma|port_fov|audio_driver)\b", body)
        for key in (*targets, "r.realshadows", "r.softshadows", "r.projectives", "port_haze", "port_light_half"):
            assert re.search(rf'str_ax = "@{re.escape(key)}"\s+call save_(int|float)', saved), key
    print("PASS video presets: three buttons in both languages, shadow cap, EAX, PhysX, Apply and SaveConfig")


def check_audio_reverb(root, fragments, zig):
    """Run the shipped menu poller and the two guards from the patched script."""
    script = (fragments / "reverb.txt").read_text(encoding="latin1")
    original = (root / "sounds/reverb.sndshader").read_text(encoding="latin1")
    guard = "  if (audio_driver > 0) if (audio_reverb = 0) rev = 0\n"
    assert script.count(guard) == 1 and script.replace(guard, "").rstrip() in original
    assert script.index("ForcedReverb>0") < script.index(guard) < script.index("_call audio.SetReverbByIndex(rev)")
    settings = (root / "menu/menu_options.s").read_text(encoding="latin1")
    assert 'ax = _sys_audio_reverb\n   set_value "@audio_reverb"' in settings
    poll = (ROOT / "android/host/cryo_cheats.c").read_text(encoding="utf-8")
    poll = poll[poll.index("static void poll_audio_reverb("):poll.index("static void poll_menu_settings(")]
    program = r"""
#include <assert.h>
#include <math.h>
#include <string.h>
static float audio_reverb;
static int missing, writes;
static int script_float(const char *n, int *i, float *v) {
    (void)i; assert(!strcmp(n, "audio_reverb")); *v=audio_reverb; return !missing;
}
static int script_set_float(const char *n, int *i, float v) {
    (void)i; assert(!missing && !strcmp(n, "audio_reverb")); ++writes; audio_reverb=v; return 1;
}
""" + poll + """
static int preset(int audio_driver, int rev, int ForcedReverb) {
    if (ForcedReverb>0) rev = ForcedReverb;
""" + guard.replace(" = 0)", " == 0)") + r""";
    return rev;
}
int main(int argc, char **argv) {
    (void)argv;
    int first=argc==1, other=!first;
    poll_audio_reverb(0); /* default zero before script configuration */
    missing=1; poll_audio_reverb(1);
    missing=0; audio_reverb=first; poll_audio_reverb(1);
    assert(audio_reverb==first && !writes);
    for (int i=0;i<4;i++) {
        int wanted=(i&1)?first:other;
        audio_reverb=wanted; poll_audio_reverb(1); /* Apply in menu */
        assert(preset(2,0,0)==0);
        poll_audio_reverb(0);
        assert(preset(2,21,0)==(wanted?21:0));
        assert(preset(2,9,24)==(wanted?24:0));
        assert(preset(1,9,24)==(wanted?24:0));
        assert(preset(0,9,24)==24);
        missing=1; audio_reverb=!wanted; poll_audio_reverb(0);
        assert(writes==i);
        missing=0; poll_audio_reverb(0); /* old save */
        assert(audio_reverb==wanted && writes==i+1);
        poll_audio_reverb(1); poll_audio_reverb(0);
        assert(audio_reverb==wanted && writes==i+1);
    }
}
"""
    src, exe = fragments / "reverb.c", fragments / "reverb.exe"
    src.write_text(program, encoding="utf-8")
    subprocess.run([zig, "cc", "-O1", str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    subprocess.run([str(exe), "off"], check=True)
    print("PASS EAX: cold starts, Apply, old saves, driver 1, missing variable and forced rooms")


def check_shot_lights(root, fragments):
    guard = re.compile(r'^   if \(port_light_half < 1\.5\)\n   \{\n([^\n]*create_light [^\n]+\n)   \}\n', re.M)
    for name, fragment, start, end, count in (
        ("shots.s", "player_lights.txt", "procedure CLIENT_Shot_END", "procedure Shot_AddShells", 5),
        ("ch_shots.s", "enemy_lights.txt", "procedure Fire_Make", "procedure Shells_Make", 6),
    ):
        source = (root / "game" / name).read_text(encoding="latin1")
        original = source[source.index(start):source.index(end)]
        patched = (fragments / fragment).read_text(encoding="latin1")
        assert len(guard.findall(patched)) == count == source.count("create_light")
        for quality in (0, 1, 2):
            actual = guard.sub(r"\1" if quality < 1.5 else "", patched)
            expected = original if quality < 2 else re.sub(r"^.*create_light .*\n", "", original, flags=re.M)
            assert actual.rstrip() == expected.rstrip(), (name, quality)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--phone-scripts", type=Path,
                        default=Path(os.environ.get("CRYO_GAME_SCRIPTS", DEFAULT_PHONE)))
    args = parser.parse_args()
    pc = scripts_root(args.game)
    phone = scripts_root(args.phone_scripts)
    config_source = (ROOT / "android/host/cryo_config.c").read_text(encoding="utf-8")
    assert config_source.count('{ "audio_reverb", "1" }') == 1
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
            check_video_presets(fragments)
            check_audio_reverb(source, fragments, zig)
            check_ppsh_smoke(source, fragments)
            check_shot_lights(source, fragments)
    print("PASS lighting: economy skips exactly five player and six enemy flash lights, RNG and effects preserved")
    print("PASS PPSh smoke: 48/24/12/12 sprites, barrel heat, opacity and original random draws")
    print("PASS Video rows: light and FPS together in RU/EN, distinct script variables and SaveConfig")
    print("PASS menu script patch anchors, RU/EN gyro and touch rows, LF/CRLF round-trip and both script copies")


if __name__ == "__main__":
    main()
