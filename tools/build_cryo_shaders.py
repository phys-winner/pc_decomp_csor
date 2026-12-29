"""Pretranslate Cryostasis SM4 effect bytecode to the renderer's shader library.

The .fxo files already contain DXBC. This tool extracts each unique shader container,
translates it with the BioShock port's bs_shaderc (DXVK DXBC -> GLSL, on the PC),
then glslc (NDK) produces Vulkan 1.1 SPIR-V. The device looks the program up by the
FNV-1a 64 of the DXBC Create*Shader receives. Nothing compiles HLSL on the phone.

SM2/SM3 .fxo files are D3DX9 effect bytecode. They are not part of this library:
shader model 4 is the path the port boots, and that path calls the Direct3D 10 device.
"""
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(os.environ.get("CRYO_GAME", r"C:\Games\Cryostasis")) / "Data/Scripts/shaders"
BIOSHOCK_TOOLS = ROOT / "reference/bioshock/tools"
SHADER_ABI = 2  # android/render10/r10_shaderlib.h
D3DX10_IMAGE = ROOT / "generated/input/d3dx10_39.dll"
WORK = ROOT / "build/render10/shaderlib"
OUTPUT = ROOT / "build/render10/cryo_shaderlib10.bin"

# These are the five point -> four-vertex triangle-strip passes paired with
# vertex shader 324fb088bf86cab2. No other GS can use that vertex input ABI.
FLUID_GS = {"6b466715dc6a1c24", "1228cfcd70e45224", "f44598cf2b8ef287",
            "dbd482cc0ac58464", "28b6fdfee3dc2f5a"}


def expand_fluid(row):
    """Run the original GS through the requested EmitVertex in each VS invocation.

    The common VS reads two adjacent float4s from a typed buffer. Supply them
    with a divisor of one and fold its scale/lifetime conversion into main.
    Preserve the emitted varyings and apply the clip transform exactly once.
    """
    text = row["es"]
    replacements = [
        ("layout(points) in;\nlayout(max_vertices = 4, triangle_strip) out;", ""),
        ("layout(location = 0) in vec4 v0[1];", "layout(location = 0) in vec4 particle_position;"),
        ("layout(location = 1) in vec3 v1[1];", "layout(location = 1) in vec4 particle_velocity;"),
        ("vec4 shader_in[1][2];", "vec4 shader_in[2];"),
        ("shader_in[0][", "shader_in["),
        ("void gs_main()\n{", "void gs_main()\n{\n    int corner = 0;"),
        ("EmitVertex();", "if (corner++ == gl_VertexID) return;"),
        ("EndPrimitive();", ""),
        ("shader_in[0] = v0[0];", """float age = particle_position.w * uintBitsToFloat(983815946u);
    shader_in[0] = vec4(particle_position.xyz * 128.0, isnan(age) ? 2.5 : min(age, 2.5));"""),
        ("shader_in[1] = vec4(v1[0].x, v1[0].y, v1[0].z, shader_in[1].w);",
         "shader_in[1] = particle_velocity;"),
    ]
    for before, after in replacements:
        if before not in text:
            raise ValueError(f"{row['hash']}: unexpected geometry shader, missing {before!r}")
        text = text.replace(before, after)
    if row["bindings"] != [[6, 320, 2147483647]] or row["ubos"] != [[0, 0]]:
        raise ValueError(f"{row['hash']}: unexpected geometry shader bindings")
    # Keep the original DXBC key for GSSetShader. Only GLES supports this
    # expansion. A geometry SPIR-V module is not a valid vertex module.
    row.update(type=1, es=text, bindings=[[6, 160, 2147483647]], spirv=b"")


def lower_buffer_textures(row):
    """Map VS typed reads (icicles and particle positions) to ES 3.0 texelFetch.

    The DXVK buffer binding numbers 192 and 193 are not GLES texture units.
    PS uses 0..5. Reserve 14 and 15 for these two vertex texture views.
    """
    text = row["es"]
    if "samplerBuffer" not in text:
        return
    for slot in (0, 1):
        decl = f"layout(binding = {192 + slot}) uniform highp samplerBuffer t{slot};"
        if decl not in text:
            continue
        unit = 14 + slot
        text = text.replace(decl, f"""layout(binding = {unit}) uniform highp sampler2D typed{slot};
vec4 read_buffer{slot}(int i) {{ return texelFetch(typed{slot}, ivec2(i & 1023, i >> 10), 0); }}""")
        text = text.replace(f"texelFetch(t{slot}, ", f"read_buffer{slot}(")
        row["combined"].append([unit, slot, -1])
    if "samplerBuffer" in text or row["type"] != 1:
        raise ValueError(f"{row['hash']}: unexpected ES buffer texture")
    row["es"] = text


