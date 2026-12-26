"""Lift pinned Cryostasis PE32 images to C. Original files stay read-only.

The generator is BioShock's checked lifter (the same pcrecomp line the native
Direct3D 10 layer was brought up with). Output lands in this project's
generated/ tree.
"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from fmod_seams import apply as apply_fmod_seams
from aspect_seams import apply as apply_aspect_seams

ROOT = Path(__file__).resolve().parents[1]
BIOSHOCK = ROOT / "reference/bioshock"
sys.path.insert(0, str(BIOSHOCK / "tools"))
import lift_game  # noqa: E402
from lift_game import BoundedDisassembler, collect_functions, emit_dispatch, emit_functions  # noqa: E402
from pe_rebase import rebase_image  # noqa: E402
import pefile  # noqa: E402


_lift_function_linear = lift_game.lift_function_linear


def _lift_function_with_local_targets(lifter, name, instructions, leaders, func_start, **kwargs):
    """Derive local join points from the final body, not the decoder's radius.

    The decoder only discovers direct branch leaders within 1 MiB of the
    entry. A thunk can own a far chunk straddling that limit: its later branch
    destinations are decoded inline, but absent from function.blocks. Passing
    those incomplete leaders to the emitter creates global-tail stubs for
    instructions it already emitted. Recompute the local targets after CFG/EH
    completion, also giving joins the emitter's normal flag-state reset.
    """
    addresses = {instruction.address for instruction in instructions}
    targets = {instruction.get_branch_target() for instruction in instructions
               if instruction.is_jump}
    targets.update(kwargs.get("indirect_targets") or ())
    return _lift_function_linear(lifter, name, instructions,
                                 set(leaders) | (targets & addresses), func_start, **kwargs)


lift_game.lift_function_linear = _lift_function_with_local_targets


def _printable_run(data):
    return sum(32 <= byte < 127 for byte in data)


def looks_like_embedded_text(data):
    """D3DX keeps C strings in .text. 'bias\\0\\0\\0bx2' is only nine printable
    bytes in the first sixteen, so a plain printable count misses it."""
    if len(data) < 16:
        return False
    if _printable_run(data[:16]) >= 12:
        return True
    window = data[:32]
    printable = sum(32 <= byte < 127 for byte in window)
    nuls = window.count(0)
    return printable >= 8 and nuls >= 1 and printable + nuls >= len(window) - 1


_disassemble_function = BoundedDisassembler.disassemble_function

# Existing port coverage: the script VM has 0x12A opcodes, and memmove's
# backward-copy table is indexed -7..0. Keep these emission-only expansions
# separate from root discovery so existing 100-function chunks stay stable.
BODY_TABLES = {0x005BC8F0: {0x005C43CC: (0, 0x12A)},
               0x00611240: {0x00611500: (-7, 8)},
               0x182886D0: {0x1828898C: (-7, 8)},
               0x182895C0: {0x1828987C: (-7, 8)}}
OPCODE_ENTRIES = [0x004014DD, 0x0040263F, 0x00403319, 0x0040342C, 0x004038A5,
                  0x00404FCA, 0x00405F65, 0x00406FFF, 0x004073BF, 0x0040861B,
                  0x00409124, 0x0040999E, 0x0040A3EE, 0x0040B1DB, 0x00533AA0,
                  0x00533B70, 0x005345E0, 0x005AB380, 0x005AEC40, 0x005AECE0,
                  0x005B4700]


def _disassemble_function_soft(self, address, imports=None):
    """D3DX embeds error strings in .text. A pointer at one is not a function."""
    try:
        data = self.read_bytes(address, 32)
    except Exception:
        data = b""
    # FMOD has real prologues resembling text (0A0234CE, 0A087700,
    # 0A0878F0). Rejecting them also loses 0A0877A6 and shifts C chunks.
    # Its metadata roots are still filtered in lift_spec's keep().
    if (address not in getattr(self, "port_catalog", ())
            and self.image_base != 0x0A000000 and looks_like_embedded_text(data)):
        return None
    try:
        tables = self.jump_tables
        if getattr(self, "port_emitting", False):
            self.jump_tables = {**tables, **BODY_TABLES.get(address, {})}
        try:
            return _disassemble_function(self, address, imports)
        finally:
            self.jump_tables = tables
    except ValueError as error:
        if "Decode window limit" not in str(error):
            raise
        print(f"runaway entry {address:#x} rejected", flush=True)
        return None


BoundedDisassembler.disassemble_function = _disassemble_function_soft


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def code_address(pe, address):
    section = pe.get_section_by_rva(address - pe.OPTIONAL_HEADER.ImageBase)
    return section is not None and bool(section.Characteristics & 0x20000000)


def metadata_roots(pe):
    """Exports, the entry, SafeSEH and TLS must decode. Relocation targets are
    only candidates: D3DX points them at strings that live in .text."""
    base = pe.OPTIONAL_HEADER.ImageBase
    required = {
        base + symbol.address
        for symbol in getattr(getattr(pe, "DIRECTORY_ENTRY_EXPORT", None), "symbols", [])
        if not symbol.forwarder and code_address(pe, base + symbol.address)
    }
    reloc = set()
    entry = base + pe.OPTIONAL_HEADER.AddressOfEntryPoint
    if code_address(pe, entry):
        required.add(entry)
    for block in getattr(pe, "DIRECTORY_ENTRY_BASERELOC", []) or []:
        for relocation in block.entries:
            if relocation.type != 3:
                continue
            section = pe.get_section_by_rva(relocation.rva)
            if section is None or section.Characteristics & 0x20000000:
                continue
            raw = pe.get_data(relocation.rva, 4)
            if len(raw) != 4:
                raise ValueError("Truncated relocation pointer")
            pointer = struct.unpack("<I", raw)[0]
            if code_address(pe, pointer):
                reloc.add(pointer)
    load_config = getattr(pe, "DIRECTORY_ENTRY_LOAD_CONFIG", None)
    if load_config:
        table = getattr(load_config.struct, "SEHandlerTable", 0)
        count = getattr(load_config.struct, "SEHandlerCount", 0)
        if count > 1000000:
            raise ValueError("Unreasonable SafeSEH table length")
        if count:
            raw = pe.get_data(table - base, count * 4)
            if len(raw) != count * 4:
                raise ValueError("Truncated SafeSEH table")
            for (rva,) in struct.iter_unpack("<I", raw):
                if not code_address(pe, base + rva):
                    raise ValueError(f"SafeSEH handler is not executable: {base + rva:#x}")
                required.add(base + rva)
    tls = getattr(pe, "DIRECTORY_ENTRY_TLS", None)
    if tls and tls.struct.AddressOfCallBacks:
        table = tls.struct.AddressOfCallBacks - base
        for index in range(1024):
            raw = pe.get_data(table + index * 4, 4)
            if len(raw) != 4:
                raise ValueError("Truncated TLS callback table")
            address = struct.unpack("<I", raw)[0]
            if not address:
                break
            if not code_address(pe, address):
                raise ValueError("TLS callback outside code")
            required.add(address)
        else:
            raise ValueError("Unterminated TLS callback table")
    return required, reloc


def unpack_upx(original, source_name):
    """FMOD Ex ships UPX 2.01. The packer's exports are not code. Unpack a copy."""
    if b"UPX0\x00" not in original[:0x400]:
        return original
    upx = os.environ.get("UPX")
    if not upx:
        candidate = Path(os.environ.get("TEMP", ".")) / "upx-4.2.4-win64" / "upx.exe"
        if candidate.is_file():
            upx = str(candidate)
    if not upx or not Path(upx).is_file():
        raise ValueError(f"UPX-packed module and upx.exe was not found: {source_name}")
    with tempfile.TemporaryDirectory(prefix="cryo-upx-") as tmp:
        packed = Path(tmp) / source_name
        unpacked = Path(tmp) / ("unpacked-" + source_name)
        packed.write_bytes(original)
        # UPX itself interprets UPX as command options, not an executable path.
        environment = {key: value for key, value in os.environ.items() if key.upper() != "UPX"}
        subprocess.run([upx, "-d", "-o", str(unpacked), str(packed)], check=True, env=environment)
        raw = unpacked.read_bytes()
    if b"UPX0\x00" in raw[:0x400]:
        raise ValueError(f"UPX unpack left a packed image: {source_name}")
    return raw


