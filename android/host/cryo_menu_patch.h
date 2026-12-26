#ifndef CRYO_MENU_PATCH_H
#define CRYO_MENU_PATCH_H

#include <stddef.h>

/* Patches supported game scripts in memory. Returns 1 when the path is handled,
 * 0 for unrelated paths and -1 when a required anchor is absent/ambiguous. */
int cryo_menu_patch_target(const char *relative);
int cryo_menu_patch(const char *relative, char **text, size_t *size);

#endif
