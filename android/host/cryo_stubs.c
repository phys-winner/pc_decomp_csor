/* Symbols the borrowed renderer still links, with Cryostasis behaviour. */
#include "host.h"

int r10_upscaler_mode(void) { return 0; }

uint32_t bioshock_game_explorer_create(void) { return 0; }
uint32_t bioshock_mmdevice_enumerator_create(void) { return 0; }

/* BioShock seams left in the borrowed renderer. Cryostasis never calls them. */
void sub_10AF7D40(void) {}
void void_bioshock_note_scene(uint32_t scene) { (void)scene; }
uint32_t void_bioshock_find_function(uint32_t object, const char *name)
{
    (void)object;
    (void)name;
    return 0;
}
