/* msvcrt.dll for modules built /MD (D3DX9, D3DX10, PhysX, FMOD).
 *
 * The game images do not carry a lifted msvcr80, so these imports would trap
 * on the first CRT call. cdecl shims pop only the return address. _CIxxx and
 * the double-returning helpers use the guest x87 stack. Data exports
 * (_adjust_fdiv, _iob, __pioinfo, __badioinfo) are guest objects, not code;
 * pe.c asks void_msvcrt_data for them.
 */
#define _GNU_SOURCE
#include "host.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wctype.h>

#define CRT "msvcrt.dll"

static double arg_double(int i)
{
    uint64_t bits = (uint64_t)ARG(i) | ((uint64_t)ARG(i + 1) << 32);
    double v;
    memcpy(&v, &bits, 8);
    return v;
}

static void store_double(uint32_t va, double v)
{
    uint64_t bits;
    memcpy(&bits, &v, 8);
    MEM32(va) = (uint32_t)bits;
    MEM32(va + 4) = (uint32_t)(bits >> 32);
}

/* Host objects are built with RECOMP_X87_WINDOW, same as the lifted code. */
#define FP_POP() fp_pop()
#define FP_PUSH(v) fp_push(v)

static int span_ok(uint32_t va, uint32_t size, int write)
{
    if (!size) return 1;
    if ((uint64_t)va + size > 0x100000000ull) return 0;
    return write ? void_vm_writable(va, size) : void_vm_readable(va, size);
}

/* --------------------------------------------------------------- data */
static uint32_t data_blob(uint32_t *slot, uint32_t size)
{
    if (!*slot) *slot = void_galloc(size ? size : 4);
    return *slot;
}

/* MSVC FILE is 32 bytes: ptr, cnt, base, flag, file, charbuf, bufsiz, tmpfname. */
#define CRT_FILE_SIZE 32u
#define CRT_IOB_COUNT 32u

uint32_t void_msvcrt_data(const char *export_name)
{
    static uint32_t adjust, iob, pioinfo, badio;
    if (!strcmp(export_name, "_adjust_fdiv")) return data_blob(&adjust, 4);
    if (!strcmp(export_name, "_iob")) {
        uint32_t base = data_blob(&iob, CRT_FILE_SIZE * CRT_IOB_COUNT);
        if (base && MEM32(base + 16) == 0 && MEM32(base + CRT_FILE_SIZE + 16) == 0) {
            MEM32(base + 16) = 0;
            MEM32(base + CRT_FILE_SIZE + 16) = 1;
            MEM32(base + 2 * CRT_FILE_SIZE + 16) = 2;
        }
        return base;
    }
    if (!strcmp(export_name, "__pioinfo")) return data_blob(&pioinfo, 64 * 4);
    if (!strcmp(export_name, "__badioinfo")) return data_blob(&badio, 64);
    return 0;
}

/* ------------------------------------------------------------ memory */
CDECL_EXPORT(CRT, memcpy)
{
    uint32_t d = ARG(0), n = ARG(2);
    if (n && span_ok(d, n, 1) && span_ok(ARG(1), n, 0)) memcpy(GPTR(d), GPTR(ARG(1)), n);
    return d;
}
CDECL_EXPORT(CRT, memmove)
{
    uint32_t d = ARG(0), n = ARG(2);
    if (n && span_ok(d, n, 1) && span_ok(ARG(1), n, 0)) memmove(GPTR(d), GPTR(ARG(1)), n);
    return d;
}
CDECL_EXPORT(CRT, memset)
{
    uint32_t d = ARG(0), n = ARG(2);
    if (n && span_ok(d, n, 1)) memset(GPTR(d), (int)ARG(1), n);
    return d;
}
CDECL_EXPORT(CRT, memcmp)
{
    uint32_t n = ARG(2);
    if (!n) return 0;
    if (!span_ok(ARG(0), n, 0) || !span_ok(ARG(1), n, 0)) return 0;
    return (uint32_t)memcmp(GPTR(ARG(0)), GPTR(ARG(1)), n);
}
CDECL_EXPORT(CRT, memchr)
{
    uint32_t n = ARG(2);
    if (!n || !span_ok(ARG(0), n, 0)) return 0;
    void *p = memchr(GPTR(ARG(0)), (int)ARG(1), n);
    return p ? ARG(0) + (uint32_t)((uint8_t *)p - (uint8_t *)GPTR(ARG(0))) : 0;
}
CDECL_EXPORT(CRT, malloc) { return void_galloc(ARG(0) ? ARG(0) : 1); }
CDECL_EXPORT(CRT, calloc)
{
    uint64_t n = (uint64_t)ARG(0) * (uint64_t)ARG(1);
    if (!n || n > 0x7FF00000ull) return 0;
    return void_galloc((uint32_t)n);
}
CDECL_EXPORT(CRT, free) { void_gfree(ARG(0)); return 0; }
CDECL_EXPORT(CRT, realloc)
{
    if (!ARG(0)) return void_galloc(ARG(1) ? ARG(1) : 1);
    if (!ARG(1)) { void_gfree(ARG(0)); return 0; }
    return void_heap_realloc(void_process_heap(), ARG(0), ARG(1), 0, 0);
}
CDECL_EXPORT_AS(CRT, op_new, "??2@YAPAXI@Z") { return void_galloc(ARG(0) ? ARG(0) : 1); }
CDECL_EXPORT_AS(CRT, op_delete, "??3@YAXPAX@Z") { void_gfree(ARG(0)); return 0; }

