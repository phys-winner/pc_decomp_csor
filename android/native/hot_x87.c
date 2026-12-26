/* Native replacements for two hot x87 loops.
 *
 * sub_005ED520: per-triangle face normals. Cross product, length, then
 *   n *= 1 / (sqrt(len2) + qword[0x67A210]). One guest sqrt per triangle.
 * sub_004013C5: the body at 0x4C8E20 (ILT jmp). Walks a mesh index list,
 *   rejects by bitset / flags / distance / cone, and pushes hits. The guest
 *   calls (transform, predicate, container) stay RECOMP_CALL.
 *
 * x87 is double, rounded to float at each fstp dword. #pragma keeps the
 * multiplies from folding into FMA. A push/pop burst reproduces the window
 * slots the lifted sequence zeros (fp_pop clears the new st7) without
 * running the flag traffic.
 *
 * sub_005B6C20 is not here: 33 guest calls, a channel jump table, alloca
 * and the security-cookie check.
 */
#pragma STDC FP_CONTRACT OFF

#include "native_rt.h"

#include <stdlib.h>
#include <string.h>

extern void sub_005ED520__lifted(void);
extern void sub_004013C5__lifted(void);
extern void sub_0060E030(void);
extern void sub_004049E9(void);
extern void sub_00403ED6(void);
extern void sub_004065FA(void);
extern void sub_004078B5(void);

/* RECOMP_CALL publishes the caller's flag locals. Native code keeps them here. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

static float f32(double x) { return (float)x; }

static float ld_f(uint32_t va) {
    float f;
    uint32_t u = MEM32(va);
    memcpy(&f, &u, 4);
    return f;
}

static void st_f(uint32_t va, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    MEM32(va) = u;
}

/* Peak extra depth M from entry sp zeros st[8-M] .. st[7] and their i64. */
#ifndef RECOMP_X87_BATCH_DAMAGE
#define RECOMP_X87_BATCH_DAMAGE 1
#endif
static void x87_damage(int depth) {
    int i;
    if (depth <= 0) return;
#if defined(RECOMP_X87_WINDOW) && RECOMP_X87_BATCH_DAMAGE
    /* No tag transition or recenter may occur in either half of the burst.
     * Preserve the temporary below-window writes as well as final ST7 slots. */
    if (__builtin_expect(depth <= 8 && !g_fpu_irregular && g_fpu_fast_limit == 8 &&
            (unsigned)g_fp_top <= 8u - (unsigned)depth &&
            g_fp_sp >= depth + 8 && g_fp_sp <= RECOMP_X87_SLOTS - 9, 1)) {
        int sp = g_fp_sp;
        for (i = 0; i < depth; ++i) {
            g_st_win[sp - depth + i] = 0.0;
            g_st_i64_win[sp - depth + i] = 0;
            g_st_win[sp + 8 - depth + i] = 0.0;
            g_st_i64_win[sp + 8 - depth + i] = 0;
        }
        lift32_clear_c1();
        return;
    }
#endif
    for (i = 0; i < depth; i++) fp_push(0.0);
    for (i = 0; i < depth; i++) fp_pop();
}

static void frame_flags(uint32_t before, uint32_t frame) {
    g_esp = before + frame;
    g_flag_a = before;
    g_flag_b = frame;
    g_flag_cf = g_esp < before;
    g_flag_k = FK_ADD;
}

static int ah_parity_odd(uint32_t mask) {
    uint32_t ah = (g_eax >> 8) & 0xFFu;
    return !RECOMP_PF((ah & mask) << 24, 24);
}

/* ---- sub_005ED520 ----------------------------------------------------- */

static unsigned face_calls, face_mis;

