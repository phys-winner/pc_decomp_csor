"""Install exact, idempotent Cryostasis viewport-aspect seams.

Usage: python tools/aspect_seams.py --apply [generated/cryostasis]
       python tools/aspect_seams.py --check [generated/cryostasis]
"""
import argparse
from dataclasses import dataclass
from pathlib import Path
import sys

DEFAULT_DIR = Path(__file__).resolve().parents[1] / "generated/cryostasis"


@dataclass(frozen=True)
class Seam:
    name: str
    filename: str
    original: str
    replacement: str
    count: int = 1


SEAMS = [
    Seam("world angle after first store", "functions_0049.c",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0x6D6A5C) = _v; } /* 0x0053584C: fstp dword ptr [0x6d6a5c] */\n",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0x6D6A5C) = _v; } /* 0x0053584C: fstp dword ptr [0x6d6a5c] */\n"
         "    { extern void void_cryo_aspect_world(void); void_cryo_aspect_world(); }\n"),
    Seam("world angle after camera-attached store", "functions_0049.c",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0x6D6A5C) = _v; } /* 0x00535E0C: fstp dword ptr [0x6d6a5c] */\n",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0x6D6A5C) = _v; } /* 0x00535E0C: fstp dword ptr [0x6d6a5c] */\n"
         "    { extern void void_cryo_aspect_world_final(void); void_cryo_aspect_world_final(); }\n"),
    Seam("viewmodel projection scales", "functions_0000.c",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0x6D6A6C) = _v; } /* 0x0047A90F: fstp dword ptr [0x6d6a6c] */\n",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0x6D6A6C) = _v; } /* 0x0047A90F: fstp dword ptr [0x6d6a6c] */\n"
         "    { extern void void_cryo_aspect_viewmodel(void); void_cryo_aspect_viewmodel(); }\n"),
    Seam("projection matrix complete", "functions_0021.c",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0xB85DA4) = _v; } /* 0x00494C05: fstp dword ptr [0xb85da4] */\n",
         "    { float _v = (float)fp_pop(); *(float*)ADDR(0xB85DA4) = _v; } /* 0x00494C05: fstp dword ptr [0xb85da4] */\n"
         "    { extern void void_cryo_viewmodel_matrix(void); void_cryo_viewmodel_matrix(); }\n"),
]


def call_seam(filename, address, target, horizontal, kind, count=1):
    call_address = f"{int(target[4:], 16):x}"
    original = f"    RECOMP_CALL({target}); /* 0x{address}: call 0x{call_address} */\n    RECOMP_FLAGS_IN();\n"
    # The target comment is stable in lifted output; target names are the 32-bit callees.
    mode = {"coordinate": 0, "length": 1, "extent": 2}[kind]
    replacement = (f"    RECOMP_CALL({target}); /* 0x{address}: call 0x{call_address} */\n"
                   f"    {{ extern float void_cryo_aspect_map_2d_output(float, int, int); "
                   f"fp_push(void_cryo_aspect_map_2d_output((float)fp_pop(), {horizontal}, {mode})); }}\n"
                   "    RECOMP_FLAGS_IN();\n")
    return Seam(f"2D {kind} at {address}", filename, original, replacement, count)


# The engine mapper output is W*x/1024 or H*y/768. These caller seams recover
# canvas values for coordinates/lengths; literal far corners remain full viewport extents.
for addr, target, axis, kind, file, copies in (
    ("004A397D", "sub_004024DC", 1, "extent", "functions_0030.c", 1),
    ("004A398F", "sub_00408224", 0, "extent", "functions_0030.c", 1),
    ("004A3A84", "sub_004024DC", 1, "extent", "functions_0032.c", 1),
    ("004A3A96", "sub_00408224", 0, "extent", "functions_0032.c", 1),
    ("004A4DBD", "sub_004024DC", 1, "coordinate", "functions_0030.c", 1),
    ("004A4DCD", "sub_00408224", 0, "coordinate", "functions_0030.c", 1),
    ("004A4DDD", "sub_004024DC", 1, "length", "functions_0030.c", 1),
    ("004A4DED", "sub_00408224", 0, "length", "functions_0030.c", 1),
    ("005B0CE7", "sub_004024DC", 1, "coordinate", "functions_0062.c", 1),
    ("005B0D14", "sub_00408224", 0, "coordinate", "functions_0062.c", 1),
    ("005B0D2D", "sub_00408224", 0, "length", "functions_0062.c", 1),
    ("005B0D45", "sub_004024DC", 1, "length", "functions_0062.c", 1),
    ("005C6F98", "sub_004024DC", 1, "length", "functions_0062.c", 5),
    ("005C6FA7", "sub_00408224", 0, "length", "functions_0062.c", 5),
    ("005C700D", "sub_004024DC", 1, "coordinate", "functions_0062.c", 5),
    ("005C703A", "sub_00408224", 0, "coordinate", "functions_0062.c", 5),
    ("005C7229", "sub_004024DC", 1, "coordinate", "functions_0062.c", 5),
    ("005C7256", "sub_00408224", 0, "coordinate", "functions_0062.c", 5),
    ("005C74AE", "sub_004024DC", 1, "coordinate", "functions_0062.c", 5),
    ("005C74DB", "sub_00408224", 0, "coordinate", "functions_0062.c", 5),
    ("005C761A", "sub_004024DC", 1, "coordinate", "functions_0062.c", 5),
    ("005C7645", "sub_00408224", 0, "coordinate", "functions_0062.c", 5),
):
    SEAMS.append(call_seam(file, addr, target, axis, kind, copies))


class SeamError(ValueError):
    pass


def _plan(directory, checking):
    directory = Path(directory)
    contents, changed, errors = {}, set(), []
    for filename in dict.fromkeys(seam.filename for seam in SEAMS):
        try:
            contents[filename] = (directory / filename).read_bytes()
        except OSError as error:
            errors.append(f"{filename}: cannot read: {error}")

    for seam in SEAMS:
        if seam.filename not in contents:
            continue
        raw = contents[seam.filename]
        nl = b"\r\n" if b"\r\n" in raw else b"\n"
        original = seam.original.encode().replace(b"\n", nl)
        replacement = seam.replacement.encode().replace(b"\n", nl)
        applied = raw.count(replacement)
        pristine = raw.replace(replacement, b"").count(original)
        if applied == seam.count and pristine == 0:
            continue
        if applied == 0 and pristine == seam.count and not checking:
            contents[seam.filename] = raw.replace(original, replacement)
            changed.add(seam.filename)
            continue
        reason = "missing anchor" if not applied and not pristine else "ambiguous anchor"
        errors.append(f"{seam.filename}: {seam.name}: {reason} ({pristine} pristine, {applied} applied, expected {seam.count})")
    if errors:
        raise SeamError("Aspect seams failed:\n  " + "\n  ".join(errors))
    return contents, changed


def apply(directory=DEFAULT_DIR):
    contents, changed = _plan(directory, False)
    for filename in sorted(changed):
        (Path(directory) / filename).write_bytes(contents[filename])
    return changed


def check(directory=DEFAULT_DIR):
    _plan(directory, True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--apply", nargs="?", type=Path, const=DEFAULT_DIR)
    mode.add_argument("--check", nargs="?", type=Path, const=DEFAULT_DIR)
    args = parser.parse_args(argv)
    try:
        if args.check is not None:
            check(args.check)
            print(f"Aspect seams OK: {len(SEAMS)} exact anchors in {args.check}")
        else:
            changed = apply(args.apply)
            print(f"Aspect seams applied: {len(changed)} files changed in {args.apply}")
    except (SeamError, OSError) as error:
        print(str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
