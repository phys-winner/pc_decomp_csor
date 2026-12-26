"""What is known about calls between lifted bodies: dead flags, and bodies that only jump to another one (load).

Flags: which bodies need the arithmetic flags of their caller, and which callers look at the flags of a body that returned.

Every lifted body hands its four flag variables over at each call and each `ret` (RECOMP_FLAGS_OUT). Compilers keep no flags across a
call, so nearly all of these values are never read. This tool follows the variables through the C text of all lifted bodies, backwards
and over calls, until nothing changes, and writes config/call_flags.json:
    in    bodies that may read a flag before they set it: calls to them hand the flags over
    out   bodies whose flags may be read after they returned (or passed on by a body like that): their `ret` hands them back
Everything else is left out by guest_address.fold (statement RECOMP_FLAGS_DEAD). Calls through a register or memory hand no flags over:
the bodies that read flags on entry are helpers of the CRT's math, reached by direct calls, and data words that were lifted as code. A
module in which a caller reads flags after such a call is left out (named here; so far only code that never runs). The tool stops at a
form that it does not know.

    python tools/call_facts.py [--jobs 2]          (only after a new lift: config/call_flags.json holds the digest of the texts)"""
import argparse
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re

import linked_modules

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "config/call_flags.json"
NAMES = {"_flag_k": 1, "_flag_a": 2, "_flag_b": 4, "_cf": 8}
EVERY = 15
BODY = re.compile(r"^void (sub_[0-9A-F]{8})\(void\) \{[^\n]*\n(.*?)^\}", re.S | re.M)
COMMENT = re.compile(r"/\*.*?\*/")
TOKEN = re.compile(
    r"(?P<assign>\b(?:_flag_[kab]|_cf)\s*=(?!=))|(?P<name>\b(?:_flag_[kab]|_cf)\b)"
    r"|(?P<ret>\bRECOMP_FLAGS_OUT\(\); esp \+= \d+; \{ (?:RECOMP_EH_LEAVE\(\); )?RECOMP_REGS_OUT\(\); return; \})"
    r"|(?P<back>\bRECOMP_FLAGS_IN\(\))|(?P<publish>\bRECOMP_FLAGS_OUT\b)"
    r"|\bRECOMP_CALL\((?P<call>\w+)\)|(?P<icall>\bRECOMP_ICALL\()|\bRECOMP_ITAIL\((?P<tail>0x[0-9A-F]{8}u|_itail_tgt)\)"
    r"|(?P<always>\bif \((?:0x)?0*[1-9A-F][0-9A-F]*u?\))|(?P<cond>\b(?:if|while|for|else|do|switch|case|default)\b)"
    r"|\bgoto (?P<goto>\w+)|(?P<leave>\breturn\b)|(?P<open>\{)|(?P<close>\})|(?P<semi>;)|(?P<question>\?|&&|\|\|)")
LABEL = re.compile(r"^\s*(L_[0-9A-F]+|_ljump):")

# events of a line, in the order of execution: (kind, value)
USE, SET, JUMP, STOP, CALL, ICALL, BACK, EXIT, TAIL = range(9)


def events(line, state):
    """state: braces that are open over lines, True where their content always runs"""
    out, held, conditional = [], [], False         # held: the assignments whose value is being read: [flag, always, flags in the value]
    position = 0
    for m in TOKEN.finditer(line):
        always = not conditional and all(state)
        if m["semi"]:
            out += [(SET, h) for h in held]
            held, conditional = [], False
        elif m["assign"]:
            if held and line[position:m.start()].strip():
                raise SystemExit(f"assignment inside an assignment: {line}")
            held.append([NAMES[m[0].split("=")[0].strip()], always, 0])         # a = b = value;
        elif m["name"]:
            if held:
                for h in held:
                    h[2] |= NAMES[m[0]]
            else:
                out.append((USE, NAMES[m[0]]))
        elif m["question"]:
            pass
        elif m["ret"]:
            out += [(EXIT, always), *([(STOP, 0)] if always else [])]
        elif m["back"]:
            out.append((BACK, always))
        elif m["publish"]:
            raise SystemExit(f"flags published in an unknown place: {line}")
        elif m["call"]:
            out.append((CALL, m["call"]))
        elif m["icall"]:
            out.append((ICALL, 0))
        elif m["tail"]:
            out.append((TAIL, m["tail"]))
        elif m["always"]:
            pass
        elif m["cond"]:
            conditional = True
        elif m["goto"]:
            out.append((JUMP, m["goto"]))
            if always:
                out.append((STOP, 0))
        elif m["leave"]:
            if always:
                out.append((STOP, 0))
        elif m["open"]:
            state.append(not conditional)
            conditional = False
        elif m["close"]:
            if state:
                state.pop()
            conditional = False
        position = m.end()
    if held:
        raise SystemExit(f"assignment over two lines: {line}")
    return out


