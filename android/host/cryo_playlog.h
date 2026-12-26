/* Playtest session log: <userdata>/logs/playtest-<date>-<time>.log, the newest PL_KEEP sessions, PL_LIMIT bytes
 * each. Producers format into a lock-free queue and never touch storage; one writer thread owns the file.
 * CRYO_PLAYLOG=0 turns it off. Every record: local time, uptime, [pl-*] tag, text, context (map, state,
 * last save, player position). No personal data: no serials, accounts or network names. */
#ifndef CRYO_PLAYLOG_H
#define CRYO_PLAYLOG_H
#include <stdint.h>

typedef struct {
    uint64_t now_ns, cpu_ns, frame;      /* at the frame's end; cpu = presenting thread's CPU clock */
    uint32_t draws, passes, pipelines, uploads_kb, submits, gpu_frames;
    uint64_t draw_ns, present_ns, wait_us, acquire_us, qpresent_us, submit_us, query_us, status_us, gpu_us;
    const char *backend;
} cryo_pl_frame_stats;

/* Before void_log_open: keeps the two previous cryostasis.log files in logs/ and starts the session. */
void cryo_pl_open(const char *userdata) __attribute__((weak));
void cryo_pl_frame(const cryo_pl_frame_stats *) __attribute__((weak));          /* guest thread, each present */
void cryo_pl_event(const char *tag, const char *fmt, ...) __attribute__((weak, format(printf, 2, 3)));
void cryo_pl_tee(const char *line) __attribute__((weak));                       /* every void_log line */
void cryo_pl_crash(const char *what) __attribute__((weak));                     /* fatal paths, signal context */
void cryo_pl_flush(void) __attribute__((weak));                                 /* normal exit */
void cryo_pl_mark(const char *source) __attribute__((weak));
void cryo_pl_battery(int temp_tenths, int level, int plugged) __attribute__((weak));
void cryo_pl_active(int active) __attribute__((weak));                          /* app resumed with a surface */
void cryo_pl_save_read(const char *host_path) __attribute__((weak));
void cryo_pl_save_written(const char *host_path, int fd, uint64_t opened_ns, int write_error) __attribute__((weak));
#endif
