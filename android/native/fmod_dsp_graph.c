/* FMOD Ex 0A0384CF. Walk the DSP inputs in postorder. The mixer visits this
 * graph on every block. Keep the parent and its current link in the same
 * guest stack slots as the recursive routine, without a host call and a
 * register handoff per edge. A null link payload ends the list. Sharing a
 * node between branches is legal and must still visit it twice. */
#include "native_rt.h"

extern void sub_0A0384CF__lifted(void);

void sub_0A0384CF(void)
{
    if (!cryo_native_on(0x0A0384CFu)) { sub_0A0384CF__lifted(); return; }
    const uint32_t entry = g_esp - 12;  /* below saved ebx, esi, edi */
    uint32_t sp = entry, node = g_ecx, link = MEM32(node + 0x28);
    for (;;) {
        RECOMP_BACKEDGE();
        if (link != node + 0x28) {
            uint32_t input = MEM32(link + 8);
            if (input) {
                sp -= 16;
                MEM32(sp) = node;
                MEM32(sp + 4) = link;
                node = MEM32(input + 0xE0);
                link = MEM32(node + 0x28);
                continue;
            }
        }
        uint32_t pending = MEM32(node + 0x100);
        uint32_t flags = MEM32(node + 0xFC) & ~1u;
        MEM32(node + 0xFC) = flags;
        if (MEM8(pending)) {
            flags |= 8;
            MEM32(node + 0xFC) = flags;
            MEM8(pending) = 0;
        }
        if (sp == entry) {
            g_eax = 0;
            g_ecx = flags;
            g_esp = entry + 16;
            g_flag_k = FK_TEST;
            g_flag_a = g_flag_b = g_flag_cf = 0;
            return;
        }
        node = MEM32(sp);
        link = MEM32(MEM32(sp + 4));
        sp += 16;
    }
}