def prepare(spec):
    source = Path(spec["source"])
    original = source.read_bytes()
    if digest(original) != spec["sha256"]:
        raise ValueError(f"Original SHA-256 mismatch: {source}")
    raw = unpack_upx(original, source.name)
    pe = pefile.PE(data=raw, fast_load=True)
    if pe.FILE_HEADER.Machine != 0x14C or pe.OPTIONAL_HEADER.Magic != 0x10B:
        raise ValueError(f"Expected PE32 i386: {source}")
    base = int(spec["base"], 0)
    old_base = pe.OPTIONAL_HEADER.ImageBase
    pe.close()
    image = raw
    if old_base != base:
        image, _relocation = rebase_image(raw, base)
        if rebase_image(image, old_base)[0] != raw:
            raise ValueError(f"Reverse relocation failed: {source}")
    target = ROOT / "generated/input" / spec["file"]
    target.parent.mkdir(parents=True, exist_ok=True)
    if not target.is_file() or target.read_bytes() != image:
        target.write_bytes(image)
    return target, digest(image)


def lift_spec(spec):
    directory = ROOT / "generated" / spec["name"]
    directory.mkdir(parents=True, exist_ok=True)
    write_json(directory / "report.json", {"status": "GENERATING"})
    binary, image_hash = prepare(spec)
    pe = pefile.PE(str(binary))
    required, reloc = metadata_roots(pe)
    base = pe.OPTIONAL_HEADER.ImageBase

    def keep(address):
        try:
            sample = pe.get_data(address - base, 32)
        except Exception:
            sample = b""
        return not looks_like_embedded_text(sample)

    dropped = len(required) + len(reloc) - len({a for a in required | reloc if keep(a)})
    required = {address for address in required if keep(address)}
    reloc = {address for address in reloc if address not in required and keep(address)}
    if dropped:
        print(f'{spec["name"]}: dropped {dropped} string-like roots', flush=True)
    print(f'{spec["name"]}: {len(required)} required roots, {len(reloc)} relocation candidates',
          flush=True)
    # The executable has no relocation directory. Its data still holds vtables.
    # A DLL's relocation candidates are not catalog entries: a .text string
    # rejects instead of aborting the module.
    pointer_entries = None if spec.get("exe") else tuple(reloc)
    catalog_path = ROOT / "config/lift_catalog.json"
    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))[spec["name"]] if catalog_path.is_file() else None
    if catalog:
        # Pin the already shipped entry inventory independently of the shared
        # donor's evolving discovery heuristics. Decode the original PE afresh.
        if catalog["image_sha256"] != image_hash:
            raise ValueError(f"Lift catalog image mismatch: {spec['name']}")
        info = lift_game.analyze_pe(str(binary))
        imports = lift_game.build_iat_map(info)
        decoder = BoundedDisassembler(binary.read_bytes(), info.image_base, info.sections)
        entries = {int(address, 0) for address in catalog["entries"]}
        supplement_entries = {int(address, 0) for supplement in catalog.get("supplements", [])
                              for address in supplement["entries"]}
        decoder.port_catalog = entries | supplement_entries | set(OPCODE_ENTRIES if spec.get("exe") else ())
        functions = {}
        for address in sorted(entries):
            function = decoder.disassemble_function(address, imports)
            if function is None or not function.blocks:
                raise ValueError(f"Pinned catalog entry failed to decode: {address:#x}")
            lift_game.complete_eh_owner(decoder, function, imports)
            function.blocks.clear()
            function.calls_to.clear()
            function.jump_targets.clear()
            functions[address] = function
        rejected = []
    else:
        supplement_entries = set()
        info, imports, decoder, functions, rejected = collect_functions(
            binary, [], required, label=spec["file"], compact=True,
            pointer_entries=pointer_entries, jump_tables=None)
    for module in getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", []) or []:
        for symbol in module.imports:
            imports[symbol.address] = (
                module.dll.decode(),
                symbol.name.decode() if symbol.name else f"#{symbol.ordinal}",
            )
    decoder.port_emitting = True
    extras = OPCODE_ENTRIES if spec.get("exe") else []
    report = emit_functions(directory, imports, decoder, functions,
                            label=spec["file"], header_name="functions.h", chunk_prefix="functions",
                            additional_entries=extras)
    if extras:
        lifter = lift_game.CheckedLifter(iat_map=imports, lifted=set(functions) | set(extras),
                                        precise_sbb=True, precise_carry=True)
        bodies = ['#define RECOMP_GENERATED_CODE\n#include "functions.h"',
                  '/* Script opcodes 0x100..0x129 call these. The 256-entry jump-table scan\n'
                  '   never reached them, so they were not roots of the original lift. */']
        for address in extras:
            function = decoder.disassemble_function(address, imports)
            instructions = sorted({i.address: i for b in function.blocks.values()
                                   for i in b.instructions}.values(), key=lambda i: i.address)
            bodies.append(lift_game.lift_function_linear(
                lifter, f"sub_{address:08X}", instructions, set(function.blocks), address,
                indirect_targets=function.jump_targets))
        (directory / "functions_opcode.c").write_bytes(("\n\n".join(bodies) + "\n").encode("utf-8"))
        report["sources"].append("functions_opcode.c")
        report["functions"] += len(extras)
    if supplement_entries:
        lifter = lift_game.CheckedLifter(iat_map=imports, lifted=set(functions) | supplement_entries,
                                        precise_sbb=True, precise_carry=True)
        for supplement in catalog["supplements"]:
            bodies = []
            for entry in supplement["entries"]:
                address = int(entry, 0)
                function = decoder.disassemble_function(address, imports)
                instructions = sorted({i.address: i for b in function.blocks.values()
                                       for i in b.instructions}.values(), key=lambda i: i.address)
                bodies.append(lift_game.lift_function_linear(
                    lifter, f"sub_{address:08X}", instructions, set(function.blocks), address,
                    indirect_targets=function.jump_targets))
            text = supplement["prefix"] + supplement["separator"].join(bodies) + supplement["suffix"]
            (directory / supplement["source"]).write_text(text)
            report["sources"].append(supplement["source"])
        with (directory / "functions.h").open("a") as header:
            for address in sorted(supplement_entries):
                header.write(f"void sub_{address:08X}(void);\n")
        report["functions"] += len(supplement_entries)
    if spec["name"] == "cryostasis":
        changed = apply_aspect_seams(directory)
        print(f"cryostasis: aspect seams applied to {len(changed)} files", flush=True)
    if spec["name"] == "fmodex":
        changed = apply_fmod_seams(directory)
        print(f"fmodex: native seams applied to {len(changed)} files", flush=True)
    # Remove obsolete numbered outputs when a catalog's partition changes.
    # Only generated chunks in this module are eligible; inputs stay intact.
    for path in directory.glob("functions_[0-9][0-9][0-9][0-9].c"):
        if path.name not in report["sources"]:
            path.unlink()
    report.update(status="GENERATED", module=spec["file"],
                  original_sha256=spec["sha256"], image_sha256=image_hash,
                  image_base=hex(info.image_base), entry_rva=hex(info.entry_point_rva),
                  metadata_roots=len(required) + len(reloc), rejected_entries=rejected,
                  dispatch_entries=[hex(address) for address in sorted(set(functions) | set(extras) | supplement_entries)])
    write_json(directory / "report.json", report)
    pe.close()
    print(f'{spec["name"]}: {report["functions"]} functions, '
          f'traps {len(report.get("functions_containing_traps", []))}', flush=True)


