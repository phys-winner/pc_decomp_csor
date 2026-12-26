/* 0x404DCC (body 0x5D0E90), thiscall on the game's sound object 0x883BF00, args: event name, 1. Loads one FMOD event: getEvent() in
 * blocking mode, which reads all samples of the event. The game asks for an event when a script plays it for the first time in a level (the
 * whole sound system is rebuilt with every level), so the read stands in the middle of a frame. The large ones hold the sounds for all
 * materials: ent_collision, the sound of every thing that hits another, has 374 samples, 27 MB in 1900 reads. That is the .4 to .6 s of
 * standstill at the first broken object of a level on a Snapdragon 732G; ent_scratch, 13 MB more, comes a few frames later. The hero's
 * first breath (26 MB) and first step (23 MB) are the same kind of stop in the first seconds.
 *
 * cryo_sound_preload() asks for these events behind the loading screen, with the calls that the script commands audio.project, audio.fx
 * and audio.camerafx make. It plays nothing. The events land in the game's own table, where the scripts find them.
 * CRYO_SOUND_PRELOAD: 1 physics, 2 hero, 3 both (default), 0 off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "native_rt.h"

void sub_00404DCC__lifted(void);
void sub_00407112(void);   /* project index by file name, loads it once */
void sub_0040BEFB(void);   /* event index by name, loads it once */
void cryo_pl_event(const char *tag, const char *fmt, ...);

enum { SOUND = 0x0883BF00, SOUND_SYSTEM = 332, SOUND_CURRENT = 24, SOUND_STREAM = 592, SOUND_3D = 593,
       SOUND_EVENTS = 308 };
static int preloading;   /* under the machine lock, like all of the game's state */

static double ms_since(const struct timespec *a)
{
    struct timespec b;
    clock_gettime(CLOCK_MONOTONIC, &b);
    return (double)(b.tv_sec - a->tv_sec) * 1e3 + (double)(b.tv_nsec - a->tv_nsec) / 1e6;
}

void sub_00404DCC(void)
{
    char name[96];
    struct timespec a;
    strncpy(name, (const char *)GPTR(MEM32(g_esp + 4)), sizeof name - 1);
    name[sizeof name - 1] = 0;
    clock_gettime(CLOCK_MONOTONIC, &a);
    sub_00404DCC__lifted();
    double ms = ms_since(&a);
    static double limit = -1;
    if (limit < 0) limit = getenv("CRYO_SOUND_LOG_MS") ? atof(getenv("CRYO_SOUND_LOG_MS")) : 8.0;   /* 0: every event */
    if (!preloading && ms >= limit) cryo_pl_event("pl-ev", "sound first used: %s ms=%.1f", name, ms);
}

/* thiscall, two arguments, the callee takes them off the stack */
static uint32_t sound_call(void (*f)(void), const char *name)
{
    uint32_t sp = g_esp, text = sp - 128;
    memset(GPTR(text), 0, 128);
    strncpy((char *)GPTR(text), name, 127);
    g_esp = text;
    PUSH32(g_esp, 0xFFFFFFFFu);
    PUSH32(g_esp, text);
    PUSH32(g_esp, 0x005C7C5Bu);
    g_ecx = SOUND;
    f();
    g_esp = sp;
    return g_eax;
}

void cryo_sound_preload(void)
{
    static const char *const project[] = { "physics_ui.fev", "hero.fev" };
    static const struct { uint8_t project, space; const char *name; } events[] = {   /* space: 1 = audio.fx, 0 = audio.camerafx */
        { 0, 1, "physics_ui/PHYSICS/physics/ent_collision" },   /* 27.5 MB */
        { 0, 1, "physics_ui/PHYSICS/physics/ent_scratch" },     /* 13.0 */
        { 0, 1, "physics_ui/PHYSICS/hits/bullet_hit" },         /* 3.0 */
        { 0, 0, "physics_ui/PHYSICS/hits/fist_hit" },           /* 1.9 */
        { 0, 0, "physics_ui/PHYSICS/hits/axe_hit" },            /* 1.0 */
        { 1, 0, "hero/PLAYER/breath/player_breath" },           /* 26.0 */
        { 1, 0, "hero/PLAYER/footsteps/footsteps" },            /* 23.4 with parts of the others */
        { 1, 0, "hero/PLAYER/footsteps/cloth_move" },           /* 3.6 */
    };
    const char *env = getenv("CRYO_SOUND_PRELOAD");
    const int sets = env ? atoi(env) : 3;
    char text[128] = "";
    size_t used = 0;
    if (!sets || !MEM32(SOUND + SOUND_SYSTEM)) return;
    uint32_t current = MEM32(SOUND + SOUND_CURRENT), before = MEM32(SOUND + SOUND_EVENTS);
    uint8_t stream = MEM8(SOUND + SOUND_STREAM), space = MEM8(SOUND + SOUND_3D);
    struct timespec all;
    clock_gettime(CLOCK_MONOTONIC, &all);
    preloading = 1;
    int loaded = -1;
    for (unsigned i = 0; i < sizeof events / sizeof *events; ++i) {
        if (!(sets >> events[i].project & 1)) continue;
        if (loaded != events[i].project) {
            if ((int32_t)sound_call(sub_00407112, project[events[i].project]) < 0) continue;
            loaded = events[i].project;
        }
        struct timespec a;
        clock_gettime(CLOCK_MONOTONIC, &a);
        MEM8(SOUND + SOUND_STREAM) = 0;
        MEM8(SOUND + SOUND_3D) = events[i].space;
        uint32_t index = sound_call(sub_0040BEFB, events[i].name);
        int n = snprintf(text + used, sizeof text - used, " %d/%.0f", (int32_t)index, ms_since(&a));
        if (n > 0 && used + (size_t)n < sizeof text) used += (size_t)n;
    }
    preloading = 0;
    MEM8(SOUND + SOUND_STREAM) = stream;
    MEM8(SOUND + SOUND_3D) = space;
    MEM32(SOUND + SOUND_CURRENT) = current;
    cryo_pl_event("pl-ev", "sound preload: events %u -> %u ms=%.0f, index/ms:%s", before, MEM32(SOUND + SOUND_EVENTS), ms_since(&all), text);
}
