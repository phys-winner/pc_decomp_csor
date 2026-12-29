/* Symbols the input and config objects call that belong to the rest of the host.
 * The test links the real cryo_config.c and input.c; these are only the
 * neighbors those files already expect. */
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include "../android/host/input.c"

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

static uint64_t now = UINT64_C(1000000000);
uint64_t void_monotonic_ns(void) { return now; }
void cryo_test_advance_ms(unsigned ms) { now += ms * UINT64_C(1000000); }

/* The script detector publishes the mode. It has its own fixture. */
void cryo_test_mode(int mode)
{
    pthread_mutex_lock(&input_lock);
    cryo_publish_mode_locked(mode);
    pthread_mutex_unlock(&input_lock);
}

float cryo_port_option(enum cryo_port_option option) { return 100.f; }
int void_cryo_aspect_fix_enabled(void) { return 0; }
void void_cryo_input_dimensions(int *w, int *h) { *w = 1280; *h = 720; }
void void_cryo_canvas_dimensions(int *w, int *h) { *w = 1280; *h = 720; }
const char *void_data_dir(void) { return "."; }
uint8_t *void_files_read_game(const char *path, size_t *size) { abort(); }
int void_vm_readable(uint32_t address, uint32_t size) { return 0; }
int void_vm_writable(uint32_t address, uint32_t size) { return 0; }
int cryo_ls_enabled;
void cryo_ls_input(int a,int b,int c,int d) {}
void cryo_ls_observe(int a,int b,int c,int d) {}
void cryo_ls_present(int a,int b,int c,int d) {}
int cryo_menu_patch_target(const char *relative) { abort(); }
int cryo_menu_patch(const char *relative, char **text, size_t *size) { abort(); }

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
