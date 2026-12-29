"""Trace GL calls before and after the texture queue optimization, and count
AArch64 instructions in both the producer and consumer on Unicorn. No device.
Run with python tests/test_glq_texture.py, the Android NDK and Unicorn."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
RENDER = ROOT / "android/render10"

# Two translation units as in the app. Link only the queue and replay routines
# reached here. Calls from the capture whitelist other than these three are
# unexpected (the capture replay itself binds its framebuffer).
QUEUE = r"""
#include "r10_glq.c"
#include <assert.h>

cryo_ls_counter cryo_ls_counters[CLS_COUNT];
int cryo_ls_enabled, cryo_ls_cpu_enabled, cryo_ls_sites_enabled;
pthread_t cryo_ls_main_thread;
void cryo_ls_site_begin(cryo_ls_site_scope *s, const char *p, uint32_t c, uint32_t t) {}
void cryo_ls_site_finish(cryo_ls_site_scope *s) {}
void void_log(const char *fmt, ...) {}
GLenum glGetError(void) { return GL_NO_ERROR; }
void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params) { abort(); }
void glFinish(void) { abort(); }
void glGetFramebufferAttachmentParameteriv(GLenum t, GLenum a, GLenum n, GLint *p) { abort(); }
void glGetIntegerv(GLenum n, GLint *p) { abort(); }
GLboolean glIsEnabled(GLenum n) { abort(); }

extern void record(unsigned, unsigned, unsigned);
void glActiveTexture(GLenum t) { record(1, t, 0); }
void glBindTexture(GLenum t, GLuint name) { record(2, t, name); }
void glBindSampler(GLuint unit, GLuint name) { record(3, unit, name); }
#undef glBindFramebuffer
void glBindFramebuffer(GLenum target, GLuint id) {}

static glq_chunk chunk;
static uint8_t captured[65536], diverted[65536];
void start_queue(int mode) {
    glq_active = mode != 0;
    glq_slow = glq_check = mode == 2;
    glq_cur = &chunk;
    chunk.used = chunk.ncmd = glq_since_submit = 0;
    glq_half.data = captured;
    glq_half.size = sizeof captured;
    glq_half.capture = mode == 3;
    glq_div.data = diverted;
    glq_div.size = sizeof diverted;
    glq_div.on = mode == 4;
    glq_batch_set(1);
}
unsigned replay(void) {
    glq_batch_set(0);
    assert(glq_cur == &chunk && glq_head == NULL);
    glq_cur = NULL;
    unsigned commands = chunk.ncmd;
    glq_replay(&chunk);
    glq_free = NULL;
    glq_free_n = 0;
    if (glq_half.capture) {
        glq_half.capture = 0;
        GLuint fbo = 1;
        glq_capture_run_replay(&fbo);
    }
    if (glq_div.on) glq_div_run(0);
    return commands;
}
"""

BIND = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include "r10_glq.h"

void start_queue(int mode);
unsigned replay(void);
static int cache;
static int gles_cache_on(void) { return cache; }

#define GLES_TEX_UNITS 64
static int shadow_active;
typedef struct { int valid; GLenum target; GLuint tex, sampler; } gles_tex_shadow;
static gles_tex_shadow shadow_tex[GLES_TEX_UNITS];
/* INSERT */

static void before(unsigned unit, GLenum target, GLuint tex, GLuint sampler, int bind_tex, int bind_samp)
{
    int slot = unit < GLES_TEX_UNITS;
    gles_tex_shadow *s = slot ? &shadow_tex[unit] : NULL;
    int hit = gles_cache_on() && slot && s->valid;
    int same_tex = hit && s->target == target && s->tex == tex;
    int same_samp = hit && s->sampler == sampler;
    if (bind_tex && !same_tex) {
        gles_active_texture(GL_TEXTURE0 + unit);
        glBindTexture(target, tex);
    }
    if (bind_samp && !same_samp) glBindSampler(unit, sampler);
    if (slot && bind_tex && bind_samp) {
        s->valid = 1; s->target = target; s->tex = tex; s->sampler = sampler;
    } else if (slot && s->valid) {
        if (bind_tex) { s->target = target; s->tex = tex; }
        if (bind_samp) s->sampler = sampler;
    }
}

enum { N = 144 };
typedef struct { unsigned event, a, b; } call;
static call events[6*N], expected[6*N];
static unsigned n;
void record(unsigned kind, unsigned a, unsigned b) {
    assert(n < 6*N);
    events[n++] = (call){kind, a, b};
}

typedef struct { unsigned unit, target, tex, sampler; int bt, bs; } bind;
static bind trace[N];
static unsigned seed = 41;
static unsigned rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void prepare(int pattern) {
    for (unsigned i = 0; i < N; ++i) {
        unsigned u = i % 6, d = i / 6;
        bind b = { u, GL_TEXTURE_2D, u + 1, u + 2, 1, 1 };
        if (pattern == 0) { b.tex += d; b.sampler += d; }
        if (pattern == 1) { if (u < 3) b.tex += d; if (!u) b.sampler += d / 4; }
        if (pattern == 3) {
            b.unit = rnd() % 9 == 0 ? 64 : rnd() % 4;
            b.target = rnd() & 1 ? GL_TEXTURE_2D : GL_TEXTURE_CUBE_MAP;
            b.tex = rnd() % 5; b.sampler = rnd() % 3;
            b.bt = rnd() & 1; b.bs = rnd() & 1;
        }
        trace[i] = b;
    }
}
#define HINT(n) __asm__ volatile("hint #%0" :: "i"(n) : "memory")
#define SEND(fn) for (unsigned i = 0; i < N; ++i) { const bind *b = trace+i; fn(b->unit,b->target,b->tex,b->sampler,b->bt,b->bs); }
static void reset(int mode) {
    memset(shadow_tex, 0, sizeof shadow_tex);
    shadow_active = -1;
    n = 0;
    start_queue(mode);
}
int main(int argc, char **argv) {
    int pattern = atoi(argv[1]);
    unsigned calls = 0, old_commands = 0, commands = 0;
    unsigned rounds = pattern == 3 ? 100 : 8;
    for (unsigned r = 0; r < rounds; ++r) {
        int mode = pattern == 3 ? r % 5 : 1;
        cache = pattern != 3 || (r / 5) & 1;
        prepare(pattern);
        reset(mode);
        HINT(80); SEND(before); unsigned old = replay(); HINT(96);
        assert(old == (mode == 0 ? 0 : mode == 3 ? n/2 : n));
        memcpy(expected, events, n * sizeof(call));
        unsigned saved = n;
        int active = shadow_active;
        gles_tex_shadow shadows[GLES_TEX_UNITS];
        memcpy(shadows, shadow_tex, sizeof shadows);
        reset(mode);
        HINT(81); SEND(gles_bind_texture_sampler); unsigned now = replay(); HINT(97);
        assert(saved == n && !memcmp(events, expected, n * sizeof(call)));
        assert(active == shadow_active && !memcmp(shadows, shadow_tex, sizeof shadows));
        assert(now <= old && (mode != 2 || now == old));
        if (mode == 3) assert(n % 2 == 0 && !memcmp(events, events+n/2, n/2*sizeof(call)));
        calls += n; old_commands += old; commands += now;
    }
    printf("%u requests, %u identical GL calls, queue entries %u -> %u\n", rounds*N, calls, old_commands, commands);
    return 0;
}
"""


