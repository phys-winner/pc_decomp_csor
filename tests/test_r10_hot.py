"""Count AArch64 main-thread instructions in effect setters and GLES bindings.

Run python tests/test_r10_hot.py with the Android NDK and Unicorn. An optional
path to an older render10 folder selects its r10_effect.c and r10_gles.c with
all other dependencies fixed for comparison. No device or APK is needed.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from test_glq_texture import QUEUE, RENDER, ROOT

HINT = r"""
#define HINT(n) __asm__ volatile("hint #%0" :: "i"(n) : "memory")
"""

EFFECT = r"""
static void vectors(unsigned size, unsigned changed, int two_bindings)
{
    cryo_effect *e = calloc(1, sizeof *e);
    cryo_var *v[8];
    for (unsigned i = 0; i < 8; ++i) {
        char name[16];
        snprintf(name, sizeof name, "u%u", i);
        v[i] = add_var(e, name, 64*i, size, CRYO_NUM, 0, 0);
        if (two_bindings) add_var(e, name, 64*i, size, CRYO_NUM, 1, 1);
    }
    cb_store(e, 0, 0, 512);
    if (two_bindings) cb_store(e, 1, 1, 512);
    uint8_t src[65] = {0};
    for (unsigned n = 0; n <= 120; ++n) {
        if (n == 1) HINT(80);
        for (unsigned i = 0; i < 8; ++i) {
            src[1] = i < changed ? n + 1 : 4;
            if (size > 16) publish_numeric(v[i], src+1, size);
            else r10_effect_set_vector(v[i], src+1);
        }
        if (n == 0) r10_effect_flush();
    }
    HINT(96);
    assert(r10_effect_pending == e);
    assert(e->value_generation == (10 + 120 * changed) * (1 + two_bindings));
    r10_effect_flush();

    /* Unaligned input, signed zero, NaN payloads, and an external buffer write.
     * Each new bit pattern changes exactly once per binding. */
    const uint32_t bits[] = {0, 0x80000000u, 0x7FC00001u, 0x7FC00002u};
    for (unsigned i = 0; i < 4; ++i) {
        uint64_t gen = e->value_generation;
        memcpy(src + 1, &bits[i], 4);
        publish_numeric(v[0], src + 1, size);
        publish_numeric(v[0], src + 1, size);
        assert(e->value_generation == gen + 1 + two_bindings);
        assert(!memcmp(e->cb_bytes[0][0], src + 1, size));
        if (two_bindings) assert(!memcmp(e->cb_bytes[1][1], src + 1, size));
        r10_effect_flush();
    }
    ++e->cb_res[0][0]->version;
    uint64_t gen = e->value_generation;
    publish_numeric(v[0], src + 1, size);
    assert(e->value_generation == gen + 1 && e->cb_dirty[0][0]);
    assert(e->cb_lo[0][0] == 0 && e->cb_hi[0][0] == 512);
    r10_effect_flush();
}
"""

# The existing effect test supplies its real D3D10 method tables, fake uploader
# and a repeatable mesh workload. Its final stats include upload count/bytes.
EFFECT_CASES = r"""
    wvp_dumped = 1;
    unsigned pattern = atoi(argv[3]);
    if (pattern == 0) { HINT(80); bench(48); HINT(96); }
    else vectors(pattern / 10 % 100, pattern % 10, pattern / 1000 == 2);
"""

TEXTURES = r"""
#include <assert.h>
void start_queue(int);
unsigned replay(void);

static unsigned hashval = 29, calls, driver;
void record(unsigned kind, unsigned a, unsigned b)
{
    ++calls;
    hashval = hashval * 16777619u ^ kind;
    hashval = hashval * 16777619u ^ a;
    hashval = hashval * 16777619u ^ b;
}

