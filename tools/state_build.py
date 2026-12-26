"""build_android.py --state-locals: the guest state of the lifted bodies in C locals (state_locals.py, state_rewrite.py).

The build script keeps its fingerprint without the switch: the lines that belong to the switch end in the mark below, and the identity of the
cooked meshes (cryo_cook_guest.c) reads the script without them. With the switch it covers this pass too."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MARK = b"# state-locals"
HEADERS = ROOT / "android/runtime/state"        # not in android/runtime: every header there is part of every object's key
PREFIX = HEADERS / "guest_locals_prefix.h"
HOST = [ROOT / "android/host", ROOT / "android/render10", ROOT / "android/native"]


class BuildScript:
    """Stands for build_android.py in the list of files that identify the cooked meshes."""

    def __init__(self, path, on):
        self.path, self.on = path, on

    def relative_to(self, folder):
        return self.path.relative_to(folder)

    def read_bytes(self):
        text = self.path.read_bytes()
        if not self.on:
            return b"".join(line for line in text.splitlines(True) if not line.rstrip().endswith(MARK))
        files = [ROOT / "tools" / name for name in ("state_build.py", "state_locals.py", "state_rewrite.py")] + sorted(HEADERS.glob("*.h"))
        return text + b"".join(path.read_bytes() for path in files)


def check(args, parser):
    if not args.state_locals:
        return
    if not args.guest_cpu or args.call_protocol or args.x87_check or not args.x87_locals:
        parser.error("--state-locals needs --guest-cpu and --x87-locals, and replaces --call-protocol")


def rewrite(lifted, x87_map, folder, jobs, separate):
    """Changes x87_map: {source: copy in locals form}. Runs before the native overrides rename their bodies."""
    import call_facts
    import state_rewrite
    generated, sources = ROOT / "generated", []
    facts = call_facts.load()
    for source in lifted:
        module = source.parent.name
        if not source.name.startswith("functions_") or module in separate:
            continue
        name = source.relative_to(generated)
        plain = folder.parent / "x87src_plain" / name        # x87_locals.py writes every source there, before guest_address.fold
        text = state_rewrite.straight(plain.read_bytes(), facts.get(module))
        copy = folder / "in" / name
        copy.parent.mkdir(parents=True, exist_ok=True)
        if not copy.is_file() or copy.read_bytes() != text:
            copy.write_bytes(text)
        sources.append((module, source, copy, copy))
    mapping, receipt = state_rewrite.rewrite_sources(sources, [], HOST, folder / "src", folder / "work", generated, jobs)
    x87_map.update(mapping)
    print(f"state locals: {len(mapping)} sources; {receipt['bodies']}", flush=True)
    return set(mapping)


def flags(items):
    """The compiler flags of a rewritten source: the other prefix header."""
    at = items.index("-include") + 1
    return [*items[:at], PREFIX.as_posix(), *items[at + 1:], "-I" + HEADERS.as_posix()]
