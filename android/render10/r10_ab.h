/* Values of a switch compared inside one running scene (measurements only): CRYO_GLES_AB=<switch>:<a>:<b>[:<frames>[:<rounds>]][,<the next one>...]
 * switch: FRAGOPTS, GPU_OPTS, LIGHTOPTS, LIGHTDIRECT, HALFOPTS, LIGHTHALF, LAZYCOPY, LAYERS or DROP (r10_drop.h). A round is a b b a, each part <frames> frames (default 60), so a slow drift (heat) hits both
 * alike. The first AB_SKIP frames after a change do not count: frames of the old value are still on their way. After <rounds> rounds (default 5) the next switch
 * of the list follows, the others have their normal value then; after the last one the first comes again. One log line per part; the numbers are times between two
 * Presents, which is the GPU's time as long as the GPU is the limit. Only for bits that are looked at for each draw or frame: programs are built once with the
 * first value they see. */
#ifndef R10_AB_H
#define R10_AB_H
enum { AB_FRAGOPTS = 1, AB_GPU_OPTS, AB_LIGHTOPTS, AB_LIGHTDIRECT, AB_HALFOPTS, AB_LIGHTHALF, AB_LAZYCOPY, AB_LAYERS, AB_DROP, AB_LAST = AB_DROP };
enum { AB_SKIP = 10, AB_TESTS = 12 };
static const char *const ab_names[] = { "", "FRAGOPTS", "GPU_OPTS", "LIGHTOPTS", "LIGHTDIRECT", "HALFOPTS", "LIGHTHALF", "LAZYCOPY", "LAYERS", "DROP" };
typedef struct { int which, value[2], frames, rounds, part; } ab_test;
static struct { ab_test test[AB_TESTS]; int n, at, now, frame, asked; uint64_t last, sum; unsigned count; } ab;

static void ab_init(void)
{
    ab.asked = 1;
    for (const char *e = getenv("CRYO_GLES_AB"); e && *e && ab.n < AB_TESTS;) {
        ab_test t = { 0, { 0, 0 }, 60, 5, 0 };
        char name[24];
        const int got = sscanf(e, "%23[^:]:%d:%d:%d:%d", name, &t.value[0], &t.value[1], &t.frames, &t.rounds);
        for (int i = 1; got >= 3 && i <= AB_LAST; ++i) if (!strcmp(name, ab_names[i])) t.which = i;
        if (t.frames < AB_SKIP + 5) t.frames = 60;
        if (t.rounds < 1) t.rounds = 5;
        R10_LOG("GLES: AB %s %d against %d, %d frames each, %d rounds%s", got ? name : "?", t.value[0], t.value[1], t.frames, t.rounds, t.which ? "" : ": not understood");
        if (t.which) ab.test[ab.n++] = t;
        e = strchr(e, ',');
        if (e) ++e;
    }
}

static int ab_pick(int which, int normal)
{
    if (!ab.asked) ab_init();
    return ab.n && ab.test[ab.at].which == which ? ab.test[ab.at].value[ab.now] : normal;
}

static void ab_frame(void)
{
    if (!ab.n) return;
    ab_test *t = &ab.test[ab.at];
    const uint64_t time = r10_now_ns();
    if (ab.frame > AB_SKIP && ab.last) { ab.sum += time - ab.last; ++ab.count; }
    ab.last = time;
    if (++ab.frame < t->frames) return;
    R10_LOG("GLES: AB %s part %d value %d frames %u avg_ms %.3f", ab_names[t->which], t->part, t->value[ab.now], ab.count, ab.count ? ab.sum / 1e6 / ab.count : 0.0);
    if (++t->part % (4 * t->rounds) == 0) ab.at = (ab.at + 1) % ab.n;
    const int part = ab.test[ab.at].part & 3;
    ab.now = part == 1 || part == 2;
    ab.frame = 0; ab.sum = 0; ab.count = 0;
}
#endif
