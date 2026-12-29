/* File-only fixtures have neither the FMOD threads nor a stream recorder. */
int cryo_stream_trace_on(void) { return 0; }
int void_stream_trace_fmod_thread(void) { return 0; }
uint32_t void_thread_id(void) { return 1; }
void cryo_stream_trace_event(uint32_t kind, uint32_t tid, uint32_t a, uint32_t b, uint32_t c)
{
    (void)kind; (void)tid; (void)a; (void)b; (void)c;
}