def merge_dispatch(specs):
    entries, headers, module_lines = [], [], []
    for spec in specs:
        directory = ROOT / "generated" / spec["name"]
        report_path = directory / "report.json"
        if not report_path.exists():
            continue
        report = json.loads(report_path.read_text(encoding="utf-8"))
        if report.get("status") != "GENERATED":
            continue
        if digest((ROOT / "generated/input" / spec["file"]).read_bytes()) != report["image_sha256"]:
            raise ValueError(f"Stale generated image: {spec['file']}")
        entries.extend(int(address, 0) for address in report["dispatch_entries"])
        headers.append(f'{spec["name"]}/functions.h')
        module_lines.append('{"%s", "%s", %su, %d, 0},' % (
            spec["file"], spec["file"], spec["base"], int(spec.get("exe", False))))
    if not entries:
        raise ValueError("No generated modules")
    emit_dispatch(ROOT / "generated/dispatch.c", entries, headers)
    (ROOT / "generated/modules.inc").write_text("\n".join(module_lines) + "\n", encoding="utf-8")


SPECS = [
    {"name": "cryostasis", "file": "cryostasis.exe", "exe": True, "base": "0x400000",
     "source": r"c:\Games\Cryostasis\cryostasis.exe"},
    {"name": "fmodex", "file": "fmodex.dll", "exe": False, "base": "0x0A000000",
     "source": r"c:\Games\Cryostasis\fmodex.dll"},
    {"name": "fmodevent", "file": "fmod_event.dll", "exe": False, "base": "0x0C000000",
     "source": r"c:\Games\Cryostasis\fmod_event.dll"},
    {"name": "nxcharacter", "file": "NxCharacter.dll", "exe": False, "base": "0x0D000000",
     "source": r"c:\Games\Cryostasis\NxCharacter.dll"},
    {"name": "nxcooking", "file": "NxCooking.dll", "exe": False, "base": "0x0E000000",
     "source": r"c:\Games\Cryostasis\NxCooking.dll"},
    {"name": "physxcore", "file": "PhysXCore.dll", "exe": False, "base": "0x18000000",
     "source": r"C:\Program Files (x86)\NVIDIA Corporation\PhysX\Engine\v2.7.3\PhysXCore.dll"},
    {"name": "theora", "file": "theora.dll", "exe": False, "base": "0x1A000000",
     "source": r"c:\Games\Cryostasis\theora.dll",
     "linked": False, "why": "no image imports or loads it"},
    {"name": "d3dx10", "file": "d3dx10_39.dll", "exe": False, "base": "0x1C000000",
     "source": r"C:\Windows\SysWOW64\d3dx10_39.dll",
     "linked": False, "why": "android/render10/r10_effect.c has the two functions that cryostasis.exe imports"},
    {"name": "d3dx9", "file": "D3DX9_39.dll", "exe": False, "base": "0x30000000",
     "source": r"c:\Games\Cryostasis\D3DX9_39.dll",
     "linked": False, "why": "android/host/cryo_d3dx9.c has the two functions that cryostasis.exe imports"},
]


def pinned():
    specs = []
    for spec in SPECS:
        raw = Path(spec["source"]).read_bytes()
        item = dict(spec)
        item["sha256"] = digest(raw)
        specs.append(item)
    write_json(ROOT / "config/modules.json", {"modules": [
        {k: spec[k] for k in ("name", "file", "exe", "base", "source", "sha256", "linked", "why") if k in spec} for spec in specs
    ]})
    return specs


def main():
    args = [a for a in sys.argv[1:] if a != "--no-merge"]
    specs = pinned()
    only = set(args)
    for spec in specs:
        if only and spec["name"] not in only:
            continue
        lift_spec(spec)
    if "--no-merge" not in sys.argv[1:]:
        merge_dispatch(specs)


if __name__ == "__main__":
    main()