static void impl_005ED520(void) {
    uint32_t saved_ebx = g_ebx, saved_ebp = g_ebp, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t mesh, count, ntri, cursor, idx;
    g_cur_func = 0x005ED520u;
    g_esp -= 0x28u;
    g_esp -= 4; MEM32(g_esp) = saved_ebx;
    mesh = MEM32(g_esp + 0x30);
    g_esp -= 4; MEM32(g_esp) = saved_ebp;
    MEM32(g_esp + 8) = 0;
    count = MEM32(mesh + 0xE4);
    if (count == 0) {
        g_esp += 8;
        frame_flags(g_esp, 0x28u);
        g_esp += 4;
        return;
    }
    g_esp -= 4; MEM32(g_esp) = saved_esi;
    cursor = MEM32(g_esp + 0x3C) + 8u;
    g_esp -= 4; MEM32(g_esp) = saved_edi;
    ntri = 0;
    idx = 0;
    for (;;) {
        uint32_t ibase = MEM32(mesh + 0x274);
        uint32_t base = MEM32(mesh + 0x2A4);
        uint32_t i1 = (uint32_t)MEM16(ibase + idx + 2u);
        uint32_t i0 = (uint32_t)MEM16(ibase + idx);
        uint32_t i2 = (uint32_t)MEM16(ibase + idx + 4u);
        uint32_t v1 = base + i1 * 12u;
        uint32_t v0 = base + i0 * 12u;
        uint32_t v2 = base + i2 * 12u;
        float x0 = ld_f(v0), y0 = ld_f(v0 + 4u), z0 = ld_f(v0 + 8u);
        float e1x = f32((double)ld_f(v1) - (double)x0);
        float e1y = f32((double)ld_f(v1 + 4u) - (double)y0);
        float e1z = f32((double)ld_f(v1 + 8u) - (double)z0);
        float e2x = f32((double)ld_f(v2) - (double)x0);
        float e2y = f32((double)ld_f(v2 + 4u) - (double)y0);
        float e2z = f32((double)ld_f(v2 + 8u) - (double)z0);
        double p1, p2;
        float nx, ny, nz, len2, rootf, scale;
        double sum, root;
        p1 = (double)e1y * (double)e2z;
        p2 = (double)e1z * (double)e2y;
        nx = f32(p1 - p2);
        p1 = (double)e1z * (double)e2x;
        p2 = (double)e1x * (double)e2z;
        ny = f32(p1 - p2);
        p1 = (double)e1x * (double)e2y;
        p2 = (double)e1y * (double)e2x;
        nz = f32(p1 - p2);
        st_f(g_esp + 0x14, e2x); st_f(g_esp + 0x18, e2y); st_f(g_esp + 0x1C, e2z);
        st_f(g_esp + 0x20, e1x); st_f(g_esp + 0x24, e1y); st_f(g_esp + 0x28, e1z);
        st_f(g_esp + 0x2C, nx); st_f(g_esp + 0x30, ny); st_f(g_esp + 0x34, nz);
        st_f(cursor - 8u, nx);
        st_f(cursor - 4u, ny);
        st_f(cursor, nz);
        nx = ld_f(cursor - 8u); ny = ld_f(cursor - 4u); nz = ld_f(cursor);
        p1 = (double)ny * (double)ny + (double)nx * (double)nx;
        len2 = f32(p1 + (double)nz * (double)nz);
        st_f(g_esp + 0x3C, len2);
        /* Cross product peaks at 7. Length stays inside that. */
        x87_damage(7);
        g_eax = v0; g_ecx = v2; g_edx = base; g_edi = v1;
        g_ebx = mesh; g_esi = cursor; g_ebp = idx;
        fp_push((double)ld_f(g_esp + 0x3C));
        RECOMP_CALL(sub_0060E030);
        root = fp_pop();
        rootf = f32(root);
        st_f(g_esp + 0x3C, rootf);
        sum = (double)ld_f(g_esp + 0x3C) + *(double *)ADDR(0x67A210);
        scale = f32(sum == 0.0 ? 1.0 : 1.0 / sum);
        st_f(g_esp + 0x3C, scale);
        st_f(cursor - 8u, f32((double)ld_f(cursor - 8u) * (double)scale));
        st_f(cursor - 4u, f32((double)ld_f(cursor - 4u) * (double)scale));
        st_f(cursor, f32((double)scale * (double)ld_f(cursor)));
        ntri += 1u;
        idx += 0x20u;
        cursor += 12u;
        MEM32(g_esp + 0x10) = ntri;
        g_eax = ntri; g_ebp = idx; g_esi = cursor; g_ebx = mesh;
        RECOMP_BACKEDGE();
        if (ntri >= count) break;
    }
    g_esp += 4; g_edi = saved_edi;
    g_esp += 4; g_esi = saved_esi;
    g_esp += 4; g_ebp = saved_ebp;
    g_esp += 4; g_ebx = saved_ebx;
    frame_flags(g_esp, 0x28u);
    g_esp += 4;
}

