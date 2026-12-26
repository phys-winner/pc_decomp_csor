/* Render-stage scripts, body 0x5C9370: cdecl (id, procedure, set defaults).
 *
 * Every particle and every drawn material stage runs one of these op lists (48 bytes per op, layout in script_cond.c and
 * material_expr.c). The loop, the expressions, the conditions and the plain state ops are done here, engine calls go to the
 * same functions as before. A procedure with an op of `lifted_only` (textures, stage-local state) is left to the lifted
 * body as a whole, because those ops share locals.
 */
#include "script_engine.h"

#define VA 0x005C9370u
#define SPRITE 0x006DCB78u          /* object being drawn */
#define SIZE_X 0x006DCB94u
#define SIZE_Y 0x006DCB98u
#define SIZE_Z 0x006DCB9Cu

/* RECOMP_ICALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;
extern void sub_005C9370__lifted(void);
extern void sub_00402F7C(void);     /* light at a point: ecx, (float[4], float[3], radius) */
extern void sub_004033F0(void);     /* default render state */
extern void sub_0040798C(void);     /* draw a sprite (pos, size x, size y, r, g, b, a) */

/* 1 = the lifted body has to run the procedure. Codes that the lifted switch ignores are 0 like the native ones. */
#define R(a, b) [a ... b] = 1
#define LIFTED_ONLY \
    R(57, 58), R(61, 62), R(83, 88), R(96, 99), \
    R(105, 105), R(127, 128), R(159, 161), R(169, 170), \
    R(230, 232)
static uint8_t lifted_only[353] = { LIFTED_ONLY, [132] = 1 };
static uint8_t lifted_only_later[353] = { LIFTED_ONLY };       /* 132 works in the first finished run of a procedure only */
#undef LIFTED_ONLY
#undef R

/* color_r / g / b / alpha: 0..255 in the register, 0..1 in the state. */
static inline void colour(uint32_t op, uint32_t slot, uint32_t reg, uint32_t state)
{
    float v;
    value(op, slot, named(reg));
    v = loadf(named(reg));
    if (0.0f > v) v = 0.0f;
    else if (!(255.0f > v)) v = 255.0f;
    storef(named(reg), v);
    storef(state, v / 255.0f);
}

extern void sub_00407C66(void);     /* text, buffer, flags: name and flags of a texture */
extern void sub_00404B65(void);     /* thiscall (name, int *number): the texture */

/* The texture named by the op; its number goes to `number`. */
static uint32_t texture(uint32_t op, uint32_t number)
{
    const uint32_t sp = g_esp, name = sp - 0x104;
    g_esp = name;
    push(op + 8);
    push(name);
    push(MEM32(op + 0x1C));
    call(sub_00407C66);
    g_esp += 12;
    push(number);
    push(name);
    g_ecx = 0x006BA460u;
    call(sub_00404B65);
    g_esp = sp;
    return g_eax;
}

extern void sub_00403E54(void);     /* (name, int *number): number of a texture */
extern void sub_0040A6EB(void);     /* ecx = 0x6BAF08: something with flags at +0x8C */
extern void sub_00405B50(void);     /* al / eax = 1: water reflections on */
extern void sub_00409CAF(void);     /* (argb) */

#define PASS 0x006BAFD0u            /* flags of the pass being drawn */

/* The texture that an op names: looked up in the first run. */
static inline uint32_t map(uint32_t op)
{
    if (MEM32(op + 4) == 0) {
        push(op + 4);
        push(MEM32(op + 0x1C));
        g_ecx = 0x006BA238u;
        call(sub_00403E54);
    }
    return MEM32(op + 4);
}

/* In use; `flags`: 0x2000 after op 30. */
static inline void mark(uint32_t number, uint32_t flags)
{
    uint32_t at = number * 272u + MEM32(0x006BA24Cu) + 0x108u;
    MEM32(at) = (MEM32(at) & ~0x20u) | flags;
}

/* Draw with another material. */
static inline void other_material(uint32_t op)
{
    if (MEM32(op + 4) == 0) MEM32(op + 4) = find(0x0877E148u, MEM32(op + 0x1C), 0, 0);
    MEM32(0x006DCAECu) = MEM32(0x006DCAE8u);
    MEM32(0x006DCAE8u) = MEM32(op + 4);
}

/* fistp of a 64-bit integer with truncation, low half */
static inline uint32_t low_int(float v) { return v > -9.2233720e18f && v < 9.2233720e18f ? (uint32_t)(int64_t)v : 0u; }

/* A state = expression * wave register * factor. */
static inline void scroll(uint32_t op, uint32_t slot, uint32_t state, uint32_t wave, double factor)
{
    value(op, slot, state);
    storef(state, (float)((double)loadf(named(wave)) * factor * (double)loadf(state)));
}