class Body:
    def __init__(self, text):
        self.lines, self.labels, state, call = [], {}, [], None
        started = False
        for raw in text.split("\n"):
            line = COMMENT.sub("", raw)
            label = LABEL.match(line)
            if label:
                self.labels[label[1]] = len(self.lines)
            if "RECOMP_ENTER(" in line:
                started, state = True, []
                continue
            if not started:
                continue
            found = events(line, state)
            for k, (kind, value) in enumerate(found):
                if kind in (CALL, ICALL):
                    call = value if kind == CALL else "*"
                elif kind == BACK:
                    found[k] = (BACK, (call, value))
                    call = None
            self.lines.append(found)
        self.fixed = not any(kind in (CALL, ICALL, EXIT, TAIL) for line in self.lines for kind, _ in line)

    def live(self, out, needs):
        """out: flags that callers of this body read; needs(callee) -> flags. -> (live at entry, {callee: flags read after it}, places)"""
        n = len(self.lines)
        at = [0] * (n + 1)
        after = defaultdict(int)
        while True:
            changed = False
            for i in range(n - 1, -1, -1):
                live = at[i + 1]
                for kind, value in reversed(self.lines[i]):
                    if kind == USE:
                        live |= value
                    elif kind == SET:
                        flag, always, read = value
                        if live & flag:             # a value for a flag that nobody reads counts as not read
                            live = (live & ~flag if always else live) | read
                    elif kind == JUMP:
                        live |= at[self.labels[value]] if value in self.labels else EVERY
                    elif kind == STOP:
                        live = 0
                    elif kind == EXIT:
                        live |= out
                    elif kind == CALL:
                        live |= needs(value)
                    elif kind == ICALL:
                        live |= needs("*")
                    elif kind == TAIL:
                        live |= needs(value) | out
                        after[value] |= out
                    elif kind == BACK:
                        after[value[0]] |= live
                        if value[1]:
                            live = 0
                if live != at[i]:
                    at[i], changed = live, True
            if not changed:
                return at[0], {k: v for k, v in after.items() if v}


def read(path):
    text = path.read_text(encoding="latin-1").replace("\r\n", "\n")
    return {m[1]: Body(m[2]) for m in BODY.finditer(text)}


def solve(item):
    module, paths = item
    bodies, digest = {}, hashlib.sha256()
    for path in paths:
        digest.update(path.read_bytes())
        bodies.update(read(path))
    entry, out = defaultdict(int), defaultdict(int)
    users = defaultdict(set)
    for name, body in bodies.items():
        for line in body.lines:
            for kind, value in line:
                if kind == CALL:
                    users[value].add(name)
                elif kind == TAIL and value != "_itail_tgt":
                    users["sub_" + value[2:10]].add(name)
    places = set()

    def needs(callee):
        if callee == "*" or callee == "_itail_tgt":
            return 0
        if callee.startswith("0x"):
            callee = "sub_" + callee[2:10]
        return entry[callee] if callee in bodies else 0

    work = set(bodies)
    while work:
        name = work.pop()
        live, after = bodies[name].live(out[name], needs)
        if live & ~entry[name]:
            entry[name] |= live
            work |= users[name]
        for callee, flags in after.items():
            if callee in ("*", None, "_itail_tgt"):
                places.add((name, str(callee), flags))
                continue
            if callee.startswith("0x"):
                callee = "sub_" + callee[2:10]
            if callee in bodies and flags & ~out[callee]:
                out[callee] |= flags
                work.add(callee)
            elif callee not in bodies:
                places.add((name, callee, flags))
    return module, digest.hexdigest(), len(bodies), {k: v for k, v in entry.items() if v}, {k: v for k, v in out.items() if v}, sorted(places)


