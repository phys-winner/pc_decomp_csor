"""Audit generated bodies for unresolved labels and tails to local instructions."""
import argparse
import json
from pathlib import Path
import re


def audit(root):
    findings = []
    files = sorted(Path(root).rglob("*.c"))
    functions = 0
    for path in files:
        source = path.read_text(encoding="utf-8")
        for match in re.finditer(r"^void (sub_[0-9A-Fa-f]+)\(void\) \{\n(.*?)^\}", source, re.M | re.S):
            functions += 1
            body = match[2]
            instructions = set(re.findall(r"/\* 0x([0-9A-Fa-f]{8}):", body))
            defined = set(re.findall(r"^\s*L_([0-9A-Fa-f]{8}):", body, re.M))
            referenced = set(re.findall(r"\bgoto L_([0-9A-Fa-f]{8})", body))
            tails = set(re.findall(r"RECOMP_ITAIL\(0x([0-9A-Fa-f]{8})u\)", body))
            for kind, addresses in (("undefined_label", referenced - defined),
                                    ("tail_to_local_instruction", tails & instructions)):
                for address in sorted(addresses):
                    findings.append(dict(file=str(path), function=match[1], kind=kind, address=address))
    return dict(files=len(files), functions=functions, count=len(findings), findings=findings)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(Path(__file__).resolve().parents[1] / "generated"))
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = audit(args.root)
    if args.output:
        args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({key: value for key, value in result.items() if key != "findings"}))
