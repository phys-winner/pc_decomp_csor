#ifndef CRYO_STREAM_TRACE_H
#define CRYO_STREAM_TRACE_H
#include <stdint.h>

enum cryo_stream_trace_kind {
    CST_THREAD_START = 1, CST_SLEEP_BEGIN, CST_SLEEP_END, CST_WAIT_BEGIN, CST_WAIT_END,
    CST_CS_BEGIN, CST_CS_END, CST_MACHINE_WAIT, CST_READ_BEGIN, CST_READ_END,
    CST_SET_EVENT, CST_STREAM_POS, CST_STREAM_FILL, CST_PCM_START, CST_READ_MEMORY, CST_STREAM_LIST
};

int cryo_stream_trace_on(void);
void cryo_stream_trace_event(uint32_t kind, uint32_t tid, uint32_t a, uint32_t b, uint32_t c);
void cryo_stream_trace_pcm_start(uint32_t tid);
void cryo_stream_trace_sleep_stream(uint32_t tid, uint32_t ms, uint32_t system);
int cryo_stream_trace_is_fmod_cs(uint32_t cs);
void cryo_stream_trace_set_system(uint32_t system);
void cryo_stream_trace_dump(void);
void cryo_stream_trace_maybe_dump(void);

#endif
