/* Per-handle positional read-ahead. Caller owns the mutex and lifetime.
 * No speculative error is exposed: fall back to the original requested read.
 * Epoch is captured BEFORE pread, so concurrent mutation cannot bless stale data.
 */
#ifndef CRYO_READ_AHEAD_H
#define CRYO_READ_AHEAD_H
#define CRYO_AHEAD_BYTES (128u * 1024u)
typedef struct {
    unsigned char *data;
    uint64_t start, epoch, next;
    size_t length;
    unsigned sequential;
} cryo_read_ahead;
static int cryo_ahead_hit(const cryo_read_ahead *c, uint64_t at, size_t n, uint64_t epoch)
{
    return c->data && c->epoch == epoch && at >= c->start &&
        at - c->start <= c->length && n <= c->length - (size_t)(at - c->start);
}
static ssize_t cryo_ahead_read(cryo_read_ahead *c, int fd, void *out, size_t n,
    uint64_t at, uint64_t bias, uint64_t limit, uint64_t epoch, int allow_fill)
{
    if (!n || n >= 16384) return 0;
    if (cryo_ahead_hit(c, at, n, epoch)) {
        memcpy(out, c->data + (size_t)(at - c->start), n);
        c->next = at + n;
        return (ssize_t)n;
    }
    c->sequential = at == c->next ? c->sequential + (c->sequential < 2) : 1;
    c->next = at + n;
    if (!allow_fill || c->sequential < 2 || at >= limit) return 0;
    if (!c->data) c->data = malloc(CRYO_AHEAD_BYTES);
    if (!c->data) return 0;
    size_t want = limit - at < CRYO_AHEAD_BYTES ? (size_t)(limit - at) : CRYO_AHEAD_BYTES;
    ssize_t got;
    do { got = pread(fd, c->data, want, (off_t)(bias + at)); } while (got < 0 && errno == EINTR);
    c->length = 0;
    if (got < 0) return 0;
    c->start = at; c->epoch = epoch; c->length = (size_t)got;
    size_t take = (size_t)got < n ? (size_t)got : n;
    memcpy(out, c->data, take);
    return (ssize_t)take;
}
#endif
