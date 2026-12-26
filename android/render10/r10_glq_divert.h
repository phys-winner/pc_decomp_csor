/* Commands that run later than they were given (r10_layers.h). Included by r10_glq.c before glq_replay.
 * Between glq_divert(1) and glq_divert(0) the GL thread keeps the commands in a list; glq_divert_flush(marks) runs the list in its order at that place
 * (marks + 2: and keeps it for another run). The commands in the
 * list see the GL state of the flush, not of their first place, and the commands after glq_divert(0) do not see their state: whoever calls this has to
 * send all state again after every one of the three calls.
 * A command that the producer waits for cannot be kept: then the list runs at once (marks 0) and the rest is not diverted. That is the order as given. */
#ifndef R10_GLQ_DIVERT_H
#define R10_GLQ_DIVERT_H
int glq_divert_marks;       /* GL thread: the argument of the flush that is running, else 0 */
static struct { uint8_t *data; uint32_t used, size, runs, early; int on; } glq_div;
typedef struct { glq_rp rp; void *own; uint32_t step, pad; } glq_div_cmd;

static void glq_div_run(int marks)
{
    const int on = glq_div.on, keep = marks & 2;
    glq_div.on = 0;
    glq_divert_marks = marks & 1 ? marks & ~2 : 0;
    for (uint32_t at = 0; at < glq_div.used;) {
        glq_div_cmd *c = (glq_div_cmd *)(glq_div.data + at);
        if (c->rp) c->rp(c->own ? c->own : (void *)(c + 1));
        if (!keep) free(c->own);
        at += c->step;
    }
    if (!keep) glq_div.used = 0;
    glq_divert_marks = 0;
    glq_div.on = on;
}
static void glq_rp_divert(void *p) { glq_div.on = *(const int *)p; }
static void glq_rp_divert_flush(void *p) { glq_div.on = 0; ++glq_div.runs; glq_div_run(*(const int *)p); }

/* 1: the command was put into the list, which owns ext from then on. n: bytes of the arguments, a multiple of 8, 0 with ext. */
static int glq_div_take(glq_rp rp, uint32_t how, const void *arg, uint32_t n, void *ext)
{
    if (rp == glq_rp_divert || rp == glq_rp_divert_flush) return 0;
    const uint32_t step = (uint32_t)sizeof(glq_div_cmd) + n;
    if (how != H_SYNC && glq_div.used + step > glq_div.size) {
        const uint32_t size = glq_div.size ? glq_div.size * 2 : 256 << 10;
        uint8_t *data = size <= 4u << 20 && step <= 128 << 10 ? realloc(glq_div.data, size) : NULL;
        if (data) { glq_div.data = data; glq_div.size = size; }
    }
    if (how == H_SYNC || glq_div.used + step > glq_div.size) {
        if (glq_div.early++ < 8) R10_LOG("GLQ: a %s command ends a diverted part, %u bytes run at once", how == H_SYNC ? "synchronous" : "large", glq_div.used);
        glq_div_run(0);
        glq_div.on = 0;
        return 0;
    }
    glq_div_cmd *c = (glq_div_cmd *)(glq_div.data + glq_div.used);
    c->rp = rp; c->own = how == H_OWN ? ext : NULL; c->step = step;    /* own: freed after it ran */
    if (n) memcpy(c + 1, arg, n);
    glq_div.used += step;
    return 1;
}
#endif
