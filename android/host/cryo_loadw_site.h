/* Diagnostic build-copy annotations. Guest return-marker stack words and
 * lifted register/flag protocols are unchanged. Only the original ICALL is
 * executed. This header is never injected unless CRYO_LOADW_CALLSITES=1 at
 * build time; CRYO_LOADSTAT_SITES=1 activates it at process launch. */
#ifndef CRYO_LOADW_SITE_H
#define CRYO_LOADW_SITE_H
#include <stdint.h>
extern int cryo_ls_sites_enabled;
extern __thread uint32_t cryo_ls_guest_return;
extern __thread uint32_t cryo_ls_guest_sp;
#define CRYO_LW_CALL(CALL, RET) do { \
    int _lw_on = cryo_ls_sites_enabled; \
    uint32_t _lw_previous = 0, _lw_previous_sp = 0; \
    if (_lw_on) { _lw_previous = cryo_ls_guest_return; _lw_previous_sp = cryo_ls_guest_sp; \
        cryo_ls_guest_return = (RET); cryo_ls_guest_sp = esp - 4u; } \
    CALL; \
    if (_lw_on) { cryo_ls_guest_return = _lw_previous; cryo_ls_guest_sp = _lw_previous_sp; } \
} while (0)
#endif