THUNK = re.compile(rb"^void sub_([0-9A-F]{8})\(void\) \{(?:(?!^\})[^\n]*\n)*?L_\1:\r?\n    goto L_([0-9A-F]{8}); /\* 0x\1: jmp [^\n]*\n"
                   rb"    \{ RECOMP_REGS_OUT\(\); return; \} /\* end of function \*/\r?\n    L_\2: RECOMP_ITAIL\(0x\2u\); \{ RECOMP_REGS_OUT\(\); return; \}\r?\n"
                   rb"    RECOMP_REGS_OUT\(\);\r?\n\}", re.M)


def kept():
    """Addresses that calls have to reach as they are: (replaced bodies of config/native_overrides.json, every address that the host's code names)."""
    found = set()
    natives = {int(e["symbol"][4:], 16) for e in json.loads((ROOT / "config/native_overrides.json").read_text(encoding="utf-8"))["overrides"]}
    for path in [*(ROOT / "android/host").glob("*.[ch]"), *(ROOT / "android/render10").glob("*.[ch]")]:
        found |= {int(n, 16) for n in re.findall(r"\b0x([0-9A-Fa-f]{5,8})u?\b", path.read_text(encoding="utf-8", errors="replace"))}
    return natives, found


@lru_cache(1)
def load():
    """{module: {'in': set, 'out': set, 'jumps': {thunk: body}, 'bodies': set}}; the flags only for modules whose texts are still the ones that were read.
    jumps: bodies that consist of one jump to another body. Their callers can call that body. bodies: the ones that a jump may call without
    the dispatch table, because host code does not name them (void_dispatch_add)."""
    flags = json.loads(OUTPUT.read_text(encoding="utf-8")) if OUTPUT.is_file() else {}
    (natives, named), facts, unlinked = kept(), {}, linked_modules.unlinked()
    for folder in sorted((ROOT / "generated").iterdir()):
        paths = sorted(folder.glob("functions_*.c")) if folder.is_dir() else []
        if not paths or folder.name in unlinked:
            continue
        digest, bodies, jumps = hashlib.sha256(), set(), {}
        for path in paths:
            text = path.read_bytes()
            digest.update(text)
            bodies |= {int(n, 16) for n in re.findall(rb"^void sub_([0-9A-F]{8})\(void\) \{", text, re.M)}
            jumps.update({int(m[1], 16): int(m[2], 16) for m in THUNK.finditer(text)})
        jumps = {a: b for a, b in jumps.items() if b in bodies and a not in natives and a not in named and b not in named}
        for a in jumps:                                             # a jump to a jump
            seen = {a}
            while jumps[a] in jumps and jumps[a] not in seen:
                seen.add(jumps[a])
                jumps[a] = jumps[jumps[a]]
        facts[folder.name] = {"bodies": bodies - named, "jumps": {a: b for a, b in jumps.items() if a != b and b not in jumps}}
        entry = flags.get(folder.name)
        if entry and entry["digest"] == digest.hexdigest():
            facts[folder.name].update({"in": set(entry["in"]), "out": set(entry["out"])})
        elif entry:
            print(f"{folder.name}: new texts, run tools/call_facts.py; every call hands the flags over", flush=True)
    return facts


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("modules", nargs="*")
    args = parser.parse_args()
    modules = json.loads((ROOT / "config/modules.json").read_text(encoding="utf-8"))["modules"]
    items = [(m["name"], sorted((ROOT / "generated" / m["name"]).glob("functions_*.c"))) for m in modules if not args.modules or m["name"] in args.modules]
    result = {}
    with ProcessPoolExecutor(args.jobs) as pool:
        for module, digest, count, entry, out, places in pool.map(solve, items):
            print(f"{module}: {count} bodies, {len(entry)} read flags on entry, {len(out)} hand flags back", flush=True)
            for name, callee, flags in places:
                print(f"  {name}: flags {flags:x} read after a call to {callee}")
            if places:
                print(f"  {module} keeps its flags: a caller of an unknown body reads them (or data was lifted as code)")
                continue
            result[module] = {"digest": digest, "in": sorted(entry), "out": sorted(out)}
    if not args.modules:
        OUTPUT.write_text(json.dumps(result, indent=1) + "\n", encoding="utf-8")
    else:
        for module, r in result.items():
            print(module, "in", r["in"][:40], "out", r["out"][:40])


if __name__ == "__main__":
    main()
