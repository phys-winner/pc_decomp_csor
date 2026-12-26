"""The rows "Half-size light" and "Haze" of poll_menu_settings (android/host/cryo_cheats.c): only the options page changes the setting, a loaded save must not.
The branches are cut out of the source file, so the test runs the text that ships. Usage: python tests/run_light_half_row_test.py [other cryo_cheats.c]"""
import os, shutil, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "android/host/cryo_cheats.c"
text = source.read_text(encoding="utf-8")
start = text.index('    if (script_float("port_light_half"')
end = text.index("    if (!host_settings_ready && have_qa", start)
PROGRAM = r"""
#include <math.h>
#include <stdio.h>
#include <string.h>
#define void_log(...) ((void)0)
static float row_light = 1, row_haze = 1;
static int light_half_script_index, haze_script_index, host_light_half_ready, host_light_half_value = 1, host_haze_ready, host_haze_value = 1;
static float *row(const char *name) { return strcmp(name, "port_haze") ? &row_light : &row_haze; }
static int script_float(const char *name, int *index, float *value) { (void)index; *value = *row(name); return 1; }
static int script_set_float(const char *name, int *index, float value) { (void)index; *row(name) = value; return 1; }
static void poll(int editing_options)
{
    float haze, light_half;
""" + text[start:end] + r"""
}
static int bad;
static void is(const char *what, float light, float haze)
{
    int ok = row_light == light && host_light_half_value == (int)light && row_haze == haze && host_haze_value == (int)haze;
    printf("%s %s: light row %g renderer %d, haze row %g renderer %d\n", ok ? "PASS" : "FAIL", what, row_light, host_light_half_value, row_haze, host_haze_value);
    bad += !ok;
}
int main(void)
{
    for (int first = 0; first < 2; ++first) {              /* the setting of the player */
        const int other = !first;
        host_light_half_ready = host_haze_ready = 0; row_light = first; row_haze = 2; poll(0); is("start with config.cfg", first, 2);
        row_light = other; row_haze = 0; poll(0); is("a save with the other value is loaded", first, 2);
        poll(1); is("the options are opened after it", first, 2);
        row_light = other; row_haze = 3; poll(1); is("changed on the page", other, 3);
        poll(0); is("page closed", other, 3);
        row_light = first; row_haze = 1; poll(0); poll(0); is("an old save is loaded again", other, 3);
        row_light = other; row_haze = 3; poll(0); is("a save with the same value is loaded", other, 3);
    }
    puts(bad ? "FAILED" : "PASS");
    return bad != 0;
}
"""
zig = os.environ.get("ZIG") or shutil.which("zig")
if not zig: sys.exit("zig not found (set ZIG)")
with tempfile.TemporaryDirectory() as folder:
    c, exe = Path(folder) / "row.c", Path(folder) / "row.exe"
    c.write_text(PROGRAM, encoding="utf-8")
    subprocess.run([zig, "cc", "-Wall", "-O1", str(c), "-o", str(exe)], check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
