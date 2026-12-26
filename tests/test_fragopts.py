"""CRYO_GLES_FRAGOPTS (android/render10/r10_fragopts.h) on the PC's OpenGL driver: the particle shader of the game against its variant that stops early.
Random quads with the game's own particle textures are blended into an 8 bit target by both; every pixel has to be equal, and the count of samples that
reach the blend shows what is saved. The variant is made with the strings of the C source.
Bits 4, 8, 16: every pixel shader that they change, old against new text on random inputs, float results compared bit by bit.
usage: test_fragopts.py particles|branches [rounds] [limit], or half [rounds]: how much the picture of CRYO_GLES_HALFPART differs    limit: another threshold in the place of 0.00195, for a check of the test
       test_fragopts.py 4|8|16|28|32|64 [rounds] [shader ...]    l behind the number: all textures at level 0; m: a mutant without the second pass of the loop
       test_fragopts.py blur [rounds]    the blur with 7 reads (256) against the game's with 13, with the game's vertex shaders
       test_fragopts.py focus [rounds]    the depth of field with 1 or 7 reads (512) against the game's with 13, with the game's vertex shader
       test_fragopts.py light [rounds]    light at half the width and height over a full size picture (r10_lighthalf.h)
       test_fragopts.py horizon [rounds]    a scene like the open ice (horizon, near things at the right end) at both small sizes, and the small scene depth itself
       test_fragopts.py snow [rounds]    CRYO_SNOW_CUT: snowflakes as whole quads and cut to the part of the picture that has flakes
       test_fragopts.py table    the list of tools/frag_loops.py is up to date
64: blended into an 8 bit target.
Needs moderngl, numpy, Pillow, the game's data and build/render10/shaderlib/translated.jsonl (CRYO_SHADERLIB_ROWS)"""
import ctypes
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

import moderngl
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import frag_loops

ROWS = Path(os.environ.get("CRYO_SHADERLIB_ROWS", ROOT.parent / "cryostasis/build/render10/shaderlib/translated.jsonl"))
GFX = Path("C:/Games/Cryostasis/Data/Textures/gfx")
TEXTURES = ["snow/snowflakes01.tga", "snow/snowyhaze01.tga", "smoke/smoke10_n.tga", "smoke/smoke15_n.tga", "smoke/smoke3_n.tga"]
VERTEX = """#version 320 es
layout(location = 0) in vec2 at; layout(location = 1) in vec4 a1; layout(location = 2) in vec4 a2; layout(location = 3) in vec3 a3; layout(location = 4) in vec4 a4;
layout(location = 1) out vec4 v1; layout(location = 2) out vec4 v2; layout(location = 3) out vec3 v3; layout(location = 4) out vec4 v4;
void main() { gl_Position = vec4(at, 0.0, 1.0); v1 = a1; v2 = a2; v3 = a3; v4 = a4; }"""
W, H = 600, 270
STUB = r"""
typedef unsigned long long size_t, uint64_t;
#define NULL ((void *)0)
#define UINT64_C(x) x##ull
static char heap[1 << 23]; static size_t used;
static void *malloc(size_t n) { void *p = heap + used; used += (n + 15) & ~15ull; return used <= sizeof heap ? p : NULL; }
static void free(void *p) { (void)p; }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }
void *memcpy(void *a, const void *b, size_t n) { for (size_t i = 0; i < n; ++i) ((char *)a)[i] = ((const char *)b)[i]; return a; }
void *memmove(void *a, const void *b, size_t n) { if ((char *)a <= (const char *)b) return memcpy(a, b, n); while (n--) ((char *)a)[n] = ((const char *)b)[n]; return a; }
int strncmp(const char *a, const char *b, size_t n) { for (; n; --n, ++a, ++b) { if (*a != *b) return *a - *b; if (!*a) break; } return 0; }
char *strchr(const char *s, int c) { for (; ; ++s) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; } }
char *strrchr(const char *s, int c) { const char *at = NULL; for (; *s; ++s) if (*s == (char)c) at = s; return (char *)at; }
char *strstr(const char *s, const char *w) { size_t n = strlen(w); for (; *s; ++s) if (*s == *w && !strncmp(s, w, n)) return (char *)s; return NULL; }
#include "r10_fragtext.h"
__declspec(dllexport) const char *run(const char *from, uint64_t hash, int bits)
{
    used = 0;
    char *text = malloc(strlen(from) + 1);
    memcpy(text, from, strlen(from) + 1);
    if (bits & FRAG_EARLY) text = frag_early_text(text, bits);
    if (bits & 0x3000) text = frag_half_text(text, !!(bits & 0x1000), !!(bits & 0x4000));
#ifdef FRAG_BLUR_ROWS              /* test_halfpart.py also builds an older header */
    if (bits == FRAG_BLUR) return frag_blur_text(text, hash);
#endif
#ifdef FRAG_FOCUS_ROWS
    if (bits == 0x20000) return frag_light_text(text);
    if ((bits & 0xFFFF) == FRAG_FOCUS) return frag_focus_text(text, hash, bits >> 16);      /* 0x10000: the sampler filters */
#endif
    text = frag_text(text, hash, bits);
    return bits & FRAG_ZERO ? frag_zero_text(text, bits >> 8) : text;
}
__declspec(dllexport) const char *over(int which) { return which == 0 ? frag_half_near : which == 1 ? frag_quarter_near : which == 2 ? frag_quarter_depth : which == 3 ? frag_haze_over : which == 4 ? frag_half_depth_float : frag_quarter_depth_float; }
int __stdcall DllMainCRTStartup(void *a, unsigned b, void *c) { return 1; }
"""


