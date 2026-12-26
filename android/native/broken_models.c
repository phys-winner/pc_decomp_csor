/* 0x40B5B4 (body 0x4B86E0), no arguments: the end of each pass of the level load, uploads every loaded model.
 * The game reads the "broken" model of an entity (icicles, glass, planks) only when something breaks: the search for the nearest
 * unbroken entity (0x40389B) asks the loader for the broken model of EVERY entity of the level before it compares a distance. The first
 * break of a level therefore read all of them from the disk in the middle of the game: .7 s of standstill at the first hatch (owner's R5).
 * Here the same search runs once behind the loading screen with radius 0. It finds nothing and breaks nothing, and leaves the models loaded. */
#include <time.h>
#include "native_rt.h"

void sub_0040B5B4__lifted(void);
void sub_0040389B(void);
void cryo_pl_event(const char *tag, const char *fmt, ...);
int cryo_save_load_skips_upload(void);  /* save_load_once.c */
void cryo_sound_preload(void);          /* sound_preload.c */

void sub_0040B5B4(void)
{
    if (cryo_save_load_skips_upload()) {   /* the saved game that follows loads and uploads everything itself */
        g_eax = 0;
        g_esp += 4;
        return;
    }
    /* 0x6BA120: 0 = first pass, only counts the work for the bar; 0xB90070: entities; 0x6BA47C: loaded models */
    if (cryo_native_on(0x0040B5B4u) && MEM8(0x6BA120) != 0 && (int32_t)MEM32(0xB90070) > 0) {
        uint32_t sp = g_esp, before = MEM32(0x6BA47C);
        int32_t found;
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        PUSH32(g_esp, 0);              /* radius */
        PUSH32(g_esp, 0x006D69E0u);    /* any place */
        PUSH32(g_esp, 0x00536B1Fu);    /* return address of the original call */
        sub_0040389B();
        found = (int32_t)g_eax;
        g_esp = sp;                    /* cdecl */
        clock_gettime(CLOCK_MONOTONIC, &b);
        cryo_pl_event("pl-ev", "broken models: entities=%u models %u -> %u found=%d ms=%.0f", MEM32(0xB90070), before, MEM32(0x6BA47C), found,
                      (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6);
        cryo_sound_preload();
    }
    sub_0040B5B4__lifted();
}
