"""Check tiny ES 3.0 stream uploads against the production GL queue.

Run python tests/test_glq_tiny.py [path/to/r10_gles.c] with the NDK and
Unicorn. The test compiles for ARMv7 and executes on emulated AArch64.
The GL driver is replaced with byte stores inspected at each draw.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from test_glq_texture import QUEUE, RENDER, ROOT

# start_queue() and replay() come from the texture test. Its capture whitelist
# keeps some additional GL entry points alive even with --gc-sections.
COMMON = r"""
#include <assert.h>
#include <GLES3/gl32.h>

enum { INPUTS = 3, LIMIT = 1024 };
typedef struct {
    GLuint name[INPUTS];
    unsigned size[INPUTS], first[INPUTS];
} draw_inputs;

static uint8_t value(unsigned draw, unsigned input, unsigned offset)
{
    return (uint8_t)(29 * draw + 47 * input + offset + offset / 256);
}
"""

DRIVER = r"""
static GLuint writing, elements;
static unsigned draws, sizes[INPUTS + 1];
static uint8_t bytes[INPUTS + 1][LIMIT];

void record(unsigned kind, unsigned a, unsigned b) { abort(); }

void glBindBuffer(GLenum target, GLuint buffer)
{
    if (target == GL_COPY_WRITE_BUFFER) writing = buffer;
    else if (target == GL_ELEMENT_ARRAY_BUFFER) elements = buffer;
    else abort();
}

void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    assert(target == GL_COPY_WRITE_BUFFER && usage == GL_STREAM_DRAW);
    assert(writing && writing <= INPUTS && size > 0 && size < LIMIT);
    sizes[writing] = size;
    memcpy(bytes[writing], data, size);
}

unsigned completed(void) { return draws; }

void check_draw(void *arg)
{
    const draw_inputs *d = arg;
    assert(elements == d->name[2]);
    for (unsigned i = 0; i < INPUTS; ++i) {
        GLuint id = d->name[i];
        assert(id == i + 1 && sizes[id] == d->size[i]);
        for (unsigned j = 0; j < d->size[i]; ++j)
            assert(bytes[id][j] == value(draws, i, d->first[i] + j));
    }
    ++draws;
}
"""

PRODUCER = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include "r10_glq.h"

void start_queue(int mode);
unsigned replay(void);
void check_draw(void *arg);
unsigned completed(void);

typedef struct r10_layout r10_layout;
typedef struct {
    struct { uint32_t width; } desc;
    const uint8_t *shadow, *host_copy;
} r10_resource;
static const uint8_t *r10_buffer_shadow(r10_resource *r) { return r->shadow; }
static GLuint gl_buffer_names;
static GLuint gl_name(GLuint *pool) { return ++*pool; }
static int cache;
static int gles_cache_on(void) { return cache; }
static struct { int minor; } caps;

/* RENDERER */

int main(void)
{
    uint8_t data[2 * LIMIT];
    r10_resource r = { .desc.width = sizeof data };
    assert(!tiny_upload(&r, 0, 1, 1));
    r.shadow = data;
    assert(!tiny_upload(&r, 0, 0, 0));
    assert(!tiny_upload(&r, 0, 0, LIMIT));
    assert(!tiny_upload(&r, 0, LIMIT + 2, LIMIT - 1));
    assert(!tiny_upload(&r, 0, UINT32_MAX, 16));
    assert(!gl_buffer_names);

    /* Each batch fits in one queue chunk. Run direct, queued, and checked
     * replay, with both settings of the binding cache. */
    unsigned draws = 0;
    for (unsigned batch = 0; batch < 60; ++batch) {
        unsigned mode = batch % 3;
        cache = batch % 2;
        start_queue(mode);
        gles_shadow_reset();
        for (unsigned d = 0; d < 32; ++d, ++draws) {
            draw_inputs inputs;
            for (unsigned i = 0; i < INPUTS; ++i) {
                unsigned slot = i == 0 ? 0 : i == 1 ? R10_VB_SLOTS - 1 : R10_VB_SLOTS;
                unsigned n = 1 + (draws * 31 + 29 * i) % (LIMIT - 1);
                unsigned first = d == 0 ? sizeof data - n : (draws + 123 * i) % LIMIT;
                for (unsigned j = 0; j < n; ++j) data[first + j] = value(draws, i, first + j);
                r.shadow = draws % 2 ? data : NULL;
                r.host_copy = r.shadow ? NULL : data;
                GLuint id = tiny_upload(&r, slot, first, n);
                assert(id == i + 1);
                if (slot < R10_VB_SLOTS) {
                    gles_bind_vertex_buffer(slot, id, 0, 24);
                    assert(shadow_vb[slot].valid && shadow_vb[slot].buf == id);
                    assert(!shadow_vb[slot].offset && shadow_vb[slot].stride == 24);
                } else {
                    if (draws % 5 == 1) gles_bind_element_buffer(99);
                    gles_bind_element_buffer(id);
                }
                inputs.name[i] = id;
                inputs.size[i] = n;
                inputs.first[i] = first;
                /* The caller can overwrite its bytes immediately. */
                memset(data, 0, sizeof data);
            }
            glq_run_async(check_draw, &inputs, sizeof inputs);
        }
        unsigned commands = replay();
        assert((commands != 0) == (mode != 0) && completed() == draws);
        for (unsigned i = 1; i <= INPUTS; ++i) gles_invalidate_buffer(i);
        assert(!shadow_vb[0].valid && !shadow_vb[R10_VB_SLOTS - 1].valid && !shadow_ib_valid);
    }
    assert(gl_buffer_names == INPUTS);
    printf("%u draws passed: separate stores, copied bytes, binding cache, direct/queued/checked\n", draws);
    return 0;
}
"""


