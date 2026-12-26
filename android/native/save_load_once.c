/* sub_0040B5B4 (body 0x004B86E0), sub_00404566 (0x004F4250), sub_00408AB2 (0x00490420): a saved game builds the
 * level's render resources once.
 *
 * LoadSavedGame, QuickLoad and AutoLoad of another level run "map <level>" with themselves as postconnectcommand. The map command
 * ends with the upload of all sector, item and character resources (0x4B86E0), a preload pass and a first picture of
 * the scene (0x4F52D0). In the same frame, before anything is shown, the post-connect command runs LoadGame
 * (0x4EF320), and that starts by releasing exactly those resources (0x4B1EA0) and builds all of them again from the
 * restored state. So the first set is never seen. While the map command runs for a saved game these three calls do
 * nothing; the scripts and the think step of 0x4F52D0 still run. LoadGame marks itself in 0x1BB215C.
 *
 * sub_0040B5B4 itself is wrapped in broken_models.c, which asks here first.
 *
 * Should the scene be drawn without LoadGame having come (the save could not be read), the skipped upload is made up
 * for first. CRYO_SAVE_LOAD_ONCE=0 restores the original order. */
#include "library_ports.h"
#include <string.h>
#include <strings.h>

extern void sub_0040B5B4(void), sub_00404566__lifted(void), sub_00408AB2__lifted(void);
void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

enum {
    SLO_IN_LOADGAME = 0x01BB215C,   /* dword: LoadGame runs */
    SLO_REAL_PASS = 0x006BA120,     /* byte: 0 while the map loader only counts its steps */
    SLO_COMMAND_FOLLOWS = 0x0877C777,/* byte: 1 = the map command has a command to run after it */
    SLO_POSTCONNECT = 0x0877D180,   /* dword: index of the variable postconnectcommand */
    SLO_STRINGS = 0x0880D9A4        /* char[1024][100] */
};

/* The map command draws the scene once at its end (the call at 0x4F38FB; lifted calls carry no return address that tells
 * it from others). LoadGame comes before the next picture. */
enum { SLO_NOTHING, SLO_SKIPPED, SLO_PICTURE_PASSED };
static int slo_state, slo_making_up;

static int slo_enabled(void) {
    static int on = -1;
    if (on < 0) { const char *v = getenv("CRYO_SAVE_LOAD_ONCE"); on = !v || strcmp(v, "0"); }
    return on;
}

static int slo_save_follows(void) {
    uint32_t index = MEM32(SLO_POSTCONNECT);
    if (MEM32(SLO_IN_LOADGAME) || !MEM8(SLO_COMMAND_FOLLOWS) || index >= 1024u) return 0;
    static const char *const loads[] = {"call loadsavedgame", "call quickload", "call autoload"};   /* Data/Scripts/game/loadsave.s */
    const char *command = (const char *)ADDR(SLO_STRINGS + 100u * index);
    for (unsigned i = 0; i < sizeof loads / sizeof *loads; ++i) if (!strncasecmp(command, loads[i], strlen(loads[i]))) return 1;
    return 0;
}

/* Asked by the wrapper of sub_0040B5B4 (broken_models.c). LoadGame asks too and ends the state. */
int cryo_save_load_skips_upload(void) {
    if (!MEM8(SLO_REAL_PASS)) return 0;
    slo_state = !slo_making_up && slo_enabled() && slo_save_follows() ? SLO_SKIPPED : SLO_NOTHING;
    if (slo_state) void_log("[load] render resources of the map are left to the saved game that follows");
    return slo_state != SLO_NOTHING;
}

/* The preload pass belongs to the skipped upload. */
void sub_00404566(void) {
    if (slo_state) { g_esp += 4; return; }
    sub_00404566__lifted();
}

void sub_00408AB2(void) {
    if (slo_state == SLO_SKIPPED) { slo_state = SLO_PICTURE_PASSED; g_esp += 4; return; }
    if (slo_state == SLO_PICTURE_PASSED) {
        void_log("[load] no saved game came after the map: render resources are made now");
        slo_making_up = 1;
        g_esp -= 4;
        MEM32(g_esp) = RECOMP_RETADDR;
        sub_0040B5B4();
        slo_making_up = 0;
    }
    sub_00408AB2__lifted();
}
