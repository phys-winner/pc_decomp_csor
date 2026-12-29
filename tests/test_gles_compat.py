"""Compile the packed ES library and draw all five particle passes in ANGLE.

From a Windows x64 Native Tools command prompt, with WebView2 or an ANGLE
directory containing libEGL.dll and libGLESv2.dll in ANGLE_DIR:

    python tests/test_gles_compat.py [build/render10/cryo_shaderlib10.bin]

No game shaders are copied into the test. It uses the same lowering code as
the renderer, links the warm recipes and renders to an offscreen ES 3 surface.
"""
import ctypes as ct
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
PARTICLES = (
    (0x6B466715DC6A1C24, 0x743C94E3CEC75377),
    (0x1228CFCD70E45224, 0x743C94E3CEC75377),
    (0xF44598CF2B8EF287, 0x82EC2932579F6148),
    (0xDBD482CC0AC58464, 0xD61D4A12F7A9C917),
    (0x28B6FDFEE3DC2F5A, 0x07860665041B3496),
)
INT, PTR, STR = ct.c_int, ct.c_void_p, ct.c_char_p
SIDE = 128


def prototype(dll, name, result, *args):
    function = getattr(dll, name)
    function.argtypes = args
    function.restype = result
    return function


def context():
    if "ANGLE_DIR" in os.environ:
        folder = Path(os.environ["ANGLE_DIR"])
    else:
        webview = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft/EdgeWebView/Application"
        folder = next(webview.glob("*/libEGL.dll")).parent
    with os.add_dll_directory(str(folder)):
        egl = ct.WinDLL(str(folder / "libEGL.dll"))
        gl = ct.WinDLL(str(folder / "libGLESv2.dll"))
    display = prototype(egl, "eglGetDisplay", PTR, PTR)(None)
    assert prototype(egl, "eglInitialize", INT, PTR, PTR, PTR)(display, None, None)
    config, count = PTR(), INT()
    attributes = (INT * 9)(0x3033, 1, 0x3040, 64, 0x3024, 8, 0x3023, 8, 0x3038)
    choose = prototype(egl, "eglChooseConfig", INT, PTR, PTR, PTR, INT, PTR)
    assert choose(display, attributes, ct.byref(config), 1, ct.byref(count)) and count.value
    create = prototype(egl, "eglCreateContext", PTR, PTR, PTR, PTR, PTR)
    ctx = create(display, config, None, (INT * 3)(0x3098, 3, 0x3038))
    create_surface = prototype(egl, "eglCreatePbufferSurface", PTR, PTR, PTR, PTR)
    surface = create_surface(display, config, (INT * 5)(0x3057, SIDE, 0x3056, SIDE, 0x3038))
    assert ctx and surface
    make_current = prototype(egl, "eglMakeCurrent", INT, PTR, PTR, PTR, PTR)
    assert make_current(display, surface, surface, ctx)
    print(prototype(gl, "glGetString", STR, INT)(0x1F02).decode())
    return gl


