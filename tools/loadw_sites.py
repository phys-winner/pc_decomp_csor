"""Opt-in call-site metadata in build copies, never generated/ or guest stacks.

Lifted CALLs push RECOMP_RETADDR, so a host-only read of [esp] cannot identify
guest return addresses. Find functions referencing synchronization/file IATs
and annotate their indirect calls with the original x86 CALL's decoded end.
Whole-function annotation covers imports loaded into registers. Other calls
retain the host's explicitly labelled function-level fallback.
"""
from functools import lru_cache
import json
from pathlib import Path
import re
import struct

APIS = {"Sleep", "SleepEx", "SwitchToThread", "WaitForSingleObject", "WaitForSingleObjectEx",
        "WaitForMultipleObjects", "WaitForMultipleObjectsEx", "MsgWaitForMultipleObjects",
        "MsgWaitForMultipleObjectsEx", "EnterCriticalSection", "CreateThread",
        "CreateFileA", "CreateFileW", "ReadFile", "MapViewOfFile", "MapViewOfFileEx"}
BODY = re.compile(r"(?ms)^void \w+\(void\) \{.*?^\}")
IAT = re.compile(r"MEM32\(0x([0-9A-Fa-f]+)\)")
CALL = re.compile(r"(?m)^(\s*)(RECOMP_ICALL(?:_P)?\(.*\)); /\* 0x([0-9A-Fa-f]+): call [^\n]*?\*/")


class Image:
    def __init__(self, data):
        self.data = data
        pe = self.u32(0x3c)
        if data[pe:pe+4] != b"PE\0\0":
            raise ValueError("not a PE image")
        optional = pe + 24
        if self.u16(optional) != 0x10b:
            raise ValueError("call-site metadata requires PE32")
        self.base = self.u32(optional + 28)
        self.headers = self.u32(optional + 60)
        sections = optional + self.u16(pe + 20)
        self.sections = []
        for i in range(self.u16(pe + 6)):
            off = sections + i * 40
            self.sections.append((self.u32(off + 12), self.u32(off + 16), self.u32(off + 20)))
        self.import_rva = self.u32(optional + 104)

    def u16(self, off):
        return struct.unpack_from("<H", self.data, off)[0]

    def u32(self, off):
        return struct.unpack_from("<I", self.data, off)[0]

    def offset(self, rva):
        if 0 <= rva < self.headers:
            return rva
        for va, size, raw in self.sections:
            if va <= rva < va + size:
                return raw + rva - va
        raise ValueError("RVA outside file-backed sections: %08X" % rva)

    def sync_iats(self):
        result = set()
        if not self.import_rva:
            return result
        off = self.offset(self.import_rva)
        for descriptor in range(4096):
            original, _, _, name, first = struct.unpack_from("<5I", self.data, off + descriptor * 20)
            if not any((original, name, first)):
                return result
            thunk = self.offset(original or first)
            for i in range(65536):
                value = self.u32(thunk + i * 4)
                if not value:
                    break
                if value & 0x80000000:
                    continue
                start = self.offset(value) + 2
                end = self.data.index(b"\0", start)
                if self.data[start:end].decode("ascii") in APIS:
                    result.add(self.base + first + i * 4)
            else:
                raise ValueError("unterminated import table")
        raise ValueError("unterminated import descriptors")

    def return_address(self, va):
        off = self.offset(va - self.base)
        code = self.data[off:off+16]
        return (va + call_length(code)) & 0xffffffff


def call_length(code):
    """Length of x86 near CALL E8 or FF /2; fail closed on other instructions."""
    i = 0; operand16 = address16 = False
    while code[i] in (0x66, 0x67, 0x26, 0x2e, 0x36, 0x3e, 0x64, 0x65, 0xf2, 0xf3):
        operand16 |= code[i] == 0x66
        address16 |= code[i] == 0x67
        i += 1
        if i >= 14:
            raise ValueError("invalid CALL prefixes")
    op = code[i]; i += 1
    if op == 0xe8:
        i += 2 if operand16 else 4
    elif op == 0xff:
        modrm = code[i]; i += 1
        if (modrm >> 3) & 7 != 2:
            raise ValueError("not an indirect near CALL")
        mod, rm = modrm >> 6, modrm & 7
        if address16:
            i += 2 if mod == 2 or (mod == 0 and rm == 6) else 1 if mod == 1 else 0
        else:
            if mod != 3 and rm == 4:
                sib = code[i]; i += 1
                if mod == 0 and sib & 7 == 5:
                    i += 4
            if mod == 0 and rm == 5:
                i += 4
            elif mod == 1:
                i += 1
            elif mod == 2:
                i += 4
    else:
        raise ValueError("not a near CALL opcode")
    if i > len(code) or i > 15:
        raise ValueError("truncated CALL")
    return i


@lru_cache(maxsize=32)
def module_image(root, module):
    modules = json.loads((Path(root) / "config/modules.json").read_text())["modules"]
    spec = next(row for row in modules if row["name"] == module)
    image = Image((Path(root) / "generated/input" / spec["file"]).read_bytes())
    return image, image.sync_iats()


def annotate(text, image, iats):
    count = 0

    def body(match):
        nonlocal count
        source = match.group()
        if not any(int(m.group(1), 16) in iats for m in IAT.finditer(source)):
            return source

        def call(m):
            nonlocal count
            ret = image.return_address(int(m.group(3), 16))
            count += 1
            # Keep the original operation and its instruction comment verbatim.
            return m.group(1) + "CRYO_LW_CALL(" + m.group(2) + ", 0x%08Xu); " % ret + m.group().split("; ", 1)[1]

        return CALL.sub(call, source)

    result = BODY.sub(body, text)
    if count:
        result = '#include "cryo_loadw_site.h"\n' + result
    return result, count


def build_copy(root, source, compile_source, destination):
    image, iats = module_image(str(Path(root).resolve()), source.parent.name)
    text = compile_source.read_text(encoding="utf-8")
    changed, count = annotate(text, image, iats)
    if not count:
        return compile_source
    destination.parent.mkdir(parents=True, exist_ok=True)
    data = changed.encode()
    if not destination.is_file() or destination.read_bytes() != data:
        destination.write_bytes(data)
    return destination
