#include <assert.h>
#include <stdio.h>
#include "cryo_loadw_site.h"
int cryo_ls_sites_enabled;
__thread uint32_t cryo_ls_guest_return;
__thread uint32_t cryo_ls_guest_sp;
static unsigned evaluations, calls;
static uint32_t esp = 0x10000, eax;
static void nested(void);
#define RECOMP_ICALL(target) do { \
    uint32_t value = (target); ++calls; \
    assert(value == 7); esp -= 4; eax = 42; esp += 4; \
} while (0)
static unsigned argument(void) { ++evaluations; return 7; }
static void nested(void)
{
    assert(cryo_ls_guest_return == 0x004F350Cu);
    assert(cryo_ls_guest_sp == esp - 4u);
    CRYO_LW_CALL(RECOMP_ICALL(argument()), 0x004F3514u);
    assert(cryo_ls_guest_return == 0x004F350Cu);
    assert(cryo_ls_guest_sp == esp - 4u);
}
int main(void)
{
    cryo_ls_guest_return = 99;
    cryo_ls_guest_sp = 77;
    CRYO_LW_CALL(RECOMP_ICALL(argument()), 0x004F350Cu);
    assert(cryo_ls_guest_return == 99 && eax == 42 && esp == 0x10000);
    assert(cryo_ls_guest_sp == 77);
    cryo_ls_sites_enabled = 1;
    CRYO_LW_CALL(nested(), 0x004F350Cu);
    assert(cryo_ls_guest_return == 99 && eax == 42 && esp == 0x10000);
    assert(cryo_ls_guest_sp == 77);
    assert(evaluations == 2 && calls == 2);
    puts("PASS loadW callsite context: disabled, nested restoration, one target evaluation, result/stack preservation");
    return 0;
}
