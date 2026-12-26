"""tools/guest_address.py over all lifted bodies: turns its result back with a second, simpler reader of the code and compares.

The reader follows esp by the statements of the folded text (PUSH32_S, POP32_S, esp = esp +- constant), checks every displacement that is
known there and writes the plain form again. A stack form counts only while _sp is valid: from its assignment to the next label, call,
other change of esp or the end of its block. usage: [module ...]; CRYO_X87SRC_ROOT = folder of x87 copies to read instead of generated/"""
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import call_facts
import guest_address

NUMBER = r"(?:0x[0-9A-F]+|\d+)u?|\(-(?:0x[0-9A-F]+|\d+)\)"
FORM = re.compile(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|ADDR)_S\((-?\d+)\)"
                  r"|\bPUSH32_S\((-?\d+), |\bPOP32_S\((-?\d+)\)|\b(RECOMP_I?CALL)_S\((-?\d+), "
                  r"|\besp = esp ([+-]) (\w+?)u?;|(_sp = recomp_pointer\(esp\); )|\besp [-+*/&|^]?= |([{}])"
                  r"|\b(?:PUSHAD|POPAD|POP16_VAL|PUSH16|SET_LO16\(esp|SET_LO8\(esp|RECOMP_EH_\w+|RECOMP_BACKEDGE|RECOMP_ITAIL|void_\w+)\b")


def value(text):
    return int(text.strip("()").rstrip("u"), 0)


def plain(text):
    """offsets of addresses as one decimal number, so that both sides compare as text"""
    def offsets(match):
        parts = [value(p) for p in re.findall(NUMBER, match[3])]
        big = [p for p in parts if abs(p) > 0xFFFF]
        return f"{match[1]}({match[2]} + {sum(parts)})" if not big or len(parts) else match[0]
    return re.sub(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|ADDR)\(((?:e[a-ds][xip]\b(?: \* [248])?(?: \+ (?=e))?)+)((?: \+ (?:" + NUMBER + r"))*)\)", offsets, text)


def unfold(body, name):
    out, esp, depth, taken = [], None, 0, 0       # esp - _sp, None = _sp is not valid
    for line in body.split("\n"):
        if re.match(r"\s*L_[0-9A-F]+:", line):
            esp = None
        text = re.sub(r"/\*.*?\*/", lambda m: "\0" * len(m[0]), line)       # comments stay as they are
        result, at, pushes = [], 0, []
        for m in FORM.finditer(text):
            # a push moves esp when its operand has been read: at its closing parenthesis
            while pushes and text.count("(", pushes[-1][0], m.start()) < text.count(")", pushes[-1][0], m.start()):
                esp = pushes.pop()[1]
            result.append(line[at:m.start()])
            at = m.end()
            new = m[0]
            if m[1] or m[3] or m[4] or m[5]:
                assert esp is not None, (name, line, "_sp not valid")
            if m[1]:
                new = f"{m[1]}(esp + {int(m[2]) - esp})"
            elif m[3]:
                assert int(m[3]) == esp - 4, (name, line)
                new = "PUSH32(esp, "
                pushes.append((m.start() + m[0].index("("), esp - 4))
            elif m[4]:
                assert int(m[4]) == esp, (name, line)
                new, esp = "POP32_VAL(esp)", esp + 4
            elif m[5]:
                assert int(m[6]) == esp - 4, (name, line)
                new, esp = m[5] + "(", None
            elif m[7]:
                esp = None if esp is None or not m[8][0].isdigit() else esp + int(m[8], 0) * (1 if m[7] == "+" else -1)
            elif m[9]:
                assert not out or line[:m.start()].strip() == "" or line[:m.start()].rstrip().endswith(":"), (name, line)
                new, esp, taken = "", 0, depth
            elif m[10]:
                depth += 1 if m[10] == "{" else -1
                if depth < taken:
                    esp = None
            else:
                esp = None
            result.append(new)
        if pushes:
            assert len(pushes) == 1, (name, line)
            esp = pushes[0][1]
        result.append(line[at:])
        out.append("".join(result))
    text = "\n".join(out).replace("RECOMP_REGS_LOCALS char *_sp;", "RECOMP_REGS_LOCALS")
    return re.sub(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|ADDR)_D\(((?:[^()]|\(-0x[0-9A-F]+\))*), (-?\d+)\)", lambda m: f"{m[1]}({m[2]} + {int(m[3])})".replace("+ -", "+ (-") + (")" if int(m[3]) < 0 else ""), text)