void cryo_face_normals(void);

void sub_005ED520(void) {
    CryoNativeState in, got, want;
    uint32_t a1, a2, n, bytes, esp0;
    enum { stk_n = 0xA0u, stk_bytes = stk_n + 12u };
    uint8_t *pre = NULL, *mid = NULL, *stk = NULL, *stk_mid = NULL;
    const char *why = NULL;
    if (cryo_native_on(0x0040B73Au)) { cryo_face_normals(); return; }    /* face_normals.c */
    if (!cryo_native_on(0x005ED520u)) { sub_005ED520__lifted(); return; }
    if (!cryo_native_verify(0x005ED520u)) { impl_005ED520(); return; }
    a1 = MEM32(g_esp + 4);
    a2 = MEM32(g_esp + 8);
    n = MEM32(a1 + 0xE4);
    /* Do not replay without a complete output snapshot. Large meshes and
     * allocation failure take the lifted path once, with untouched inputs. */
    if (n > 8192u || g_esp < stk_n) { sub_005ED520__lifted(); return; }
    bytes = n * 12u;
    esp0 = g_esp;
    cryo_native_state_save(&in);
    if (bytes) {
        pre = (uint8_t *)malloc(bytes);
        mid = (uint8_t *)malloc(bytes);
    }
    /* Both bodies use entry ESP+4 (the mesh argument) as len2/root/scale
     * scratch: frame ESP is entry ESP-0x38, scratch offset is +0x3c.
     * Restoring only below ESP made replay dereference that float as a mesh. */
    stk = (uint8_t *)malloc(stk_bytes);
    stk_mid = (uint8_t *)malloc(stk_bytes);
    if ((bytes && (!pre || !mid)) || !stk || !stk_mid) {
        free(pre); free(mid); free(stk); free(stk_mid);
        sub_005ED520__lifted(); return;
    }
    if (bytes) memcpy(pre, GPTR(a2), bytes);
    memcpy(stk, GPTR(esp0 - stk_n), stk_bytes);
    impl_005ED520();
    cryo_native_state_save(&got);
    if (bytes) memcpy(mid, GPTR(a2), bytes);
    memcpy(stk_mid, GPTR(esp0 - stk_n), stk_bytes);
    if (bytes) memcpy(GPTR(a2), pre, bytes);
    memcpy(GPTR(esp0 - stk_n), stk, stk_bytes);
    cryo_native_state_restore(&in);
    sub_005ED520__lifted();
    cryo_native_state_save(&want);
    /* Lazy x87 pops leave stale payload in registers tagged empty. Their tags
     * and status still compare exactly; only occupied values are architectural.
     * Canonicalize comparison copies, never the running guest state. */
    for (unsigned i = 0; i < 8; ++i) {
        unsigned gt = (got.top_bias - (unsigned)got.fp_top + i) & 7u;
        unsigned wt = (want.top_bias - (unsigned)want.fp_top + i) & 7u;
        if (((got.tw >> (2u * gt)) & 3u) == 3u) { got.st[i] = 0; got.sti[i] = 0; }
        if (((want.tw >> (2u * wt)) & 3u) == 3u) { want.st[i] = 0; want.sti[i] = 0; }
    }
    why = cryo_native_state_diff(&got, &want);
    if (!why && bytes && memcmp(GPTR(a2), mid, bytes) != 0) why = "normals";
    if (!why && memcmp(GPTR(esp0 - stk_n), stk_mid, stk_bytes) != 0) why = "stack";
    face_calls++;
    if (why) face_mis++;
    cryo_native_report(0x005ED520u, face_calls, face_mis, why ? why : "match");
    free(pre); free(mid); free(stk); free(stk_mid);
}