def main():
    ndk = Path(os.environ.get("ANDROID_NDK_HOME", Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018"))
    clang = next(ndk.glob("toolchains/llvm/prebuilt/*/bin/clang" + (".exe" if os.name == "nt" else "")))
    gles = (RENDER / "r10_gles.c").read_text(encoding="utf-8")
    binding = gles[gles.index("static void gles_active_texture("):gles.index("static void gles_bind_vertex_buffer(")]
    gen = (RENDER / "r10_glq_gen.h").read_text(encoding="utf-8")
    capture = (RENDER / "r10_glq_capture.h").read_text(encoding="utf-8")
    stubs = ""
    for name in sorted(set(re.findall(r"glq_rp_(gl\w+)", capture))):
        if name in {"glActiveTexture", "glBindTexture", "glBindSampler"}:
            continue
        decl = re.search(r"void glq_" + name + r"(\([^;]+\));", gen).group(1)
        stubs += "void " + name + decl + " { abort(); }\n"
    with tempfile.TemporaryDirectory(prefix="cryo-glq-tex-") as temp:
        q, b, out = [Path(temp) / p for p in ("queue.c", "bind.c", "test")]
        q.write_text(QUEUE.replace('#include "r10_glq.c"', '#include <GLES3/gl32.h>\n#include <stdlib.h>\n' +
                                   stubs + '#include "r10_glq.c"'), encoding="utf-8")
        b.write_text(BIND.replace("/* INSERT */", binding), encoding="utf-8")
        flags = ["-O2", "-fno-strict-aliasing", "-ffunction-sections", "-fdata-sections", "-I" + str(RENDER),
                 "-I" + str(ROOT / "android/host"), str(q), str(b)]
        subprocess.run([clang, "--target=armv7a-linux-androideabi26", "-fsyntax-only", *flags], check=True)
        subprocess.run([clang, "--target=aarch64-linux-android26", "-static", "-Wl,--gc-sections", *flags, "-o", out], check=True)
        for i, label in enumerate(["all change", "mixed", "reuse after initial bind", "random incl capture/divert"]):
            print(label, flush=True)
            count = ["-count"] if i != 3 else []
            subprocess.run([sys.executable, ROOT / "tests/arm64_user.py", *count, out, str(i)], check=True)


if __name__ == "__main__":
    main()
