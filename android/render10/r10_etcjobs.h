/* Conversion of BC1-3 textures to ETC2 beside the game (GPUs that cannot sample them: Mali, PowerVR). Decoding and encoding took 7 of 20 s of a level
 * load on a Pixel 10, all of it on the game thread, which only waited for four encoder threads. Now the game thread copies the blocks and goes on. The
 * encoder threads take stripes of 64 lines from the oldest texture; the upload is a command in the GL queue at the same place as before, it waits until
 * its texture is ready and helps. So the order of the GL commands and every byte of the textures are the same as before.
 * CRYO_GLES_ETC_ASYNC=1 turns it on; default 0 since 2026-12-24: on the Pixel 10 it made 577-702 ms of gaps in the sound while a level loads. 0: the game thread waits for every texture as before. Included by r10_gles.c. */
#ifndef R10_ETCJOBS_H
#define R10_ETCJOBS_H
#include <sys/resource.h>
enum { EJ_STRIPE = 16, EJ_WORKERS = 4 };          /* rows of blocks; threads */
#define EJ_BUDGET ((size_t)128 << 20)             /* above this the game thread converts as well */
extern void void_guest_offload_begin(void) __attribute__((weak));   /* threads.c: this thread leaves the game thread's core */
typedef struct etc_job {
    struct etc_job *next;
    uint8_t *bc, *out;
    unsigned w, h, rows, taken, finished;         /* rows of blocks */
    int kind, fmt;                                /* BC number, R10_ETC2_* */
    size_t cost;
} etc_job;
static struct {
    pthread_mutex_t lock;
    pthread_cond_t work, done;
    etc_job *first, *last;                        /* with rows that nobody has taken */
    size_t pending;
    uint64_t cpu_ns;
} ej = { .lock = PTHREAD_MUTEX_INITIALIZER, .work = PTHREAD_COND_INITIALIZER, .done = PTHREAD_COND_INITIALIZER };
static pthread_once_t ej_once = PTHREAD_ONCE_INIT;
static __thread uint8_t *ej_rgba;
static __thread size_t ej_rgba_size;

/* ej.lock held, ej.first set: converts one stripe of the oldest texture; the lock is open meanwhile. */
static void ej_stripe_locked(void)
{
    etc_job *j = ej.first;
    const unsigned at = j->taken, n = j->rows - at < EJ_STRIPE ? j->rows - at : EJ_STRIPE;
    j->taken += n;
    if (j->taken == j->rows) { ej.first = j->next; if (!ej.first) ej.last = NULL; }
    pthread_mutex_unlock(&ej.lock);
    const uint64_t start = r10_now_ns();
    const unsigned block = j->kind == 1 ? 8 : 16, line = (j->w + 3) / 4, h = at + n == j->rows ? j->h - at * 4 : n * 4;
    const size_t need = (size_t)j->w * EJ_STRIPE * 4 * 4;
    if (ej_rgba_size < need) { free(ej_rgba); ej_rgba = malloc(need); ej_rgba_size = ej_rgba ? need : 0; }
    if (ej_rgba) {
        r10_bc_decode(j->kind, 0, j->bc + (size_t)at * line * block, j->w, h, line * block, ej_rgba, j->w * 4);
        r10_etc2_encode(ej_rgba, (int)j->w, (int)h, (int)j->w * 4, j->fmt, j->out + (size_t)at * line * (j->fmt == R10_ETC2_RGBA8_EAC ? 16 : 8));
    }
    const uint64_t spent = r10_now_ns() - start;
    pthread_mutex_lock(&ej.lock);
    ej.cpu_ns += spent;
    j->finished += n;
    if (j->finished == j->rows) pthread_cond_broadcast(&ej.done);
}

static void *ej_worker(void *unused)
{
    (void)unused;
    pthread_setname_np(pthread_self(), "tex-convert");
    if (void_guest_offload_begin) void_guest_offload_begin();
    setpriority(PRIO_PROCESS, 0, 5);      /* 0 = this thread: behind the game, GL and audio threads */
    pthread_mutex_lock(&ej.lock);
    for (;;) {
        while (!ej.first) pthread_cond_wait(&ej.work, &ej.lock);
        ej_stripe_locked();
    }
    return NULL;
}