/* ---- sub_004013C5 (body 0x4C8E20) ------------------------------------ */

static unsigned cull_calls, cull_mis;

static void store3(uint32_t va, float x, float y, float z) {
    st_f(va, x); st_f(va + 4u, y); st_f(va + 8u, z);
}

static void impl_004013C5(void) {
    uint32_t saved_ebx = g_ebx, saved_ebp = g_ebp, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t esp0 = g_esp;
    uint32_t mesh, self, scene, count, i, hits;
    int bl;
    g_cur_func = 0x004013C5u;
    g_esp = esp0 - 0x8Cu;
    g_esp -= 4; MEM32(g_esp) = saved_ebx;
    g_esp -= 4; MEM32(g_esp) = saved_ebp;
    g_esp -= 4; MEM32(g_esp) = saved_esi;
    mesh = MEM32(g_esp + 0x9C);
    g_esi = mesh;
    g_eax = 0;
    g_esp -= 4; MEM32(g_esp) = saved_edi;
    self = g_ecx;
    g_edi = self;
    MEM32(g_esp + 0x14) = 0;
    if (MEM8(mesh + 0x48) & 2) {
        g_ecx = MEM32(mesh + 0x44);
        MEM32(g_esp + 0x18) = g_ecx;
    } else {
        MEM32(g_esp + 0x18) = 0;
    }
    scene = MEM32(g_esp + 0x18);
    g_ebp = scene;
    store3(g_esp + 0x20, ld_f(scene + 0xEC), ld_f(scene + 0xF0), ld_f(scene + 0xF4));
    x87_damage(1);
    bl = 1;
    g_ebx = (g_ebx & 0xFFFFFF00u) | 1u;
    if (MEM32(self + 0x34C) != 0 && MEM8(mesh + 0x6A) != 0) {
        /* push &off; push &dst where dst is [esp+0x88] after the first push. */
        uint32_t off = g_esp + 0x20;
        uint32_t dst = g_esp + 0x84;
        g_edx = off;
        g_esp -= 4; MEM32(g_esp) = off;
        g_eax = dst;
        g_esp -= 4; MEM32(g_esp) = dst;
        g_ecx = mesh + 0x50;
        RECOMP_CALL(sub_004049E9);
        g_ecx = MEM32(self + 0x34C);
        g_esp -= 4; MEM32(g_esp) = g_eax;
        RECOMP_CALL(sub_00403ED6);
        if ((g_eax & 0xFF) != 0) {
            bl = 0;
            g_ebx &= 0xFFFFFF00u;
        }
    }
    if (MEM32(self + 0x354) != 0 && MEM8(mesh + 0x69) != 0) {
        uint32_t off = g_esp + 0x20;
        uint32_t dst = g_esp + 0x84;
        g_esp -= 4; MEM32(g_esp) = off;
        g_esp -= 4; MEM32(g_esp) = dst;
        g_ecx = mesh + 0x50;
        RECOMP_CALL(sub_004049E9);
        g_ecx = MEM32(self + 0x354);
        g_esp -= 4; MEM32(g_esp) = g_eax;
        RECOMP_CALL(sub_00403ED6);
        if ((g_eax & 0xFF) != 0) goto done;
    }
    if (!bl) goto done;
    count = MEM32(mesh + 8);
    MEM32(g_esp + 0x2C) = 0;
    if ((int32_t)count <= 0) goto done;
    hits = 0;
    i = 0;
    for (;;) {
        uint32_t bitbase, word, bit, rec, flags, mask, vert, vbase;
        uint32_t index;
        float px, py, pz, dx, dy, dz, len2, rootf, rad, dot;
        double len_d, p1;
        int reject;
        int do_quad;
        index = (uint32_t)MEM16(MEM32(mesh) + i * 2u);
        bit = index & 31u;
        g_eax = 1u << bit;
        bitbase = MEM32(0xB90020);
        word = index >> 5;
        g_edx = word;
        g_ecx = bitbase + word * 4u;
        if ((MEM32(g_ecx) & g_eax) != 0) goto loop_next;
        rec = index * 0x34u + MEM32(scene + 0x190);
        MEM32(g_ecx) |= g_eax;
        mask = MEM32(self + 0x2E8) | 0x22u;
        flags = MEM32(rec + 0x24);
        g_edx = mask;
        g_ebp = flags;
        if ((flags & mask) != 0) goto loop_next;
        g_eax = MEM32(self + 0x2EC);
        g_ecx = g_eax & flags;
        if (g_ecx != g_eax) goto loop_next;
        vbase = MEM32(scene + 0x1E4);
        vert = vbase + (index << 4);
        px = f32((double)ld_f(g_esp + 0x20) + (double)ld_f(vert));
        py = f32((double)ld_f(vert + 4u) + (double)ld_f(g_esp + 0x24));
        pz = f32((double)ld_f(vert + 8u) + (double)ld_f(g_esp + 0x28));
        MEM32(g_esp + 0x1C) = vert;
        store3(g_esp + 0x30, px, py, pz);
        dx = f32((double)ld_f(self + 0x314) - (double)px);
        dy = f32((double)ld_f(self + 0x318) - (double)py);
        dz = f32((double)ld_f(self + 0x31C) - (double)pz);
        store3(g_esp + 0x3C, dx, dy, dz);
        dx = ld_f(g_esp + 0x3C); dy = ld_f(g_esp + 0x40); dz = ld_f(g_esp + 0x44);
        p1 = (double)dy * (double)dy + (double)dx * (double)dx;
        len2 = f32(p1 + (double)dz * (double)dz);
        st_f(g_esp + 0x10, len2);
        x87_damage(4);
        /* sqrt sees the post-shift registers: ecx = vertex base, edx = index<<4. */
        g_eax = vert; g_ecx = vbase; g_edx = index << 4;
        g_ebx = index; g_esi = rec; g_edi = self; g_ebp = flags;
        fp_push((double)ld_f(g_esp + 0x10));
        RECOMP_CALL(sub_0060E030);
        rootf = f32(fp_pop());
        st_f(g_esp + 0x10, rootf);
        len_d = (double)ld_f(g_esp + 0x10);
        g_edx = vert;
        rad = f32((double)ld_f(vert + 0xC) + (double)ld_f(self + 0x310));
        void_fpu_cmp = FPU_CMP((double)rad, len_d);
        g_eax = (g_eax & 0xFFFF0000u) | lift32_merge_c1((void_fpu_cmp == 2 ? 0x4500u : void_fpu_cmp < 0 ? 0x0100u : void_fpu_cmp == 0 ? 0x4000u : 0x0000u));
        /* test ah, 5; jnp -> reject. Parity odd means ordered-below. */
        if (ah_parity_odd(5u)) goto loop_next;
        st_f(g_esp + 0x10, 0.0f);
        x87_damage(1);
        if ((flags & 0x700u) != 0) st_f(g_esp + 0x10, ld_f(0x681714));
        reject = 0;
        if ((flags & 0x1000u) == 0) {
            float ix, iy, iz, thr;
            dx = f32((double)ld_f(self + 0x314) - (double)ld_f(g_esp + 0x30));
            dy = f32((double)ld_f(self + 0x318) - (double)ld_f(g_esp + 0x34));
            dz = f32((double)ld_f(self + 0x31C) - (double)ld_f(g_esp + 0x38));
            store3(g_esp + 0x48, dx, dy, dz);
            ix = f32((double)dx / len_d);
            iy = f32((double)dy / len_d);
            iz = f32((double)dz / len_d);
            st_f(g_esp + 0x84, ix); st_f(g_esp + 0x88, iy); st_f(g_esp + 0x8C, iz);
            p1 = (double)ld_f(rec + 0x1C) * (double)iy + (double)ld_f(rec + 0x18) * (double)ix;
            dot = f32(p1 + (double)ld_f(rec + 0x20) * (double)iz);
            st_f(g_esp + 0x1C, dot);
            thr = ld_f(g_esp + 0x10);
            void_fpu_cmp = FPU_CMP((double)thr, (double)dot);
            g_eax = (g_eax & 0xFFFF0000u) | lift32_merge_c1((void_fpu_cmp == 2 ? 0x4500u : void_fpu_cmp < 0 ? 0x0100u : void_fpu_cmp == 0 ? 0x4000u : 0x0000u));
            /* test ah, 0x41; je -> reject when neither C0 nor C3. */
            if (((g_eax >> 8) & 0x41u) == 0) reject = 1;
        } else {
            x87_damage(1);
        }
        if (reject) goto loop_next;
        g_ecx = MEM32(self + 0x34C);
        /* Both filter pointers null: the lift skips the quad and leaves edx = vert. */
        do_quad = (g_ecx != 0) || (MEM32(self + 0x354) != 0);
        if (do_quad) {
            uint32_t pool = MEM32(scene + 0x188);
            uint32_t s0 = (uint32_t)MEM16(rec);
            uint32_t s1 = (uint32_t)MEM16(rec + 2u);
            uint32_t s2 = (uint32_t)MEM16(rec + 4u);
            uint32_t s3 = (uint32_t)MEM16(rec + 6u);
            uint32_t p0 = pool + s0 * 12u;
            uint32_t p1a = pool + s1 * 12u;
            uint32_t p2 = pool + s2 * 12u;
            uint32_t p3 = pool + s3 * 12u;
            float oxf = ld_f(g_esp + 0x20), oyf = ld_f(g_esp + 0x24), ozf = ld_f(g_esp + 0x28);
            int k;
            uint32_t ps[4];
            uint32_t dst;
            ps[0] = p0; ps[1] = p1a; ps[2] = p2; ps[3] = p3;
            dst = g_esp + 0x54;
            for (k = 0; k < 4; k++) {
                store3(dst, f32((double)ld_f(ps[k]) + (double)oxf),
                            f32((double)ld_f(ps[k] + 4u) + (double)oyf),
                            f32((double)ld_f(ps[k] + 8u) + (double)ozf));
                dst += 12u;
            }
            x87_damage(5);
            g_edx = p3;
            g_eax = p3;
        }
        if (do_quad && g_ecx != 0 && MEM8(mesh + 0x6A) != 0) {
            uint32_t a = g_esp + 0x54;
            uint32_t b = g_esp + 0x60;
            uint32_t c = g_esp + 0x6C;
            uint32_t d = g_esp + 0x78;
            g_esp -= 4; MEM32(g_esp) = d;
            g_esp -= 4; MEM32(g_esp) = c;
            g_esp -= 4; MEM32(g_esp) = b;
            g_esp -= 4; MEM32(g_esp) = a;
            RECOMP_CALL(sub_004065FA);
            if ((g_eax & 0xFF) == 0) goto loop_next;
        }
        /* The first predicate is allowed to clobber ecx; the lift reloads this. */
        g_ecx = MEM32(self + 0x354);
        if (g_ecx != 0 && MEM8(mesh + 0x69) != 0) {
            uint32_t a = g_esp + 0x54;
            uint32_t b = g_esp + 0x60;
            uint32_t c = g_esp + 0x6C;
            uint32_t d = g_esp + 0x78;
            g_esp -= 4; MEM32(g_esp) = d;
            g_esp -= 4; MEM32(g_esp) = c;
            g_esp -= 4; MEM32(g_esp) = b;
            g_esp -= 4; MEM32(g_esp) = a;
            RECOMP_CALL(sub_004065FA);
            if ((g_eax & 0xFF) == 0) goto loop_next;
        }
        g_eax = index & 0xFFFFu;
        {
            uint32_t arg = g_esp + 0x1C;
            MEM32(arg) = g_eax;
            g_esp -= 4; MEM32(g_esp) = arg;
            g_ecx = MEM32(esp0 + 8); /* a3, the container. entry+8. */
            RECOMP_CALL(sub_004078B5);
        }
        hits += 1u;
        MEM32(g_esp + 0x14) = hits;
loop_next:
        /* The lift increments the slot after every body, including rejects. */
        i = MEM32(g_esp + 0x2C) + 1u;
        MEM32(g_esp + 0x2C) = i;
        RECOMP_BACKEDGE();
        /* The lifted backedge reloads esi and [esi+8] after guest callbacks. */
        mesh = MEM32(g_esp + 0xA0);
        if ((int32_t)i >= (int32_t)MEM32(mesh + 8)) break;
    }
done:
    g_eax = MEM32(g_esp + 0x14);
    g_esp += 4; g_edi = saved_edi;
    g_esp += 4; g_esi = saved_esi;
    g_esp += 4; g_ebp = saved_ebp;
    g_esp += 4; g_ebx = saved_ebx;
    frame_flags(g_esp, 0x8Cu);
    g_esp += 12; /* ret 8 */
}