/* ------------------------------------------------------------ strings */
static uint32_t gstrlen(uint32_t va)
{
    uint32_t n = 0;
    if (!va) return 0;
    while (n < 0x1000000u && void_vm_readable(va + n, 1) && MEM8(va + n)) ++n;
    return n;
}

CDECL_EXPORT(CRT, strlen) { return gstrlen(ARG(0)); }
CDECL_EXPORT(CRT, strcpy)
{
    uint32_t d = ARG(0), s = ARG(1), n = gstrlen(s);
    if (span_ok(d, n + 1, 1)) memcpy(GPTR(d), GPTR(s), n + 1);
    return d;
}
CDECL_EXPORT(CRT, strncpy)
{
    uint32_t d = ARG(0), s = ARG(1), n = ARG(2), have = gstrlen(s);
    if (!n || !span_ok(d, n, 1)) return d;
    uint32_t copy = have < n ? have : n;
    if (copy && span_ok(s, copy, 0)) memcpy(GPTR(d), GPTR(s), copy);
    if (copy < n) memset(GPTR(d + copy), 0, n - copy);
    return d;
}
CDECL_EXPORT(CRT, strcat)
{
    uint32_t d = ARG(0), s = ARG(1), at = gstrlen(d), n = gstrlen(s);
    if (span_ok(d + at, n + 1, 1) && span_ok(s, n + 1, 0)) memcpy(GPTR(d + at), GPTR(s), n + 1);
    return d;
}
CDECL_EXPORT(CRT, strcmp)
{
    uint32_t a = ARG(0), b = ARG(1);
    for (;;) {
        if (!void_vm_readable(a, 1) || !void_vm_readable(b, 1)) return 0;
        unsigned char ca = MEM8(a++), cb = MEM8(b++);
        if (ca != cb || !ca) return (uint32_t)(int32_t)ca - cb;
    }
}
CDECL_EXPORT(CRT, strncmp)
{
    uint32_t n = ARG(2), a = ARG(0), b = ARG(1);
    for (uint32_t i = 0; i < n; ++i) {
        if (!void_vm_readable(a + i, 1) || !void_vm_readable(b + i, 1)) return 0;
        unsigned char ca = MEM8(a + i), cb = MEM8(b + i);
        if (ca != cb || !ca) return (uint32_t)(int32_t)ca - cb;
    }
    return 0;
}
CDECL_EXPORT(CRT, _stricmp) { return (uint32_t)strcasecmp((const char *)GPTR(ARG(0)), (const char *)GPTR(ARG(1))); }
CDECL_EXPORT(CRT, _strnicmp) { return (uint32_t)strncasecmp((const char *)GPTR(ARG(0)), (const char *)GPTR(ARG(1)), ARG(2)); }
CDECL_EXPORT(CRT, strchr)
{
    uint32_t s = ARG(0);
    int c = (int)(ARG(1) & 0xFF);
    uint32_t n = gstrlen(s);
    if (!span_ok(s, n + 1, 0)) return 0;
    const char *p = strchr((const char *)GPTR(s), c);
    return p ? s + (uint32_t)(p - (const char *)GPTR(s)) : 0;
}
CDECL_EXPORT(CRT, strrchr)
{
    uint32_t s = ARG(0), n = gstrlen(s);
    if (!span_ok(s, n + 1, 0)) return 0;
    const char *p = strrchr((const char *)GPTR(s), (int)(ARG(1) & 0xFF));
    return p ? s + (uint32_t)(p - (const char *)GPTR(s)) : 0;
}
CDECL_EXPORT(CRT, _strdup)
{
    uint32_t n = gstrlen(ARG(0));
    uint32_t d = void_galloc(n + 1);
    if (d && span_ok(ARG(0), n + 1, 0)) memcpy(GPTR(d), GPTR(ARG(0)), n + 1);
    return d;
}
CDECL_EXPORT(CRT, atoi) { return (uint32_t)atoi((const char *)GPTR(ARG(0))); }
CDECL_EXPORT(CRT, atol) { return (uint32_t)atol((const char *)GPTR(ARG(0))); }

