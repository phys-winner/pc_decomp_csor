"""Haze quality (CRYO_GLES_HALFPART and the menu setting): runs the unchanged android/render10/r10_halfpart.h on the PC's OpenGL driver. The header goes into a
DLL with small stand-ins for the renderer around it; its GL calls go to the current context and are counted. Haze is drawn in three draws, in the order of
gles_draw_body(): prepare(), the renderer's state, redirect(), draw; before each call of the header the state is spoiled. Each picture has to be equal, byte for
byte, to one that is made without the header, for quality 0, 1 and 2, three sizes, changes of quality between and within frames.
3 (off) is 2 for all that still comes here, and the change between them costs nothing; what it leaves out is in test_native_sprites.py.
usage: test_halfpart.py [rounds]. Needs what test_fragopts.py needs; CRYO_OLD_HALF=commit (389cd06, the renderer of b57) for the comparison of the half mode."""
import ctypes
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import moderngl
import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).parent))
import test_fragopts as F

ROOT, HEADER = F.ROOT, (F.ROOT / "android/render10/r10_halfpart.h").read_text(encoding="utf-8")
CLANG = Path(os.environ.get("CRYO_CLANG_BIN", Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin"))
OPTS = [b"", b"0", b"1", b"2", b"4"]                                     # CRYO_GLES_HALFOPTS: default, off
EXTRA = ["glCreateShader", "glShaderSource", "glCompileShader", "glCreateProgram", "glAttachShader", "glLinkProgram", "glGenVertexArrays", "glBindSampler",
         "glActiveTexture", "glUseProgram"]
STUB = r"""
#define GL_GLES_PROTOTYPES 1
#include <GLES3/gl32.h>
#define GL_CLIP_DISTANCE0_EXT 0x3000
%(pointers)s
typedef unsigned uint32_t; typedef int int32_t; typedef unsigned char uint8_t;
#define NULL ((void *)0)
#define R10_LOG(...) ((void)0)
#define D3D10_BLEND_INV_SRC_ALPHA 6
typedef struct { uint32_t enable[8], src, dst; uint8_t mask[8]; } r10_blend_desc;
typedef struct { uint32_t depth_enable, depth_func; } r10_depth_desc;
typedef struct { struct { r10_blend_desc blend; r10_depth_desc depth; struct { uint32_t scissor; } raster; } d; } r10_state_object;
typedef struct { struct { uint32_t width, height, mips; } desc; } r10_resource;
typedef struct { r10_resource *res; uint32_t first_mip; void *be; } r10_view;
typedef struct { int32_t x, y; uint32_t w, h; } r10_viewport;
typedef struct { r10_view *rtv[8], *dsv; struct { r10_view *srv[8]; } ps; r10_state_object *blend, *depth, *raster; r10_viewport viewport[1]; uint32_t viewports, rtv_count; } r10_state;
typedef struct { r10_state st; int tracing; } r10_device;
typedef struct { uint32_t indexed; } r10_draw;
typedef struct { int hash; } r10_shader;
typedef struct { GLuint tex; } gl_view;
typedef struct { unsigned long long ps; unsigned w, h, fmt, mask, blend, draws; } gs_key;
static gs_key gs_current; static unsigned gs_draws, gs_quads; static int gpustats_on(void) { return 0; } static void gs_end(void) {} static void gs_start(gs_key k, GLuint f) {}
static int ts_enabled(void) { return 0; } static void gl_current(void) {} static void gles_check(const char *s, const r10_resource *r) {}
static int early = 1; static int frag_wants_early(const r10_state *st, const r10_shader *ps) { return early; }
static const r10_depth_desc default_depth = { 1, 2 };
static GLuint bound_fbo, vao, present_vs, picture_fbo, depth_fbo, other_fbo; static struct { int valid; } applied; static int clip_on;
static unsigned calls; static const char *mode_text, *opts_text; static const char *getenv(const char *n) { return n[14] == 'O' ? opts_text : mode_text; }   /* CRYO_GLES_HALFOPTS, HALFPART */
#ifndef NO_MENU
static int menu = 1; int cryo_haze_quality(void) { return menu; }
__declspec(dllexport) void set_menu(int q) { menu = q; }
#endif
static GLuint compile(GLenum kind, const char *text, const char *what) { GLuint s = glCreateShader(kind); glShaderSource(s, 1, &text, NULL); glCompileShader(s); return s; }
static GLuint link(GLuint v, GLuint f, const char *what) { GLuint p = glCreateProgram(); glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p); return p; }
static void gles_active_texture(GLenum u) { glActiveTexture(u); } static void gles_invalidate_textures(void) {} static void gles_use_program(GLuint p) { glUseProgram(p); }
static void gles_bind_texture_sampler(unsigned u, GLenum t, GLuint tex, GLuint s, int a, int b) { glActiveTexture(GL_TEXTURE0 + u); glBindTexture(t, tex); glBindSampler(u, s); }
/* like fbo_for(): leaves another framebuffer bound when it makes a new one */
static GLuint view_fbo(r10_view **rtv, uint32_t count, r10_view *dsv) { glBindFramebuffer(GL_DRAW_FRAMEBUFFER, other_fbo); return dsv ? depth_fbo : picture_fbo; }
static r10_view *draw_dsv(const r10_state *st) { return st->dsv; }
%(texts)s
#include "r10_halfpart.h"
static r10_resource picture_res, scene_res, image_res, depth_res; static r10_view depth_view; static gl_view scene_view; static r10_view picture_view, scene_srv, image_srv; static r10_state_object blend, raster; static r10_device dev; static r10_shader ps;
__declspec(dllexport) void set_pointer(int i, void *p) { *table[i] = p; }
__declspec(dllexport) void setup(const char *mode, const char *opts, const char *vs)
{
    mode_text = *mode ? mode : NULL; opts_text = *opts ? opts : NULL;
    present_vs = compile(GL_VERTEX_SHADER, vs, ""); glGenVertexArrays(1, &vao);
    picture_res.desc.mips = scene_res.desc.mips = 1;
    image_res.desc.width = image_res.desc.height = 64;
    picture_view.res = &picture_res; scene_srv.res = &scene_res; scene_srv.be = &scene_view; image_srv.res = &image_res; image_srv.be = &image_srv;
    dev.st.rtv[0] = &picture_view; dev.st.ps.srv[0] = &scene_srv; dev.st.ps.srv[1] = &image_srv; dev.st.blend = &blend; dev.st.raster = &raster; blend.d.blend.dst = 6;
    dev.st.viewports = dev.st.rtv_count = 1; depth_view.res = &depth_res;
}
__declspec(dllexport) void target(GLuint picture, GLuint with_depth, GLuint other, GLuint scene, int w, int h)
{
    depth_res.desc.width = w; depth_res.desc.height = h; picture_fbo = picture; depth_fbo = with_depth; other_fbo = other; scene_view.tex = scene;
    picture_res.desc.width = scene_res.desc.width = dev.st.viewport[0].w = w; picture_res.desc.height = scene_res.desc.height = dev.st.viewport[0].h = h;
}
static void known(void) { applied.valid = 1; bound_fbo = picture_fbo; hp.dirty = 0; }
__declspec(dllexport) int wants(int width, int scissor, int is_early, int depth) { r10_draw dr = { 1 }; image_res.desc.width = width; raster.d.raster.scissor = scissor; early = is_early; dev.st.dsv = depth ? &depth_view : NULL;
    int r = hp_wants(&dev, &dr, &ps); image_res.desc.width = 64; raster.d.raster.scissor = 0; early = 1; dev.st.dsv = NULL; return r; }
/* gles_draw_body() up to the state of the draw: 0, or the variant of the particle shader */
__declspec(dllexport) int prepare(int depth, int width)
{
    r10_draw dr = { 1 };
    dev.st.dsv = depth ? &depth_view : NULL; image_res.desc.width = width;
    known();
    int half = hp_mode() ? hp_wants(&dev, &dr, &ps) : 0;
    if (hp.open && (!half || hp_other(&dev.st))) hp_flush_for(&dev, 1);
    if (half && !hp_begin(&dev)) { half = 0; hp_flush(&dev); }
    return half;
}
__declspec(dllexport) void redirect(void) { known(); hp_redirect(&dev); }
__declspec(dllexport) void flush(void) { known(); hp_flush(&dev); }
__declspec(dllexport) void present(void) { known(); hp_flush(&dev); hp_frame(); }
__declspec(dllexport) int touch(int which) { known(); hp_touch(&dev, which == 0 ? &picture_res : which == 1 ? &scene_res : &image_res); return hp.open; }
__declspec(dllexport) int is_open(void) { return hp.open; }
__declspec(dllexport) int told(void) { return !applied.valid && bound_fbo == 0xFFFFFFFFu && hp.dirty; }     /* the renderer knows that the state is gone */
__declspec(dllexport) void other_picture(int on) { static r10_resource r; static r10_view v; r = picture_res; v = picture_view; v.res = &r; dev.st.rtv[0] = on ? &v : &picture_view; }
__declspec(dllexport) void small_depth(int on) { depth_res.desc.width = picture_res.desc.width / (on ? 2 : 1); }
__declspec(dllexport) int value(void) { return cryo_haze_value(); }
__declspec(dllexport) unsigned count(void) { unsigned n = calls; calls = 0; return n; }
__declspec(dllexport) unsigned name(int i) { return i == 0 ? hp.tex : i == 1 ? hp.low_tex : i == 2 ? hp.fbo : hp.low_fbo; }
int __stdcall DllMainCRTStartup(void *a, unsigned b, void *c) { return 1; }
"""


def library(texts, *flags):
    names = sorted(set(re.findall(r"\bgl[A-Z]\w+(?=\()", HEADER)) | set(EXTRA))
    pointers = "".join(f"static __typeof__({n}) *p_{n};\n" for n in names) + "static void **const table[] = { " + ", ".join(f"(void **)&p_{n}" for n in names) + " };\n"
    pointers += "".join(f"#define {n} (++calls, p_{n})\n" for n in names)
    out = Path(tempfile.gettempdir()) / "cryo_fragtext"
    out.mkdir(exist_ok=True)
    (out / "include").mkdir(exist_ok=True)
    (out / "include/stdint.h").write_text("typedef int int32_t; typedef unsigned uint32_t; typedef long long int64_t; typedef unsigned long long uint64_t, size_t;\n")
    base = out / f"half{os.getpid()}_{len(list(out.glob('half*.dll')))}"
    base.with_suffix(".c").write_text(STUB % {"pointers": pointers, "texts": texts}, encoding="utf-8")
    subprocess.run([CLANG / "clang.exe", "--target=x86_64-w64-mingw32", "-O1", "-ffreestanding", "-fno-builtin", "-nostdinc", "-w", f"-I{out / 'include'}", f"-I{ROOT / 'android/render10'}",
                    f"-I{CLANG.parent / 'sysroot/usr/include'}", *flags, "-c", base.with_suffix(".c"), "-o", base.with_suffix(".o")], check=True)
    subprocess.run([CLANG / "ld.lld.exe", "-m", "i386pep", "-shared", "-e", "DllMainCRTStartup", base.with_suffix(".o"), "-o", base.with_suffix(".dll")], check=True)
    for kind in (".c", ".o"):
        base.with_suffix(kind).unlink()
    lib = ctypes.CDLL(str(base.with_suffix(".dll")))
    lib.set_pointer.argtypes = [ctypes.c_int, ctypes.c_void_p]
    for i, n in enumerate(names):
        lib.set_pointer(i, address(n))
    return lib


def address(name):
    gl32 = ctypes.WinDLL("opengl32")
    gl32.wglGetProcAddress.restype, gl32.wglGetProcAddress.argtypes = ctypes.c_void_p, [ctypes.c_char_p]
    p = gl32.wglGetProcAddress(name.encode()) or ctypes.cast(getattr(gl32, name), ctypes.c_void_p).value
    assert p, name
    return p


def old_texts(commit):
    """particle shader and blend of the half mode as they were in that commit (frag_half_text without the quarter size)"""
    folder = Path(tempfile.gettempdir()) / "cryo_fragtext" / f"old{commit}"
    (folder / "android/render10").mkdir(parents=True, exist_ok=True)
    for name in ("r10_fragtext.h", "r10_fragloops.inc", "r10_fragdark.inc"):
        (folder / "android/render10" / name).write_bytes(subprocess.run(["git", "-C", ROOT, "show", f"{commit}:android/render10/{name}"], check=True, capture_output=True).stdout)
    root, stub = F.ROOT, F.STUB
    F.ROOT, F.STUB = folder, re.sub(r"\{ return which == 0.*?\}", "{ return frag_half_near; }", stub.replace(", !!(bits & 0x4000))", ")"))
    try:
        return F.text_functions()
    finally:
        F.ROOT, F.STUB = root, stub


def main():
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 6
    gl, change = moderngl.create_standalone_context(require=430), F.text_functions()
    texts = F.STUB[:F.STUB.index("__declspec")]         # r10_fragtext.h and what it needs of the C library
    vs = re.search(r"present_vs_text\[\] =\n(.*?);\n(?=static)", (ROOT / "android/render10/r10_gles.c").read_text(encoding="utf-8"), re.S)[1]
    vs = "".join(eval(x) for x in re.findall(r'"(?:[^"\\]|\\.)*"', vs))
    shader, text = next((h, x) for h, x in F.frag_loops.shaders(F.ROWS) if h == "815176b653e34a22")
    full_screen = "#version 320 es\nlayout(location = 0) in vec2 at; void main() { gl_Position = vec4(at, 0.0, 1.0); }"

    def shaders(change, bits, over):                    # with depth test, without, over the picture
        return [gl.program(vertex_shader=F.VERTEX, fragment_shader=change(text, shader, b)) for b in bits] + ([gl.program(vertex_shader=full_screen, fragment_shader=change.over(over))] if over is not None else [])
    programs = {0: shaders(change, (1, 1), None), 1: shaders(change, (0x1001, 0x2001), 0), 2: shaders(change, (0x5001, 0x6001), 1),
                "1s": shaders(change, (0x5001, 0x6001), 3), "2s": shaders(change, (0x5001, 0x6001), 3)}            # s: with bit 4
    commit = os.environ.get("CRYO_OLD_HALF", "389cd06")
    programs["old"] = shaders(old_texts(commit), (0x1001, 0x2001), 0)
    small_depth = {q: gl.program(vertex_shader=full_screen, fragment_shader=change.over(n)) for q, n in ((2, 2), ("1s", 4), ("2s", 5))}
    rng = np.random.default_rng(4)
    image = gl.texture((64, 64), 4, Image.open(F.GFX / F.TEXTURES[1]).convert("RGBA").tobytes())
    light = gl.texture((8, 8), 4, rng.integers(100, 256, (8, 8, 4), np.uint8).tobytes())
    for t in (image, light):
        t.filter = (moderngl.LINEAR, moderngl.LINEAR)
    constants = gl.buffer(reserve=15 * 16)
    constants.bind_to_uniform_block(16)
    c = np.zeros((15, 4), "f4")
    c[4, :2], c[14, 3] = (65535, 1), 8192
    constants.write(c.tobytes())
    corners = gl.buffer(np.array([-1, -1, 3, -1, -1, 3], "f4").tobytes())
    wrong_sampler = gl.sampler(texture=light, filter=(moderngl.NEAREST, moderngl.NEAREST), repeat_x=True)
    is_texture, is_framebuffer = (ctypes.WINFUNCTYPE(ctypes.c_ubyte, ctypes.c_uint)(address(n)) for n in ("glIsTexture", "glIsFramebuffer"))
    get_integer = ctypes.WINFUNCTYPE(None, ctypes.c_uint, ctypes.POINTER(ctypes.c_int))(address("glGetIntegerv"))

    def bound():
        n = ctypes.c_int()
        get_integer(0x8CA6, n)
        return n.value
    draw_buffer = ctypes.WINFUNCTYPE(None, ctypes.c_uint, ctypes.c_uint)(address("glBindFramebuffer"))

    def fbo(size, components=4, linear=True, kind="f1"):
        t = gl.texture(size, components, dtype=kind)
        t.repeat_x = t.repeat_y = False
        t.filter = (moderngl.LINEAR, moderngl.LINEAR) if linear else (moderngl.NEAREST, moderngl.NEAREST)
        return gl.framebuffer([t])

    class Size:
        def __init__(self, W, H):
            self.size = W, H
            self.scene = gl.texture((W, H), 4)
            self.scene.filter = (moderngl.NEAREST, moderngl.NEAREST)
            self.picture, self.other = fbo((W, H)), fbo((W, H))
            self.with_depth = gl.framebuffer(self.picture.color_attachments, gl.depth_texture((W, H)))      # the picture in the framebuffer of a draw with depth buffer
            self.small = {1: fbo(((W + 1) // 2, (H + 1) // 2)), 2: fbo(((W + 3) // 4, (H + 3) // 4))}
            self.small["old"] = self.small["1s"] = self.small[1]
            self.small["2s"] = self.small[2]
            self.low = {2: fbo(self.small[2].size, 2, False), "1s": fbo(self.small[1].size, 1, False, "f4"), "2s": fbo(self.small[2].size, 1, False, "f4")}

        def random(self):
            W, H = self.size
            z = np.where(rng.random((H // 30 + 1, W // 30 + 1)) < .3, 10., 80.).repeat(30, 0).repeat(30, 1)[:H, :W]
            packed = np.zeros((H, W, 4), np.uint8)
            packed[..., 0], packed[..., 1] = rng.integers(0, 256, (H, W)), z
            self.scene.write(packed.tobytes())
            self.back = rng.integers(0, 256, (H // 10 + 1, W // 10 + 1, 4), np.uint8).repeat(10, 0).repeat(10, 1)[:H, :W].copy()
            self.buffers = []
            for _ in range(3):
                data = np.zeros((12, 6, 17), "f4")
                for q in range(12):
                    at, size, w, fade = rng.uniform(-1, 1, 2), rng.uniform(.3, 1.5, 2), rng.uniform(5, 100), rng.uniform(.2, 1)
                    for i, (x, y) in enumerate(((0, 0), (1, 0), (1, 1), (0, 0), (1, 1), (0, 1))):
                        p = at + size * (np.array((x, y)) - .5)
                        data[q, i] = [*p, x, y, .2, w, w * (p[0] + 1) / 2, w * (p[1] + 1) / 2, 0, w, p[0] * w, -p[1] * w, w, .7, .7, .7, fade]
                self.buffers.append(gl.buffer(data.tobytes()))

        def draw(self, quality, n):
            gl.vertex_array(programs[quality][n == 2], [(self.buffers[n], "2f 4f 4f 3f 4f", *range(5))]).render()     # the last draw has no depth test

        def state(self, target):                        # what the renderer sets up for a draw into the picture
            for f in (self.picture, self.other):
                f.scissor = None
            target.color_mask = True, True, True, False
            target.use()
            gl.enable_only(moderngl.BLEND | moderngl.DEPTH_TEST)
            gl.blend_func = moderngl.SRC_ALPHA, moderngl.ONE_MINUS_SRC_ALPHA
            for unit, t in enumerate((self.scene, image, light)):
                gl.clear_samplers(unit, unit + 1)
                t.use(unit)

        def spoil(self):                                # leftovers of other draws: nothing of it may reach what the header draws
            self.other.scissor, self.other.viewport, self.other.color_mask = (3, 5, 40, 20), (7, 9, 50, 60), (False, True, False, True)
            self.other.use()
            gl.enable_only(moderngl.CULL_FACE | moderngl.DEPTH_TEST | moderngl.BLEND)
            gl.cull_face, gl.front_face = "front_and_back", "cw"
            gl.blend_func, gl.blend_equation = (moderngl.ZERO, moderngl.ONE_MINUS_SRC_COLOR), moderngl.FUNC_SUBTRACT
            for unit in range(3):
                light.use(unit)
                wrong_sampler.use(unit)

        def tidy(self):
            gl.blend_equation = moderngl.FUNC_ADD
            self.other.scissor, self.other.viewport, self.other.color_mask = None, (0, 0, *self.size), (True,) * 4

        def begin(self):
            self.tidy()
            for f in (self.picture, self.other):
                f.color_attachments[0].write(self.back.tobytes())
            self.with_depth.depth_attachment.write(rng.random(self.size[::-1], "f4").tobytes())
            self.depths = self.with_depth.depth_attachment.read()

        def read(self):
            return np.frombuffer(self.picture.color_attachments[0].read(), np.uint8).copy()

        def reference(self, quality):                   # the same picture without the header
            self.begin()
            if quality == 0:
                for n in range(3):
                    self.state(self.picture)
                    gl.disable(moderngl.DEPTH_TEST)
                    self.draw(0, n)
                return self.read()
            small = self.small[quality]
            self.state(small)
            gl.enable_only(moderngl.NOTHING)
            low = self.low.get(quality)
            if low:
                low.use()
                gl.vertex_array(small_depth[quality], [(corners, "2f", 0)]).render()
            small.color_mask = (True,) * 4
            small.use()
            small.clear(0, 0, 0, 1)
            gl.enable_only(moderngl.BLEND)
            gl.blend_func = moderngl.SRC_ALPHA, moderngl.ONE_MINUS_SRC_ALPHA, moderngl.ZERO, moderngl.ONE_MINUS_SRC_ALPHA
            if low:
                low.color_attachments[0].use(0)
            for n in range(3):
                self.draw(quality, n)
            self.picture.color_mask = True, True, True, False
            self.picture.use()
            gl.blend_func = moderngl.ONE, moderngl.SRC_ALPHA
            for unit, t in enumerate((small.color_attachments[0], self.scene, low.color_attachments[0] if low else light)):
                t.use(unit)
            if "size" in programs[quality][2]:
                programs[quality][2]["size"].value = small.width / self.size[0], small.height / self.size[1], 1 / small.width, 1 / small.height
            gl.vertex_array(programs[quality][2], [(corners, "2f", 0)]).render()
            return self.read()

        def with_header(self, lib, quality, end, middle=None):
            self.begin()
            for n in range(3):
                if n == 1 and middle is not None:
                    lib.set_menu(middle)                # in the middle of the frame: not before the next one
                self.spoil()
                draws_open = lib.is_open()
                variant = lib.prepare(n < 2, 64)
                assert variant == (quality and (4 if with_small or quality == 2 else 2) - (n < 2)), (variant, quality)
                self.tidy()
                self.state(self.small[quality] if quality and draws_open else self.picture)
                if not quality:
                    gl.disable(moderngl.DEPTH_TEST)
                else:
                    lib.redirect()
                    assert lib.told() and lib.is_open()
                self.draw(f"{quality}s" if quality and with_small else quality, n)
            assert lib.touch(2) == (quality > 0)        # another texture: stays open
            self.spoil()
            if end < 2:
                assert lib.touch(end) == 0              # the picture or the scene depth is used
            elif end > 2:                               # another draw into the same picture; 4: with a depth buffer that is too small
                lib.small_depth(end == 4)
                assert lib.prepare(1, 256) == 0
                assert not quality or bound() == (self.with_depth if end == 3 and following_pass else self.picture).glo
                lib.small_depth(0)
                assert self.with_depth.depth_attachment.read() == self.depths, "the depth buffer was written"
            else:
                lib.flush()
            assert not quality or lib.told()
            now = self.read()
            lib.count()
            lib.flush()                                 # nothing left to do
            assert lib.count() == 0
            assert (np.frombuffer(self.other.color_attachments[0].read(), np.uint8) == self.back.ravel()).all(), "the wrong target was drawn"
            assert gl.error == "GL_NO_ERROR"
            return now

    def new_library(mode=b"", opts=b"", *flags):
        lib = library(texts, *flags)
        lib.setup.argtypes = [ctypes.c_char_p] * 3
        keep.extend((ctypes.create_string_buffer(mode), ctypes.create_string_buffer(opts)))
        lib.setup(*keep[-2:], vs.encode())
        return lib
    keep, sizes, bad = [], [Size(1200, 540), Size(800, 360), Size(1201, 541)], 0

    def use(lib, s):
        lib.target(s.picture.glo, s.with_depth.glo, s.other.glo, s.scene.glo, *s.size)
    # which draws
    for mode, menu, first, opts in ((b"", 1, 0, b""), (b"", 2, 2, b"0"), (b"2", 0, 2, b"2"), (b"1", 2, 0, b"1"), (b"0", 2, None, b""), (b"7", 1, 0, b"9"), (b"", 9, 0, b"0"), (b"", 3, 2, b""), (b"", 3, 2, b"0"),
                                    (b"3", 0, 2, b""), (b"3", 1, 2, b"0"), (b"4", 2, 2, b"0"), (b"", 4, 0, b"0"), (b"", -1, 0, b"0")):
        lib, alone = new_library(mode, opts), opts in (b"0", b"2")
        first = first if first is None or opts not in (b"", b"9") else 2
        use(lib, sizes[0])
        lib.set_menu(menu)
        assert lib.value() == (int(mode) if mode in (b"0", b"1", b"2", b"3") else menu if 0 <= menu <= 3 else 1)
        lib.count()
        got = [lib.wants(*x) for x in ((64, 0, 1, 1), (64, 0, 1, 0), (256, 0, 1, 1), (64, 1, 1, 1), (64, 0, 0, 1))]
        assert got == ([0] * 5 if first is None else [first + 1, alone and first + 2, 0, 0, 0]) and lib.count() == 0, (mode, menu, opts, got)
    lib = new_library(b"", b"", "-DNO_MENU")
    use(lib, sizes[0])
    assert lib.wants(64, 0, 1, 1) == 3, "without the host's function: half"
    # off, and no smoke in the frame: no texture, no framebuffer, no pass, not one call
    for mode, menu in ((b"", 3), (b"3", 1)):
        lib = new_library(mode, b"")
        use(lib, sizes[0])
        lib.set_menu(menu)
        lib.count()
        for _ in range(3):
            assert lib.prepare(1, 256) == 0 and lib.prepare(0, 256) == 0 and not lib.is_open()
            lib.present()
        assert lib.count() == 0 and not any(lib.name(i) for i in range(4))
    # a draw without depth test for itself: into the picture, or (without the option) into the target; joined with others in every case
    for opts, alone, first in ((b"", 0, 2), (b"0", 2, 0)):
        lib = new_library(b"", opts)
        use(lib, sizes[0])
        lib.count()
        assert lib.prepare(0, 64) == alone and (lib.count() == 0) == (alone == 0)
        assert lib.prepare(1, 64) == first + 1
        lib.redirect()
        assert lib.prepare(0, 64) == first + 2 and lib.is_open()
        lib.other_picture(1)
        assert lib.prepare(0, 64) == alone and not lib.is_open()       # the open target belongs to another picture: over that one first
        lib.other_picture(0)
    # pictures: quality and size change from frame to frame
    differs, off = {}, 0
    order = [(1, 0), (2, 0), (0, 0), (1, 0), (1, 1), (2, 1), (2, 2), (1, 2), (0, 2), (2, 0), (2, 1), (0, 1), (1, 2), (1, 0),
             (3, 0), (2, 0), (0, 0), (3, 0), (3, 1), (2, 1), (3, 1), (1, 1), (3, 2), (0, 2)]
    for opts in OPTS:
        lib, following_pass, with_small = new_library(b"", opts), not opts or int(opts) & 2, not opts or int(opts) & 4
        lib.set_menu(order[0][0])
        for k in range(rounds * len(order)):
            quality, at = order[k % len(order)]
            following = asked = order[(k + 1) % len(order)][0]
            off += quality == 3
            quality, following = min(quality, 2), min(following, 2)
            s = sizes[at]
            s.random()
            use(lib, s)
            old_names = [lib.name(i) for i in range(4)]
            lib.count()
            now = s.with_header(lib, quality, k % 5, asked if k % 2 else None)
            names = [lib.name(i) for i in range(4)]
            assert [bool(n) for n in names] == [quality > 0, quality == 2 or quality > 0 and bool(with_small)] * 2, (quality, names)
            way = f"{quality}s" if quality and with_small else quality
            for q in {way, "old" if way == 1 and at < 2 else way}:      # b57 rounded an odd size down, now it is rounded up
                f = differs.setdefault((str(q), s.size), [0, 0, 0.0, 0])
                d = np.abs(now.astype(int) - s.reference(q))
                f[0] += int((d > 0).sum())
                f[1] += 1
                f[2] += 100 * (now != s.back.ravel()).mean()
                f[3] = max(f[3], int(d.max()))
            if quality:                                     # the check can fail: another quality gives another picture
                assert (now != s.reference(f"{3 - quality}s" if with_small else 3 - quality)).any() and (now != s.reference(0)).any()
            lib.set_menu(asked)
            lib.count()
            lib.present()
            calls = lib.count()
            assert (calls == 0) if quality in (0, following) else calls > 0, calls
            if quality != following:
                assert not any(is_texture(n) for n in names[:2] if n) and not any(is_framebuffer(n) for n in names[2:] if n), "left over"
            draw_buffer(0x8D40, s.picture.glo)
            lib.present()                                   # a frame without haze
            lib.prepare(1, 64 if following == 0 else 256)
            assert lib.count() == 0
            for b in s.buffers:
                b.release()
    for (q, size), (n, pictures, changed, most) in sorted(differs.items()):
        what = f"quality 1 against the half mode of {commit}" if q == "old" else f"quality {q[0]}{' with bit 4' if q[1:] else ''} against the way without the header"
        print(f"{what}, {size[0]}x{size[1]}: {pictures} pictures, {changed / pictures:.0f} % of the values changed by the haze, {n} values different (largest {most})")
        bad += n
    print(f"{off} of the pictures of quality 2 were made with the value 3")
    return bad > 0


if __name__ == "__main__":
    raise SystemExit(main())
