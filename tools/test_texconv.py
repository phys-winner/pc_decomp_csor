"""PC DDS sample, UTX3 and renderer-key verification through WSL Ubuntu-22.04."""
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(r"C:\Games\Cryostasis")
REFERENCE = ROOT / "reference/bioshock/reference"
BUILD = ROOT / "build/texconv/pc_test"
FORMATS = {b"DXT1": "DXT1", b"DXT3": "DXT3", b"DXT5": "DXT5"}


def wsl_path(path):
    p = Path(path).resolve()
    drive = p.drive[0].lower()
    return "/mnt/" + drive + p.as_posix()[2:]


def run_wsl(command, env=None, check=True, capture=False):
    exports = " ".join(f"{k}={shlex_quote(str(v))}" for k, v in (env or {}).items())
    shell = ("env " + exports + " ") if exports else ""
    args = ["wsl.exe", "-d", "Ubuntu-22.04", "--", "bash", "-lc", shell + command]
    return subprocess.run(args, check=check, text=True, capture_output=capture)


def shlex_quote(value):
    import shlex
    return shlex.quote(value)


def dds_info(path):
    with path.open("rb") as f:
        h = f.read(128)
    if len(h) != 128 or h[:4] != b"DDS ":
        return None
    if struct.unpack_from("<I", h, 4)[0] != 124:
        return None
    fourcc = h[84:88]
    if fourcc not in FORMATS:
        return None
    height, width = struct.unpack_from("<II", h, 12)
    mips = struct.unpack_from("<I", h, 28)[0] or 1
    caps2 = struct.unpack_from("<I", h, 112)[0]
    if not width or not height or mips > 15 or caps2 & 0x200000:
        return None
    faces = 6 if caps2 & 0x200 else 1
    if faces == 6 and caps2 & 0xFC00 != 0xFC00:
        return None
    block_bytes = 8 if fourcc == b"DXT1" else 16
    blocks = sum(((max(1, width >> i) + 3) // 4) * ((max(1, height >> i) + 3) // 4) for i in range(mips)) * faces
    file_bytes = path.stat().st_size
    if file_bytes != 128 + blocks * block_bytes:
        return None
    pixels = sum(max(1, width >> i) * max(1, height >> i) for i in range(mips)) * faces
    return FORMATS[fourcc], width, height, mips, faces, pixels, file_bytes, blocks * 16


def pick_samples(data):
    groups = {name: [] for name in FORMATS.values()}
    for p in data.rglob("*"):
        if p.is_file() and p.suffix.lower() == ".dds":
            info = dds_info(p)
            if info: groups[info[0]].append((p, info))
    counts = {"DXT1": 26, "DXT3": 8, "DXT5": 26}
    selected = []
    for fmt, needed in counts.items():
        rows = sorted(groups[fmt], key=lambda row: (row[1][1] * row[1][2], row[1][6]))
        if len(rows) < needed:
            raise RuntimeError(f"only {len(rows)} valid {fmt} files, need {needed}")
        indexes = sorted({round(i * (len(rows) - 1) / (needed - 1)) for i in range(needed)}) if needed > 1 else [0]
        selected += [(p, info) for p, info in (rows[i] for i in indexes)]
    selected_paths = {p for p, _ in selected}
    selected += [(p, info) for rows in groups.values() for p, info in rows if info[4] == 6 and p not in selected_paths]
    if len(selected) < 60:
        raise RuntimeError(f"sample contains only {len(selected)} DDS files")
    return selected


def check_pack(path):
    data = path.read_bytes()
    header = struct.unpack_from("<IIIIQQQQII4I", data, 0)
    magic, version, family, count, index_offset, payload_bytes, source_bytes, _container, sources, skipped, *_ = header
    if magic != 0x33585455 or version != 2 or family not in (1, 2):
        raise RuntimeError("invalid UTX3 header")
    entry_size = struct.calcsize("<QQQIIIHHHHI")
    if len(data) != index_offset + count * entry_size or payload_bytes != index_offset - struct.calcsize("<IIIIQQQQII4I"):
        raise RuntimeError("invalid UTX3 extent/size")
    entries = [struct.unpack_from("<QQQIIIHHHHI", data, index_offset + i * entry_size) for i in range(count)]
    keys = [e[0] for e in entries]
    if keys != sorted(set(keys)):
        raise RuntimeError("UTX3 index keys are not unique and sorted")
    for key, raw_off, packed_off, raw_size, packed_size, gl, width, height, levels, dxt, reserved in entries:
        fourcc = 0x00545844 | (dxt << 24)
        if not width or not height or levels != 1 or dxt not in (ord("1"), ord("3"), ord("5")) or reserved:
            raise RuntimeError("invalid UTX3 entry metadata")
        blocks = ((width + 3) // 4) * ((height + 3) // 4)
        if raw_size != blocks * (8 if fourcc == 0x31545844 else 16):
            raise RuntimeError("raw BC level size mismatch")
        expected = blocks * (8 if gl == 0x9274 else 16)
        if packed_size != expected or raw_off < 72 or packed_off != raw_off + raw_size or packed_off + packed_size > index_offset:
            raise RuntimeError("converted level size or payload range mismatch")
    return {"family": family, "entries": count, "sources": sources, "skipped": skipped,
            "bytes": len(data), "source_bytes": source_bytes, "keys": set(keys), "index": entries}


def main():
    global shlex_quote
    data = GAME / "Data"
    selected = pick_samples(data)
    if len(selected) < 60 or {row[1][0] for row in selected} != set(FORMATS.values()):
        raise RuntimeError("DDS sample does not include all three BC formats")
    if len({(info[1], info[2]) for _, info in selected}) < 4 or not any(info[4] == 6 for _, info in selected):
        raise RuntimeError("DDS sample must include different sizes and all available cube DDS files")
    BUILD.mkdir(parents=True, exist_ok=True)
    cli = BUILD / "texconv-cli"
    lookup = BUILD / "texture-cache-lookup"
    root = wsl_path(ROOT)
    astc, etcpak = wsl_path(REFERENCE / "astcenc/Source"), wsl_path(REFERENCE / "etcpak")
    sources = sorted((REFERENCE / "astcenc/Source").glob("astcenc_*.cpp"))
    sources += [REFERENCE / "etcpak" / n for n in ("ProcessRGB.cpp", "Tables.cpp", "Dither.cpp", "Decode.cpp")]
    sources += [ROOT / "android/texconv/codec.cpp", ROOT / "android/texconv/cryo_textures.cpp"]
    source_args = " ".join(wsl_path(p) for p in sources)
    compile_cli = (f"g++ -O2 -std=c++17 -pthread -DTEXCONV_CLI -DBCDEC_STATIC -DBCDEC_IMPLEMENTATION "
                   f"-DASTCENC_NEON=0 -DASTCENC_SVE=0 -DASTCENC_SSE=0 -DASTCENC_AVX=0 -DASTCENC_POPCNT=0 -DASTCENC_F16C=0 "
                   f"-I{astc} -I{etcpak} -I{root}/android/texconv {source_args} -lm -o {wsl_path(cli)}")
    compile_lookup = (f"gcc -O2 -D_GNU_SOURCE -std=c11 -I{root}/android/host -I{root}/android/runtime -I{root}/android/texconv "
                      f"{root}/tests/texture_cache_lookup_test.c {root}/android/host/texture_cache.c -o {wsl_path(lookup)}")
    run_wsl(compile_cli, check=True)
    run_wsl(compile_lookup, check=True)
    with tempfile.TemporaryDirectory(prefix="cryo-texconv-test-", dir=BUILD) as temp:
        tmp = Path(temp); sample_game = tmp / "game"; sample_data = sample_game / "Data"; cache = tmp / "cache"
        sample_data.mkdir(parents=True); cache.mkdir()
        sample_copy = []
        for i, (source, info) in enumerate(selected):
            target = sample_data / f"{info[0]}_{i:03}.dds"
            shutil.copyfile(source, target); sample_copy.append((target, info))
        sample_bytes = sum(info[6] for _, info in selected)
        sample_pixels = sum(info[5] for _, info in selected)
        tic = time.perf_counter()
        quality = {"ETC2": [], "ASTC": []}
        quality_seconds = {}
        for family in (1, 2):
            name = "ETC2" if family == 1 else "ASTC"
            family_start = time.perf_counter()
            for dds, info in sample_copy:
                result = run_wsl(f"{wsl_path(cli)} quality {wsl_path(dds)} {family}", capture=True)
                values = dict(part.split("=", 1) for part in result.stdout.strip().split())
                quality[name].append((info[0], float(values["psnr"])))
            quality_seconds[name] = time.perf_counter() - family_start
        etc_start = time.perf_counter()
        run_wsl(f"{wsl_path(cli)} convert {wsl_path(sample_game)} {wsl_path(cache)} 1")
        etc_convert_seconds = time.perf_counter() - etc_start
        etc_pack_path = cache / "Data/port-textures.tvt"
        etc_pack = check_pack(etc_pack_path)
        expected_levels = sum(info[3] * info[4] for _, info in sample_copy)
        if etc_pack["sources"] != len(sample_copy) or etc_pack["entries"] > expected_levels:
            raise RuntimeError("UTX3 source or mip-face level count mismatch")
        lookup_env = {"PORT_TEXTURE_CACHE_ROOT": wsl_path(cache)}
        lookup_results = 0
        for dds, _info in sample_copy:
            run_wsl(f"{wsl_path(lookup)} {wsl_path(dds)}", env=lookup_env, capture=True)
            lookup_results += 1
        etc_size = etc_pack["bytes"]
        # Kill an ASTC replacement after it has emitted a partial .part; the complete ETC2 stays readable.
        kill_cmd = (f"CRYO_TEXCONV_TEST_DELAY_MS=100 timeout -s KILL 2s {wsl_path(cli)} convert "
                    f"{wsl_path(sample_game)} {wsl_path(cache)} 2")
        killed = run_wsl(kill_cmd, check=False, capture=True)
        if killed.returncode == 0:
            raise RuntimeError("kill-mid-conversion command unexpectedly completed")
        if not etc_pack_path.with_name(etc_pack_path.name + ".part").is_file():
            raise RuntimeError("kill-mid-conversion did not leave the interrupted temporary file")
        preserved = check_pack(etc_pack_path)
        if preserved["family"] != 1:
            raise RuntimeError("killed replacement damaged the previous complete pack")
        astc_start = time.perf_counter()
        run_wsl(f"{wsl_path(cli)} convert {wsl_path(sample_game)} {wsl_path(cache)} 2")
        astc_convert_seconds = time.perf_counter() - astc_start
        astc_pack = check_pack(etc_pack_path)
        if astc_pack["family"] != 2:
            raise RuntimeError("restart did not atomically install the ASTC pack")
        run_wsl(f"{wsl_path(cli)} undo {wsl_path(sample_game)} {wsl_path(cache)}")
        if etc_pack_path.exists() or etc_pack_path.with_name(etc_pack_path.name + ".part").exists():
            raise RuntimeError("Undo did not remove the pack and partial file")
    # Header-only whole-corpus estimate; includes un-deduplicated per-level entries and a 20% write margin.
    full_info = [dds_info(p) for p in data.rglob("*") if p.is_file() and p.suffix.lower() == ".dds"]
    full_info = [row for row in full_info if row]
    full_counts = {fmt: sum(1 for row in full_info if row[0] == fmt) for fmt in FORMATS.values()}
    if len(full_info) != 2713 or full_counts != {"DXT1": 839, "DXT3": 8, "DXT5": 1866}:
        raise RuntimeError(f"full DDS validation mismatch: {len(full_info)} files, {full_counts}")
    total_pixels = sum(row[5] for row in full_info)
    total_work = sum(row[7] for row in full_info)
    full_bytes = sum(row[6] for row in full_info)
    sample_work = sum(info[7] for _, info in selected)
    scale = total_work / sample_work
    raw_bytes = etc2_low = etc2_high = astc_bytes = full_levels = 0
    for row in full_info:
        fmt, width, height, mips, faces = row[:5]
        block_bytes = 8 if fmt == "DXT1" else 16
        for level in range(mips):
            w, h = max(1, width >> level), max(1, height >> level)
            blocks = ((w + 3) // 4) * ((h + 3) // 4) * faces
            raw = blocks * block_bytes; raw_bytes += raw; full_levels += faces
            astc_bytes += blocks * 16; etc2_low += blocks * (8 if fmt == "DXT1" else 16)
            etc2_high += blocks * 16
    pack_index = full_levels * struct.calcsize("<QQQIIIHHHHI")
    astc_est = raw_bytes + astc_bytes + pack_index + 72
    etc2_low_est, etc2_high_est = raw_bytes + etc2_low + pack_index + 72, raw_bytes + etc2_high + pack_index + 72
    print(f"PC DDS sample: {len(selected)} files, {sample_bytes:,} bytes, {sample_pixels:,} mip-texels, "
          f"formats {sum(1 for _,i in selected if i[0]=='DXT1')} DXT1 / {sum(1 for _,i in selected if i[0]=='DXT3')} DXT3 / "
          f"{sum(1 for _,i in selected if i[0]=='DXT5')} DXT5, all sampled cube files included")
    for name in ("ETC2", "ASTC"):
        by_format = {}
        for fmt, score in quality[name]: by_format.setdefault(fmt, []).append(score)
        print(name + " mean PSNR dB: " + ", ".join(f"{fmt}={sum(v)/len(v):.2f}" for fmt, v in by_format.items()))
    print(f"Quality sample time ETC2={quality_seconds['ETC2']:.2f}s, ASTC={quality_seconds['ASTC']:.2f}s.")
    print(f"Full time estimate from {sample_work:,} sample / {total_work:,} total BC texel-slots: "
          f"ETC2 encode ~{etc_convert_seconds*scale:.0f}s; ASTC encode ~{astc_convert_seconds*scale:.0f}s (PC, linear extrapolation).")
    print(f"ETC2 pack estimate {etc2_low_est/1e9:.2f}-{etc2_high_est/1e9:.2f} GB (modeled DXT1 opaque-to-alpha); "
          f"ASTC pack estimate {astc_est/1e9:.2f} GB, before exact content deduplication.")
    print(f"ETC2 sample pack {etc_size:,} bytes ({etc_pack['entries']:,} unique levels); ASTC pack {astc_pack['bytes']:,} bytes "
          f"({astc_pack['entries']:,} unique levels); renderer lookup passed for {lookup_results} real DDS files.")
    print(f"Whole-data source {len(full_info)} DDS / {full_bytes:,} bytes / {total_pixels:,} mip-texels / "
          f"{full_levels:,} mip-face levels; cube DDS are included.")


if __name__ == "__main__":
    import shlex
    main()
