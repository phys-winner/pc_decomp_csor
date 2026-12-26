"""Every guest address of the short form against the old text, without running anything: check_addresses.py [k/n] [unit ...] (default: all units with the short form).
guest_address.fold() turns MEM32(ebp + 0x8) into MEM32_D(ebp, 8), and MEM32(esp + 0x8), PUSH32, POP32 and calls into accesses at a distance from _sp. Here the first
kind is translated back and compared; for the second kind the stack depth since `_sp = recomp_pointer(esp)` is followed in the OLD text, independent of fold()."""
from collections import Counter
from pathlib import Path
import re
import sys

ROOT = Path(__file__).parent.parent
sys.path[:0] = [str(ROOT / "tests"), str(ROOT / "tools")]
import test_forms as F

COMMENT, WORD = re.compile(r"/\*.*?\*/"), re.compile(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|SMEM8|SMEM16|ADDR|XMM_MEM|PUSH32|POP32|POP32_VAL|RECOMP_\w*CALL)(_[DSN]+)?\(")
ESP = re.compile(r"\besp (\+|-)= (0x[0-9A-Fa-f]+|\d+)u?;|\besp = esp (\+|-) (0x[0-9A-Fa-f]+|\d+)u?;")


def argument(text, at):
    """The arguments of the call whose bracket opens before at."""
    depth, start, out = 1, at, []
    for i in range(at, len(text)):
        c = text[i]
        depth += (c in "([") - (c in ")]")
        if c == "," and depth == 1 or not depth:
            out.append(text[start:i].strip())
            start = i + 1
            if not depth:
                return out
    return out


def address(text, extra=0):
    """A sum as (sorted terms, constant modulo 2^32)."""
    terms, constant, depth, start, sign, parts = [], extra, 0, 0, 1, []
    for i, c in enumerate(text + " + "):
        depth += (c in "([") - (c in ")]")
        if not depth and text[i:i + 3] in (" + ", " - ") or i == len(text):
            parts.append((sign, text[start:i].strip()))
            if i < len(text):
                sign, start = 1 if text[i + 1] == "+" else -1, i + 3
            else:
                break
    for sign, part in parts:
        while part.startswith("(") and part.endswith(")") and part.count("(") == 1:
            part = part[1:-1].strip()
        if re.fullmatch(r"-?(0x[0-9A-Fa-f]+|\d+)[uU]?", part):
            constant += sign * int(part.rstrip("uU"), 0)
        elif sign == 1 and re.search(r" [+-] ", part) and part.count("(") == 0:
            more = address(part)
            terms += more[0]
            constant += more[1]
        else:
            terms.append(part if sign == 1 else "-" + part)
    return sorted(terms), constant & 0xFFFFFFFF


def check(unit, count, bad):
    module, facts, (old, new), _, _ = F.texts(unit, None)
    a, b = (t.decode("latin-1").split("\n") for t in (old, new))
    if len(a) != len(b):
        bad.append((unit, "different number of lines"))
        return
    depth, body = None, None
    for x, y in zip(a, b):
        if y.startswith("void new_"):
            body, depth = y[9:17], None
        elif re.match(r"\s*L_\w+:", y):
            depth = None
        x, y = COMMENT.sub("", x), COMMENT.sub("", y)
        if "_sp = recomp_pointer(esp);" in y:
            depth = 0
        if x == y and "(" not in x and "esp" not in x:
            continue
        p, q = ([(m[1], m[2] or "", argument(t, m.end())) for m in WORD.finditer(t)] for t in (x, y))
        if len(p) != len(q):
            count["another shape"] += 1
            if any(k in y for k in ("_D(", "_S(", "_SN(")):
                bad.append((unit, body, x.strip()[:90], y.strip()[:90]))
            continue
        for (n, _, s), (m, kind, t) in zip(p, q):
            if not kind:
                continue
            stack, constant = "S" in kind, None
            if stack and depth is None:
                count["stack depth not known"] += 1
                bad.append((unit, body, "no depth", y.strip()[:90]))
                continue
            if n in ("PUSH32", "POP32", "POP32_VAL") or n.startswith("RECOMP"):
                if not stack:
                    count["other"] += 1
                    continue
                constant = depth if n.startswith("POP") else depth - 4
                good = int(t[0]) == constant
            elif stack:
                terms, constant = address(s[0])
                good = terms == ["esp"] and (constant + depth) & 0xFFFFFFFF == int(t[0]) & 0xFFFFFFFF
            else:
                good = address(s[0]) == address(t[0], int(t[1]))
            count["stack" if stack else "offset"] += 1
            if n.removesuffix("_VAL") != m or not good:
                bad.append((unit, body, x.strip()[:90], y.strip()[:90], depth))
        if depth is not None:
            for n, _, s in p:
                if n == "PUSH32":
                    depth -= 4
                elif n.startswith("POP32"):
                    depth += 4
            for m in ESP.finditer(x):
                depth += (1 if (m[1] or m[3]) == "+" else -1) * int(m[2] or m[4], 0)


def main():
    arguments, part = sys.argv[1:], (0, 1)
    if arguments and "/" in arguments[0] and arguments[0][0].isdigit():
        part = tuple(map(int, arguments.pop(0).split("/")))
    units = arguments or [f"{p.parent.name}/{p.name}" for p in sorted((ROOT / "generated").glob("*/functions_*.c")) if p.parent.name not in ("d3dx9", "d3dx10")]
    count, bad = Counter(), []
    for unit in units[part[0]::part[1]]:
        check(unit, count, bad)
        count["units"] += 1
    print(dict(count), len(bad), "wrong or not checked")
    for line in bad[:12]:
        print("  ", line)
    return bool(bad)


if __name__ == "__main__":
    raise SystemExit(main())
