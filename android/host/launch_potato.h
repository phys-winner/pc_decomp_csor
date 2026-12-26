/* Shared by files/config in the same TU in the PC harness; per-TU snapshots
 * are identical in production, where launch options never change in gameplay. */
#ifndef CRYO_LAUNCH_POTATO_H
#define CRYO_LAUNCH_POTATO_H
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
static pthread_once_t potato_once = PTHREAD_ONCE_INIT;
static int potato_enabled;
static void potato_init_once(void) {
    const char *v = getenv("CRYO_POTATO");
    potato_enabled = v && !strcmp(v, "1");
}
static int launch_potato_on(void) {
    pthread_once(&potato_once, potato_init_once);
    return potato_enabled;
}
#endif