def renderer_code(path):
    source = path.read_text(encoding="utf-8")
    slots = re.search(r"^#define R10_VB_SLOTS \d+", (RENDER / "r10.h").read_text(encoding="utf-8"), re.M)

    def section(start, end):
        i = source.index(start)
        return source[i:source.index(end, i)]

    return "\n".join([
        slots.group(),
        section("#define GLES_TEX_UNITS ", "static void gles_invalidate_program("),
        section("static void gles_bind_vertex_buffer(", "static void gles_bind_ubo("),
        section("static GLuint tiny_upload(", "static void bind_constant_buffers("),
    ])


def queue_code():
    gen = (RENDER / "r10_glq_gen.h").read_text(encoding="utf-8")
    capture = (RENDER / "r10_glq_capture.h").read_text(encoding="utf-8")
    provided = {"glActiveTexture", "glBindTexture", "glBindSampler", "glBindBuffer"}
    stubs = ["#include <stdlib.h>"]
    for name in sorted(set(re.findall(r"glq_rp_(gl\w+)", capture)) - provided):
        args = re.search(r"void glq_" + name + r"(\([^;]+\));", gen).group(1)
        stubs.append(f"void {name}{args} {{ abort(); }}")
    return COMMON + "\n".join(stubs) + "\n" + QUEUE + DRIVER


def main():
    source = Path(sys.argv[1]) if len(sys.argv) > 1 else RENDER / "r10_gles.c"
    ndk = Path(os.environ.get("ANDROID_NDK_HOME", Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018"))
    clang = next(ndk.glob("toolchains/llvm/prebuilt/*/bin/clang" + (".exe" if os.name == "nt" else "")))
    with tempfile.TemporaryDirectory(prefix="cryo-glq-tiny-") as temp:
        queue, producer, out = [Path(temp) / p for p in ("queue.c", "producer.c", "tiny")]
        queue.write_text(queue_code(), encoding="utf-8")
        producer.write_text(COMMON + PRODUCER.replace("/* RENDERER */", renderer_code(source)), encoding="utf-8")
        flags = ["-O2", "-fno-strict-aliasing", "-ffunction-sections", "-fdata-sections", "-I" + str(RENDER),
                 "-I" + str(ROOT / "android/host"), queue, producer]
        subprocess.run([clang, "--target=armv7a-linux-androideabi26", "-fsyntax-only", *flags], check=True)
        subprocess.run([clang, "--target=aarch64-linux-android26", "-static", "-Wl,--gc-sections", *flags, "-o", out], check=True)
        subprocess.run([sys.executable, "-B", ROOT / "tests/arm64_user.py", out], check=True)


if __name__ == "__main__":
    main()
