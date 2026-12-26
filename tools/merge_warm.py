#!/usr/bin/env python3
"""Merge GLES recipe lists pulled from Cryostasis userdata into config/warm/gles.bin."""
from __future__ import annotations
import argparse
import os
import struct
import tempfile
from pathlib import Path

MAGIC = b"R10WARM1"
VERSION = 1
HEADER = struct.Struct("<8sIIQ")
RECIPE = struct.Struct("<QQII")
LIMIT = 4096


def read_list(path: Path):
    data = path.read_bytes()
    if len(data) < HEADER.size:
        raise ValueError(f"{path}: truncated header")
    magic, version, count, library = HEADER.unpack_from(data)
    if magic != MAGIC or version != VERSION or count > LIMIT:
        raise ValueError(f"{path}: unsupported recipe format")
    if len(data) != HEADER.size + count * RECIPE.size:
        raise ValueError(f"{path}: invalid recipe count/size")
    records = [RECIPE.unpack_from(data, HEADER.size + i * RECIPE.size) for i in range(count)]
    return library, records


def merge(inputs: list[Path], output: Path, expected_library: int | None = None):
    library = expected_library
    records = []
    seen = set()
    for path in inputs:
        key, rows = read_list(path)
        if library is None:
            library = key  # informational only; runtime resolves each hash against its active library
        for row in rows:
            identity = (row[0], row[1], row[3])  # stored options are not recipe identity
            if identity not in seen:
                seen.add(identity)
                records.append(row)
                if len(records) > LIMIT:
                    raise ValueError(f"merged recipe limit ({LIMIT}) exceeded")
    if library is None:
        raise ValueError("no input recipe lists")
    output.parent.mkdir(parents=True, exist_ok=True)
    payload = bytearray(HEADER.pack(MAGIC, VERSION, len(records), library))
    for row in records:
        payload.extend(RECIPE.pack(*row))
    fd, temp = tempfile.mkstemp(prefix=output.name + ".", suffix=".tmp", dir=output.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(payload)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temp, output)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)
    return library, len(records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-o", "--output", type=Path, default=Path("config/warm/gles.bin"))
    parser.add_argument("--library-key", type=lambda s: int(s, 16))
    parser.add_argument("inputs", nargs="+", type=Path)
    args = parser.parse_args()
    key, count = merge(args.inputs, args.output, args.library_key)
    print(f"{args.output}: {count} recipes, library {key:016x}")


if __name__ == "__main__":
    main()
