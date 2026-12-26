/* 0x55AF40 (own symbol) thiscall (): the behaviour of every model, once per frame. The lifted body runs unchanged; before it, the parts of the
 * records that each turn of its loop begins with are asked for. Phone profiles b42 of ten locations: .25 to .77 % of the main thread, and a good
 * third of that behind the first loads of a record. Models: 0x1F8C bytes each, array 0x8782C24, count 0x8782C2C. */
#include "native_rt.h"

void sub_0055AF40__lifted(void);

void sub_0055AF40(void)
{
    static const uint16_t parts[] = {0xC6C, 0x17C, 0x1E5C, 0x1DCC, 0, 0x54, 0xD4, 0x1A34, 0xC80};
    if (cryo_native_on(0x0055AF40u)) {
        uint32_t models = MEM32(0x8782C24), count = MEM32(0x8782C2C);
        if ((int32_t)count > 0) {
            if (count > 48) count = 48;
            for (uint32_t i = 0; i < count; ++i)
                for (uint32_t k = 0; k < sizeof parts / sizeof *parts; ++k) __builtin_prefetch(GPTR(models + 0x1F8C * i + parts[k]), 1);
        }
    }
    sub_0055AF40__lifted();
}