def compile_all(gl, lower, data, patch=None):
    assert data[:8] == b"BS10SHL2"
    source = prototype(gl, "glShaderSource", None, INT, INT, PTR, PTR)
    shaders = {}
    dynamic = {}
    typed = 0
    for index in range(struct.unpack_from("<I", data, 12)[0]):
        at = 64 + index * 128
        key = struct.unpack_from("<Q", data, at)[0]
        vertex = data[at + 28]
        start, size = struct.unpack_from("<II", data, at + 92)
        text = zlib.decompress(data[start:start + size])
        if patch and b"vec4 m[4096];" in text:
            offset, count = struct.unpack_from("<II", data, at + 52)
            assert count == 1 and data[offset] == 0
            start, size = struct.unpack_from("<II", data, at + 104)
            iface = zlib.decompress(data[start:start + size])
            mutable = ct.create_string_buffer(text)
            original = patch(mutable, iface, len(iface), 65536)
            assert original and not original % 16
            assert mutable.value == text.replace(b"vec4 m[4096];", b"vec4 m[%4d];" % (original // 16))
            limited = ct.create_string_buffer(text)
            assert patch(limited, iface, len(iface), 16384) == original
            assert limited.value == mutable.value
            text = mutable.value
            dynamic[key] = original
        if b"read_buffer0(" in text:
            count = struct.unpack_from("<H", data, at + 30)[0]
            offset = struct.unpack_from("<I", data, at + 48)[0]
            bindings = list(struct.iter_unpack("<Bbbx", data[offset:offset + 4 * count]))
            expected = [(14, 0, -1)] if key == 0x324FB088BF86CAB2 else [(14, 0, -1), (15, 1, -1)]
            assert bindings == expected, (hex(key), bindings)
            typed += 1
        output = ct.create_string_buffer(4 * len(text) + 256)
        assert lower(text, vertex, output), hex(key)
        shader = gl.glCreateShader(0x8B31 if vertex else 0x8B30)
        source(shader, 1, ct.byref(STR(output.value)), None)
        gl.glCompileShader(shader)
        ok = INT()
        gl.glGetShaderiv(shader, 0x8B81, ct.byref(ok))
        if not ok.value:
            log = ct.create_string_buffer(2048)
            gl.glGetShaderInfoLog(shader, len(log), None, log)
            raise AssertionError((hex(key), log.value))
        shaders[key] = shader
    assert typed == 21, typed
    return shaders, dynamic


def link(gl, shaders, vs, ps):
    program = gl.glCreateProgram()
    gl.glAttachShader(program, shaders[vs])
    gl.glAttachShader(program, shaders[ps])
    gl.glLinkProgram(program)
    ok = INT()
    gl.glGetProgramiv(program, 0x8B82, ct.byref(ok))
    if not ok.value:
        log = ct.create_string_buffer(2048)
        gl.glGetProgramInfoLog(program, len(log), None, log)
        raise AssertionError((hex(vs), hex(ps), log.value))
    return program


def check_particles(gl, shaders):
    def upload(target, name, values):
        gl.glBindBuffer(target, name)
        data = struct.pack(f"<{len(values)}f", *values)
        gl.glBufferData(target, len(data), data, 0x88E4)

    def pixels():
        out = ct.create_string_buffer(SIDE * SIDE * 4)
        gl.glReadPixels(0, 0, SIDE, SIDE, 0x1908, 0x1401, out)
        assert gl.glGetError() == 0
        return out.raw

    prototype(gl, "glBufferData", None, INT, ct.c_size_t, PTR, INT)
    prototype(gl, "glReadPixels", None, INT, INT, INT, INT, INT, INT, PTR)
    prototype(gl, "glVertexAttribPointer", None, INT, INT, INT, INT, INT, PTR)
    gl.glViewport(0, 0, SIDE, SIDE)
    tex, names = INT(), (INT * 2)()
    gl.glGenTextures(1, ct.byref(tex))
    gl.glBindTexture(0x0DE1, tex)
    tex_image = prototype(gl, "glTexImage2D", None, *([INT] * 8), PTR)
    tex_image(0x0DE1, 0, 0x8058, 1, 1, 0, 0x1908, 0x1401, b"\xff" * 4)
    gl.glTexParameteri(0x0DE1, 0x2801, 0x2600)
    gl.glTexParameteri(0x0DE1, 0x2800, 0x2600)
    gl.glGenBuffers(2, names)
    prototype(gl, "glClearColor", None, *([ct.c_float] * 4))(.2, .4, .6, 1.)
    gl.glClear(0x4000)
    background = pixels()
    identity = [float(i % 5 == 0) for i in range(16)]
    for vs, ps in PARTICLES:
        program = link(gl, shaders, vs, ps)
        gl.glUseProgram(program)
        # RDEF layouts of WorldViewProj, FogParams, CustomValue, WorldView and CameraPos.
        custom = 6 if vs == PARTICLES[-1][0] else 8
        constants = [1.] * 1024
        constants[:16] = identity
        constants[16:20] = [1., .5, 1., 1.]
        constants[custom * 4 + 1] = .02
        constants[(custom + 1) * 4:(custom + 5) * 4] = identity
        constants[(custom + 5) * 4:(custom + 6) * 4] = [0., 0., -2., 1.]
        upload(0x8A11, names[0], constants)
        gl.glBindBufferBase(0x8A11, 0, names[0])
        images = []
        for x, y in ((0., 0.), (.5, .3)):
            upload(0x8892, names[1], [x / 128, y / 128, .5 / 128, 100., .1, .1, .2, 0.])
            for location in (0, 1):
                gl.glEnableVertexAttribArray(location)
                gl.glVertexAttribPointer(location, 4, 0x1406, 0, 32, location * 16)
                gl.glVertexAttribDivisor(location, 1)
            gl.glClear(0x4000)
            gl.glDrawArraysInstanced(5, 0, 4, 1)
            images.append(pixels())
        assert len(set([background, *images])) == 3, hex(vs)
        gl.glDeleteProgram(program)
        print(f"Particle {vs:016x} drew at both positions")


def verify(library, helper):
    gl = context()
    dll = ct.CDLL(helper)
    lower = prototype(dll, "lower", INT, STR, INT, PTR)
    patch = prototype(dll, "patch", INT, PTR, STR, INT, INT)
    select_range = prototype(dll, "select_range", INT, INT, INT, INT, INT)
    default = prototype(dll, "default_mode", INT, INT, STR, STR)
    assert default(2, b"ARM", b"Mali-T830") == 2
    assert default(2, b"Qualcomm", b"Adreno (TM) 650") == 2
    assert default(2, b"Qualcomm", b"Adreno (TM) 530") == 0
    assert default(0, b"Qualcomm", b"Adreno (TM) 308") == 0
    assert default(2, b"Imagination Technologies", b"PowerVR DXT") == 0
    assert default(2, b"IMG", b"PowerVR Rogue") == 0
    assert default(1, b"ARM", b"Mali-T830") == 0
    declared = prototype(dll, "declared", INT, STR)
    restore = prototype(dll, "restore", INT, PTR, INT)
    verified = prototype(dll, "verified", INT, INT, PTR)
    for source, driver in [(320, 320), (0, 0), (0, 640), (3840, 0), (400, 65536), (4096, 32)]:
        size = INT(driver)
        assert verified(source, ct.byref(size)) == int(source != 0 and source == driver)
        assert size.value == max(source, driver)
        if source != driver:
            assert select_range(0, 2048, size.value, 0) >= max(2048, source, driver)
    for invalid in (b"", b"vec4 m[", b"vec4 m[4097];", b"vec4 m[2]; vec4 m[2];"):
        assert not declared(invalid)
    assert select_range(0, 3840, 256, 1024) == 3840
    assert select_range(1, 3840, 256, 1024) == 1024
    assert select_range(2, 3840, 256, 1024) == 256
    for mode in (0, 1, 2):
        assert select_range(mode, 3840, 0, 256) == 3840
        assert select_range(mode, 3840, 65536, 65536) == 65536
    for invalid in (b"", b"BSIF", b"BSIF" + bytes(24) + bytes([255]) * 4):
        buf = ct.create_string_buffer(b"vec4 m[4096];")
        assert patch(buf, invalid, len(invalid), 16384) == 0
        assert buf.value == b"vec4 m[1024];"
    data = Path(library).read_bytes()
    plan = prototype(dll, "plan", INT, STR, INT, PTR, PTR)
    classify = prototype(dll, "classify", INT, STR, INT)
    layout = prototype(dll, "layout", None, INT, PTR, PTR)
    seen = set()
    for i in range(struct.unpack_from("<I", data, 12)[0]):
        at = 64 + i * 128
        n = struct.unpack_from("<H", data, at + 30)[0]
        tex, cb, count = struct.unpack_from("<III", data, at + 48)
        first, length = INT(), INT()
        binding = plan(data, at, ct.byref(first), ct.byref(length))
        assert length.value == n and first.value == (tex if n else 0)
        expected = -1 if not count else data[cb+1] if count == 1 and data[cb] == 0 else -2
        assert binding == expected
        start, size = struct.unpack_from("<II", data, at + 92)
        shader = zlib.decompress(data[start:start+size])
        assert bool(declared(shader)) == (count == 1)
        if declared(shader) == 65536:
            start, size = struct.unpack_from("<II", data, at + 104)
            iface = zlib.decompress(data[start:start + size])
            for limit in (16384, 65536):
                mutable = ct.create_string_buffer(shader)
                expected_size = patch(mutable, iface, len(iface), limit)
                assert declared(mutable) == expected_size
                assert restore(mutable, limit)
                assert declared(mutable) == limit
                assert not restore(mutable, limit)
        else:
            mutable = ct.create_string_buffer(shader)
            assert not restore(mutable, 65536) and mutable.value == shader
        seen.add(binding)
    assert {-2, -1, 0, 16} <= seen
    assert classify(bytes([3, 5]), 1) == -2
    assert classify(bytes([0, 7]), 1) == 7
    # Include duplicate slots, zero instance steps, and the highest slot.
    rng = random.Random(0x10)
    for _ in range(1000):
        elements = [(rng.randrange(16), rng.randrange(16), rng.randrange(2), rng.randrange(5))
                    for _ in range(rng.randrange(33))]
        expected = [0] * 19
        for loc, slot, instance, step in elements:
            expected[0] |= 1 << slot
            expected[1] |= 1 << loc
            if instance:
                expected[2] |= 1 << slot
                expected[3 + slot] = step
        result = (ct.c_uint32 * 19)()
        records = (ct.c_uint32 * 128)(*(v for e in elements for v in e))
        layout(len(elements), records, result)
        assert list(result) == expected
    print("Validated library binding plans and 1000 input layouts")
    shaders, _ = compile_all(gl, lower, data)
    recipes = (ROOT / "config/warm/gles.bin").read_bytes()
    assert recipes[:8] == b"R10WARM1"
    pairs = {(v, f) for v, f, _, _ in struct.iter_unpack("<QQII", recipes[24:])}
    assert pairs
    for v, f in pairs:
        gl.glDeleteProgram(link(gl, shaders, v, f))
    print(f"Compiled {len(shaders)} shaders and linked {len(pairs)} distinct warm pairs")
    check_particles(gl, shaders)
    for shader in shaders.values():
        gl.glDeleteShader(shader)
    shaders, dynamic = compile_all(gl, lower, data, patch)
    assert len(dynamic) == 190 and min(dynamic.values()) == 160 and max(dynamic.values()) == 4624
    checked = 0
    get_index = prototype(gl, "glGetUniformBlockIndex", ct.c_uint, INT, STR)
    for v, f in pairs:
        program = link(gl, shaders, v, f)
        for key, block in ((v, b"bs_vs_cb0"), (f, b"bs_ps_cb0")):
            if key not in dynamic:
                continue
            i = get_index(program, block)
            if i != 0xffffffff:
                size = INT()
                gl.glGetActiveUniformBlockiv(program, i, 0x8A40, ct.byref(size))
                assert size.value == dynamic[key], (hex(key), size.value, dynamic[key])
                checked += 1
        gl.glDeleteProgram(program)
    assert checked and gl.glGetError() == 0
    print(f"CBTRIM=2 compiled {len(dynamic)} reflected blocks, verified {checked} linked sizes")


def main():
    if len(sys.argv) == 3:
        verify(*sys.argv[1:])
        return
    library = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/render10/cryo_shaderlib10.bin"
    with tempfile.TemporaryDirectory() as work:
        wrapper = Path(work) / "lower.c"
        (Path(work) / "com.h").write_text("""
typedef struct { int unused; } void_com_object;
typedef struct void_com_class void_com_class;
#define __attribute__(x)
#define __builtin_expect(x,y) (x)
""")
        wrapper.write_text("""
#include "r10_essl300.h"
#include "r10_cb_range.h"
#include "r10.h"
#include "r10_shaderlib.h"
const uint8_t *r10_lib;
__declspec(dllexport) int plan(const uint8_t *data, unsigned at, int *offset, int *count) {
    r10_lib = data;
    r10_gl_bindings p = r10_gl_decode_bindings((const r10_lib_shader *)(data + at));
    *offset = p.textures ? (int)((const uint8_t *)p.textures - data) : 0;
    *count = p.texture_count;
    return p.cb0;
}
__declspec(dllexport) int classify(const uint8_t *data, unsigned count) {
    r10_lib_shader shader = { 0 };
    shader.ubo_count = count;
    r10_lib = data;
    return r10_gl_decode_bindings(&shader).cb0;
}
__declspec(dllexport) void layout(unsigned count, const unsigned *input, unsigned *out) {
    r10_layout l = { 0 };
    for (unsigned i = 0; i < count; ++i, input += 4) {
        r10_element e = { input[0], 0, input[1], 0, input[2], input[3] };
        r10_layout_note(&l, &e);
    }
    out[0] = l.slot_mask;
    out[1] = l.location_mask;
    out[2] = l.instanced_mask;
    memcpy(out + 3, l.step, sizeof l.step);
}
__declspec(dllexport) unsigned patch(char *text, const uint8_t *iface, uint32_t size, uint32_t limit) {
    uint32_t reflected = r10_cb0_bytes(iface, size);
    r10_cb_patch(text, limit, reflected);
    return reflected;
}
__declspec(dllexport) unsigned select_range(unsigned mode, uint32_t width, uint32_t block, uint32_t peak) {
    return r10_cb_range(mode, width, block, peak);
}
__declspec(dllexport) unsigned default_mode(int minor, const char *vendor, const char *renderer) {
    return r10_cb_default(minor, vendor, renderer);
}
__declspec(dllexport) unsigned declared(const char *text) { return r10_cb_declared(text); }
__declspec(dllexport) int restore(char *text, uint32_t limit) { return r10_cb_restore(text, limit); }
__declspec(dllexport) int verified(uint32_t declared, uint32_t *linked) { return r10_cb_verified(declared, linked); }
__declspec(dllexport) int lower(const char *text, int vertex, char *out) {
    char *result = r10_lower_essl(text, vertex, 0);
    if (!result) return 0;
    strcpy(out, result);
    free(result);
    return 1;
}
""")
        subprocess.run(["cl", "/LD", "/O2", "/std:c11", "/nologo", "/I", work, "/I", ROOT / "android/render10", wrapper], cwd=work, check=True)
        # Run in a child so Windows can delete the loaded DLL at the end of the test.
        subprocess.run([sys.executable, __file__, library, Path(work) / "lower.dll"], check=True)


if __name__ == "__main__":
    main()