/* Ops 57, 58, 61 and 62 (animated textures) set locals that 13 to 27 use. Procedures with them run lifted, so those locals
 * keep their first values here: no blend between two pictures and no op to skip. */
static void impl_005C9370(void)
{
    const uint32_t procedure = MEM32(g_esp + 8), sp = g_esp;
    const uint32_t slot = sp - 0x20, scratch = sp - 0x1C, light = sp - 0x18;   /* op index, float, float[4] */
    int32_t i = 0;
    uint32_t flags = 0, number;

    g_esp = sp - 0x40;
    if (MEM8(sp + 12)) call(sub_004033F0);
    for (; i < (int32_t)MEM32(procedure + OP_COUNT); ++i) {
        uint32_t op = MEM32(procedure + PROC_OPS) + (uint32_t)i * OP_SIZE;
        ++g_backedges;
        MEM32(slot) = (uint32_t)i;
        switch (MEM32(op)) {
        case 36:                                        /* another material, only in the pass that asks for it */
            if (!(MEM32(0x006BAFD0u) & 0x2000u)) break;
            if (MEM32(op + 0x1C)) {
                if (MEM32(op + 4) == 0) MEM32(op + 4) = find(0x0877E148u, MEM32(op + 0x1C), 0, 0);
                MEM32(0x006DCAECu) = MEM32(0x006DCAE8u);
                MEM32(0x006DCAE8u) = MEM32(op + 4);
            }
            storef(0x08826B58u, MEM32(MEM32(0x006DC890u) + 0x174) == 0x15A || MEM32(0x006DC88Cu) == 0x15A ? 1.0f : 0.0f);
            break;
        case 4: case 5: case 6: case 7: case 8: case 9: case 10: case 11: case 12:
            number = map(op);
            MEM32(0x006DD564u + (MEM32(op) - 4) * 4u) = number;
            mark(number, flags);
            break;
        case 13:                                        /* the picture, with a second one to blend to */
            number = map(op);
            MEM32(0x006DC828u) = MEM32(op + 8);
            MEM32(0x006DC824u) = number;
            mark(number, flags);
            if (MEM32(op + 8)) mark(MEM32(op + 8), flags);
            if (MEM32(PASS) & 0x800u) {
                if (MEM32(0x006DC874u) == 0) {
                    MEM32(0x08826B54u) = MEM32(0x08826B50u);
                    MEM32(0x006DC874u) = MEM32(0x006DC824u);
                    MEM32(0x006DC878u) = MEM32(0x006DC828u);
                }
                if (MEM32(0x006DC87Cu) == 0) {
                    MEM32(0x08826B58u) = MEM32(0x08826B50u);
                    MEM32(0x006DC87Cu) = MEM32(0x006DC824u);
                    MEM32(0x006DC880u) = MEM32(0x006DC828u);
                }
            }
            break;
        case 14: number = map(op); MEM32(0x006DC828u) = number; mark(number, flags); break;
        case 15: case 16: case 17: case 18: case 19: case 20: case 21:
            number = map(op);
            MEM32(0x006DC82Cu + (MEM32(op) - 15) * 4u) = number;
            break;
        case 22: number = map(op); MEM32(0x006DC874u) = number; MEM32(0x006DC878u) = MEM32(op + 8); break;
        case 23: number = map(op); MEM32(0x006DC87Cu) = number; MEM32(0x006DC880u) = MEM32(op + 8); break;
        case 24: number = map(op); MEM32(0x006DC868u) = number; break;
        case 25: number = map(op); MEM32(0x006DC884u) = number; break;
        case 26: number = map(op); MEM32(0x006DC86Cu) = number; break;
        case 27:
            if (!(MEM32(PASS) & 0x400000u)) break;
            number = map(op);
            MEM32(0x006DC824u) = number;
            MEM32(0x006DC828u) = 0xFFFFFFFFu;
            mark(number, flags);
            break;
        case 28: number = map(op); MEM32(0x006DC870u) = number; mark(number, flags); break;
        case 30: flags |= 0x2000u; break;
        case 31: case 32:
            if (!(MEM32(PASS) & 0x800u)) break;
            g_ecx = 0x006BAF08u;
            call(sub_0040A6EB);
            if (((MEM32(g_eax + 0x8C) & 0x4000u) != 0) == (MEM32(op) == 32)) other_material(op);
            break;
        case 33: if (MEM32(PASS) & 0x2000000u) other_material(op); break;
        case 34: if (MEM32(PASS) & 0x4000000u) other_material(op); break;
        case 35: if (MEM32(PASS) & 0x100u) other_material(op); break;
        case 37:
            call(sub_00405B50);
            if (g_eax == 1 && (MEM32(PASS) & 0x70000u)) other_material(op);
            break;
        case 54: case 55:                               /* on / off for the device, noted for the end of the material */
            push(0.5f < loadf(op + 12));
            g_ecx = MEM32(0x006DC890u);
            RECOMP_ICALL(MEM32(MEM32(g_ecx) + (MEM32(op) == 54 ? 0xFCu : 0xF0u)));
            MEM8(MEM32(op) == 54 ? 0x006DCB51u : 0x006DCB50u) = 1;
            break;
        case 63: scroll(op, slot, 0x08826AF8u, 0x0877DF10u, (double)0.01f); break;
        case 64: scroll(op, slot, 0x08826AECu, 0x0877DF08u, 1.0); break;
        case 65: scroll(op, slot, 0x08826AF0u, 0x0877DF08u, 1.0); break;
        case 66: scroll(op, slot, 0x08826AF4u, 0x0877DF0Cu, 1.0); break;
        case 67:
            value(op, slot, 0x08826AFCu);
            storef(0x08826AFCu, (float)((double)loadf(named(0x0877DFD4u)) * (double)loadf(0x08826AFCu) * 0.0625));
            break;
        case 69: case 70:                               /* colour: registers 0..255, state 0..1 */
            if (MEM32(op) == 70 && MEM8(MEM32(op + 0x1C)) == '\\') {
                MEM32(slot) += 1;
                call_op(sub_00404692, MEM32(procedure + PROC_OPS) + MEM32(slot) * OP_SIZE);
                MEM32(named(0x0877D080u)) = MEM32(RESULT_1);
                MEM32(named(0x0877D084u)) = MEM32(RESULT_1);
                MEM32(named(0x0877D088u)) = MEM32(RESULT_1);
            } else {
                MEM32(named(0x0877D088u)) = MEM32(op + 12);
                MEM32(named(0x0877D084u)) = MEM32(op + 16);
                MEM32(named(0x0877D080u)) = MEM32(op + 20);
                if (MEM32(op) == 69) MEM32(named(0x0877D07Cu)) = MEM32(op + 24);
            }
            storef(0x08826AC0u, loadf(named(0x0877D088u)) / 255.0f);
            storef(0x08826AC4u, loadf(named(0x0877D084u)) / 255.0f);
            storef(0x08826AC8u, loadf(named(0x0877D080u)) / 255.0f);
            break;
        case 71:
            storef(0x08826B28u, loadf(op + 12) / 255.0f);
            storef(0x08826B2Cu, loadf(op + 16) / 255.0f);
            storef(0x08826B30u, loadf(op + 20) / 255.0f);
            break;
        case 117: {
            uint32_t a = low_int(loadf(named(0x0877D07Cu))), r = low_int(loadf(named(0x0877D088u)));
            uint32_t g = low_int(loadf(named(0x0877D084u))), b = low_int(loadf(named(0x0877D080u)));
            push(((((a << 8) | r) << 8 | g) << 8) | b);
            call(sub_00409CAF);
            g_esp += 4;
            break;
        }
        case 39:
            if (MEM32(op + 4) == 0) texture(op, op + 4);
            MEM32(0x006DCB7Cu) = MEM32(op + 4) * 0x8E5Cu + MEM32(0x006BA474u);
            break;
        case 40:
            MEM32(scratch) = 0;
            MEM32(0x006DCB7Cu) = texture(op, scratch);
            break;
        case 145: value(op, slot, REGISTERS + (uint32_t)to_int(loadf(REGISTERS + MEM32(op + 0x14) * 4u)) * 4u); break;
        case 219: storef(0x08826B60u, loadf(named(0x0877E04Cu)) * loadf(op + 12)); break;
        case 346: case 347: case 348: case 349: case 350: case 351: case 352: MEM32(0x006DC88Cu) = MEM32(op); break;
        case 72: colour(op, slot, 0x0877D088u, 0x08826AC0u); break;
        case 73: colour(op, slot, 0x0877D084u, 0x08826AC4u); break;
        case 74: colour(op, slot, 0x0877D080u, 0x08826AC8u); break;
        case 75: colour(op, slot, 0x0877D07Cu, 0x08826ACCu); break;
        case 76: if (loadf(0x006DC980u) != 0.0f) colour(op, slot, 0x0877D07Cu, 0x08826ACCu); break;   /* alpha of ... in some passes only */
        case 77: value(op, slot, 0x08826B34u); storef(0x08826B34u, loadf(0x08826B34u) / 255.0f); break;
        case 78: if (MEM32(PASS) & 0x00400000u) colour(op, slot, 0x0877D07Cu, 0x08826ACCu); break;
        case 79:                                        /* 2dscale */
            if (MEM8(MEM32(op + 0x1C)) == '\\') {       /* one wave op per axis follows */
                static const uint32_t size[3] = { SIZE_X, SIZE_Y, SIZE_Z };
                for (uint32_t axis = 0; axis < 3; ++axis) {
                    if (axis == 0 || MEM8(MEM32(op + 0x1C) + axis) == '\\') {
                        MEM32(slot) += 1;
                        call_op(sub_00404692, MEM32(procedure + PROC_OPS) + MEM32(slot) * OP_SIZE);
                    }
                    storef(size[axis], loadf(size[axis]) * loadf(RESULT_1));
                }
            } else {
                float scale;
                MEM32(scratch) = MEM32(op + 12);
                value(op, slot, scratch);
                scale = loadf(scratch);
                storef(SIZE_X, loadf(SIZE_X) * scale);
                storef(SIZE_Y, scale * loadf(SIZE_Y));
                storef(SIZE_Z, loadf(SIZE_X));
            }
            break;
        case 81:                                        /* color_world */
            storef(scratch, 1.0f);
            if (MEM32(op + 0x1C)) value(op, slot, scratch);
            if (MEM32(SPRITE)) {
                pushf((float)((double)loadf(MEM32(SPRITE) + 0x60) + 32.0));
                push(0x006DCB60u);
                push(light);
                g_ecx = 0x006BAF08u;
                call(sub_00402F7C);
                memmove(GPTR(MEM32(SPRITE) + 0x84), GPTR(g_eax), 16);
                MEM32(MEM32(SPRITE) + 0xA4) = MEM32(scratch);
            }
            break;
        case 82: value(op, slot, 0x08826B38u); break;
        case 100: value(op, slot, 0x08826AB0u); break;
        case 101: value(op, slot, 0x08826AB4u); break;
        case 103: value(op, slot, 0x08826A8Cu); break;
        case 104: value(op, slot, 0x08826A98u); break;
        case 106: storef(0x08826B00u, loadf(op + 0xC)); storef(0x08826B04u, loadf(op + 0x10)); break;     /* pairs of the texture transforms */
        case 107: storef(0x08826B20u, loadf(op + 0xC) * loadf(0x006DCB34u)); storef(0x08826B24u, loadf(op + 0x10) * loadf(0x006DCB38u)); break;
        case 108: storef(0x08826B08u, loadf(op + 0xC)); storef(0x08826B0Cu, loadf(op + 0x10)); break;
        case 109: storef(0x08826B10u, loadf(op + 0xC) * loadf(0x08826B10u)); storef(0x08826B14u, loadf(op + 0x10) * loadf(0x08826B14u)); break;
        case 110: storef(0x08826B18u, loadf(op + 0xC)); storef(0x08826B1Cu, loadf(op + 0x10)); break;
        case 126: {                                     /* render_sprite */
            uint32_t sprite = MEM32(SPRITE);
            if (sprite) storef(sprite + 0x60, (float)(((double)loadf(SIZE_Y) + (double)loadf(SIZE_X)) * 0.5));
            pushf(loadf(named(0x0877D07Cu)) / 255.0f);
            pushf(loadf(named(0x0877D080u)) / 255.0f);
            pushf(loadf(named(0x0877D084u)) / 255.0f);
            pushf(loadf(named(0x0877D088u)) / 255.0f);
            pushf(loadf(SIZE_Y));
            pushf(loadf(SIZE_X));
            push(0x006DCB54u);
            call(sub_0040798C);
            g_esp += 28;
            break;
        }
        case 135: case 136: case 137: case 138: case 139: case 140: case 143: call_op(sub_00404692, op); break;
        case 142: current_shader(op); break;
        case 144: value(op, slot, REGISTERS + MEM32(op + 0x14) * 4u); break;
        case 167: get_objectdata(op); break;
        case 168: set_objectdata(op); break;
        case 193:
            if (!holds(op)) MEM32(slot) += MEM32(op + 8) ? MEM32(op + 8) : 1u;
            break;
        case 194: goto done;
        case 198: case 199: run_procedure(op, 0); break;
        case 200: engine_call(op); break;
        case 208: value(op, slot, SIZE_X); break;
        case 209: value(op, slot, SIZE_Y); break;
        case 210: value(op, slot, SIZE_Z); break;
        default: break;
        }
        i = (int32_t)MEM32(slot);
    }
done:
    MEM32(procedure + PROC_FLAGS) |= 1u;
    MEM32(SHADER) = 0xFFFFFFFFu;
    g_esp = sp + 4;
    yield_point();
}

void sub_005C9370(void)
{
    uint32_t procedure = MEM32(g_esp + 8);
    if (!cryo_native_on(VA) || procedure == 0 || MEM32(procedure + OP_COUNT) == 0 ||
        !supported(procedure, MEM8(procedure + PROC_FLAGS) & 1u ? lifted_only_later : lifted_only, sizeof lifted_only, "5C9370")) {
        sub_005C9370__lifted();
        return;
    }
    impl_005C9370();
}