def containers(data):
    found = []
    start = 0
    while True:
        at = data.find(b"DXBC", start)
        if at < 0:
            break
        start = at + 4
        if at + 32 > len(data):
            continue
        version, size, count = struct.unpack_from("<III", data, at + 20)
        if version != 1 or size < 32 or count == 0 or count > 64 or at + size > len(data):
            continue
        if at + 32 + 4 * count > at + size:
            continue
        fourcc = []
        ok = True
        for index in range(count):
            offset = struct.unpack_from("<I", data, at + 32 + 4 * index)[0]
            if offset + 8 > size:
                ok = False
                break
            fourcc.append(data[at + offset:at + offset + 4])
        if ok:
            found.append((at, size, tuple(fourcc)))
    return found


def shader_blobs(helper):
    unique = {}
    for path in GAME.rglob("*.fxo"):
        data = path.read_bytes()
        for at, size, fourcc in containers(data):
            if b"SHDR" not in fourcc and b"SHEX" not in fourcc:
                continue
            blob = data[at:at + size]
            unique.setdefault(blob, path.name)
    if not unique:
        raise SystemExit("no SM4 shaders in game effects under " + str(GAME))
    for _, blob in helper:
        unique.setdefault(blob, D3DX10_IMAGE.name)
    return list(unique)


def declare_base_vertex(text):
    """GLES has no gl_BaseVertex. The translator names that builtin cryo_base_vertex
    and the GLES draw sets the uniform to the draw's base vertex."""
    if "cryo_base_vertex" not in text or "uniform int cryo_base_vertex;" in text:
        return text
    lines = text.split("\n")
    at = 0
    while at < len(lines) and (lines[at].startswith("#") or lines[at].startswith("precision ") or lines[at].strip() == ""):
        at += 1
    lines.insert(at, "uniform int cryo_base_vertex;")
    return "\n".join(lines)


def enable_draw_parameters(lib):
    before = "\tcase BuiltInBaseVertex:\n\t\tif (options.es)\n\t\t\tSPIRV_CROSS_THROW(\"BaseVertex not supported in ES profile.\");\n"
    after = "\tcase BuiltInBaseVertex:\n\t\tif (options.es)\n\t\t\treturn \"cryo_base_vertex\";\n"
    if (before, after) not in lib.CROSS_OVERLAY:
        lib.CROSS_OVERLAY.append((before, after))
    # GLSL ES supplies InstanceID relative to the draw. SPIRV-Cross already declares the base uniform.
    instance = '\tcase BuiltInBaseInstance:\n\t\tif (options.es)\n\t\t\tSPIRV_CROSS_THROW("BaseInstance not supported in ES profile.");\n'
    instance_index = '\tcase BuiltInInstanceIndex:\n\t\tif (options.vulkan_semantics)'
    for source, target in (
        (instance, '\tcase BuiltInBaseInstance:\n\t\tif (options.es) return "SPIRV_Cross_BaseInstance";\n'),
        (instance_index, '\tcase BuiltInInstanceIndex:\n\t\tif (options.es) return "(gl_InstanceID + SPIRV_Cross_BaseInstance)";\n\t\tif (options.vulkan_semantics)'),
    ):
        if (source, target) not in lib.CROSS_OVERLAY:
            lib.CROSS_OVERLAY.append((source, target))
    return lib.host_exe()