def text_functions():
    """the C functions of r10_fragtext.h in a small DLL (clang of the NDK, or CRYO_CLANG_BIN)"""
    clang = Path(os.environ.get("CRYO_CLANG_BIN", Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin"))
    out = Path(tempfile.gettempdir()) / "cryo_fragtext"
    out.mkdir(exist_ok=True)
    (out / "text.c").write_text(STUB, encoding="utf-8")
    subprocess.run([clang / "clang.exe", "--target=x86_64-w64-mingw32", "-O1", "-ffreestanding", "-fno-builtin", "-nostdinc", "-Wno-incompatible-library-redeclaration",
                    f"-I{ROOT / 'android/render10'}", "-c", out / "text.c", "-o", out / "text.o"], check=True)
    dll = out / f"text{os.getpid()}_{ROOT.name}.dll"
    subprocess.run([clang / "ld.lld.exe", "-m", "i386pep", "-shared", "-e", "DllMainCRTStartup", out / "text.o", "-o", dll], check=True)
    run = ctypes.CDLL(str(dll)).run
    run.restype, run.argtypes = ctypes.c_char_p, [ctypes.c_char_p, ctypes.c_uint64, ctypes.c_int]

    def change(text, shader, bits):
        new = run(text.encode(), int(shader, 16), bits)
        assert new, shader
        return new.decode()
    over = ctypes.CDLL(str(dll)).over
    over.restype = ctypes.c_char_p
    change.over = lambda which: over(which).decode()       # over the picture: 0 half, 1 quarter, 3 both with the depth as one number; the small scene depth: 2 quarter; as one number: 4 half, 5 quarter
    return change


def particles(gl, change, rounds, limit, bits=1):
    shaders = {h: text for h, text in frag_loops.shaders(ROWS) if h in ("815176b653e34a22", "32d6f7c7dc6c2e21")}
    assert len(shaders) == 2
    rng = np.random.default_rng(1)
    pictures = []
    for name in TEXTURES:
        t = gl.texture(*(lambda i: (i.size, 4, i.tobytes()))(Image.open(GFX / name).convert("RGBA")))
        t.build_mipmaps()
        t.filter = (moderngl.LINEAR_MIPMAP_LINEAR, moderngl.LINEAR)
        pictures.append(t)
    light = gl.texture((64, 64), 4, rng.integers(0, 256, (64, 64, 4), np.uint8).tobytes())
    light.build_mipmaps()
    light.filter = (moderngl.LINEAR_MIPMAP_LINEAR, moderngl.LINEAR)
    depth = gl.texture((W, H), 4)
    depth.filter = (moderngl.NEAREST, moderngl.NEAREST)
    targets = [gl.framebuffer([gl.texture((W, H), 4)]) for _ in range(2)]
    constants = gl.buffer(reserve=15 * 16)
    constants.bind_to_uniform_block(16)
    wrong, worst, drawn, per = 0, 0, 0, {}
    for shader, text in shaders.items():
        programs = [gl.program(vertex_shader=VERTEX, fragment_shader=t) for t in (text, change(text, shader, bits).replace("0.00195", limit))]
        for k in range(rounds):
            quads = int(rng.integers(1, 40))
            c = np.zeros((15, 4), "f4")
            c[4, :2] = (65535, 1) if rng.random() < .5 else (rng.uniform(0, 4000), rng.uniform(1, 5000))        # fog
            c[14, 3] = rng.uniform(500, 40000)
            constants.write(c.tobytes())
            zs = rng.uniform(0, 256, (H // 9, W // 10)).repeat(9, 0).repeat(10, 1)
            pixels = np.zeros((H, W, 4), np.uint8)
            pixels[..., 1] = zs
            pixels[..., 0] = (zs % 1) * 255
            depth.write(pixels.tobytes())
            data = np.zeros((quads, 6, 17), "f4")
            for q in range(quads):
                at, size, uv = rng.uniform(-1, 1, 2), rng.uniform(.02, 1.5, 2), rng.integers(0, 2, 2)
                w, fade, level = rng.uniform(.5, 50), rng.choice([0, .002, .05, .3, 1, 1.5, -.5]) * rng.uniform(.5, 1) if k % 2 else rng.uniform(.3, 1), rng.uniform(0, 1)
                colour = rng.uniform(0, 1.2, 3)
                for i, (x, y) in enumerate(((0, 0), (1, 0), (1, 1), (0, 0), (1, 1), (0, 1))):
                    p = at + size * (np.array((x, y)) - .5)
                    data[q, i] = [*p, x ^ uv[0], y ^ uv[1], level, rng.uniform(0, 256), rng.uniform(0, w), rng.uniform(0, w), 0, w, p[0] * w, -p[1] * w, w, *colour, fade]
            buffer = gl.buffer(data.tobytes())
            back = rng.integers(0, 256, (H, W, 4), np.uint8).tobytes()
            which = int(rng.integers(len(pictures)))
            additive, results = rng.random() < .3, []
            for i, (program, target) in enumerate(zip(programs, targets)):
                target.color_attachments[0].write(back)
                target.use()
                target.color_mask = True, True, True, False
                gl.enable(moderngl.BLEND)
                gl.blend_func = (moderngl.SRC_ALPHA, moderngl.ONE if additive else moderngl.ONE_MINUS_SRC_ALPHA)
                depth.use(0)
                pictures[which].use(1)
                light.use(2)
                query = gl.query(samples=True)
                with query:
                    gl.vertex_array(program, [(buffer, "2f 4f 4f 3f 4f", *range(5))]).render()
                if k % 2 == 0:          # particles with an ordinary fade
                    per.setdefault(which, [0, 0])[i] += query.samples
                results.append(np.frombuffer(target.color_attachments[0].read(), np.uint8).astype(int))
            buffer.release()
            drawn += int((results[0] != np.frombuffer(back, np.uint8)).sum())
            d = np.abs(results[0] - results[1])
            wrong += int((d > 0).sum())
            worst = max(worst, int(d.max()))
    print(gl.info["GL_RENDERER"], f"{2 * rounds} pictures, {drawn} channel values changed by the particles, {wrong} differ between the two shaders, largest difference {worst}")
    print("samples that still reach the blend, fades of 0.3 to 1:", "; ".join(f"{TEXTURES[k]} {100 * v[1] / v[0]:.0f} %" for k, v in sorted(per.items())))
    return wrong > 0


def snow(gl, change, rounds):
    """CRYO_SNOW_CUT: snowflakes as whole quads and as the parts that android/native/particle_quads.c makes of them (its numbers are read from the source), with the game's
    vertex and pixel shader and the particle variant that stops early, into 8 bits. Prints the pixels that are drawn and how far the pictures differ. Lighting: the vertex
    shader gives each corner a share of the light that ends at two distances; near them a smaller quad has slightly other values between its corners."""
    source = (ROOT / "android/native/particle_quads.c").read_text(encoding="utf-8")
    parts = [np.array([float(v) for v in m]) / 256 for m in re.findall(r"= CUT\((\d+), (\d+), (\d+), (\d+)\)", source.replace("), level3", "), = level3").replace("level3[2][4][2] = CUT", "= CUT"))]
    limits = [float(a) / float(b) for a, b in re.findall(r"slope >= ([\d.]+)f / ([\d.]+)f", source)]
    assert len(parts) == len(limits) == 2 and limits[0] > limits[1]
    text = {json.loads(l)["hash"]: json.loads(l)["es"] for l in ROWS.read_text(encoding="utf-8").splitlines() if l[:60].find("c197bbf3b89c09b9") > 0 or l[:60].find("815176b653e34a22") > 0}
    pixel, vertex = (re.sub(r"/\*@Q\d+@\*/", "", text[h]) for h in ("815176b653e34a22", "c197bbf3b89c09b9"))
    programs = [gl.program(vertex_shader=vertex, fragment_shader=change(pixel, "815176b653e34a22", bits)) for bits in (1, 0)]
    rng, W, H = np.random.default_rng(5), 1200, 540
    image = Image.open(GFX / TEXTURES[0]).convert("RGBA")
    flakes = gl.texture(image.size, 4, image.tobytes())
    flakes.build_mipmaps()
    light = gl.texture((64, 64), 4, np.asarray(Image.fromarray(rng.integers(0, 256, (6, 6, 4), np.uint8)).resize((64, 64), Image.BILINEAR)).tobytes())
    light.filter = (moderngl.LINEAR, moderngl.LINEAR)
    depth = gl.texture((W, H), 4)
    depth.filter = (moderngl.NEAREST, moderngl.NEAREST)
    target = gl.framebuffer([gl.texture((W, H), 4)])
    blocks = [gl.buffer(reserve=15 * 16) for _ in range(2)]
    blocks[0].bind_to_uniform_block(0)
    blocks[1].bind_to_uniform_block(16)
    bad = 0
    for name, planes in (("light the same at all corners or linear", False), ("light ends inside of quads", True)):
        for sampler in (moderngl.LINEAR_MIPMAP_NEAREST, moderngl.LINEAR_MIPMAP_LINEAR):
            flakes.filter = (sampler, moderngl.LINEAR)
            samples, over, worst, changed, times, kinds = [0, 0], [0, 0, 0], 0, 0, [0, 0], [0, 0, 0]
            for k in range(rounds):
                focal = .8                              # par_WorldViewProj in a trace of the game
                v, c = np.zeros((15, 4), "f4"), np.zeros((15, 4), "f4")
                v[0, 0], v[1, 1], v[2], v[3, 2] = focal, focal * W / H, (0, 0, 1.00012, -8.00098), 1
                v[14, 3] = c[14, 3] = 38912
                v[7], v[8], v[10] = (.4, .1, .5, 9), (-.1, .4, .5, 9), (0, 0, 1, 0)
                v[9] = (.02, .01, 1, 0)
                v[11, 3], v[12, 3] = (rng.uniform(50, 400), rng.uniform(500, 900)) if planes else (-1, 1e5)
                v[13] = 1
                c[4, :2] = 38912, 1
                blocks[0].write(v.tobytes())
                blocks[1].write(c.tobytes())
                packed = np.zeros((H, W, 4), np.uint8)
                packed[..., 1] = rng.integers(2, 12)
                depth.write(packed.tobytes())
                lists = [[], []]
                for _ in range(200):
                    far, size, turn = rng.uniform(20, 900), rng.uniform(40, 120) * rng.uniform(.5, 1), rng.uniform(0, 2 * np.pi)
                    x, y = rng.uniform(-1, 1) * far / focal, rng.uniform(-1, 1) * far / focal * H / W
                    colour, slope = [rng.uniform(.3, 1)] * 3 + [rng.uniform(.3, 1)], size / far
                    part = 0 if slope >= limits[0] else 1 if slope >= limits[1] else 2
                    kinds[part] += 1
                    for i, box in enumerate((np.array((0, 0, 1, 1)), parts[part] if part < 2 else np.array((0, 0, 1, 1)))):
                        corner = []
                        for a, b in ((box[0], box[1]), (box[2], box[1]), (box[2], box[3]), (box[0], box[3])):
                            p, q = (2 * a - 1) * size, (1 - 2 * b) * size
                            corner.append([x + p * np.cos(turn) - q * np.sin(turn), y + p * np.sin(turn) + q * np.cos(turn), far, *colour, a, b])
                        lists[i] += [corner[j] for j in (0, 1, 2, 0, 2, 3)]
                results = []
                back = np.full((H, W, 4), int(rng.integers(10, 120)), np.uint8).tobytes()
                for i, data in enumerate(lists):
                    buffer = gl.buffer(np.array(data, "f4").tobytes())
                    for program in programs[::-1]:      # all pixels are counted with the game's shader, then the picture and the time with the one that stops early
                        target.use()
                        target.color_attachments[0].write(back)
                        target.color_mask = True, True, True, False
                        gl.enable(moderngl.BLEND)
                        gl.blend_func = moderngl.SRC_ALPHA, moderngl.ONE_MINUS_SRC_ALPHA
                        depth.use(0); flakes.use(1); light.use(2)
                        array, query = gl.vertex_array(program, [(buffer, "3f 4f 2f", 0, 1, 3)]), gl.query(samples=True, time=True)
                        with query:
                            array.render()
                    times[i] += query.elapsed / 1e3 / rounds
                    counting = gl.query(samples=True)
                    with counting:
                        gl.vertex_array(programs[1], [(buffer, "3f 4f 2f", 0, 1, 3)]).render()
                    samples[i] += counting.samples
                    target.color_attachments[0].write(back)
                    gl.vertex_array(programs[0], [(buffer, "3f 4f 2f", 0, 1, 3)]).render()
                    results.append(np.frombuffer(target.color_attachments[0].read(), np.uint8).reshape(H, W, 4)[..., :3].astype(int))
                    buffer.release()
                d = np.abs(results[0] - results[1]).max(-1)
                changed += int((np.abs(results[0] - int(back[0])).max(-1) > 0).sum())
                over = [o + int((d > n).sum()) for n, o in enumerate(over)]
                worst = max(worst, int(d.max()))
            wrong = worst > (2 if not planes else 255)
            bad += wrong
            print(f"{name}, {'one mip level' if sampler == moderngl.LINEAR_MIPMAP_NEAREST else 'two mip levels'}: quads {kinds[0]} level 2, {kinds[1]} level 3, {kinds[2]} whole; pixels drawn {100 * samples[1] / samples[0]:.1f} %; "
                  f"{changed} pixels with flakes, off by 1: {over[0] - over[1]}, by 2: {over[1] - over[2]}, more: {over[2]}, largest {worst}; PC time {times[0]:.0f} -> {times[1]:.0f} us{'  WRONG' if wrong else ''}")
    return bad > 0


def surfaces(gl, change, bits, rounds, names, mutant=False, level=False):
    """all pixel shaders with the old and the new text on random inputs into float targets"""
    rng = np.random.default_rng(2)
    size = 64
    noise = [rng.integers(0, 256, (64, 64, 4), np.uint8) for _ in range(6)]
    flat = []
    for k in range(4):
        n = noise[k] if k else np.asarray(Image.fromarray(noise[0]).resize((8, 8)).resize((64, 64), Image.BILINEAR))
        tex = gl.texture((64, 64), 4, n.tobytes())
        tex.build_mipmaps()
        tex.filter = (moderngl.LINEAR_MIPMAP_LINEAR, moderngl.LINEAR)
        flat.append(tex)
    cube = gl.texture_cube((64, 64), 4, b"".join(n.tobytes() for n in noise))
    volume = gl.texture3d((16, 16, 16), 4, noise[1].tobytes())
    spots = []                                          # images of a lamp: black outside of some discs; the last one is black everywhere
    for discs in (3, 1, 0):
        y, x = np.mgrid[0:64, 0:64]
        near = min([np.hypot(x - rng.uniform(16, 48), y - rng.uniform(16, 48)) for _ in range(discs)], key=lambda a: a.min()) if discs else np.full((64, 64), 99)
        i = (np.clip(24 - near, 0, 8)[..., None] / 8 * noise[discs]).astype(np.uint8)
        i[..., 3] = 178
        spots.append(gl.texture((64, 64), 4, i.tobytes()))
        spots[-1].build_mipmaps()
        spots[-1].filter = (moderngl.LINEAR_MIPMAP_NEAREST, moderngl.LINEAR)
    dark = lit = 0
    zero = bits >> 8                                    # frag_zero_text: blending into 8 bits
    targets = [gl.framebuffer([gl.texture((size, size), 4, dtype="f1" if zero else "f4") for _ in range(4)]) for _ in range(2)]
    drawn = [0, 0]
    constants, extra = gl.buffer(reserve=256 * 16), gl.buffer(reserve=256 * 16)
    corners = gl.buffer(np.array([-1, -1, 3, -1, -1, 3], "f4").tobytes())
    changed = skipped = bad = 0
    silent, worst, unequal, values = [], 0.0, 0, 0
    steps = np.zeros(256, np.int64)
    for shader, text in frag_loops.shaders(ROWS):
        if names and shader not in names:
            continue
        if zero:                                        # brings many colours near the limit
            if "out vec4 o0;\n" not in text or " o1;" in text:
                continue
            end = text.rindex("}")
            text = text[:end].replace("out vec4 o0;\n", "out vec4 o0;\nuniform float cryo_scale;\n") + "    o0 *= cryo_scale;\n}\n"
        new = change(text, shader, bits)
        if zero and mutant:
            new = new.replace("0.00195", "0.0024")
        if new == text:
            continue
        changed += 1
        for x in re.findall(r"clamp\((_\d+), 0\.0, 1\.0\)", new):
            assert len(re.findall(rf"\b{x}\b", new)) == 2, (shader, x)
        if mutant and bits & 32:
            new = new.replace("cryo_dark.xyz == vec3(0.0)", "cryo_dark.x < 0.03")
        elif mutant and not zero:                       # the second pass of the relief loop is missing
            a, b = [m.start() for m in re.finditer(r"\n    }\n    {\n", new)][:2]
            new = new[:a] + new[b:]
        if level:                                       # no level of detail from derivatives: the sampler of the PC picks it differently even for a statement that did not change
            text, new = (re.sub(r"texture\((bs_ps_t\d+_s\d+), ([^;]*)\);", r"textureLod(\1, \2, 0.0);", x) for x in (text, new))
        if "Shadow" in text:
            skipped += 1
            continue
        inputs = re.findall(r"layout\(location = (\d+)\) (?:flat )?in (\w+) (\w+);", text)
        vertex = "#version 320 es\nlayout(location = 0) in vec2 at; uniform vec4 P[48];\n" + "".join(f"layout(location = {n}) out {k} {v};\n" for n, k, v in inputs)
        vertex += "void main() { gl_Position = vec4(at, 0.0, 1.0);\n" + "".join(
            f"{v} = (P[{3 * int(n)}] + P[{3 * int(n) + 1}] * at.x + P[{3 * int(n) + 2}] * at.y){'.x' if k == 'float' else '.' + 'xyzw'[:int(k[-1])]};\n" for n, k, v in inputs) + "}"
        try:
            programs = [gl.program(vertex_shader=vertex, fragment_shader=t) for t in (text, new)]
        except moderngl.Error as error:
            print(shader, "does not link:", str(error).strip().splitlines()[-1])
            bad += 1
            continue
        arrays = [gl.vertex_array(p, [(corners, "2f", 0)]) for p in programs]
        samplers = re.findall(r"layout\(binding = (\d+)\) uniform highp sampler(\w+) ", text)
        image = re.search(r"vec4 cryo_dark = texture\w*\((bs_ps_t\d+_s\d+)", new)
        image = image and int(re.search(r"layout\(binding = (\d+)\) uniform highp sampler2D " + image[1] + ";", text)[1])
        seen = 0
        for k in range(rounds):
            scale = (.1, 1, 8)[k % 3]
            c = rng.uniform(0, 1, (256, 4)) * scale if k % 2 else rng.uniform(-1, 1, (256, 4)) * scale
            for m, component in re.findall(r"uint\(cb0\.m\[(\d+)\]\.(\w)\)", text):      # the index of a constant array of four
                c[int(m), "xyzw".index(component)] = rng.integers(0, 4)
            constants.write(c.astype("f4").tobytes())
            extra.write(rng.uniform(-1, 1, (256, 4)).astype("f4").tobytes())
            for binding in range(16, 32):
                (constants if binding == 16 else extra).bind_to_uniform_block(binding)
            p = np.concatenate([rng.uniform(-1, 1, (16, 1, 4)) * scale, rng.uniform(-1, 1, (16, 2, 4)) * scale / 2], 1).astype("f4")
            p[:, 0, 3] = np.abs(p[:, 0, 3]) + scale
            for n, kind in samplers:
                (cube if kind.startswith("Cube") else volume if kind == "3D" else flat[(int(n) + k) % 4]).use(int(n))
            if image is not None:
                spots[2 if k == rounds - 1 else k % 2].use(image)
            results = []
            for program, array, target in zip(programs, arrays, targets):
                if "P" in program:
                    program["P"].write(p.reshape(48, 4)[:program["P"].array_length].tobytes())
                target.use()
                if zero:
                    target.color_attachments[0].write(noise[k % 6].tobytes())
                    if "cryo_scale" in program:
                        program["cryo_scale"].value = (.003, .01, .1, 1, .002, .03, .3)[k % 7]
                    target.color_mask = [(True, True, True, zero == 2)] + [(False,) * 4] * 3
                    gl.enable(moderngl.BLEND)
                    gl.blend_func = (moderngl.ONE, moderngl.ONE) if zero == 2 else (moderngl.SRC_ALPHA, moderngl.ONE if k % 4 == 3 else moderngl.ONE_MINUS_SRC_ALPHA)
                    query = gl.query(samples=True)
                    with query:
                        array.render(moderngl.TRIANGLES)
                    drawn[len(results)] += query.samples
                    results.append(np.frombuffer(target.color_attachments[0].read(), "u1").astype("f4")[None])
                    continue
                gl.disable(moderngl.BLEND)
                gl.clear(-77.0, -77.0, -77.0, -77.0)
                array.render(moderngl.TRIANGLES)
                results.append(np.stack([np.frombuffer(a.read(), "f4") for a in target.color_attachments[:1 + ("o1;" in text)]]))
            a, b = results
            if image is not None:
                nothing = (a[0] == 0) | np.isnan(a[0])
                assert k < rounds - 1 or (nothing | (a[0] == -77)).all(), f"{shader}: light without an image"
                dark += int(nothing.sum())
                lit += int((a[0] != -77).sum())
            seen += int((a != -77).sum())
            same = (a.view("u4") == b.view("u4")) | (a == b) | (np.isnan(a) & np.isnan(b))
            values += a.size
            unequal += int((~same).sum())
            u, v = (x.astype(int) if zero else np.rint(np.nan_to_num(np.clip(x, 0, 1)) * 255).astype(int) for x in (a, b))
            steps += np.bincount(np.abs(u - v).ravel(), minlength=256)
            if not same.all() and int(np.abs(u - v).max()) > 1:
                worst = max(worst, float(np.abs(u - v).max()))
        if not seen:
            silent.append(shader)
        for x in (*arrays, *programs):
            x.release()
    if lit:
        print(f"{100 * dark / lit:.0f} % of the values are 0 in the old shader")
    if zero:
        print(f"{('', 'alpha', 'add')[zero]}: {100 * drawn[1] / drawn[0]:.0f} % of the fragments still reach the blend")
    print(f"bits {bits & 255}{' mutant' if mutant else ''}{' textures at level 0' if level else ''}: {changed} shaders changed, {skipped} with shadow samplers and {bad} that do not link not compared, {len(silent)} drew nothing {silent[:4]}; "
          f"{values} values, {unequal} not bit-equal; as 8 bit {steps[1:].sum()} differ, {steps[2:].sum()} by more than one step: " + ", ".join(f"{n} differ by {k}" for k, n in enumerate(steps) if n and k)[:300])
    return unequal


def as_phone(text):
    """The PC computes everything with 32 bits. A phone may take 16 bit floats for a whole number that is turned into a float, unless the text says that whole numbers are
    highp (in a fragment shader they are mediump by default): then 300 * 1200 is too large, and the sum stays at the last pixel. The Adreno does that."""
    if "precision highp int;" in text:
        return text
    # (unpackHalf2x16(packHalf2x16(v)) is not enough: the driver of the PC takes the pair out)
    line = "ivec2 b = ivec2((vec2(q) + 0.001) * vec2(full) / vec2((full + 3) / 4));"
    if line in text:
        text = text.replace(line, "ivec2 b = ivec2(min(h(h(h(vec2(q) + 0.001) * vec2(full)) / vec2((full + 3) / 4)), 32767.0));")
        text = text.replace("void main()", "vec2 h(vec2 v) { v = uintBitsToFloat((floatBitsToUint(v) + 4096u) & 4294959104u); return mix(v, vec2(1e30), greaterThan(v, vec2(65504.0))); }\nvoid main()")
    return text


def small_depth(gl, change):
    """The small scene depth of all sizes against the same choice made with numpy, every texel; and no shader text may leave the precision of whole numbers open."""
    bad = 0
    for n in range(6):
        if "precision highp int;" not in change.over(n):
            print("shader text", n, "leaves whole numbers at mediump")
            bad += 1
    rng = np.random.default_rng(7)
    quad = gl.buffer(np.array([-1, -1, 3, -1, -1, 3], "f4").tobytes())
    vertex = "#version 320 es\nlayout(location = 0) in vec2 at; void main() { gl_Position = vec4(at, 0.0, 1.0); }"
    for w, h in ((1200, 540), (1201, 541), (800, 360), (1333, 601), (1334, 600), (2400, 1080)):
        packed = np.zeros((h, w, 4), np.uint8)
        packed[..., :2] = np.kron(rng.integers(0, 256, (h // 8 + 1, w // 8 + 1, 2)), np.ones((8, 8, 1), int))[:h, :w]
        packed[..., 0] ^= rng.integers(0, 2, (h, w), np.uint8)
        depth = gl.texture((w, h), 4, packed.tobytes())
        depth.filter = (moderngl.NEAREST, moderngl.NEAREST)
        z = (packed[..., 1] / np.float32(255) * np.float32(256) + packed[..., 0] / np.float32(255)).astype("f4")
        for n, part in ((4, 2), (5, 4)):
            sw, sh = (w + part - 1) // part, (h + part - 1) // part
            low = gl.framebuffer([gl.texture((sw, sh), 1, dtype="f4")])
            low.use()
            gl.disable(moderngl.BLEND)
            depth.use(0)
            gl.vertex_array(gl.program(vertex_shader=vertex, fragment_shader=as_phone(change.over(n))), [(quad, "2f", 0)]).render()
            got = np.frombuffer(low.color_attachments[0].read(), "f4").reshape(sh, sw)
            qy, qx = np.mgrid[0:sh, 0:sw]
            if part == 2:
                wants = [z[((qy + .5) * h / sh - .5 + a).astype(int), ((qx + .5) * w / sw - .5 + b).astype(int)] for a in (1e-3, -1e-3) for b in (1e-3, -1e-3)]  # exactly between two pixels: either
            else:
                by, bx = ((qy + .001) * h / sh).astype(int), ((qx + .001) * w / sw).astype(int)
                block = np.stack([z[np.minimum(by + (i >> 2), h - 1), np.minimum(bx + (i & 3), w - 1)] for i in range(16)])
                near, far = block.min(0), block.max(0)
                wants = [np.where(far - near < np.float32(.1) * near, block[5], np.where((qx + qy) & 1, far, near))]
            wrong = np.all([np.abs(got - want) > 1e-3 + 1e-5 * want for want in wants], 0)
            bad += bool(wrong.any())
            print(f"small depth 1/{part} of {w}x{h}: {wrong.sum()} of {wrong.size} texels wrong" + (f", first column {np.flatnonzero(wrong.any(0))[0] * part}" if wrong.any() else ""))
    return bad


def halfsize(gl, change, rounds, scene=""):
    """Haze quality 1 (half) and 2 (quarter), each without and with bit 4 of CRYO_GLES_HALFOPTS, against full size, before a wall with things in front of it. Prints the difference, and how much the haze flickers when
    the camera moves: the scene and the haze move by whole pixels, each picture is moved back and compared with the one before (at full size that is 0)."""
    W, H, STEPS = 1200, 540, 5
    shader, text = next((h, x) for h, x in frag_loops.shaders(ROWS) if h == "815176b653e34a22")
    rng = np.random.default_rng(3)
    pictures = []
    for name in TEXTURES[1:]:
        t = gl.texture((64, 64), 4, Image.open(GFX / name).convert("RGBA").tobytes())
        t.build_mipmaps()
        t.filter = (moderngl.LINEAR_MIPMAP_NEAREST, moderngl.LINEAR)
        pictures.append(t)
    light = gl.texture((8, 8), 4, rng.integers(100, 256, (8, 8, 4), np.uint8).tobytes())
    light.filter = (moderngl.LINEAR, moderngl.LINEAR)
    depth = gl.texture((W, H), 4)
    depth.filter = (moderngl.NEAREST, moderngl.NEAREST)
    full = gl.framebuffer([gl.texture((W, H), 4)])
    WAYS = {1: ("half, HALFOPTS bit 4 off", 2, 0x1001, 0, None), 2: ("quarter, bit 4 off", 4, 0x5001, 1, 2), 3: ("half", 2, 0x5001, 3, 4), 4: ("quarter", 4, 0x5001, 3, 5)}
    small = {q: gl.framebuffer([gl.texture((W // way[1], H // way[1]), 4)]) for q, way in WAYS.items()}
    lows = {q: gl.framebuffer([gl.texture((W // way[1], H // way[1]), *((2,) if q == 2 else (1, None, 0, 1, "f4")))]) for q, way in WAYS.items()}
    for f in lows.values():
        f.color_attachments[0].filter = (moderngl.NEAREST, moderngl.NEAREST)
    for f in (*small.values(), *lows.values()):
        f.color_attachments[0].repeat_x = f.color_attachments[0].repeat_y = False
    constants = gl.buffer(reserve=15 * 16)
    constants.bind_to_uniform_block(16)
    original = change(text, shader, 1)                  # with the comparison that the depth test makes
    line = "r0 = textureLod(bs_ps_t0_s0, r0.xyxx.xy, 0.0);"
    assert original.count(line) == 1
    original = original.replace(line, line + "\n    if (shader_in[1].w > r0.y * 256.0 + r0.x) discard;")
    programs = [gl.program(vertex_shader=VERTEX, fragment_shader=t) for t in (original, *(change(text, shader, way[2]) for way in WAYS.values()))]
    quad = gl.buffer(np.array([-1, -1, 3, -1, -1, 3], "f4").tobytes())
    over = [gl.program(vertex_shader="#version 320 es\nlayout(location = 0) in vec2 at; void main() { gl_Position = vec4(at, 0.0, 1.0); }", fragment_shader=as_phone(change.over(n))) for n in range(6)]
    ys, xs = np.mgrid[0:H, 0:W + STEPS]
    figures, flicker, worst = {q: [] for q in WAYS}, {q: [] for q in range(5)}, 0
    change4, lines = {3: [], 4: []}, {q: [] for q in WAYS}
    for k in range(rounds):
        c = np.zeros((15, 4), "f4")
        c[4, :2] = 65535, 1
        c[14, 3] = 38912                                # as in the game: a depth of 1 is 152 of its units, haze fades within 32 of them before a surface
        constants.write(c.tobytes())
        wide = 6 + 3 * xs / W + 2 * ys / H
        if k % 2:                                       # and a floor that is seen flat: far more than 2 % from pixel to pixel at its end
            wide = np.minimum(wide * 3, 655 / np.maximum(ys - H // 2, 1e-3))       # the eye 170 units over it
        if scene == "m1":                               # the sky, ground to a horizon, a hull in front of it, and at the right end of the picture something near below the horizon
            row = int(rng.integers(190, 215))
            wide = np.where(ys < row, 250, np.minimum(250, 1500 / np.maximum(ys - row, 1e-3)))
            wide = np.where(ys > 300 + 20 * np.sin(xs / 90), 4, wide)
            wide = np.where((xs > W - 60) & (ys >= row), 3, wide)
        for _ in range(0 if scene else 12):             # things in front: discs and slanted bars
            x, y, r, near = rng.uniform(0, W), rng.uniform(0, H), rng.uniform(4, 90), rng.uniform(.7, 4)
            a = rng.uniform(0, np.pi)
            wide = np.where((np.hypot(xs - x, ys - y) < r) if rng.random() < .5 else (np.abs((xs - x) * np.cos(a) + (ys - y) * np.sin(a)) < r / 6), near, wide)
        quads = 40
        data = np.zeros((quads, 6, 17), "f4")
        for q in range(quads):
            at, size, uv, colour = rng.uniform(-1.1, 1.1, 2), rng.uniform(.3, 1.2) * np.array((1, 2.2)), rng.integers(0, 2, 2), rng.uniform(.5, .9) * np.ones(3)
            w, fade = rng.uniform(.7, 7) * (1 + k % 2), rng.uniform(.15, .8)
            if scene:
                w, fade = rng.uniform(5, 60), rng.uniform(.05, .3)
            for i, (x, y) in enumerate(((0, 0), (1, 0), (1, 1), (0, 0), (1, 1), (0, 1))):
                p = at + size * (np.array((x, y)) - .5)
                data[q, i] = [*p, x ^ uv[0], y ^ uv[1], .2, w, w * (p[0] + 1) / 2, w * (p[1] + 1) / 2, 0, w, p[0] * w, -p[1] * w, w, *colour, fade]
        which, before = int(rng.integers(len(pictures))), None
        for step in range(STEPS if k < 6 else 1):
            z = wide[:, step:step + W]
            packed = np.zeros((H, W, 4), np.uint8)
            packed[..., 1] = np.floor(z * 255 / 256)
            packed[..., 0] = np.clip((z - packed[..., 1] * (256 / 255)) * 255, 0, 255)
            depth.write(packed.tobytes())
            moved = data.copy()
            moved[..., 0] -= 2 * step / W
            moved[..., 6] -= moved[..., 5] * step / W
            moved[..., 10] -= moved[..., 5] * 2 * step / W
            buffer = gl.buffer(moved.tobytes())
            back = np.where(z[..., None] < 4.5, 30, 120).astype(np.uint8) * np.ones((1, 1, 4), np.uint8)
            results = []
            for mode in range(5):
                full.color_attachments[0].write(back.tobytes())
                gl.disable(moderngl.BLEND)
                depth.use(0)
                if mode and WAYS[mode][4]:
                    low = lows[mode]
                    low.use()
                    gl.vertex_array(over[WAYS[mode][4]], [(quad, "2f", 0)]).render()
                    low.color_attachments[0].use(0)
                target = small[mode] if mode else full
                target.use()
                if mode:
                    target.color_mask = (True,) * 4
                    target.clear(0, 0, 0, 1)
                gl.enable(moderngl.BLEND)
                gl.blend_func = (moderngl.SRC_ALPHA, moderngl.ONE_MINUS_SRC_ALPHA, moderngl.ZERO, moderngl.ONE_MINUS_SRC_ALPHA)
                target.color_mask = (True, True, True, bool(mode))
                pictures[which].use(1)
                light.use(2)
                gl.vertex_array(programs[mode], [(buffer, "2f 4f 4f 3f 4f", *range(5))]).render()
                if mode:
                    full.use()
                    full.color_mask = True, True, True, False
                    gl.blend_func = moderngl.ONE, moderngl.SRC_ALPHA
                    target.color_attachments[0].use(0)
                    depth.use(1)
                    lows[mode].color_attachments[0].use(2)
                    last = over[WAYS[mode][3]]
                    if "size" in last:
                        last["size"].value = target.width / W, target.height / H, 1 / target.width, 1 / target.height
                    gl.vertex_array(last, [(quad, "2f", 0)]).render()
                results.append(np.frombuffer(full.color_attachments[0].read(), np.uint8).reshape(H, W, 4)[..., :3].astype(int))
            buffer.release()
            edge = np.zeros((H, W), bool)               # within four pixels of a step of the depth
            for s in ((0, 1), (1, 0)):
                jump = np.abs(z - np.roll(z, 1, s.index(1))) > .1 * z
                for n in range(-4, 4):
                    edge |= np.roll(jump, n, s.index(1))
            if before:
                for mode in range(5):
                    d = np.abs(results[mode][:, :-1] - before[mode][:, 1:]).max(-1)
                    e = edge[:, :-1]
                    flicker[mode].append([d.mean(), 100 * (d > 8).mean(), d[e].mean(), 100 * (d[e] > 8).mean(), d.max()])
            before = results
            if step:
                continue
            for mode in (3, 4):
                d = np.abs(results[mode] - results[mode - 2]).max(-1)
                change4[mode].append([d.mean(), 100 * (d > 2).mean(), 100 * (d > 8).mean(), d.max()])
            for mode in WAYS:
                d = np.abs(results[mode] - results[0]).max(-1)
                if scene:                               # the part between the horizon and the hull, against the full size
                    part = (results[mode] - results[0])[row + 8:270, :W - 70].mean(-1)
                    lines[mode].append([part.mean(), np.abs(part).mean(), np.abs(part.mean(0)).max()])
                figures[mode].append([d.mean(), 100 * (d > 2).mean(), 100 * (d > 8).mean(), d.max(), d[edge].mean(), 100 * (d[edge] > 8).mean(), 100 * edge.mean(), 100 * (np.abs(results[0] - back[..., :3]).max(-1) > 0).mean()])
            if "CRYO_TEST_PICTURE" in os.environ:       # the spot where half (or CRYO_TEST_WAY) is worst: full, bit 4 off half and quarter, half, quarter
                spots = np.add.reduceat(np.add.reduceat((np.abs(results[int(os.environ.get("CRYO_TEST_WAY", 3))] - results[0]).max(-1) > 8).astype(int), range(0, H, 30), 0), range(0, W, 30), 1)
                if spots.max() > worst:
                    worst = spots.max()
                    y, x = (max(0, min(int(n) * 30 - 30, m - 90)) for n, m in zip(np.unravel_index(spots.argmax(), spots.shape), (H, W)))
                    Image.fromarray(np.concatenate([r[y:y + 90, x:x + 90].repeat(5, 0).repeat(5, 1) for r in results], 1).astype(np.uint8)).save(os.environ["CRYO_TEST_PICTURE"])
    bad = 0
    for mode, f in figures.items():
        f, g = np.array(f), np.array(flicker[mode])
        m, n = f.mean(0), g.mean(0)
        print(f"haze {WAYS[mode][0]}: {rounds} pictures, mean difference {m[0]:.2f} of 255, over 2: {m[1]:.2f} %, over 8: {m[2]:.2f} %, largest {f[:, 3].max():.0f}; "
              f"at edges of the depth ({m[6]:.1f} % of the picture) mean {m[4]:.2f}, over 8: {m[5]:.1f} %; {m[7]:.0f} % of the pixels have particles")
        print(f"   camera moves one pixel: mean change {n[0]:.2f}, over 8: {n[1]:.2f} %; at edges mean {n[2]:.2f}, over 8: {n[3]:.1f} %, largest {g[:, 4].max():.0f} (full size: largest {np.array(flicker[0])[:, 4].max():.0f})")
        if scene:
            m = np.array(lines[mode])
            wrong = np.abs(m[:, 0]).max() > 1 or m[:, 1].max() > 2
            bad += wrong
            print(f"   between horizon and hull: mean {m[:, 0].mean():.2f} (picture with the most {np.abs(m[:, 0]).max():.2f}), size of the difference {m[:, 1].max():.2f}, worst column {m[:, 2].max():.1f}{'  WRONG' if wrong else ''}")
        if mode in change4:
            m = np.array(change4[mode])
            print(f"   against bit 4 off: mean {m[:, 0].mean():.3f}, over 2: {m[:, 1].mean():.3f} %, over 8: {m[:, 2].mean():.4f} %, largest {m[:, 3].max():.0f}")
    return bad


def blur(gl, change, rounds):
    """both directions, the two sizes of the game, on noise (the worst case), on pictures with soft and with hard edges"""
    rows = {}
    for line in open(ROWS, encoding="utf-8"):
        if any(h in line[:60] for h in ("2bfe3b04b2d54d95", "ebf8a4cccdd70436", "6dcaa22108390e7b", "b65faa676ee5b2ad")):
            row = json.loads(line)
            rows[row["hash"]] = row["es"]
    rng, wrong = np.random.default_rng(3), 0
    for vertex, fragment in (("6dcaa22108390e7b", "2bfe3b04b2d54d95"), ("b65faa676ee5b2ad", "ebf8a4cccdd70436")):
        progs = [gl.program(vertex_shader=rows[vertex], fragment_shader=t) for t in (rows[fragment], change(rows[fragment], fragment, 256))]
        for w, h in ((600, 270), (256, 256)):
            block = np.zeros((16, 4), "f4")
            block[0], block[1], block[2], block[3], block[4], block[5] = [2 / w, 0, 0, -1], [0, -2 / h, 0, 1], [0, 0, 1, 0], [0, 0, 0, 1], [1, 1, 1, 1], [0, 0, w, h]
            constants = gl.buffer(block)
            square = [(x, y, 0.5, 0xFFFFFFFF, x / w, y / h) for x, y in ((0, 0), (w, 0), (0, h), (w, h))]
            data = gl.buffer(b"".join(struct.pack("<3fI2f", *v) for v in square))
            target = gl.framebuffer([gl.texture((w, h), 4)])
            most, off, total, spent, inner = 0, 0, 0, [0, 0], 0
            for r in range(rounds):
                kind = r % 3
                if kind == 0:
                    image = rng.integers(0, 256, (h, w, 4), np.uint8)
                else:
                    small = Image.fromarray(rng.integers(0, 256, (h // (30 if kind == 1 else 12), w // (30 if kind == 1 else 12), 4), np.uint8), "RGBA")
                    image = np.asarray(small.resize((w, h), Image.BICUBIC if kind == 1 else Image.NEAREST))
                source = gl.texture((w, h), 4, image.tobytes())
                source.filter, source.repeat_x, source.repeat_y = (moderngl.LINEAR, moderngl.LINEAR), False, False
                source.use(0)
                pictures = []
                for i, prog in enumerate(progs):
                    for m in prog:
                        if isinstance(prog[m], moderngl.UniformBlock): prog[m].binding = 3
                    constants.bind_to_uniform_block(3)
                    vao = gl.vertex_array(prog, [(data, "3f4 4x1 2f4", "v0", "v2")])
                    target.use(); target.clear()
                    query = gl.query(time=True)
                    with query:
                        for _ in range(20): vao.render(moderngl.TRIANGLE_STRIP)
                    spent[i] += query.elapsed / 20000
                    pictures.append(np.frombuffer(target.read(components=4), np.uint8).reshape(h, w, 4).astype(int))
                d = np.abs(pictures[0] - pictures[1])
                most, off, total = max(most, int(d.max())), off + int((d > 0).sum()), total + d.size
                inner = max(inner, int(d[8:-8, 8:-8].max()))
                assert pictures[0].std() > 1
                source.release()
            print(f"{fragment} {w}x{h}: {rounds} pictures, off by up to {most} ({inner} away from the edge), {off / total:.3%} of the values differ; PC time {spent[0] / rounds:.1f} -> {spent[1] / rounds:.1f} us")
            wrong += most > 1 or off > 0.05 * total
    return wrong > 0


def focus(gl, change, rounds):
    """both directions at the two render scales, scene depths around the start of the blur (far as in bios20, and near), noise, soft and hard pictures"""
    want, rows = ("49477b938b83433a", "3ff0183826a9285d", "b30d571786a9bb25"), {}
    for line in open(ROWS, encoding="utf-8"):
        if any(h in line[:60] for h in want):
            row = json.loads(line)
            rows[row["hash"]] = row["es"]
    rng, wrong = np.random.default_rng(5), 0
    weight = [0.002216, 0.008764, 0.026995, 0.064759, 0.120985, 0.176033, 0.199471]
    for name, fragment, linear in (("rows", want[1], 1), ("columns", want[2], 1), ("rows without a filter", want[1], 0), ("columns without a filter", want[2], 0)):
        progs = [gl.program(vertex_shader=rows[want[0]], fragment_shader=t) for t in (rows[fragment], change(rows[fragment], fragment, 512 | linear << 16))]
        for w, h in ((1200, 540), (2400, 1080)):
            block = np.zeros((4096, 4), "f4")
            block[0], block[1], block[2], block[3] = [2 / w, 0, 0, -1], [0, -2 / h, 0, 1], [0, 0, 1, 0], [0, 0, 0, 1]
            block[6], block[7], block[8] = [0, 0, w, h], [1, 1, 1, 1], [0, 0, 0, 20480]
            block[39:52, 0], block[39:52, 1] = np.arange(-6, 7), weight + weight[5::-1]
            square = [(x, y, 0.5, 0xFFFFFFFF, x / w, y / h) for x, y in ((0, 0), (w, 0), (0, h), (w, h))]
            data = gl.buffer(b"".join(struct.pack("<3fI2f", *v) for v in square))
            target = gl.framebuffer([gl.texture((w, h), 4)])
            per = {k: [0, 0, 0] for k in ("sharp", "between", "full")}
            spent = [0, 0]
            for r in range(rounds):
                near = r % 4 == 3
                block[5] = [0, 3000, 5000, 0] if near else [0, 0, 8192, 0]
                constants = gl.buffer(block)
                distance = np.asarray(Image.fromarray(rng.uniform(0, 6000 if near else 14000, (h // 90, w // 90)).astype("f4")).resize((w, h), Image.BICUBIC if r % 2 else Image.NEAREST)).clip(0, 20479)
                whole = np.round(distance / 20480 * 65280).astype(int)          # y * 256 + x in 255ths, as the game packs it
                depth = np.zeros((h, w, 4), np.uint8)
                depth[..., 1], depth[..., 0] = whole // 256, whole % 256
                if r % 3 == 0:
                    image = rng.integers(0, 256, (h, w, 4), np.uint8)
                else:
                    small = Image.fromarray(rng.integers(0, 256, (h // (30 if r % 3 == 1 else 4), w // (30 if r % 3 == 1 else 4), 4), np.uint8), "RGBA")
                    image = np.asarray(small.resize((w, h), Image.BICUBIC if r % 3 == 1 else Image.NEAREST))
                texture = [gl.texture((w, h), 4, depth.tobytes()), gl.texture((w, h), 4, image.tobytes())]
                texture[0].filter = (moderngl.NEAREST, moderngl.NEAREST)
                texture[1].filter = (moderngl.LINEAR, moderngl.LINEAR) if linear else (moderngl.NEAREST, moderngl.NEAREST)
                pictures = []
                for i, prog in enumerate(progs):
                    for m in prog:
                        if isinstance(prog[m], moderngl.UniformBlock): prog[m].binding = 3
                        elif m.endswith("t0_s0"): prog[m].value = 0
                        elif m.endswith("t1_s1"): prog[m].value = 1
                    constants.bind_to_uniform_block(3)
                    for k, t in enumerate(texture): t.repeat_x = t.repeat_y = False; t.use(k)
                    vao = gl.vertex_array(prog, [(data, "3f4 4x1 2f4", "v0", "v2")])
                    target.use(); target.clear()
                    query = gl.query(time=True)
                    with query:
                        for _ in range(6): vao.render(moderngl.TRIANGLE_STRIP)
                    spent[i] += query.elapsed / 6000
                    pictures.append(np.frombuffer(target.read(components=4), np.uint8).reshape(h, w, 4).astype(int))
                d = np.abs(pictures[0] - pictures[1]).max(2)         # row 0 is v = 0, like the textures
                n = block[5, 1] - (depth[..., 1] / 255.0 * 256 + depth[..., 0] / 255.0) * 80
                k = np.where(n > 0, np.clip(n / max(block[5, 1], 1e-9), 0, 1), np.clip((-n - block[5, 2]) / 1024, 0, 1))
                for part, mask in (("sharp", k == 0), ("between", (k > 0) & (k < 1)), ("full", k == 1)):
                    if mask.any():
                        p = per[part]
                        p[0], p[1], p[2] = max(p[0], int(d[mask].max())), p[1] + int((d[mask] > 0).sum()), p[2] + int(mask.sum())
                assert (np.abs(pictures[0] - image)[k == 0] == 0).mean() > 0.999, 'the zones are not in line with the picture'
                assert pictures[0].std() > 1
                for t in texture: t.release()
                constants.release()
            print(f"{name} {w}x{h}: " + ", ".join(f"{k} off by up to {a}, {b / max(c, 1):.3%} of {c} pixels" for k, (a, b, c) in per.items()) + f"; PC time {spent[0] / rounds:.0f} -> {spent[1] / rounds:.0f} us")
            wrong += per["sharp"][0] > 0 or per["between"][0] > 1 or per["full"][0] > 1 or not all(p[2] > 1000 for p in per.values())
    return wrong > 0


def light(gl, change, rounds):
    """rectangles and slopes at random depths, each with a light of its own: a pixel has to get the light of its surface when one of the four small texels around it has it"""
    want, rows = ("320635b294867725", "df7a0491f87b63aa"), {}
    for line in open(ROWS, encoding="utf-8"):
        if any(h in line[:60] for h in want):
            row = json.loads(line)
            rows[row["hash"]] = row["es"]
    rng, wrong, W2, H2 = np.random.default_rng(9), 0, 800, 360
    corner = "#version 320 es\nprecision highp float;\nout vec2 a; out vec4 b;\nvoid main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1); a = p; b = vec4(1.0); gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n"
    for shader in want:
        text = rows[shader]
        kind = re.search(r"layout\(location = 2\) in (vec\d) v2;", text)[1]
        vertex = corner.replace("out vec2 a; out vec4 b;", f"layout(location = 1) out vec2 a; layout(location = 2) out {kind} b;").replace("vec4(1.0)", f"{kind}({'0.0' if shader == want[0] else '1.0'})")
        progs = [gl.program(vertex_shader=vertex, fragment_shader=t) for t in (text, change(text, shader, 0x20000))]
        target = gl.framebuffer([gl.texture((W2, H2), 4)])
        worst, off, off_far, off_plain, lost, count = 0, 0, 0, 0, 0, 0
        for r in range(rounds):
            boxes = [(0, 0, W2, H2, rng.uniform(100, 250), rng.uniform(-.1, .1), rng.integers(0, 256, 4))]
            for _ in range(int(rng.integers(3, 40))):
                x, y, w, h = rng.uniform(0, W2), rng.uniform(0, H2), rng.uniform(1, 200), rng.uniform(1, 120)
                boxes.append((x, y, x + w, y + h, rng.uniform(2, 90), rng.uniform(-.004, .004), rng.integers(0, 256, 4)))
            def raster(xs, ys):
                X, Y = np.meshgrid(xs, ys)
                depth, owner, colour = np.full(X.shape, 1e9), np.zeros(X.shape, int), np.zeros((*X.shape, 4), np.uint8)
                for i, (x0, y0, x1, y1, z, slope, c) in enumerate(boxes):
                    d = z * (1 + slope * (X - x0) / 50)
                    m = (X >= x0) & (X < x1) & (Y >= y0) & (Y < y1) & (d < depth)
                    depth[m], owner[m], colour[m] = d[m], i, c
                packed = np.zeros((*X.shape, 4), np.uint8)
                whole = np.round(depth * 255).astype(int).clip(0, 65535)
                packed[..., 1], packed[..., 0] = whole // 256, whole % 256
                return packed, owner, colour
            scene, owner, full = raster(np.arange(W2) + .5, np.arange(H2) + .5)
            low, low_owner, small = raster(np.arange(W2 // 2) * 2 + 1., np.arange(H2 // 2) * 2 + 1.)
            texture = [gl.texture((i.shape[1], i.shape[0]), 4, i.tobytes()) for i in (full, small, scene, low)]
            for t, f in zip(texture, (moderngl.LINEAR, moderngl.LINEAR, moderngl.NEAREST, moderngl.NEAREST)): t.filter = (f, f); t.repeat_x = t.repeat_y = False
            pictures = []
            for k, prog in enumerate((progs[0], progs[0], progs[1])):       # the game's shader with the full light, with the small one, and the new shader
                texture[0 if not k else 1].use(0); texture[1].use(40); texture[2].use(41); texture[3].use(42)
                if "bs_ps_t0_s0" in prog: prog["bs_ps_t0_s0"].value = 0
                target.use(); target.clear()
                gl.vertex_array(prog, []).render(moderngl.TRIANGLE_STRIP, vertices=4)
                pictures.append(np.frombuffer(target.read(components=4), np.uint8).reshape(H2, W2, 4)[..., :3].astype(int))
            assert (np.abs(pictures[0] - full[..., :3]).max(2) <= 1).all(), "the picture is not in line with the light"
            bx, by = np.floor((np.arange(W2) + .5) / 2 - .5).astype(int), np.floor((np.arange(H2) + .5) / 2 - .5).astype(int)
            seen, near = np.zeros((H2, W2), bool), np.zeros((H2, W2), bool)       # near: one of the four belongs to another surface at almost the same depth
            whole, low_whole = (i[..., 1] * 256.0 + i[..., 0] for i in (scene, low))
            for i in (0, 1):
                for j in (0, 1):
                    at = np.ix_(np.clip(by + j, 0, H2 // 2 - 1), np.clip(bx + i, 0, W2 // 2 - 1))
                    seen |= low_owner[at] == owner
                    near |= (low_owner[at] != owner) & (np.abs(low_whole[at] - whole) < 0.1 * whole)
            d = np.abs(pictures[2] - pictures[0]).max(2)
            worst = max(worst, int(d[seen & ~near].max())); off_far += int((d[seen & ~near] > 3).sum()); off += int((d[seen] > 3).sum()); off_plain += int((np.abs(pictures[1] - pictures[0]).max(2)[seen] > 3).sum())
            lost += int((~seen).sum()); count += seen.size
            for t in texture: t.release()
        print(f"{shader}: {off / count:.4%} of {count} pixels have the light of another surface (more than 3 of 255), {off_far} of them next to a surface whose depth differs by 10 % or more (largest {worst}); {off_plain / count:.3%} with the game's shader; {lost / count:.3%} lie on surfaces that no small texel has")
        # The weights have no step: at a depth difference of 10 % (e = 0.09 z against 0.01 z) and with only the farthest of the four texels its own (1/16 bilinear) a pixel
        # takes 15/16/81 / (1/16 + 15/16/81) = 15.6 % from the other surface, 40 of 255.
        wrong += worst > 40 or off / count > 0.002 or off_plain / count < 0.005
    return wrong > 0


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else "particles"
    rounds = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    change, gl = text_functions(), moderngl.create_standalone_context(require=430)
    if what in ("particles", "branches"):
        return particles(gl, change, rounds or 200, sys.argv[3] if len(sys.argv) > 3 else "0.00195", 1 if what == "particles" else 1 + 128)
    if what == "half":
        return halfsize(gl, change, rounds or 20)
    if what == "blur":
        return blur(gl, change, rounds or 12)
    if what == "light":
        return light(gl, change, rounds or 12)
    if what == "focus":
        return focus(gl, change, rounds or 12)
    if what == "snow":
        return int(snow(gl, change, rounds or 20))
    if what == "horizon":
        return int(small_depth(gl, change) + halfsize(gl, change, rounds or 6, "m1") > 0)
    if what == "table":
        old = re.findall(r"0x(\w{16})", (ROOT / "android/render10/r10_fragloops.inc").read_text())
        print(len(old), "shaders with two passes in the table, the same as from the texts:", old == frag_loops.table(ROWS))
        return old != frag_loops.table(ROWS)
    if what.startswith("64"):
        return sum([surfaces(gl, change, 64 | kind << 8, rounds or 14, sys.argv[3:], "m" in what, "l" in what) for kind in (1, 2)]) > 0
    return surfaces(gl, change, int(what.rstrip("ml")), rounds or 12, sys.argv[3:], "m" in what, "l" in what) > 0


if __name__ == "__main__":
    raise SystemExit(main())
