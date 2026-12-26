"""Pixel shaders of the library whose only loop is the relief loop of the surface materials: a float counter that starts at 0, grows by 1 and leaves at 2, so it always
makes two passes. Proves that from the text of each shader and writes the list for CRYO_GLES_FRAGOPTS bit 4.
usage: frag_loops.py [translated.jsonl]    writes android/render10/r10_fragloops.inc"""
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
ROWS = Path(os.environ.get("CRYO_SHADERLIB_ROWS", ROOT.parent / "cryostasis/build/render10/shaderlib/translated.jsonl"))
OUT = ROOT / "android/render10/r10_fragloops.inc"
ZERO, ONE, TWO = "uintBitsToFloat(0u)", "uintBitsToFloat(1065353216u)", "uintBitsToFloat(1073741824u)"


def shaders(path=ROWS):
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        row = json.loads(line)
        if row.get("type") == 0 and "es" in row:
            yield row["hash"], re.sub(r"/\*@Q\d+@\*/", "", row["es"])


def writes(lines, register, component):
    """what the lines assign to register.component, in order; None for a form that is not understood"""
    found, copies = [], {}
    for line in lines:
        line = line.strip()
        m = re.fullmatch(r"(?:vec4 )?(_\d+)\.(\w+) = (.*);", line)
        if m:
            if component in m[2]:
                copies[m[1]] = m[3] if m[2] == component else None
            continue
        if re.match(register + r"\.", line):
            return None
        m = re.fullmatch(register + r" = (.*);", line)
        if not m:
            continue
        if re.fullmatch(r"_\d+", m[1]):
            if m[1] in copies:
                found.append(copies[m[1]])
            elif f"vec4 {m[1]} = {register};" not in (x.strip() for x in lines):
                return None
            continue
        parts = re.fullmatch(r"vec4\(([^()]*)\)", m[1])
        parts = [p.strip() for p in parts[1].split(",")] if parts else []
        if len(parts) != 4:
            found.append(None)                      # a texture or another whole value
        elif parts["xyzw".index(component)] != f"{register}.{component}":
            found.append(None)
    return found


def two_passes(text):
    if text.count("for (;;)") != 1 or text.count("break;") != 1 or text.count("continue;") != 1:
        return False
    body = text[text.index("void ps_main()"):]
    m = re.search(r"\n    for \(;;\)\n    \{\n(.*?\n)        continue;\n    \}\n", body, re.S)
    head = m and re.match(r"        vec4 (_\d+) = (r\d+);\n        \1\.(\w) = uintBitsToFloat\(\((r\d+)\.(\w) >= " + re.escape(TWO) + r"\) \? 4294967295u : 0u\);\n        \2 = \1;\n"
                          r"        if \(floatBitsToUint\(\2\.\3\) != 0u\)\n        \{\n            break;\n        \}\n", m[1])
    if not head or (head[2], head[3]) == (head[4], head[5]):
        return False
    register, component = head[4], head[5]
    before, inside = body[:m.start()].split("\n"), m[1][head.end():].split("\n")
    start, step = writes(before, register, component), writes(inside, register, component)
    if not start or start[-1] != ZERO or not step or len(step) != 1 or not step[0]:
        return False
    sums = [l.strip() for l in inside if re.match(rf"\s*precise float {step[0]} = ", l)]
    return sums == [f"precise float {step[0]} = {register}.{component} + {ONE};"]


def table(path=ROWS):
    return sorted(h for h, text in shaders(path) if two_passes(text))


if __name__ == "__main__":
    found = table(*sys.argv[1:2])
    rows = "".join("    " + " ".join(f"UINT64_C(0x{h})," for h in found[i:i + 4]) + "\n" for i in range(0, len(found), 4))
    OUT.write_text("/* tools/frag_loops.py: pixel shaders whose only loop makes exactly two passes, sorted */\n" + rows, encoding="utf-8", newline="\n")
    print(len(found), "shaders")