def main():
    image = D3DX10_IMAGE.read_bytes()
    helpers = [(at, image[at:at + size]) for at, size, kinds in containers(image) if b"SHDR" in kinds or b"SHEX" in kinds]
    if not helpers:
        raise SystemExit("D3DX10 image has no embedded shader programs")
    blobs = shader_blobs(helpers)
    if not blobs:
        raise SystemExit("no SM4 shader DXBC under " + str(GAME))
    print(f"unique shader DXBC: {len(blobs)}", flush=True)
    sys.path.insert(0, str(BIOSHOCK_TOOLS))
    import build_shaderlib10 as lib

    # Keep the GLES overlays and translator objects local to this port.
    lib.WORK = WORK
    lib.TREE = WORK / "tree"
    WORK.mkdir(parents=True, exist_ok=True)
    translator = enable_draw_parameters(lib)
    payload = bytearray()
    for blob in blobs:
        payload += struct.pack("<II", 0, len(blob)) + blob + b"\0" * (-len(blob) % 4)
    (WORK / "input.bin").write_bytes(payload)
    done = subprocess.run([str(translator), str(WORK / "input.bin"), str(WORK / "translated.jsonl")],
                          capture_output=True, text=True)
    print(done.stdout.strip(), flush=True)
    if done.returncode:
        raise SystemExit("bs_shaderc failed:\n" + done.stderr[-4000:])
    rows = [json.loads(line) for line in (WORK / "translated.jsonl").read_text(encoding="utf-8").splitlines() if line]
    if len(rows) != len(blobs):
        raise SystemExit(f"translator returned {len(rows)} rows for {len(blobs)} containers")
    kept, failed = [], []
    for blob, row in zip(blobs, rows):
        if "error" in row:
            failed.append((row.get("hash", "?"), row["error"]))
            continue
        row["es"] = declare_base_vertex(lib.es_fixup(re.sub(r"/\*@Q\d+@\*/", "", row["es"]), row["type"] == 0))
        row["vk"] = lib.vk_fixup(row["vk"], row["type"] == 0)
        row["interface"] = lib.interface(blob)
        row["sha"] = hashlib.sha256(blob).hexdigest()
        kept.append(row)
    print(f"translated {len(kept)}, failed {len(failed)}", flush=True)
    if failed:
        (WORK / "translate-errors.txt").write_text("\n\n".join(f"{name}\n{error}" for name, error in failed), encoding="utf-8")
    jobs = []
    for index, row in enumerate(kept):
        stage = "frag" if row["type"] == 0 else "vert" if row["type"] == 1 else "geom"
        jobs.append(((index, "spirv"), row["vk"], stage))
        if row["clip_distance"]:
            jobs.append(((index, "spirv_noclip"), lib.strip_clip(row["vk"]), stage))
    errors = []
    import concurrent.futures
    with concurrent.futures.ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        for (index, field), spirv, error in pool.map(lib.glslc_one, jobs):
            if error:
                errors.append((kept[index]["hash"], error))
            else:
                kept[index][field] = spirv
    bad = {name for name, _error in errors}
    if errors:
        (WORK / "glslc-errors.txt").write_text("\n\n".join(f"{name}\n{error}" for name, error in errors), encoding="utf-8")
    ready = [row for row in kept if row["hash"] not in bad and row.get("spirv")]
    print(f"glslc rejected {len(bad)}, packing {len(ready)}", flush=True)
    geometry = [row for row in ready if row["type"] == 2 and row["hash"] in FLUID_GS]
    for row in geometry:
        expand_fluid(row)
    ready = [row for row in ready if row["type"] in (0, 1)]
    for row in ready:
        lower_buffer_textures(row)
    if geometry:
        print(f"geometry shaders expanded to instanced vertex shaders: {len(geometry)}", flush=True)
    if not ready:
        raise SystemExit("no shader survived translation")
    library, key, sizes = lib.pack(ready, [], [], [], b"cryostasis-sm4", version=SHADER_ABI)
    index = {row["sha"]: (i, row["type"]) for i, row in enumerate(sorted(ready, key=lambda row: (int(row["hash"], 16), row["size"])))}
    references = []
    for offset, blob in helpers:
        digest = hashlib.sha256(blob).hexdigest()
        if digest not in index:
            raise SystemExit("D3DX10 helper shader lacks a native program: " + digest)
        program, stage = index[digest]
        references.append(dict(offset=offset, size=len(blob), shader=program, stage=stage, sha256=digest))
    OUTPUT.write_bytes(library)
    manifest = {
        "library": OUTPUT.name,
        "sha256": hashlib.sha256(library).hexdigest(),
        "bytes": len(library),
        "key": f"{key:016x}",
        "shaders": len(ready),
        "d3dx10": {"sha256": hashlib.sha256(image).hexdigest(), "references": references},
        "translate_failed": len(failed),
        "glslc_failed": len(bad),
        **sizes,
    }
    OUTPUT.with_suffix(".json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(manifest, indent=2), flush=True)


if __name__ == "__main__":
    main()
