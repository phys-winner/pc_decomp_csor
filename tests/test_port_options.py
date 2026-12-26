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
}


def main():
    spec = json.loads((ROOT / "android/port.json").read_text(encoding="utf-8"))
    launcher = [option["key"] for option in spec["options"]]
    assert launcher == ["render_scale", "large_address_aware", "adpf", "community_fixes", "text_language", "voice_language"], launcher
    java = (ROOT / "android/app/src/org/cryostasis/port/GameActivity.java").read_text(encoding="utf-8")
    cheats = (ROOT / "android/host/cryo_cheats.c").read_text(encoding="utf-8")
    menu = (ROOT / "android/host/cryo_menu_patch.c").read_text(encoding="latin-1")
    names = re.search(r"touch_preference_names\[\] = \{(.*?)\};", cheats, re.S)[1].lower()
    for key, (old, low, high, default, variable) in MOVED.items():
        launcher_key = f'"{old}"' if old else "null"
        assert f'case "{key}": return movedOption(key, value, {launcher_key}, {low}, {high}, {default});' in java, key
        assert f'"{key}"' in names, key
        limits = re.search(rf'\{{ "{variable}", -1, [^,]+, (-?[\d.]+)f, (-?[\d.]+)f \}}', cheats)
        assert (float(limits[1]), float(limits[2])) == (low, high), key
        assert f'"float {variable} = {default}\\n"' in menu, key
        # one row in English, one in Russian
        assert len(re.findall(rf'menu_state_min = {low}; menu_state_max = {high}\\n"\s+"   state_cmd = \\"@{variable}\\"', menu)) == 2, key
    print("PASS options moved to the game's menu: ranges, defaults, launcher fallback")


if __name__ == "__main__":
    main()
