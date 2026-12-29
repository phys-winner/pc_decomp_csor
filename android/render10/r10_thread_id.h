#ifndef R10_THREAD_ID_H
#define R10_THREAD_ID_H

/* The ARMv7 compiler lowers __builtin_thread_pointer to __aeabi_read_tp,
 * which Android's dynamic linker does not provide. Compare the opaque
 * pthread identifiers consistently on the producer and consumer instead. */
#ifdef __arm__
#include <pthread.h>
#define glq_tp() ((void *)(uintptr_t)pthread_self())
#else
#define glq_tp() __builtin_thread_pointer()
#endif

#endif
