/* Native replacements for the natD hot-game set.
 *
 * No symbol is overridden. Each candidate is a large x87 body whose on-CPU
 * samples sit in guest-call traffic or in an x87 window walk that cannot be
 * split into a bit-exact helper.
 *
 * The translation unit stays in the tree so the diff harness can clang -c it
 * the same way as hot_game.c. Nothing here is referenced.
 */
#include "native_rt.h"

typedef int cryo_hot_game2_unused;