static int allow_srgb;
int void_bioshock_srgb_textures(void) { return allow_srgb; }
static r10_resource res[12];
static r10_state_object smp[12];
static r10_view views[12];
static gl_view gv[12];
static gl_sampler gs[12];
static gl_res gr[12];
static r10_format format[12];
static r10_stage_state stage;
static r10_lib_combined comb[6];
static unsigned seed = 1223;
static unsigned rnd(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

static void random_binding(unsigned i)
{
    unsigned j = rnd() % 12;
    format[j].kind = rnd() % 3 == 0 ? R10_FMT_DEPTH : R10_FMT_COLOR;
    format[j].srgb = rnd() % 2;
    gs[j].nearest = rnd() % 2 ? j + 90 : 0;
    gs[j].compare = rnd() % 2;
    stage.srv[i] = rnd() % 12 == 0 ? NULL : &views[j];
    stage.sampler[i] = rnd() % 12 == 0 ? NULL : &smp[rnd() % 12];
    comb[i].unit = rnd() % 10 ? rnd() % 6 : 64;
    comb[i].texture = rnd() % 7 ? (int)i : -1;
    comb[i].sampler = rnd() % 7 ? (int)i : -1;
    gv[j].base = rnd() % 3;
    gr[j].id = rnd() % 6 + 1 + 8*j;
    gr[j].target = rnd() % 2 ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    lc.dst = rnd() % 2 ? NULL : &res[j];
    lc.src = &res[rnd() % 12];
    allow_srgb = rnd() % 2;
}

int main(int argc, char **argv)
{
    unsigned pattern = atoi(argv[1]);
    if (pattern == 4) setenv("CRYO_GLES_CACHE", "0", 1);
    if (pattern == 5) setenv("BIOSHOCK_R10_TRACE", "1", 1);
    for (unsigned i = 0; i < 12; ++i) {
        gv[i] = (gl_view){.tex=i+1, .target=GL_TEXTURE_2D, .levels=4};
        gr[i] = (gl_res){.id=i+1, .target=GL_TEXTURE_2D, .max_level=3};
        gs[i] = (gl_sampler){.id=i+30, .raw=i+60};
        res[i].be = &gr[i]; res[i].fmt = &format[i]; res[i].desc.dim = R10_DIM_TEXTURE2D;
        views[i].res = &res[i]; views[i].be = &gv[i]; views[i].fmt = &format[i];
        smp[i].be = &gs[i];
        if (i < 6) comb[i] = (r10_lib_combined){i, i, i};
    }
    for (unsigned r = 0; r < 4; ++r) {
        /* Direct GL in diagnostic modes: glGetError is synchronous. */
        start_queue(pattern < 4);
        for (unsigned d = 0; d < 32; ++d) {
            for (unsigned i = 0; i < 6; ++i) {
                unsigned changed = pattern == 0 ? 6 : pattern == 1 ? 3 : 0;
                stage.srv[i] = &views[i + (i < changed && (d & 1) ? 6 : 0)];
                int alt = (pattern == 0 && (d & 1)) || (pattern == 1 && !i && (d & 4));
                stage.sampler[i] = &smp[i + (alt ? 6 : 0)];
                if (pattern >= 3) random_binding(i);
            }
            HINT(80);
            bind_textures(&stage, comb, 6);
            HINT(96);
        }
        driver += replay();
    }
    /* Recorded on the original binder. Each hash includes GL call order,
     * units, texture/sampler names, targets and selected mip levels. */
    static const unsigned expected[][3] = {
        {2304, 768, 0x4cfd201du}, {811, 387, 0xb726d251u}, {18, 6, 0xa0ed9e4du},
        {2729, 1447, 0x2e40b84du}, {3321, 0, 0xcccb402du}, {2729, 0, 0x2e40b84du},
    };
    assert(calls == expected[pattern][0] && driver == expected[pattern][1] && hashval == expected[pattern][2]);
    printf("GL calls %u driver %u hash %08x\n", calls, driver, hashval);
    return 0;
}
"""

DRIVER = r"""
void glTexParameteri(GLenum t, GLenum key, GLint value) { record(4+t, key, value); }
"""


def main():
    source = Path(sys.argv[1]) if len(sys.argv) > 1 else RENDER
    ndk = Path(os.environ.get("ANDROID_NDK_HOME", Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018"))
    clang = next(ndk.glob("toolchains/llvm/prebuilt/*/bin/clang" + (".exe" if os.name == "nt" else "")))
    with tempfile.TemporaryDirectory(prefix="cryo-r10-hot-") as temp:
        tmp = Path(temp)
        # Both generated headers belong to unrelated code eliminated by the linker.
        (tmp / "cryo_playlog_build.h").write_text('#define CRYO_BUILD_NAME "test"\n')
        (tmp / "r10_vk_shaders.h").write_text('extern const char r10_fsr_easu_es[], r10_fsr_rcas_es[];\n')
        flags = ["-O2", "-fno-strict-aliasing", "-ffunction-sections", "-fdata-sections", "-std=gnu11",
                 "-ffp-contract=off", "-DCRYO_COM_EXTERNAL", "-DRECOMP_X87_WINDOW", "-Wno-macro-redefined",
                 "-I" + str(RENDER), "-I" + str(ROOT / "android/host"), "-I" + str(ROOT / "android/runtime")]

        def build(name, contents, *more):
            c, exe = tmp / (name + ".c"), tmp / name
            c.write_text(contents, encoding="utf-8")
            # Unreached Android runtime services have no implementation here.
            subprocess.run([clang, "--target=aarch64-linux-android26", "-static", "-Wl,--gc-sections",
                            "-Wl,--unresolved-symbols=ignore-all", *flags, c, *more, "-o", exe], check=True)
            return exe

        def run(exe, *args):
            subprocess.run([sys.executable, ROOT / "tests/arm64_user.py", "-count", exe, *args], check=True, timeout=60)

        model = (ROOT / "tests/effect_lazy_test.c").read_text(encoding="utf-8")
        model = model.replace('#include "../android/render10/r10_effect.c"',
                              (source / "r10_effect.c").read_text(encoding="utf-8"))
        model = model.replace("int main(", HINT + EFFECT + "\nint main(")
        model = model.replace("bench((unsigned)atoi(argv[3]));", EFFECT_CASES)
        fx = build("effects", model, RENDER / "r10_objects.c", RENDER / "r10_device.c")
        for case in ("1160", "1163", "1168", "1043", "1643", "2163", "0"):
            label = f"{case[0]} binding(s), {int(case[1:3])} bytes, {case[3]}/8 changed, 960 setters" if case != "0" else "48 meshes"
            print("effects", label, flush=True)
            run(fx, "bench", "3", case)

        q = tmp / "queue.c"
        q.write_text(QUEUE + DRIVER, encoding="utf-8")
        tex = build("textures", (source / "r10_gles.c").read_text(encoding="utf-8") + HINT + TEXTURES, q)
        for i, label in enumerate(["change", "mixed", "reuse", "random", "uncached", "diagnostics"]):
            print(f"textures {label}: 128 stages x 6", flush=True)
            run(tex, str(i))


if __name__ == "__main__":
    main()