static void ej_start(void)
{
    for (int i = 0; i < EJ_WORKERS; ++i) {
        pthread_t t;
        if (pthread_create(&t, NULL, ej_worker, NULL)) break;
        pthread_detach(t);
    }
}

/* Waits for one texture. As long as nobody has taken its last stripe this thread converts too. */
static void ej_wait(etc_job *j)
{
    pthread_mutex_lock(&ej.lock);
    while (j->finished < j->rows) {
        if (j->taken < j->rows) ej_stripe_locked();
        else pthread_cond_wait(&ej.done, &ej.lock);
    }
    pthread_mutex_unlock(&ej.lock);
}

static void ej_free(etc_job *j)
{
    pthread_mutex_lock(&ej.lock);
    ej.pending -= j->cost;
    pthread_mutex_unlock(&ej.lock);
    free(j->bc); free(j->out); free(j);
}

typedef struct { etc_job *job; GLenum target, internal; GLint mip, x, y, layer; GLsizei w, h, bytes; int flat; } ej_upload;
static void ej_upload_run(void *p)         /* GL thread */
{
    const ej_upload *u = p;
    ej_wait(u->job);
    if (u->flat) glCompressedTexSubImage2D(u->target, u->mip, u->x, u->y, u->w, u->h, u->internal, u->bytes, u->job->out);
    else glCompressedTexSubImage3D(u->target, u->mip, u->x, u->y, u->layer, u->w, u->h, 1, u->internal, u->bytes, u->job->out);
    ej_free(u->job);
}

static int ej_async(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_GLES_ETC_ASYNC"); on = e && *e && strcmp(e, "0") != 0; }
    return on;
}

/* Blocks `data` of a BC texture (kind 1-3) as ETC2 into the bound texture: `u` holds everything but the job. 0: no memory. */
static int ej_submit(ej_upload *u, int kind, int fmt, const void *data, unsigned pitch)
{
    pthread_once(&ej_once, ej_start);
    const unsigned rows = ((unsigned)u->h + 3) / 4, row = (((unsigned)u->w + 3) / 4) * (kind == 1 ? 8 : 16);
    etc_job *j = calloc(1, sizeof *j);
    if (j) { j->bc = malloc((size_t)row * rows); j->out = malloc((size_t)u->bytes); }
    if (!j || !j->bc || !j->out) { if (j) { free(j->bc); free(j->out); free(j); } return 0; }
    for (unsigned y = 0; y < rows; ++y) memcpy(j->bc + (size_t)y * row, (const uint8_t *)data + (size_t)y * pitch, row);
    j->w = (unsigned)u->w; j->h = (unsigned)u->h; j->rows = rows; j->kind = kind; j->fmt = fmt;
    j->cost = (size_t)row * rows + (size_t)u->bytes;
    pthread_mutex_lock(&ej.lock);
    if (ej.last) ej.last->next = j; else ej.first = j;
    ej.last = j;
    ej.pending += j->cost;
    if (rows > EJ_STRIPE) pthread_cond_broadcast(&ej.work); else pthread_cond_signal(&ej.work);
    const int full = ej.pending > EJ_BUDGET && ej.first;
    pthread_mutex_unlock(&ej.lock);
    if (full || !ej_async()) {
        /* Up to 0.3 s: the audio producer may have the guest machine meanwhile, or the loading music stops. */
        unsigned batch = glq_batch_pause();   /* not with the GL queue locked, as in ring_next_segment */
        void_machine_lend_begin();
        pthread_mutex_lock(&ej.lock);
        while (ej.pending > EJ_BUDGET && ej.first) ej_stripe_locked();
        pthread_mutex_unlock(&ej.lock);
        if (!ej_async()) ej_wait(j);
        void_machine_lend_end();
        glq_batch_resume(batch);
    }
    u->job = j;
    glq_run_async(ej_upload_run, u, (uint32_t)sizeof *u);
    return 1;
}
#endif
