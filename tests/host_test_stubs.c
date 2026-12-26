/* Symbols the input and config objects call that belong to the rest of the host.
 * The test links the real cryo_config.c and input.c; these are only the
 * neighbors those files already expect. */
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

static char last_log[512];

int cryo_test_log_has(const char *text)
{
    return text && strstr(last_log, text) != NULL;
}

void void_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_log, sizeof last_log, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", last_log);
}

uint64_t void_monotonic_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint32_t void_tick_ms(void)
{
    return (uint32_t)(void_monotonic_ns() / 1000000ull);
}

void void_post_message(uint32_t hwnd, uint32_t msg, uint32_t wparam, uint32_t lparam)
{
    (void)hwnd;
    (void)msg;
    (void)wparam;
    (void)lparam;
}

uint32_t void_window_main(void)
{
    return 0;
}
