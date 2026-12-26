"""CRYO_GPU_OPTS bit 32: the loop over the blend slots of apply_fixed_state() (android/render10/r10_gles.c, unchanged text) runs with recorders in place of the
GL calls over random sequences of blend states. After every draw the state that GL has must be the one that Direct3D asked for; blending of a slot that
writes nothing may only be off with bit 32. usage: test_blendslots.py [draws]"""
import ctypes
import os
from pathlib import Path
import random
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).parent.parent
CLANG = Path(os.environ.get("CRYO_CLANG_BIN", Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin"))
STUB = r"""
typedef unsigned GLuint; typedef unsigned uint32_t; typedef unsigned char uint8_t;
#define GL_BLEND 1
#define D3D10_BLEND_BLEND_FACTOR 14
typedef struct { uint32_t enable[8], src, dst, op, src_alpha, dst_alpha, op_alpha; uint8_t mask[8]; } r10_blend_desc;
typedef struct { struct { r10_blend_desc blend; } d; } r10_state_object;
typedef struct { r10_state_object *blend; } r10_state;
static struct { int max_draw_buffers; } caps = { 8 };
static struct { uint32_t func[6]; uint8_t on, mask, func_known; } blend_slot[8];
static r10_state_object ld_blend, now; static int opts; static int gpu_opts(void) { return opts; }
__declspec(dllexport) uint32_t gl_on[8], gl_func[8][6], gl_mask[8]; __declspec(dllexport) uint32_t calls;
static void glEnablei(int c, GLuint i) { gl_on[i] = 1; ++calls; } static void glDisablei(int c, GLuint i) { gl_on[i] = 0; ++calls; }
static void glBlendFuncSeparatei(GLuint i, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { gl_func[i][0] = a; gl_func[i][1] = b; gl_func[i][2] = c; gl_func[i][3] = d; ++calls; }
static void glBlendEquationSeparatei(GLuint i, uint32_t a, uint32_t b) { gl_func[i][4] = a; gl_func[i][5] = b; ++calls; }
static void glColorMaski(GLuint i, int r, int g, int b, int a) { gl_mask[i] = r | g << 1 | b << 2 | a << 3; ++calls; }
static uint32_t gl_blend(uint32_t v) { return v; } static uint32_t gl_blend_alpha(uint32_t v) { return v; } static uint32_t gl_blend_op(uint32_t v) { return v; }
int memcmp(const void *a, const void *b, unsigned long long n) { const uint8_t *p = a, *q = b; for (; n; --n) if (*p++ != *q++) return 1; return 0; }
void *memcpy(void *a, const void *b, unsigned long long n) { uint8_t *p = a; const uint8_t *q = b; while (n--) *p++ = *q++; return a; }
/* known 0: another function has changed the GL state */
__declspec(dllexport) void draw(int o, int known, const uint32_t *v)
{
    opts = o;
    r10_state state = { &now }, *st = &state;
    r10_blend_desc *b = &now.d.blend;
    for (int i = 0; i < 8; ++i) { b->enable[i] = v[i]; b->mask[i] = v[8 + i]; }
    b->src = v[16]; b->dst = v[17]; b->op = v[18]; b->src_alpha = v[19]; b->dst_alpha = v[20]; b->op_alpha = v[21];
    if (!known) for (int i = 0; i < 8; ++i) { gl_on[i] = 7; gl_mask[i] = 99; for (int k = 0; k < 6; ++k) gl_func[i][k] = 77; }
%s
}
int __stdcall DllMainCRTStartup(void *a, unsigned b, void *c) { return 1; }
"""


def main():
    draws = int(sys.argv[1]) if len(sys.argv) > 1 else 200000
    text = (ROOT / "android/render10/r10_gles.c").read_text(encoding="utf-8")
    body = text[text.index("static void apply_fixed_state(r10_device *d)\n{"):]
    loop = body[body.index("        for (int i = 0; i < caps.max_draw_buffers"):body.index("        if (b->alpha_to_coverage)")]
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        c, o, dll = (Path(folder) / f"slots.{x}" for x in ("c", "o", "dll"))
        c.write_text(STUB.replace("%s", loop), encoding="utf-8")
        subprocess.run([CLANG / "clang.exe", "--target=x86_64-w64-mingw32", "-O1", "-ffreestanding", "-fno-builtin", "-w", "-c", c, "-o", o], check=True)
        subprocess.run([CLANG / "ld.lld.exe", "-m", "i386pep", "-shared", "-e", "DllMainCRTStartup", o, "-o", dll], check=True)
        lib = ctypes.CDLL(str(dll))
        on, func, mask = (ctypes.c_uint * 8).in_dll(lib, "gl_on"), ((ctypes.c_uint * 6) * 8).in_dll(lib, "gl_func"), (ctypes.c_uint * 8).in_dll(lib, "gl_mask")
        rng, free = random.Random(1), 0
        states = [[rng.randint(0, 1) for _ in range(8)] + [rng.choice((0, 0, 7, 8, 15)) for _ in range(8)] + [rng.randint(1, 4) for _ in range(6)] for _ in range(40)]
        for opts in (7, 39):
            for n in range(draws):
                s = rng.choice(states)
                lib.draw(opts, int(n > 0 and rng.random() > .1), (ctypes.c_uint * 22)(*s))
                for i in range(8):
                    want = s[i] and (s[8 + i] or opts != 39)
                    free += bool(s[i]) and not want
                    assert on[i] == bool(want) and mask[i] == s[8 + i], (opts, n, i)
                    assert not want or list(func[i]) == [s[16], s[17], s[19], s[20], s[18], s[21]], (opts, n, i)
        handle = lib._handle
        del lib
        ctypes.WinDLL("kernel32").FreeLibrary(ctypes.c_void_p(handle))
    print(f"2 x {draws} draws with 8 slots: GL has the state that was asked for; {free} times blending of a slot without writes left out")


if __name__ == "__main__":
    main()