def main():
    source = Path(os.environ.get("CRYO_X87SRC_ROOT", ROOT / "generated"))
    files = bodies = runs = pushes = accesses = fields = silent = loud = quiet = 0
    known = call_facts.load()
    for path in sorted(source.glob("*/functions_*.c")):
        if len(sys.argv) > 1 and path.parent.name not in sys.argv[1:]:
            continue
        before = path.read_bytes()
        after = guest_address.fold(before)
        flags = known.get(path.parent.name)
        if flags and "in" in flags:
            dropped = guest_address.fold(before, flags)
            silent += dropped.count(b"RECOMP_FLAGS_DEAD") + len(re.findall(rb"CALL_S?N\(", dropped))
            loud += dropped.count(b"RECOMP_FLAGS_OUT") + len(re.findall(rb"CALL(?:_S)?\(", dropped))
            jumps = flags["jumps"]
            expected = re.sub(rb"(?<=CALL)(\(|_S\(-?\d+, )sub_(\w+)",
                              lambda m: m[1] + b"sub_%08X" % jumps.get(int(m[2], 16), int(m[2], 16)), after)
            tails = lambda m: b"RECOMP_TAIL(sub_%08X)" % jumps.get(int(m[1], 16), int(m[1], 16)) if jumps.get(int(m[1], 16), int(m[1], 16)) in flags["bodies"] else m[0]
            expected = re.sub(rb"RECOMP_ITAIL\(0x([0-9A-F]{8})u\)", tails, expected)
            assert expected == re.sub(rb"(CALL(?:_S)?)_?N\(", rb"\1(", dropped).replace(b"RECOMP_FLAGS_DEAD", b"RECOMP_FLAGS_OUT")
            for name, body in ((m[1].decode(), m[2]) for m in guest_address.BODY.finditer(dropped)):
                assert name not in flags["out"] or b"RECOMP_FLAGS_DEAD" not in body
                assert not flags["in"] & {c.decode() for c in re.findall(rb"CALL_S?N\((?:-?\d+, )?(sub_\w+)\)", body)}, name
        files += 1
        old = {m[1]: m[2] for m in guest_address.BODY.finditer(before)}
        new = {m[1]: m[2] for m in guest_address.BODY.finditer(after)}
        assert list(old) == list(new)
        assert guest_address.BODY.sub(b"", before) == guest_address.BODY.sub(b"", after)
        for name, body in new.items():
            text = body.decode("latin-1")
            for m in re.finditer(r"RECOMP_BACKEDGE_QUIET\(\);\r?\n[^\n]*goto (L_\w+);", text):      # no call between the label and the jump
                loop = re.sub(r"/\*.*?\*/", "", text[text.index(f"\n{m[1]}:"):m.end()])
                assert not re.search(r"CALL|TAIL|void_", loop), (name, m[0])
                quiet += 1
            text = text.replace("RECOMP_BACKEDGE_QUIET()", "RECOMP_BACKEDGE()")
            a, b = plain(old[name].decode("latin-1")), plain(unfold(text, name.decode()))
            if a != b:
                for x, y in zip(a.split("\n"), b.split("\n")):
                    if x != y:
                        raise SystemExit(f"{path}: {name.decode()}\n  was {x}\n  now {y}")
            bodies += 1
            runs += text.count("_sp = recomp_pointer")
            pushes += text.count("PUSH32_S(") + text.count("POP32_S(") + text.count("CALL_S(")
            accesses += len(re.findall(r"(?:MEM\w+|ADDR)_S\(", text))
            fields += text.count("_D(")
    print(f"{files} files, {bodies} bodies turn back into the lifted text: {runs} runs with {pushes} pushes, pops and calls and {accesses} other stack accesses, "
          f"{fields} pointers with displacement; {quiet} loops without calls; {silent} calls and returns without flags, {loud} with flags or behind a tail jump")


if __name__ == "__main__":
    main()