void cryo_light_faces(void);

void sub_004013C5(void) {
    CryoNativeState in, got, want;
    uint32_t esp0, stk_n = 0x120u;
    uint32_t bit = MEM32(0xB90020);
    uint8_t *stk = NULL, *stk_mid = NULL, *bits = NULL, *bits_mid = NULL;
    const char *why = NULL;
    const uint32_t bit_n = 256u;
    if (cryo_native_on(0x004C8E20u)) { cryo_light_faces(); return; }     /* light_faces.c */
    if (!cryo_native_on(0x004013C5u)) { sub_004013C5__lifted(); return; }
    if (!cryo_native_verify(0x004013C5u)) { impl_004013C5(); return; }
    esp0 = g_esp;
    cryo_native_state_save(&in);
    if (esp0 >= stk_n) {
        stk = (uint8_t *)malloc(stk_n);
        stk_mid = (uint8_t *)malloc(stk_n);
        memcpy(stk, GPTR(esp0 - stk_n), stk_n);
    }
    if (bit) {
        bits = (uint8_t *)malloc(bit_n);
        bits_mid = (uint8_t *)malloc(bit_n);
        memcpy(bits, GPTR(bit), bit_n);
    }
    impl_004013C5();
    cryo_native_state_save(&got);
    if (stk) memcpy(stk_mid, GPTR(esp0 - stk_n), stk_n);
    if (bits) memcpy(bits_mid, GPTR(bit), bit_n);
    if (stk) memcpy(GPTR(esp0 - stk_n), stk, stk_n);
    if (bits) memcpy(GPTR(bit), bits, bit_n);
    cryo_native_state_restore(&in);
    sub_004013C5__lifted();
    cryo_native_state_save(&want);
    why = cryo_native_state_diff(&got, &want);
    if (!why && stk && memcmp(GPTR(esp0 - stk_n), stk_mid, stk_n) != 0) why = "stack";
    if (!why && bits && memcmp(GPTR(bit), bits_mid, bit_n) != 0) why = "bitset";
    cull_calls++;
    if (why) cull_mis++;
    cryo_native_report(0x004013C5u, cull_calls, cull_mis, why ? why : "match");
    free(stk); free(stk_mid); free(bits); free(bits_mid);
}
