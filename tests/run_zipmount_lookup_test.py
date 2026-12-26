#!/usr/bin/env python3
"""Build a stored ZIP64 fixture and exercise the game's C index/lookup layer with Zig."""
import ctypes
import os
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ZIG = os.environ.get("ZIG", "zig")
ZIP64_EXTRA = 0x0001


def make_sparse(path):
    if os.name != "nt":
        return False
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    create = kernel.CreateFileW
    create.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32,
                       ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    create.restype = ctypes.c_void_p
    handle = create(str(path), 0x40000000, 0, None, 2, 0x80, None)
    invalid = ctypes.c_void_p(-1).value
    if handle == invalid:
        return False
    returned = ctypes.c_uint32()
    ok = kernel.DeviceIoControl(handle, 0x000900C4, None, 0, None, 0,
                                ctypes.byref(returned), None)
    kernel.CloseHandle(handle)
    return bool(ok)


def local_record(name, offset, size, payload, *, zip64=False, raw_name=None):
    raw = raw_name if raw_name is not None else name.encode("utf-8")
    flags = 0 if raw_name is not None else 0x800
    if zip64:
        extra = struct.pack("<HHQQ", ZIP64_EXTRA, 16, size, size)
        csize = usize = 0xFFFFFFFF
    else:
        extra = b""
        csize = usize = size
    header = struct.pack("<IHHHHHIIIHH", 0x04034B50, 45 if zip64 else 20, flags, 0,
                         0, 0, 0, csize, usize, len(raw), len(extra))
    with open(offset[0], "r+b") as f:
        f.seek(offset[1])
        f.write(header + raw + extra)
        data_at = f.tell()
        if payload is not None:
            f.write(payload)
        offset[1] = data_at + size
    return raw, flags, data_at


def central_record(raw, flags, size, local_at, data_at):
    use64 = size >= 0xFFFFFFFF or local_at >= 0xFFFFFFFF
    extra_values = bytearray()
    csize = usize = size
    hpos = local_at
    if size >= 0xFFFFFFFF:
        csize = usize = 0xFFFFFFFF
        extra_values += struct.pack("<QQ", size, size)
    if local_at >= 0xFFFFFFFF:
        hpos = 0xFFFFFFFF
        extra_values += struct.pack("<Q", local_at)
    extra = struct.pack("<HH", ZIP64_EXTRA, len(extra_values)) + extra_values if use64 else b""
    header = struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 0x0003, 45 if use64 else 20,
                         flags, 0, 0, 0, 0, csize, usize, len(raw), len(extra), 0, 0,
                         0, 0, hpos)
    return header + raw + extra


def create_fixture(archive, index):
    if not make_sparse(archive):
        raise RuntimeError("filesystem does not support a sparse >4 GiB fixture")
    size = 0x100000011
    records = []
    cursor = [str(archive), 0]
    raw, flags, data_at = local_record("Data/large.bin", cursor, size, None,
                                       zip64=True)
    records.append(("Data/large.bin", raw, flags, size, cursor[1] - size - 30 - len(raw) - 20, data_at))
    # A marker after the sparse payload proves both a >4 GiB central offset and data offset.
    before = cursor[1]
    raw, flags, data_at = local_record("Data/post/marker.txt", cursor, 8, b"AFTER4GB")
    records.append(("Data/post/marker.txt", raw, flags, 8, before, data_at))
    for i in range(65536):
        name = f"Data/many/n{i:05d}.bin"
        before = cursor[1]
        raw, flags, data_at = local_record(name, cursor, 1, b"x")
        records.append((name, raw, flags, 1, before, data_at))
    cp866_name = "Data/Russian-Русский.dat"
    raw, flags, data_at = local_record(cp866_name, cursor, 1, b"r", raw_name=cp866_name.encode("cp866"))
    records.append((cp866_name, raw, flags, 1, cursor[1] - 1 - 30 - len(raw), data_at))
    utf8_name = "Data/utf8-雪.txt"
    raw, flags, data_at = local_record(utf8_name, cursor, 1, b"u")
    records.append((utf8_name, raw, flags, 1, cursor[1] - 1 - 30 - len(raw), data_at))

    central_at = cursor[1]
    central = b"".join(central_record(raw, flags, size, local_at, data_at)
                       for _, raw, flags, size, local_at, data_at in records)
    with open(archive, "r+b") as f:
        f.seek(central_at)
        f.write(central)
        zip64_at = f.tell()
        f.write(struct.pack("<IQHHIIQQQQ", 0x06064B50, 44, 45, 45, 0, 0,
                            len(records), len(records), len(central), central_at))
        f.write(struct.pack("<IIQI", 0x07064B50, 0, zip64_at, 1))
        f.write(struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, 0xFFFF, 0xFFFF,
                            0xFFFFFFFF, 0xFFFFFFFF, 0))
        archive_size = f.tell()

    records.sort(key=lambda r: r[0].lower())
    with open(index, "wb") as f:
        f.write(b"ZMI1")
        f.write(struct.pack("<IQ", len(records), archive_size))
        f.write(bytes(32))  # fingerprint is launcher-side; native mount binds archive size + descriptor
        for name, _, _, size, _, data_at in records:
            raw = name.encode("utf-8")
            f.write(struct.pack("<QQIIQH", data_at, size, 0, 0, 0, len(raw)))
            f.write(raw)


def main():
    with tempfile.TemporaryDirectory(prefix="cryo-zipmount-") as temp:
        archive = Path(temp) / "stored-zip64.zip"
        index = Path(temp) / "stored-zip64.zmi"
        exe = Path(temp) / "zipmount-test.exe"
        create_fixture(archive, index)
        subprocess.run([ZIG, "cc", "-target", "x86_64-windows-gnu", "-std=c11",
                        str(ROOT / "android/host/zipmount.c"),
                        str(ROOT / "tests/zipmount_lookup_test.c"), "-o", str(exe)],
                       check=True, cwd=ROOT)
        subprocess.run([str(exe), str(archive), str(index)], check=True, cwd=ROOT)


if __name__ == "__main__":
    main()