CDECL_EXPORT(CRT, isalnum) { return (uint32_t)isalnum((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, isalpha) { return (uint32_t)isalpha((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, isdigit) { return (uint32_t)isdigit((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, isspace) { return (uint32_t)isspace((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, isxdigit) { return (uint32_t)isxdigit((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, tolower) { return (uint32_t)tolower((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, toupper) { return (uint32_t)toupper((int)(ARG(0) & 0xFF)); }
CDECL_EXPORT(CRT, isleadbyte) { return 0; }
CDECL_EXPORT(CRT, iswspace) { return (uint32_t)iswspace((wint_t)ARG(0)); }
CDECL_EXPORT(CRT, iswalpha) { return (uint32_t)iswalpha((wint_t)ARG(0)); }
CDECL_EXPORT(CRT, iswdigit) { return (uint32_t)iswdigit((wint_t)ARG(0)); }
CDECL_EXPORT(CRT, iswpunct) { return (uint32_t)iswpunct((wint_t)ARG(0)); }

static uint32_t wstrlen(uint32_t va)
{
    uint32_t n = 0;
    while (n < 0x100000u && void_vm_readable(va + n * 2, 2) && MEM16(va + n * 2)) ++n;
    return n;
}

CDECL_EXPORT(CRT, wcstoul)
{
    uint32_t s = ARG(0), endp = ARG(1);
    int base = (int)ARG(2);
    uint32_t n = wstrlen(s);
    char tmp[128];
    uint32_t copy = n < sizeof tmp - 1 ? n : (uint32_t)sizeof tmp - 1;
    for (uint32_t i = 0; i < copy; ++i) tmp[i] = (char)MEM16(s + i * 2);
    tmp[copy] = 0;
    char *end = NULL;
    unsigned long v = strtoul(tmp, &end, base);
    if (endp) MEM32(endp) = s + (uint32_t)(end - tmp) * 2;
    return (uint32_t)v;
}
CDECL_EXPORT(CRT, wcstombs)
{
    uint32_t dst = ARG(0), src = ARG(1), n = ARG(2), out = 0;
    while (out < n && void_vm_readable(src, 2)) {
        uint16_t c = MEM16(src);
        src += 2;
        if (!c) { if (out < n) MEM8(dst + out) = 0; return out; }
        if (dst) MEM8(dst + out) = c < 0x80 ? (uint8_t)c : '?';
        ++out;
    }
    return out;
}
CDECL_EXPORT(CRT, wctomb)
{
    uint32_t dst = ARG(0);
    uint16_t c = (uint16_t)ARG(1);
    if (!dst) return 0;
    MEM8(dst) = c < 0x80 ? (uint8_t)c : '?';
    return 1;
}

/* ------------------------------------------------------- x87 math */
#define FP1(name, expr) RAW_EXPORT(CRT, name) { double x = FP_POP(); FP_PUSH(expr); g_esp += 4u; }
#define FP2(name, expr) RAW_EXPORT(CRT, name) { double b = FP_POP(); double a = FP_POP(); FP_PUSH(expr); g_esp += 4u; }
FP1(_CIsqrt, sqrt(x))
FP1(_CIsin, sin(x))
FP1(_CIcos, cos(x))
FP1(_CItan, tan(x))
FP1(_CIexp, exp(x))
FP1(_CIlog, log(x))
FP1(_CIasin, asin(x))
FP1(_CIacos, acos(x))
FP1(_CIatan, atan(x))
FP1(_CIsinh, sinh(x))
FP1(_CIcosh, cosh(x))
FP1(_CItanh, tanh(x))
FP2(_CIpow, pow(a, b))
FP2(_CIatan2, atan2(a, b))
FP2(_CIfmod, a == 0.0 && isfinite(b) && b != 0.0 ? 0.0 : fmod(a, b))

#define CD1(name, expr) RAW_EXPORT(CRT, name) { double x = arg_double(0); FP_PUSH(expr); g_esp += 4u; }
#define CD2(name, expr) RAW_EXPORT(CRT, name) { double a = arg_double(0); double b = arg_double(2); FP_PUSH(expr); g_esp += 4u; }
CD1(floor, floor(x))
CD1(ceil, ceil(x))
CD1(sqrt, sqrt(x))
CD1(sin, sin(x))
CD1(cos, cos(x))
CD1(tan, tan(x))
CD1(log, log(x))
CD1(log10, log10(x))
CD1(exp, exp(x))
CD1(fabs, fabs(x))
CD1(acos, acos(x))
CD1(atan, atan(x))
CD2(pow, pow(a, b))
CD2(atan2, atan2(a, b))
RAW_EXPORT(CRT, ldexp) { FP_PUSH(ldexp(arg_double(0), (int)ARG(2))); g_esp += 4u; }
RAW_EXPORT(CRT, frexp)
{
    int expv = 0;
    double r = frexp(arg_double(0), &expv);
    if (r == 0.0) r = 0.0; /* MSVCRT canonicalizes zero to positive zero. */
    if (ARG(2)) MEM32(ARG(2)) = (uint32_t)expv;
    FP_PUSH(r);
    g_esp += 4u;
}
RAW_EXPORT(CRT, modf)
{
    double ip = 0;
    double r = modf(arg_double(0), &ip);
    if (ARG(2) && span_ok(ARG(2), 8, 1)) store_double(ARG(2), ip);
    FP_PUSH(r);
    g_esp += 4u;
}
RAW_EXPORT(CRT, atof) { FP_PUSH(atof((const char *)GPTR(ARG(0)))); g_esp += 4u; }
RAW_EXPORT(CRT, strtod)
{
    char *end = NULL;
    const char *s = (const char *)GPTR(ARG(0));
    double v = strtod(s, &end);
    if (ARG(1)) MEM32(ARG(1)) = ARG(0) + (uint32_t)(end - s);
    FP_PUSH(v);
    g_esp += 4u;
}
/* MSVC __ftol returns a signed 64-bit integer in EDX:EAX, even when a
 * caller only uses EAX. FMOD uses both halves for its 32.32 sample step;
 * truncating that to int32 made EAX indefinite and left a sound pointer in
 * EDX, advancing hundreds of millions of samples per output frame. */
RAW_EXPORT(CRT, _ftol)
{
    int64_t shadow = g_st_i64[0];
    double x = FP_POP();
    uint64_t value = (uint64_t)fp_st0_to_i64(x, shadow, 0x0C00u);
    g_eax = (uint32_t)value;
    g_edx = (uint32_t)(value >> 32);
    g_esp += 4u;
}

CDECL_EXPORT(CRT, _finite) { return (uint32_t)(isfinite(arg_double(0)) ? 1 : 0); }
CDECL_EXPORT(CRT, _isnan) { return (uint32_t)(isnan(arg_double(0)) ? 1 : 0); }
CDECL_EXPORT(CRT, _fpclass)
{
    /* Inspect the incoming bits: arithmetic can quiet a signaling NaN. */
    uint64_t bits = (uint64_t)ARG(0) | ((uint64_t)ARG(1) << 32);
    uint64_t fraction = bits & 0x000FFFFFFFFFFFFFull;
    unsigned exponent = (unsigned)(bits >> 52) & 0x7FFu;
    int negative = (int)(bits >> 63);
    if (exponent == 0x7FFu) {
        if (fraction) return (fraction & 0x0008000000000000ull) ? 0x0002 : 0x0001;
        return negative ? 0x0004 : 0x0200;
    }
    if (!exponent) {
        if (fraction) return negative ? 0x0010 : 0x0080;
        return negative ? 0x0020 : 0x0040;
    }
    return negative ? 0x0008 : 0x0100;
}
CDECL_EXPORT(CRT, abs) { uint32_t v = ARG(0); return (v & 0x80000000u) ? 0u - v : v; }

/* MS float.h uses an abstract bit layout, not the x87 CW/MXCSR layout.
 * Read the guest registers each time: fldcw/ldmxcsr and thread switching can
 * change them independently of this API. Keep the host FPU in nearest mode. */
static uint32_t crt_fp_exceptions(uint32_t raw)
{
    return ((raw & 1u) ? 0x10u : 0) | ((raw & 2u) ? 0x80000u : 0) |
           ((raw & 4u) ? 8u : 0) | ((raw & 8u) ? 4u : 0) |
           ((raw & 16u) ? 2u : 0) | ((raw & 32u) ? 1u : 0);
}

static uint32_t crt_fp_raw_exceptions(uint32_t flags)
{
    return ((flags & 0x10u) ? 1u : 0) | ((flags & 0x80000u) ? 2u : 0) |
           ((flags & 8u) ? 4u : 0) | ((flags & 4u) ? 8u : 0) |
           ((flags & 2u) ? 16u : 0) | ((flags & 1u) ? 32u : 0);
}

static uint32_t crt_x87_control(uint16_t cw)
{
    uint32_t pc = (cw & 0x300u) == 0 ? 0x20000u :
                  (cw & 0x300u) == 0x200u ? 0x10000u : 0;
    return crt_fp_exceptions(cw) | ((cw >> 2) & 0x300u) | pc |
           ((cw & 0x1000u) ? 0x40000u : 0);
}

static uint32_t crt_sse_control(uint32_t csr)
{
    uint32_t dn = (csr & 0x8040u) == 0x8040u ? 0x1000000u :
                  (csr & 0x8000u) ? 0x2000000u : (csr & 0x40u) ? 0x3000000u : 0;
    return crt_fp_exceptions(csr >> 7) | ((csr >> 5) & 0x300u) | dn;
}

CDECL_EXPORT(CRT, _controlfp)
{
    uint32_t value = ARG(0), mask = ARG(1) & ~0x80000u; /* _EM_DENORMAL unchanged */
    uint32_t x87 = (crt_x87_control(g_fpu_cw) & ~mask) | (value & mask);
    uint32_t sse = (crt_sse_control(g_mxcsr) & ~mask) | (value & mask);
    uint16_t pc = (x87 & 0x30000u) == 0x20000u ? 0 :
                  (x87 & 0x30000u) == 0x10000u ? 0x200u : 0x300u;
    uint16_t cw = (g_fpu_cw & ~0x1F3Fu) | crt_fp_raw_exceptions(x87) |
                  ((x87 & 0x300u) << 2) | pc | ((x87 & 0x40000u) ? 0x1000u : 0);
    if (mask) { g_fpu_cw = cw; fp_cw_masks(cw); }
    uint32_t dn = sse & 0x3000000u;
    uint32_t dn_bits = dn == 0x1000000u ? 0x8040u : dn == 0x2000000u ? 0x8000u :
                       dn == 0x3000000u ? 0x40u : 0;
    if (mask) g_mxcsr = (g_mxcsr & ~0xFFC0u) | (crt_fp_raw_exceptions(sse) << 7) |
                       ((sse & 0x300u) << 5) | dn_bits;
    x87 = crt_x87_control(g_fpu_cw);
    sse = crt_sse_control(g_mxcsr);
    return x87 | sse | (((x87 ^ sse) & 0x8031Fu) ? 0x80000000u : 0);
}
CDECL_EXPORT(CRT, _clearfp)
{
    uint32_t status = void_fpu_cmp >= 0x10000 && void_fpu_cmp <= 0x1FFFF ?
                      (uint16_t)((void_fpu_cmp & ~0x200u) | ((unsigned)g_fpu_c1<<9)) : 0;
    uint32_t flags = crt_fp_exceptions(status | (g_mxcsr & 0x3Fu));
    if (status) void_fpu_cmp &= ~0x80FF; /* FNCLEX: keep condition codes and TOP */
    g_mxcsr &= ~0x3Fu;
    return flags;
}

/* ------------------------------------------------------------ locale */
static uint32_t locale_c;
CDECL_EXPORT(CRT, setlocale)
{
    if (!locale_c) locale_c = void_gstrdup("C");
    return locale_c;
}
CDECL_EXPORT(CRT, _errno)
{
    static uint32_t slot;
    if (!slot) slot = void_galloc(4);
    return slot;
}
CDECL_EXPORT(CRT, getenv) { (void)ARG(0); return 0; }

static uint32_t rand_state = 1;
CDECL_EXPORT(CRT, srand) { rand_state = ARG(0); return 0; }
CDECL_EXPORT(CRT, rand)
{
    rand_state = rand_state * 214013u + 2531011u;
    return (rand_state >> 16) & 0x7FFFu;
}

/* ------------------------------------------------------------ qsort */
CDECL_EXPORT(CRT, qsort)
{
    uint32_t base = ARG(0), num = ARG(1), size = ARG(2), cmp = ARG(3);
    if (num < 2 || !size || size > 0x100000u) return 0;
    uint8_t *saved = (uint8_t *)malloc(size);
    if (!saved) return 0;
    for (uint32_t gap = num / 2; gap > 0; gap /= 2) {
        for (uint32_t i = gap; i < num; ++i) {
            memcpy(saved, GPTR(base + i * size), size);
            uint32_t j = i;
            while (j >= gap) {
                uint32_t args[2] = { base + (j - gap) * size, 0 };
                uint32_t temp = void_galloc(size);
                memcpy(GPTR(temp), saved, size);
                args[1] = temp;
                int32_t order = (int32_t)void_call_guest(cmp, 2, args, 0);
                void_gfree(temp);
                if (order <= 0) break;
                memmove(GPTR(base + j * size), GPTR(base + (j - gap) * size), size);
                j -= gap;
            }
            memcpy(GPTR(base + j * size), saved, size);
        }
    }
    free(saved);
    return 0;
}

/* ------------------------------------------------------- printf family */
static int format_guest(char *out, size_t cap, const char *fmt, uint32_t va)
{
    size_t n = 0;
    while (*fmt) {
        if (*fmt != '%') {
            if (n + 1 < cap) out[n] = *fmt;
            ++n;
            ++fmt;
            continue;
        }
        const char *start = fmt++;
        char spec[48];
        size_t sl = 0;
        spec[sl++] = '%';
        while (*fmt && strchr("-+ #0", *fmt)) { if (sl < sizeof spec - 1) spec[sl++] = *fmt; ++fmt; }
        while (*fmt && (isdigit((unsigned char)*fmt) || *fmt == '*')) { if (sl < sizeof spec - 1) spec[sl++] = *fmt; ++fmt; }
        if (*fmt == '.') {
            if (sl < sizeof spec - 1) spec[sl++] = *fmt;
            ++fmt;
            while (*fmt && (isdigit((unsigned char)*fmt) || *fmt == '*')) { if (sl < sizeof spec - 1) spec[sl++] = *fmt; ++fmt; }
        }
        int wide = 0, i64 = 0;
        while (*fmt && strchr("hlLwIz", *fmt)) {
            if (fmt[0] == 'I' && fmt[1] == '6' && fmt[2] == '4') { i64 = 1; fmt += 3; continue; }
            if (fmt[0] == 'I' && (fmt[1] == '3' || fmt[1] == 'x')) { fmt += 2; continue; }
            if (*fmt == 'l' && fmt[1] == 'l') { i64 = 1; fmt += 2; continue; }
            if (*fmt == 'w') wide = 1;
            ++fmt;
        }
        char conv = *fmt ? *fmt++ : 0;
        char piece[512];
        piece[0] = 0;
        if (conv == '%') { if (n + 1 < cap) out[n] = '%'; ++n; continue; }
        if (!conv) break;
        spec[sl++] = (conv == 'S') ? 's' : (conv == 'C') ? 'c' : conv;
        spec[sl] = 0;
        switch (conv) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'c': {
            if (i64) {
                uint64_t v = (uint64_t)MEM32(va) | ((uint64_t)MEM32(va + 4) << 32);
                va += 8;
                char q[56];
                size_t b = sl - 1;
                memcpy(q, spec, b);
                q[b++] = 'l'; q[b++] = 'l'; q[b++] = conv; q[b] = 0;
                snprintf(piece, sizeof piece, q, (unsigned long long)v);
            } else {
                uint32_t v = MEM32(va);
                va += 4;
                snprintf(piece, sizeof piece, spec, v);
            }
            break;
        }
        case 'p': {
            uint32_t v = MEM32(va);
            va += 4;
            snprintf(piece, sizeof piece, "%08X", v);
            break;
        }
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': {
            uint64_t bits = (uint64_t)MEM32(va) | ((uint64_t)MEM32(va + 4) << 32);
            va += 8;
            double d;
            memcpy(&d, &bits, 8);
            snprintf(piece, sizeof piece, spec, d);
            break;
        }
        case 's': case 'S': {
            uint32_t p = MEM32(va);
            va += 4;
            if (!p) strcpy(piece, "(null)");
            else if (conv == 'S' || wide) {
                char *u = void_wstr_utf8(p);
                snprintf(piece, sizeof piece, "%s", u ? u : "");
                free(u);
            } else snprintf(piece, sizeof piece, "%s", (const char *)GPTR(p));
            break;
        }
        default:
            memcpy(piece, start, (size_t)(fmt - start));
            piece[fmt - start] = 0;
        }
        for (const char *q = piece; *q; ++q) { if (n + 1 < cap) out[n] = *q; ++n; }
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return (int)n;
}

static uint32_t format_into(uint32_t buf, uint32_t count, const char *fmt, uint32_t va)
{
    char tmp[4096];
    int n = format_guest(tmp, sizeof tmp, fmt, va);
    if (n < 0) return (uint32_t)-1;
    uint32_t copy = (uint32_t)n;
    if (count != 0xFFFFFFFFu && copy >= count) copy = count ? count - 1 : 0;
    if (copy && span_ok(buf, copy + 1, 1)) {
        memcpy(GPTR(buf), tmp, copy);
        MEM8(buf + copy) = 0;
    }
    return (uint32_t)n;
}

CDECL_EXPORT(CRT, sprintf)
{
    return format_into(ARG(0), 0xFFFFFFFFu, (const char *)GPTR(ARG(1)), g_esp + 12);
}
CDECL_EXPORT(CRT, _snprintf)
{
    return format_into(ARG(0), ARG(1), (const char *)GPTR(ARG(2)), g_esp + 16);
}
CDECL_EXPORT(CRT, _vsnprintf)
{
    return format_into(ARG(0), ARG(1), (const char *)GPTR(ARG(2)), ARG(3));
}
CDECL_EXPORT(CRT, printf)
{
    char tmp[1024];
    int n = format_guest(tmp, sizeof tmp, (const char *)GPTR(ARG(0)), g_esp + 8);
    void_log("[msvcrt] %s", tmp);
    return (uint32_t)n;
}
CDECL_EXPORT(CRT, sscanf)
{
    const char *s = (const char *)GPTR(ARG(0));
    const char *fmt = (const char *)GPTR(ARG(1));
    uint32_t va = g_esp + 12;
    int assigned = 0;
    while (*fmt) {
        if (isspace((unsigned char)*fmt)) { while (isspace((unsigned char)*s)) ++s; ++fmt; continue; }
        if (*fmt != '%') { if (*s != *fmt) break; ++s; ++fmt; continue; }
        ++fmt;
        int width = 0;
        while (isdigit((unsigned char)*fmt)) { width = width * 10 + (*fmt - '0'); ++fmt; }
        char conv = *fmt ? *fmt++ : 0;
        if (conv == '%') { if (*s != '%') break; ++s; continue; }
        while (isspace((unsigned char)*s)) ++s;
        uint32_t dest = MEM32(va);
        va += 4;
        if (conv == 'n') { MEM32(dest) = (uint32_t)(s - (const char *)GPTR(ARG(0))); continue; }
        char token[256];
        int k = 0;
        int limit = width ? width : 200;
        if (conv == 's') {
            while (*s && !isspace((unsigned char)*s) && k < limit && k < (int)sizeof token - 1) token[k++] = *s++;
            token[k] = 0;
            if (!k) break;
            uint32_t n = (uint32_t)strlen(token);
            if (span_ok(dest, n + 1, 1)) memcpy(GPTR(dest), token, n + 1);
            ++assigned;
            continue;
        }
        if (conv == 'c') {
            if (!*s) break;
            MEM8(dest) = (uint8_t)*s++;
            ++assigned;
            continue;
        }
        if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'x' || conv == 'f' || conv == 'g' || conv == 'e') {
            if (*s == '+' || *s == '-') token[k++] = *s++;
            int hex = conv == 'x' || conv == 'i';
            while (*s && k < limit && k < (int)sizeof token - 1 &&
                   (isxdigit((unsigned char)*s) || *s == '.' || *s == 'x' || *s == 'X' || (hex && isalpha((unsigned char)*s))))
                token[k++] = *s++;
            token[k] = 0;
            if (!k) break;
            if (conv == 'f' || conv == 'g' || conv == 'e') {
                double v = strtod(token, NULL);
                if (span_ok(dest, 8, 1)) store_double(dest, v);
            } else {
                MEM32(dest) = (uint32_t)strtoul(token, NULL, conv == 'x' ? 16 : 10);
            }
            ++assigned;
            continue;
        }
        break;
    }
    return (uint32_t)assigned;
}

/* --------------------------------------------------------- files (best effort) */
CDECL_EXPORT(CRT, fopen)
{
    void_log("[msvcrt] fopen %s", ARG(0) ? (const char *)GPTR(ARG(0)) : "(null)");
    return 0;
}
CDECL_EXPORT(CRT, fclose) { return ARG(0) ? 0 : (uint32_t)-1; }
CDECL_EXPORT(CRT, fwrite) { return 0; }
CDECL_EXPORT(CRT, fread) { return 0; }
CDECL_EXPORT(CRT, fseek) { return (uint32_t)-1; }
CDECL_EXPORT(CRT, fflush) { return 0; }
CDECL_EXPORT(CRT, _fileno) { return (uint32_t)-1; }
CDECL_EXPORT(CRT, _isatty) { return 0; }
CDECL_EXPORT(CRT, _write) { return (uint32_t)-1; }
CDECL_EXPORT(CRT, _lseeki64) { g_edx = 0xFFFFFFFFu; return 0xFFFFFFFFu; }
CDECL_EXPORT(CRT, _stat) { return (uint32_t)-1; }
CDECL_EXPORT(CRT, _mkdir) { void_log("[msvcrt] _mkdir %s", (const char *)GPTR(ARG(0))); return (uint32_t)-1; }
CDECL_EXPORT(CRT, _findfirst) { return (uint32_t)-1; }
CDECL_EXPORT(CRT, _findnext) { return (uint32_t)-1; }
CDECL_EXPORT(CRT, _fullpath)
{
    uint32_t out = ARG(0), src = ARG(1), n = ARG(2);
    uint32_t len = gstrlen(src);
    if (!out) {
        uint32_t d = void_galloc(len + 1);
        if (d) memcpy(GPTR(d), GPTR(src), len + 1);
        return d;
    }
    if (n && len + 1 <= n && span_ok(out, n, 1)) {
        memcpy(GPTR(out), GPTR(src), len + 1);
        return out;
    }
    return 0;
}
CDECL_EXPORT(CRT, _tempnam)
{
    char text[64];
    snprintf(text, sizeof text, "cryo-%u.tmp", rand_state++);
    return void_gstrdup(text);
}
CDECL_EXPORT(CRT, _itoa)
{
    uint32_t buf = ARG(1);
    int base = (int)ARG(2);
    if (base != 10 && base != 16) base = 10;
    snprintf((char *)GPTR(buf), 32, base == 16 ? "%x" : "%d", (int)ARG(0));
    return buf;
}
CDECL_EXPORT(CRT, _ultoa)
{
    uint32_t buf = ARG(1);
    int base = (int)ARG(2);
    snprintf((char *)GPTR(buf), 32, base == 16 ? "%x" : base == 8 ? "%o" : "%u", ARG(0));
    return buf;
}
CDECL_EXPORT(CRT, _strtime)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf((char *)GPTR(ARG(0)), 9, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    return ARG(0);
}
CDECL_EXPORT(CRT, _strdate)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf((char *)GPTR(ARG(0)), 9, "%02d/%02d/%02d", tm.tm_mon + 1, tm.tm_mday, tm.tm_year % 100);
    return ARG(0);
}

/* --------------------------------------------------------- CRT startup/EH */
CDECL_EXPORT(CRT, _initterm)
{
    for (uint32_t p = ARG(0); p < ARG(1); p += 4) {
        uint32_t fn = MEM32(p);
        if (fn) void_call_guest(fn, 0, NULL, 0);
    }
    return 0;
}
CDECL_EXPORT(CRT, _initterm_e)
{
    for (uint32_t p = ARG(0); p < ARG(1); p += 4) {
        uint32_t fn = MEM32(p);
        if (!fn) continue;
        uint32_t rc = void_call_guest(fn, 0, NULL, 0);
        if (rc) return rc;
    }
    return 0;
}
CDECL_EXPORT(CRT, _lock) { return 0; }
CDECL_EXPORT(CRT, _unlock) { return 0; }
CDECL_EXPORT(CRT, _onexit) { return ARG(0); }
CDECL_EXPORT(CRT, __dllonexit) { return ARG(0); }
CDECL_EXPORT(CRT, _XcptFilter) { return 0; }
CDECL_EXPORT(CRT, _amsg_exit)
{
    void_log("[msvcrt] _amsg_exit(%u) from %08X", ARG(0), g_cur_func);
    void_lift_trap(g_cur_func, "CRT fatal error");
    return 0;
}
CDECL_EXPORT(CRT, _purecall) { void_lift_trap(g_cur_func, "pure virtual call"); return 0; }
CDECL_EXPORT(CRT, exit) { void_lift_trap(g_cur_func, "msvcrt exit"); return 0; }
CDECL_EXPORT(CRT, abort) { void_lift_trap(g_cur_func, "msvcrt abort"); return 0; }
RAW_EXPORT(CRT, terminate_fn) { void_lift_trap(g_cur_func, "msvcrt terminate"); }
static const void_shim terminate_alias VOID_SHIM_SECTION = { CRT, "?terminate@@YAXXZ", 0, terminate_fn_entry };
RAW_EXPORT(CRT, type_info_dtor) { g_eax = g_ecx; g_esp += 4u; }
static const void_shim type_info_dtor_alias VOID_SHIM_SECTION = { CRT, "??1type_info@@UAE@XZ", 0, type_info_dtor_entry };
RAW_EXPORT(CRT, __CxxFrameHandler) { void_lift_trap(g_cur_func, "__CxxFrameHandler reached (host EH should drive)"); }
RAW_EXPORT(CRT, _setjmp3) { void_lift_trap(g_cur_func, "msvcrt _setjmp3 is not hooked to a lifted frame"); }
RAW_EXPORT(CRT, longjmp) { void_lift_trap(g_cur_func, "msvcrt longjmp"); }
