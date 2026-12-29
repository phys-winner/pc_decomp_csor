"""Native parameter binders 4808F0 and 477430 (android/native/effect_vars.c) against the lifted bodies, with the real effect
layer (r10_effect.c, r10_device.c, r10_objects.c) and COM layer (com.c) under both.   usage: [cases] [seeds] [raw]"""
import native_case

HARNESS = r"""
static recomp_func_t effect_test_resolve(recomp_icache_t *site, uint32_t va);
#define EFFECT_TEST_REAL_COM
#define TEST_MEMORY_SIZE 0x10000000u
#define rnd lazy_rnd
#define void_log lazy_log
#define void_lift_trap lazy_trap
#define main lazy_main
#include "effect_lazy_test.c"
#undef rnd
#undef void_log
#undef void_lift_trap
#undef main
#undef CALL
void void_fatal(const char *f, ...) { printf("fatal %s\n", f); abort(); }
uint8_t void_page_access[1u << 20];
/* parts of the renderer and the host that no case reaches */
#define ABSENT(name) __asm__(".globl " #name "\n.set " #name ", effect_test_absent");
__attribute__((used)) void effect_test_absent(void) { printf("a part that the test leaves out was called\n"); abort(); }
ABSENT(cryo_ls_counters) ABSENT(cryo_ls_site_begin) ABSENT(cryo_ls_site_finish) ABSENT(r10_blob_bytes) ABSENT(r10_blob_create) ABSENT(r10_d3d_compile_memory)
ABSENT(r10_lib) ABSENT(r10_renderer_failed) ABSENT(r10_shader_input_signature) ABSENT(r10_shaderlib_find) ABSENT(r10_shaderlib_token) ABSENT(r10_start_error)
ABSENT(cryo_signature_shader)
ABSENT(r10_swapchain_create) ABSENT(void_astr_utf8) ABSENT(void_blocking_begin) ABSENT(void_blocking_end) ABSENT(void_gstrdup) ABSENT(void_gstrlen) ABSENT(void_slurp_win_file)

/* ---- targets of indirect calls */
#define MAX_THUNK 4000
static void_fn thunk[MAX_THUNK]; static unsigned thunks;
uint32_t void_thunk(void_fn fn, const char *name) { thunk[thunks] = fn; return 0x7F000000u + 16 * thunks++; }

/* ---- guest routines that only have to be called in the same way */
static uint32_t round_no, calls_made; static uint64_t trace;
static uint32_t mix(uint32_t k) { k = (k + round_no * 77777u + calls_made * 1299721u) * 2654435761u; k ^= k >> 15; k *= 0x85EBCA6Bu; return k ^ k >> 13; }
static uint32_t effect_at;                     /* the effect object of this run: the two sets differ there */
static void note(uint32_t who, unsigned args, uint32_t with)
{
    ++calls_made; trace = (trace ^ who ^ ((uint64_t)with << 32)) * 1099511628211ull;
    for (unsigned i = 0; i < args; ++i) { uint32_t a = MEM32(g_esp + 4 + 4 * i); trace = (trace ^ (a == effect_at ? 0xEFFEC7u : a)) * 1099511628211ull; }
    g_ecx = mix(1); g_edx = mix(2); g_eax = mix(3);
}
static float small(uint32_t k) { return (float)(int32_t)(mix(k) % 4001 - 2000) / 64.0f; }
static void vectors(void) { uint32_t n = MEM32(0xB897A4); for (uint32_t i = 0; i < n * 4; ++i) *(float *)ADDR(0xB887A4 + 4 * i) = small(10 + i); }
void sub_004071A3(void) { note(0x4071A3, 1, g_ecx); vectors(); g_esp += 8; }
void sub_00406384(void) { note(0x406384, 2, g_ecx); vectors(); g_esp += 12; }
void sub_0040A59C(void) { note(0x40A59C, 3, g_ecx); vectors(); g_esp += 16; }
void sub_00406456(void) { note(0x406456, 1, 0); g_esp += 4; }
void sub_004051D2(void) { note(0x4051D2, 1, 0); g_esp += 4; }
void sub_0040B6FE(void) { uint32_t out = MEM32(g_esp + 4); note(0x40B6FE, 1, 0); for (int i = 0; i < 3; ++i) *(float *)ADDR(out + 4 * i) = small(i); g_eax = out; g_esp += 4; }
void sub_0040817F(void) { uint32_t out = MEM32(g_esp + 4); note(0x40817F, 1, 0); for (int i = 0; i < 2; ++i) *(float *)ADDR(out + 4 * i) = small(i); g_eax = out; g_esp += 4; }
void sub_004037D3(void) { uint32_t e = MEM32(g_esp + 4); note(0x4037D3, 1, g_ecx); MEM32(e + 0xF8) = 1 + mix(5) % 60; MEM32(0x580000 + 32 * MEM32(e + 0xF8)) = 1; g_esp += 8; }
void sub_0060E558(void) { note(0x60E558, 0, 0); g_eax = mix(7) & 0x7FFF; g_esp += 4; }           /* rand */
void sub_0060E030(void) { double x = fp_pop(); fp_push(sqrt(x)); g_esp += 4; }                   /* __CIsqrt */
static void target_view(void) { note(0x450F00, 0, g_ecx); g_eax = MEM32(g_ecx + 4); g_esp += 4; }
static recomp_func_t resolver(uint32_t va) { if (!va) { printf("null call in %08x, round %u, ecx %08x eax %08x\n", g_cur_func, round_no, g_ecx, g_eax); fflush(stdout); } return va >= 0x7F000000u && va < 0x7F000000u + 16 * thunks ? thunk[(va - 0x7F000000u) / 16] : va == 0x450F00 ? target_view : NULL; }

/* ---- two equal sets of effects: one for the lifted bodies, one for the native ones */
#define SET_EFFECTS 12
static cryo_effect *host[2][SET_EFFECTS];
static uint32_t guest_heap = 0x9000000u;
uint32_t void_galloc(uint32_t n);
static uint32_t effect_va(int set, int i) { return 0x300000u + set * 0x40000u + i * 0x1000u; }
static const uint8_t matrix_types[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 }, scalar_types[] = { 0x11, 0x26, 0x31, 0x37, 0x39, 0x3A };
static int has(const uint8_t *l, unsigned n, unsigned t) { for (unsigned i = 0; i < n; ++i) if (l[i] == t) return 1; return 0; }
/* the cost runs: a lit mesh as the engine draws most of them */
static const uint8_t usual[] = { 0x00, 0x05, 0x10, 0x12, 0x0D, 0x14, 0x25, 0x2F, 0x1A, 0x27, 0x3C, 0x3F, 0x41, 0x47, 0x4D, 0x55 };
static int cost;
static void one_effect(int set, int i, uint64_t seed)
{
    nc_seed = seed;
    cryo_effect *e = calloc(1, sizeof *e);
    void_com_wrap(&e->com, &fx_class, 0); e->com.destroy = effect_destroy;
    uint32_t at[2][CRYO_CB_SLOTS] = { 0 }, list = effect_va(set, i) + 0x700, object = effect_va(set, i) + 0x800, count = 0, S = effect_va(set, i);
    unsigned wanted = cost ? sizeof usual : i == 0 ? 0 : 1 + below(33); uint8_t used[0x59] = { 0 };
    for (unsigned n = 0; n < wanted; ++n) {
        unsigned t = below(3) ? below(0x59) : 0x0D + below(0x1D); if (cost) t = usual[n]; if (used[t]) continue; used[t] = 1;
        char name[32]; snprintf(name, sizeof name, t == 0 && below(2) ? "par_WorldViewProj" : "v%02x", t);
        cryo_var *first = NULL; unsigned stages = 1 + below(3), members = 0, elements = 0, stride = 0;
        for (unsigned st = 0; st < 2; ++st) {
            if (!(stages >> st & 1)) continue;
            uint32_t size = 16, slot = below(3); int kind = t >= 0x3C ? CRYO_TEX : CRYO_NUM, mclass = 0;
            if (has(matrix_types, sizeof matrix_types, t)) { size = below(6) ? 64 : 48; mclass = 2 + below(2); }
            else if (t == 0x0B) { size = 64 * (1 + below(5)); mclass = 2 + below(2); }
            else if (t == 0x0C) size = 16 + 16 * below(3);
            else if (has(scalar_types, sizeof scalar_types, t)) size = below(8) ? 4 : 16;
            else if (t == 0x15 || t == 0x16) { if (!first) { members = below(8) ? (t == 0x15 ? 2 : 3) : 0; elements = 8; stride = t == 0x15 ? 32 : 48; } size = stride * elements; }
            else if (t == 0x17) size = 16 * (1 + below(60));
            else if (t == 0x28) size = 16 + 16 * below(2);
            else if (below(10) == 0) size = 4 + 4 * below(4);
            uint32_t offset = (at[st][slot] + 15) & ~15u;
            cryo_var *v = add_var(e, name, kind == CRYO_NUM ? offset : 0, kind == CRYO_NUM ? size : 0, kind, slot, st);
            if (mclass) { v->mclass = mclass; v->rows = v->cols = size == 48 ? 3 : 4; }
            if (kind == CRYO_NUM) at[st][slot] = offset + size;
            v->members = members; v->elements = elements; v->stride = stride;
            for (unsigned m = 0; m < members; ++m) { v->member_offset[m] = 16 * m; snprintf(v->member_name[m], 64, "m%u", m); }
            if (!first) first = v;
        }
        uint32_t o = object + 32 * count;
        MEM32(o) = 0x67B6C0; MEM32(o + 4) = t; MEM32(o + 16) = first->com.guest; MEM32(o + 20) = e->com.guest;
        MEM32(list + 4 * count++) = o;
    }
    for (unsigned st = 0; st < 2; ++st) for (unsigned s = 0; s < CRYO_CB_SLOTS; ++s) if (at[st][s]) cb_store(e, st, s, at[st][s] - (below(12) ? 0 : 16));
    e->pass_count = 1; e->pass[0].effect = e; e->pass[0].ready = 1;
    e->pass[0].shader[CRYO_VS] = new_shader(R10_KIND_VS, 10 * i); e->pass[0].shader[CRYO_PS] = new_shader(R10_KIND_PS, 10 * i + 1);
    void_com_wrap(&e->pass[0].com, &pass_class, 0); e->pass[0].com.destroy = child_keep;
    for (unsigned v = 0; v < e->var_count; ++v) e->pass[0].slot[v] = e->vars[v]->kind != CRYO_NUM ? below(5) : CRYO_NO_SLOT;
    memset((void *)ADDR(S), 0, 0x700);
    MEM32(S + 156) = list; MEM32(S + 164) = count; MEM8(S + 172) = 1; MEM32(S + 1528) = e->com.guest;
    host[set][i] = e; ++r10_effect_epoch;
}

/* ---- the state of the engine */
static float number(void) { return coordinate(24); }
static void scene(void)
{
    static const uint32_t names[] = { 0x877DF94, 0x877DF6C, 0x877DF70, 0x877E0D8, 0x877DF80, 0x877DF24, 0x877DF28, 0x877DF18, 0x877DF1C, 0x877DF34, 0x877DFE8 };
    if (below(4) == 0) for (uint32_t a = 0x88269A8; a < 0x8826D44; a += 4) MEM32(a) = below(3) ? bits_of(number()) : MEM32(a);
    for (unsigned n = below(12); n; --n) MEM32(0x88269A8 + 4 * below(115)) = bits_of(number());
    if (below(3) == 0) memcpy((void *)ADDR(0x8826B78), (void *)ADDR(0x88269A8), 460);
    for (unsigned n = below(6); n; --n) MEM32(0x8826B78 + 4 * below(115)) = MEM32(0x88269A8 + 4 * below(115));
    static const uint32_t block[][2] = { { 0xB85DE8, 16 }, { 0xB85E28, 16 }, { 0xB85E68, 16 }, { 0xB85EE8, 16 }, { 0xB85F28, 16 }, { 0xB86028, 16 }, { 0xB860A8, 16 }, { 0xB860E8, 16 },
        { 0x6DD5B8, 80 }, { 0x6DD84C, 64 }, { 0x6DCB3C, 4 }, { 0x6B5584, 3 }, { 0x6D69E0, 3 }, { 0x6DC9A4, 3 }, { 0x6D6A3C, 4 }, { 0x6B55A8, 4 }, { 0x6DCB10, 8 }, { 0x6DC894, 1 } };
    for (unsigned i = 0; i < sizeof block / sizeof *block; ++i) if (below(3) == 0) for (unsigned k = 0; k < block[i][1]; ++k) MEM32(block[i][0] + 4 * k) = bits_of(number());
    if (below(3) == 0) for (unsigned k = 0; k < 16; ++k) MEM32(0xB85DE8 + 4 * k) = k % 5 ? (below(40) ? 0 : 0x80000000u) : 0x3F800000u;
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) { MEM32(names[i]) = 3 + 7 * i; MEM32(0x87E1998 + 4 * (3 + 7 * i)) = below(3) ? bits_of((float)below(4)) : bits_of(number()); }
    MEM32(0x87E1998 + 4 * 3) = bits_of(below(30) ? (float)below(6) : below(2) ? 70.0f : -1.0f);
    MEM32(0x6BAFD0) = below(4) ? rnd() & rnd() : rnd();
    MEM32(0x6D9734) = below(3) != 0; MEM32(0x6D9730) = below(5);
    MEM32(0x6DC890) = 0x5F0000; MEM32(0x5F001C) = below(9) ? 64 + below(4000) : rnd(); MEM32(0x5F0020) = below(9) ? 64 + below(4000) : rnd(); MEM32(0x5F0048) = bits_of(number()); MEM32(0x5F004C) = bits_of(number());
    MEM8(0x6DCB0C) = below(2); MEM8(0x6DCB0D) = below(2); MEM8(0x6DC991) = below(2);
    MEM32(0x1BB2084) = below(3) ? 0x5E0000 : 0; MEM32(0x1BB2068) = below(60); MEM32(0xB897A4) = below(9) * (below(2) ? 2 : 3) % 16;
    MEM32(0x6BAF08 + 0xC) = 0x5E8000; MEM32(0x6BAF08 + 0xCC) = below(8); if (below(5) == 0) for (unsigned k = 0; k < 0x840; k += 4) MEM32(0x5E8000 + k) = bits_of(number());
    MEM32(0x6DD588) = bits_of(below(40) ? (float)below(4) + (below(2) ? 0.5f : 0) : 5.0f);
    MEM32(0x877C524) = rnd();
    static const uint32_t index[] = { 0x6DD564, 0x6DC824, 0x6DC828, 0x6DC82C, 0x6DC830, 0x6DC834, 0x6DC838, 0x6DC83C, 0x6DC840, 0x6DC844, 0x6DC874, 0x6DC878, 0x6DC87C, 0x6DC880, 0x6DC884, 0x6DC870, 0x6DCB00 };
    for (unsigned i = 0; i < sizeof index / 4; ++i) if (below(3) == 0) MEM32(index[i]) = below(8) ? below(64) : -(int)below(3);
    for (unsigned i = 0; i < 8; ++i) { MEM32(0x6DD568 + 4 * i) = below(64); }
    static const uint32_t target[] = { 0x6DC8DC, 0x6DC914, 0x6DC8F8, 0x6DC8C8, 0x6DC8CC, 0x6DC938, 0x6DC8E4, 0x6DC8EC, 0x6DC92C, 0x6DC930, 0x6DC934, 0x6DC8E8 };
    for (unsigned i = 0; i < sizeof target / 4; ++i) MEM32(target[i]) = 0x5C0000 + 16 * below(16);
    if (below(6) == 0) { unsigned k = below(64); MEM32(0x500000 + 0x110 * k + 0x108) = below(5) ? rnd() & 0x2800 : 0x1000 | (rnd() & 0xE800); MEM32(0x500000 + 0x110 * k + 0x10C) = below(8);
                         MEM32(0x500000 + 0x110 * k + 0xF8) = below(9) ? 1 + below(60) : 0; MEM32(0x580000 + 32 * below(60)) = below(7) != 0; }
}
static void world(void)
{
    static const uint32_t slots[] = { 0x40BCB2, 0x404C00, 0x40745F, 0x407860, 0x407905, 0x4092B9, 0x406A0A, 0x406852, 0x401D20, 0x40232E, 0x401E83, 0x407F59, 0x4074B4, 0x40AC90 };
    for (unsigned i = 0; i < 14; ++i) MEM32(0x67B6C0 + 4 * i) = slots[i];
    MEM32(0x5D0014) = 0x450F00;
    for (unsigned i = 0; i < 16; ++i) { MEM32(0x5C0000 + 16 * i) = 0x5D0000; MEM32(0x5C0004 + 16 * i) = i < TEXTURES ? view[i] : 0; }
    MEM32(0x6BA24C) = 0x500000; MEM32(0x1BC9AE4) = 0x580000;
    for (unsigned k = 0; k < 64; ++k) { MEM32(0x500000 + 0x110 * k + 0xF8) = 1 + k % 60; MEM32(0x580000 + 32 * k) = 1; MEM32(0x580004 + 32 * k) = k % 11 < TEXTURES ? view[k % 11] : 0; }
    for (unsigned k = 0; k < 8; ++k) { MEM32(0x877B8F4 + 4 * k) = k & 1 ? 0x5F1000 + 32 * k : 0; MEM32(0x5F1000 + 32 * k + 12) = k & 2 ? view[k] : 0; }
}

/* ---- comparison */
static const uint32_t ranges[][2] = { { 0x500000, 0x4400 }, { 0x580000, 0x800 }, { 0x6B0000, 0x30000 }, { 0xB85000, 0x5000 }, { 0x8826000, 0x1000 }, { 0x87E1998, 0x400 }, { 0x1BC9AE0, 0x40 } };
#define TOTAL (0x4400 + 0x800 + 0x30000 + 0x5000 + 0x1000 + 0x400 + 0x40)
static uint8_t before[TOTAL], after[TOTAL];
static void copy(uint8_t *to, int back)
{
    for (unsigned i = 0; i < sizeof ranges / sizeof *ranges; ++i) { void *g = (void *)ADDR(ranges[i][0]); if (back) memcpy(g, to, ranges[i][1]); else memcpy(to, g, ranges[i][1]); to += ranges[i][1]; }
}
static int effects_differ(const cryo_effect *a, const cryo_effect *b, char *why)
{
    for (unsigned st = 0; st < 2; ++st) for (unsigned s = 0; s < CRYO_CB_SLOTS; ++s) {
        if (a->cb_size[st][s] && memcmp(a->cb_bytes[st][s], b->cb_bytes[st][s], a->cb_size[st][s])) {
            unsigned at = 0; while (a->cb_bytes[st][s][at] == b->cb_bytes[st][s][at]) ++at;
            sprintf(why, "buffer %u%u at %u", st, s, at);
            for (unsigned v = 0; v < a->var_count; ++v) if (a->vars[v]->kind == CRYO_NUM && a->vars[v]->stage == st && a->vars[v]->bind == s && at >= a->vars[v]->offset && at < a->vars[v]->offset + a->vars[v]->size)
                sprintf(why + strlen(why), " %s %g %g", a->vars[v]->name, *(float *)&a->cb_bytes[st][s][at & ~3u], *(float *)&b->cb_bytes[st][s][at & ~3u]);
            return 1;
        }
        if (a->cb_dirty[st][s] != b->cb_dirty[st][s] || a->cb_lo[st][s] != b->cb_lo[st][s] || a->cb_hi[st][s] != b->cb_hi[st][s]) { sprintf(why, "dirty range %u%u", st, s); return 1; }
        if (!a->cb_res[st][s] != !b->cb_res[st][s] || (a->cb_res[st][s] && memcmp(a->cb_res[st][s]->be, b->cb_res[st][s]->be, a->cb_size[st][s]))) { sprintf(why, "uploaded buffer %u%u", st, s); return 1; }
    }
    for (unsigned v = 0; v < a->var_count; ++v)
        if (a->vars[v]->srv != b->vars[v]->srv || a->vars[v]->srv_src != b->vars[v]->srv_src || a->vars[v]->publish_dirty != b->vars[v]->publish_dirty) { sprintf(why, "texture %s", a->vars[v]->name); return 1; }
    if (a->value_generation != b->value_generation || a->resource_generation != b->resource_generation || a->wvp_ok != b->wvp_ok || a->published != b->published) { sprintf(why, "generation"); return 1; }
    return 0;
}
void sub_00406FA0(void); void sub_00406FA0__lifted(void); void sub_004093B8(void); void sub_004093B8__lifted(void);
int nc_main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), all = 0, changed = 0, laid = 0; cost = seed >= 98;      /* 99: counts, 98: the native ones alone, for a profile */
    nc_map(); nc_image(argv[1]);
    memset(void_page_access + 1, 3, 0x10000 - 1); memset(void_page_access + 0x10000, 3, 0x20);
    nc_resolver = resolver; quiet = 1; g_mem_base = (ptrdiff_t)ADDR(0); heap = 0x2000000;
    r10_device *d = NULL; assert(!r10_device_create(0, &d) && d == r10_dev);
    r10_effect_lazy = seed % 3 == 2 ? 0 : 3;
    rng = 777;
    for (unsigned i = 0; i < TEXTURES; ++i) new_texture(i);
    world(); nc_seed ^= seed * 0x1234567ull * 2654435761ull;
    for (int i = 0; i < SET_EFFECTS; ++i) { uint64_t s = nc_seed; one_effect(0, i, s); one_effect(1, i, s); nc_seed = s * 31 + 7; }
    for (unsigned n = 0; n < cases; ++n) {
        round_no = n + seed * 1000003u;
        if (!cost && below(400) == 0) {                         /* a level load: the objects come back at the same addresses */
            int i = 1 + below(SET_EFFECTS - 1); uint64_t s = nc_seed;
            r10_effect_flush(); void_com_release(&host[0][i]->com); void_com_release(&host[1][i]->com); one_effect(0, i, s); one_effect(1, i, s); nc_seed = s * 33 + 1;
        }
        if (!cost || n % 4 == 0) scene();
        if (cost) { MEM32(0x6DD588) = 0; MEM32(0x87E1998 + 12) = bits_of(3); MEM32(0x6BAFD0) &= ~0x100u; if (!n) for (unsigned k = 0; k < 64; ++k) MEM32(0x500108 + 0x110 * k) = 0; }
        int i = below(SET_EFFECTS), second = below(3) == 0; nc_regs in, out[2]; char why[200] = "";
        uint32_t S = 0x2F0000, args[7] = { 0, bits_of(number()), bits_of(number()), bits_of(number()), bits_of(number()), rnd(), below(4) ? 0 : 1 | rnd() << 8 };
        if (below(2)) args[6] &= ~0xFFu;
        uint32_t used = below(5) == 0;
        nc_regs r = { .eax = rnd(), .ecx = rnd(), .edx = rnd(), .ebx = rnd(), .esp = S, .esi = rnd(), .edi = rnd(), .ebp = rnd(), .fp_sp = 128, .fp_top = 0 }; in = r;
        copy(before, 0);
        struct { uint8_t dirty[2][CRYO_CB_SLOTS]; uint32_t lo[2][CRYO_CB_SLOTS], hi[2][CRYO_CB_SLOTS]; int pending; uint64_t generation; } ranges_of[2];
        memset(ranges_of, 0, sizeof ranges_of);
        uint64_t traces[2]; uint32_t arguments[2][7], iterator[2][3];
        for (int set = seed == 98; set < 2; ++set) {
            if (seed != 98) copy(before, 1); nc_load(&in); trace = 0; calls_made = 0; effect_at = args[0] = effect_va(set, i);
            MEM32(S) = 0xDEAD0000u; for (unsigned k = 0; k < 7; ++k) MEM32(S + 4 + 4 * k) = args[k];
            MEM32(effect_at + 52) = 99; MEM32(effect_at + 56) = 0; MEM32(effect_at + 60) = used;
            if (second) { if (set) { BEGIN(3); sub_004093B8(); END(3); } else { BEGIN(2); sub_004093B8__lifted(); END(2); } }
            else if (set) { BEGIN(1); sub_00406FA0(); END(1); } else { BEGIN(0); sub_00406FA0__lifted(); END(0); }
            nc_save(&out[set]); traces[set] = trace;
            const cryo_effect *h = host[set][i];                /* before the flush: what the binder asked for */
            memcpy(ranges_of[set].dirty, h->cb_dirty, sizeof h->cb_dirty); memcpy(ranges_of[set].lo, h->cb_lo, sizeof h->cb_lo); memcpy(ranges_of[set].hi, h->cb_hi, sizeof h->cb_hi);
            ranges_of[set].pending = r10_effect_pending == h; ranges_of[set].generation = h->value_generation;
            r10_effect_flush();
            for (unsigned k = 1; k < 7; ++k) arguments[set][k] = MEM32(S + 4 + 4 * k);
            for (unsigned k = 0; k < 3; ++k) iterator[set][k] = MEM32(effect_at + 52 + 4 * k);
            if (!set) copy(after, 0);
        }
        if (seed == 98) continue;
        const char *bad = nc_differs(&out[0], &out[1]);
        if (!bad && traces[0] != traces[1]) bad = "guest calls";
        if (!bad && memcmp(arguments[0] + 1, arguments[1] + 1, 24)) bad = "arguments";
        if (!bad && memcmp(iterator[0], iterator[1], 12)) bad = "iterator";
        if (!bad && effects_differ(host[0][i], host[1][i], why)) bad = why;
        if (!bad) { copy(before, 0); if (memcmp(before, after, TOTAL)) bad = "guest memory"; }
        if (!bad && memcmp(&ranges_of[0], &ranges_of[1], sizeof ranges_of[0])) bad = "request";
        if (bad) { printf("case %u effect %d %s: %s differs\n", n, i, second ? "changed" : "all", bad); return 1; }
        laid += MEM32(effect_va(0, i) + 164);
        if (second) ++changed; else ++all;
        if (!(n & 15)) ++r10_dev->frame;
    }
    printf("%u full and %u changed-only calls equal, %u variables, lazy %d\n", all, changed, laid, r10_effect_lazy);
    return 0;
}
"""

if __name__ == "__main__":
    root = native_case.ROOT
    wrappers = ["sub_" + x for x in "0040BCB2 00404C00 0040745F 00407860 00407905 004092B9 00406A0A 00406852 00401D20 0040232E 00401E83 00407F59 004074B4 0040AC90".split()]
    helpers = ["sub_" + x for x in ("004035D5 00405DEE 004016C2 0040819D 0040269E 0040A209 0040B40B 0060E4A0 00407F4F 0040A9D4 00406366 00401528 0040BAC8 "
                                    "004055F1 004076B2 0040718F 0040A6EB 0040369D 004032C9 00402C66 00405B50 004078DD 004099E9").split()]
    native_case.run("effect_vars", HARNESS, ["sub_00406FA0", "sub_004093B8"],
                    ["effect_vars.c", "../render10/r10_device.c", "../render10/r10_objects.c", "../host/com.c"], ["all variables 4808F0", "changed ones 477430"],
                    cases=6000, seeds=6, plain=wrappers + helpers,
                    defines=["-I" + str(root / "android/render10"), "-I" + str(root / "build/render10"), "-std=gnu11"])
