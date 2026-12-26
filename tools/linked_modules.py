"""The recompiled modules that go into the library and the APK.

generated/ keeps every module that was ever lifted. A module of config/modules.json with "linked": false stays there but out of the
build: no objects, no rows in the dispatch table, no image in the APK. "why" beside it says what does its work.
"""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GENERATED = ROOT / "generated"


def catalog():
    return json.loads((ROOT / "config/modules.json").read_text(encoding="utf-8"))["modules"]


def unlinked():
    """Names of the modules that stay out."""
    return {spec["name"] for spec in catalog() if not spec.get("linked", True)}


def module_rows():
    """[(module of config/modules.json, its row of generated/modules.inc)] for the linked modules, in the order of the link."""
    by_file, rows = {spec["file"]: spec for spec in catalog()}, []
    for line in (GENERATED / "modules.inc").read_text(encoding="utf-8").splitlines():
        match = re.match(r'\s*\{\s*"([^"]+)"', line)
        if match:
            rows.append((by_file[match[1]], line))      # KeyError: a module that the catalog does not know
    files = [spec["file"] for spec, _ in rows]
    if not files or len(set(files)) != len(files):
        raise ValueError("generated/modules.inc is empty or names a module twice")
    return [(spec, line) for spec, line in rows if spec.get("linked", True)]


def linked():
    return [spec for spec, _ in module_rows()]


def write_tables(folder):
    """Write the module list of pe.c (cryo_modules.inc) and the dispatch table without the rows of the other modules. Returns the table's path."""
    rows = module_rows()
    names = {spec["name"] for spec, _ in rows}
    text = (GENERATED / "dispatch.c").read_text(encoding="utf-8")
    headers = re.findall(r'^#include "([^"/]+)/functions\.h"$', text, re.M)
    if not names <= set(headers):
        raise ValueError("generated/dispatch.c lacks modules of generated/modules.inc")
    for name in set(headers) - names:
        entries = {int(va, 16) for va in json.loads((GENERATED / name / "report.json").read_text(encoding="utf-8"))["dispatch_entries"]}
        lines = text.splitlines(keepends=True)
        kept = [line for line in lines if line != f'#include "{name}/functions.h"\n'
                and not (line.startswith("    {0x") and int(line[5:15], 16) in entries)]
        if len(lines) - len(kept) != len(entries) + 1:
            raise ValueError(f"generated/dispatch.c and the report of {name} disagree")
        text = "".join(kept)
        print(f"{name}: not linked, {len(entries)} dispatch entries left out", flush=True)
    count = len(re.findall(r"^    \{0x", text, re.M))
    text, found = re.subn(r"recomp_dispatch_count = \d+;", f"recomp_dispatch_count = {count};", text)
    if found != 1 or not count:
        raise ValueError("generated/dispatch.c has an unknown form")
    for name, content in (("cryo_modules.inc", "".join(line + "\n" for _, line in rows)), ("dispatch.c", text)):
        target = folder / name
        if not target.is_file() or target.read_text(encoding="utf-8") != content:
            target.write_text(content, encoding="utf-8")
    return folder / "dispatch.c"
