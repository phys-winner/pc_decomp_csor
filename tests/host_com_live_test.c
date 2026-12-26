/* void_page_access against the page tables, and the inline COM lookup against its slow path,
 * over random VirtualAlloc / Protect / Free sequences. */
#include "memory.c"
#include "com.h"
#include <assert.h>
uint32_t g_cur_func;
void void_set_last_error(uint32_t error) { (void)error; }
void void_log(const char *fmt, ...) { (void)fmt; }
_Noreturn void void_fatal(const char *fmt, ...) { (void)fmt; abort(); }
void void_lift_trap(uint32_t f, const char *why) { (void)f; (void)why; abort(); }
static unsigned rs = 0x51f15e;
static unsigned rnd(unsigned n) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs % n; }
/* The body range_access had before void_page_access. */
static int old_access(uint32_t address, uint32_t size, int write)
{
    if (!size) return 1;
    uint64_t end = (uint64_t)address + size;
    if (end > guest_user_top) return 0;
    for (uint32_t p = address >> 12; p <= (uint32_t)((end - 1) >> 12); ++p) {
        if (page_state[p] != ST_COMMIT) return 0;
        int prot = host_prot(page_protect[p]);
        if (!(prot & PROT_READ) || (write && !(prot & PROT_WRITE))) return 0;
    }
    return 1;
}
#define BLOCKS 24u
int main(void)
{
    static const uint32_t prots[] = {PAGE_NOACCESS_, PAGE_READONLY_, PAGE_READWRITE_, PAGE_EXECUTE_READ_,
        PAGE_EXECUTE_READWRITE_, PAGE_READWRITE_ | PAGE_GUARD_};
    static void_com_object objects[BLOCKS * 2];
    uint32_t base[BLOCKS] = {0};
    unsigned long live = 0, slow = 0, dead = 0, yes = 0, no = 0;
    assert(void_guest_reserve());
    for (unsigned step = 0; step < 60000; ++step) {
        unsigned b = rnd(BLOCKS);
        uint32_t page = base[b] + (rnd(16) << 12), size = (1u + rnd(4)) << 12;
        switch (rnd(6)) {
        case 0: case 1:
            if (!base[b]) base[b] = void_vm_alloc(0, 0x10000, MEM_RESERVE_ | (rnd(3) ? MEM_COMMIT_ : 0), prots[rnd(6)]);
            break;
        case 2: if (base[b]) void_vm_alloc(page, size, MEM_COMMIT_, prots[rnd(6)]); break;
        case 3: if (base[b]) { uint32_t was; void_vm_protect(page, size, prots[rnd(6)], &was); } break;
        case 4: if (base[b]) void_vm_free(page, size, MEM_DECOMMIT_); break;
        case 5: if (base[b] && !rnd(4)) { assert(void_vm_free(base[b], 0, MEM_RELEASE_)); base[b] = 0; } break;
        }
        for (unsigned k = 0; k < 8; ++k) {
            uint32_t at = k == 0 ? rnd(UINT32_MAX) : k == 1 ? guest_user_top - rnd(16) : base[b] + rnd(0x11000);
            uint32_t n = rnd(2) ? rnd(16) : rnd(0x3000);
            for (int w = 0; w < 2; ++w) {
                int want = old_access(at, n, w);
                assert(range_access(at, n, w) == want);
                want ? ++yes : ++no;
            }
        }
        /* Objects at random offsets, including headers that straddle two pages; some are
         * released, some name a wrong or out-of-range index. */
        unsigned i = 1 + rnd(BLOCKS * 2 - 1);
        uint32_t guest = base[b] ? base[b] + rnd(0xFFF8) : rnd(2) ? 0 : rnd(0x10000);
        if (rnd(4) == 0) guest = (guest & ~0xFFFu) + 0xFF4u + rnd(12);
        if (void_vm_writable(guest, 8)) {
            MEM32(guest + 4) = rnd(8) ? i : rnd(2) ? 0 : VOID_COM_MAX_OBJECTS + rnd(3) - 1;
            objects[i].guest = rnd(6) ? guest : guest + 8;
            void_com_objects[i] = rnd(6) ? &objects[i] : NULL;
        }
        void *want = void_com_try_slow(guest), *got = void_com_live(guest);
        assert(!got || got == want);
        assert(got || !want || (guest & 0xFFFu) > 0xFF8u); /* only a straddling header needs the slow path */
        assert(void_com_try(guest) == want);
        if (want) assert(void_com_host(guest) == want);
        got ? ++live : want ? ++slow : ++dead;
    }
    for (uint32_t p = 0; p < PAGES; ++p) {
        int prot = page_state[p] == ST_COMMIT ? host_prot(page_protect[p]) : 0;
        assert(!!(void_page_access[p] & VOID_PAGE_READ) == !!(prot & PROT_READ));
        assert(!!(void_page_access[p] & VOID_PAGE_WRITE) == !!(prot & PROT_WRITE));
    }
    assert(live > 1000 && slow > 10 && dead > 1000 && yes > 1000 && no > 1000);
    printf("PASS com live: %lu inline, %lu straddling, %lu rejected; access %lu yes / %lu no\n", live, slow, dead, yes, no);
    return 0;
}
