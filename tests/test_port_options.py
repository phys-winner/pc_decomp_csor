"""The options that can change while the game runs live in the game's menu (g188); the launcher keeps the rest."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOVED = {  # preference key: (launcher key of g186c and older, min, max, default, script variable)
    "fov": ("fov", -10, 20, 0, "port_fov"),
    "weaponsize": ("weapon_size", 100, 160, 130, "port_weapon_size"),
    "ammocounter": ("ammo_counter", 0, 1, 0, "port_ammo_counter"),
    "uifull": ("ui_full", 0, 1, 1, "port_ui_full"),
    "gamegamma": ("game_gamma", 0, 1, 1, "port_gamma"),
    "iceopacity": (None, 0, 100, 100, "port_ice"),
    "gamepadspeed": (None, 25, 250, 100, "port_gamepad_speed"),
    "aimassist": (None, 0, 1, 0, "port_aim_assist"),
}


def main():
    spec = json.loads((ROOT / "android/port.json").read_text(encoding="utf-8"))
    launcher = [option["key"] for option in spec["options"]]
    assert launcher == ["render_scale", "large_address_aware", "adpf", "community_fixes", "text_language", "voice_language"], launcher
    java = (ROOT / "android/app/src/org/cryostasis/port/GameActivity.java").read_text(encoding="utf-8")
    cheats = (ROOT / "android/host/cryo_cheats.c").read_text(encoding="utf-8")
    menu = (ROOT / "android/host/cryo_menu_patch.c").read_text(encoding="latin-1")
    options = (ROOT / "android/host/cryo_port_options.h").read_text(encoding="utf-8")
    # cryo_port_option indexes touch_options by enum value. Keep its three parallel lists aligned.
    variables = re.findall(r'\{ "(port_\w+)"', re.search(r"touch_options\[\] = \{(.*?)\};", cheats, re.S)[1])
    names = re.findall(r'"(\w+)"', re.search(r"touch_preference_names\[\] = \{(.*?)\};", cheats, re.S)[1].lower())
    assert len(names) == len(variables)
    assert variables[8:] == ["port_" + name.lower() for name in re.findall(r"CRYO_OPTION_(\w+)", options)]
    for key, (old, low, high, default, variable) in MOVED.items():
        launcher_key = f'"{old}"' if old else "null"
        fallback = 'defaultUiFull' if key == 'uifull' else default
        assert f'case "{key}": return movedOption(key, value, {launcher_key}, {low}, {high}, {fallback});' in java, key
        assert names[variables.index(variable)] == key, key
        limits = re.search(rf'\{{ "{variable}", -1, [^,]+, (-?[\d.]+)f, (-?[\d.]+)f \}}', cheats)
        assert (float(limits[1]), float(limits[2])) == (low, high), key
        assert f'"float {variable} = {default}\\n"' in menu, key
        # one row in English, one in Russian
        assert len(re.findall(rf'menu_state_min = {low}; menu_state_max = {high}\\n"\s+"   state_cmd = \\"@{variable}\\"', menu)) == 2, key
    print("PASS options moved to the game's menu: ranges, defaults, launcher fallback")


if __name__ == "__main__":
    main()
