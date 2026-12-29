/* The other two script interpreters; layout of an op and of its expression: script_cond.c, material_expr.c.
 *
 * 0x5C6860  cdecl (id, set defaults): runs a procedure.
 * 0x5B7410  cdecl (id, particle), al = 0 when the particle has to go: init and run events of the particles.
 *
 * As in script_stage.c a procedure with an op of the table `lifted_only_*` is left to the lifted body as a whole.
 */
#include "script_engine.h"

#define VA_RUN 0x005C6860u
#define VA_EVENT 0x005B7410u
#define PROC_SIZE 716u
#define PROC_STATE 0x298u           /* 0x10: switched off */
#define PROC_INSTEAD 0x2C8u         /* u16: run this one */
#define RESULT_3 0x087E19A4u        /* register 3, the loop counter */
#define DEPTH 0x08826D44u           /* vector of running procedures: data, capacity, size */
#define ARGUMENTS 0x0877D25Cu
#define CURRENT 0x0877D218u
#define FRAME_SCALE 0x0877C52Cu

extern void sub_005C6860__lifted(void);
extern void sub_005B7410__lifted(void);
extern void sub_00404E08(void);     /* vector push: ecx, (int *) */
extern void sub_00406F05(void);     /* else (op) */
extern void sub_00407BAD(void);     /* text ops (op) */
extern void sub_00407EF5(void);     /* text expression (op, destination) */
extern void sub_00408A76(void);
extern void sub_00409C37(void);     /* condition with an engine call (op), al */

extern void sub_0040621C(void);     /* text of an op (op) */
extern void sub_00406B7C(void);     /* console command (text, 0) */
extern void sub_0040A529(void);     /* console command (text) */
extern void sub_00409E44(void);
extern void sub_00404386(void);     /* place, offset: the offset is added to the place */
extern void sub_0040B424(void);     /* sprite at a place: material, place, vector at 0x6D9068, op + 4 */
extern void sub_0040463D(void);     /* new particle: kind, place, op + 4 */

#define R(a, b) [a ... b] = 1
static uint8_t lifted_only_run[353] = {
    R(1, 3), R(38, 46), R(48, 51), R(54, 55), [58] = 1, R(69, 70), R(72, 75), [89] = 1, R(150, 166), R(169, 183),
    R(258, 260), [264] = 1, R(269, 270), [338] = 1, [343] = 1
};
static uint8_t lifted_only_event[409] = {
    [39] = 1, [43] = 1, R(165, 166), [214] = 1, [254] = 1,
    [256] = 1, R(261, 262), R(264, 265), [267] = 1, [269] = 1, [272] = 1, [280] = 1, R(341, 344), [408] = 1
};
#undef R

/* Ops that are the same in both. 0: not one of them. */
static inline __attribute__((always_inline)) int common_op(uint32_t code, uint32_t op, uint32_t slot, uint32_t procedure, uint32_t mask)
{
    switch (code) {
    case 135: case 136: case 137: case 138: case 139: case 140: case 143: call_op(sub_00404692, op); return 1;
    case 144: value(op, slot, REGISTERS + (MEM32(op + 0x14) & mask) * 4u); return 1;
    case 145: value(op, slot, REGISTERS + ((uint32_t)to_int(loadf(REGISTERS + MEM32(op + 0x14) * 4u)) & mask) * 4u); return 1;
    case 146:
        push(STRINGS + MEM32(op + 0x14) * 100u);
        push(op);
        call(sub_00407EF5);
        g_esp += 8;
        return 1;
    case 147: value(op, slot, procedure + 0x50 + MEM32(op + 0x14) * 4u); return 1;
    case 148: value(op, slot, REGISTERS + ((uint32_t)to_int(loadf(procedure + 0x50 + MEM32(op + 0x14) * 4u)) & mask) * 4u); return 1;
    case 167: get_objectdata(op); return 1;
    case 168: set_objectdata(op); return 1;
    case 185: MEM32(slot) = MEM32(op + 4) - 1; return 1;
    case 186: {                                         /* loop */
        float left = (float)((double)loadf(RESULT_3) - 1.0);
        if (!(left > 0.5f)) left = 0.0f;            /* NaN ends the loop too */
        else MEM32(slot) = MEM32(op + 4) - 1;
        storef(RESULT_3, left);
        return 1;
    }
    case 193: if (!holds(op)) MEM32(slot) += MEM32(op + 8); return 1;
    case 200: engine_call(op); return 1;
    default: return 0;
    }
}

static inline int in_range(uint32_t op)
{
    float r = loadf(RESULT_1);
    return loadf(op + 12) <= r && loadf(op + 16) > r;
}

static void impl_run(uint32_t id, uint32_t defaults, uint32_t procedure)
{
    const uint32_t sp = g_esp, slot = sp - 0x20, before = MEM32(PARAMETERS);
    uint32_t saved[8] = { 0 };
    int have_saved = 0;
    int32_t i = 0;

    g_esp = sp - 0x40;
    if ((int32_t)MEM32(DEPTH + 8) < (int32_t)MEM32(DEPTH + 4)) {
        MEM32(MEM32(DEPTH) + MEM32(DEPTH + 8) * 4u) = id;
        MEM32(DEPTH + 8) += 1;
    } else {
        push(sp + 4);
        g_ecx = DEPTH;
        call(sub_00404E08);
    }
    storef(named(CURRENT), (float)(int32_t)id);
    MEM32(PARAMETERS) = procedure;
    if (defaults) {
        storef(named(0x0877D1CCu), 0.0f);
        storef(named(0x0877D1D0u), 0.0f);
        storef(named(0x0877D1C4u), 1.0f);
        storef(named(0x0877D1C8u), 1.0f);
        storef(named(0x0877D1E0u), 0.0f);
        storef(named(0x0877D1E4u), 0.0f);
        storef(named(0x0877D1D8u), 16.0f);
        storef(named(0x0877D1DCu), 16.0f);
        storef(named(0x0877D1C0u), 0.0f);
    }
    for (; i < (int32_t)MEM32(procedure + OP_COUNT); ++i) {
        uint32_t op = MEM32(procedure + PROC_OPS) + (uint32_t)i * OP_SIZE, code = MEM32(op);
        ++g_backedges;
        MEM32(slot) = (uint32_t)i;
        if (!common_op(code, op, slot, procedure, 0xFFFu)) switch (code) {
        case 142: current_shader(op); break;
        case 149: memcpy(GPTR(named(0x0877D1E4u)), GPTR(op + 12), 16); break;
        case 196:
            call_op(sub_0040621C, op);
            push(0);
            push(g_eax);
            call(sub_00406B7C);
            g_esp += 8;
            break;
        case 197:
            call_op(sub_0040621C, op);
            call_op(sub_0040A529, g_eax);
            break;
        case 346: case 347: case 348: case 349: case 350: case 351: case 352: MEM32(0x006DC88Cu) = code; break;
        case 184: {
            double least = (double)loadf(op + 12) + 0.009999999776482582;
            if ((double)loadf(op + 16) < least) storef(op + 16, (float)least);
            if (!in_range(op)) MEM32(slot) += MEM32(op + 8);
            break;
        }
        case 191:
            call_op(sub_00409C37, op);
            if ((g_eax & 0xFFu) == 0) MEM32(slot) += MEM32(op + 8);
            break;
        case 192: call_op(sub_00406F05, op); break;
        case 194: goto done;
        case 198: case 199:
            run_procedure(op, 1);
            if (have_saved) memcpy(GPTR(named(ARGUMENTS)), saved, sizeof saved);
            have_saved = 0;
            break;
        case 201:
            have_saved = 1;
            memcpy(saved, GPTR(named(ARGUMENTS)), sizeof saved);
            break;
        case 202:
            have_saved = 0;
            memcpy(GPTR(named(ARGUMENTS)), saved, sizeof saved);
            break;
        case 203: call_op(sub_00407BAD, op); break;
        case 204: call_op(sub_00408A76, op); break;
        case 205: MEM32(procedure + PROC_STATE) |= 0x10u; break;
        default: break;
        }
        i = (int32_t)MEM32(slot);
    }
done:
    MEM32(DEPTH + 8) -= 1;
    storef(named(CURRENT), (float)(int32_t)id);
    MEM32(PARAMETERS) = before;
    g_esp = sp + 4;
    yield_point();
}

void sub_005C6860(void)
{
    uint32_t id = MEM32(g_esp + 4), procedure;
    if (!cryo_native_on(VA_RUN)) { sub_005C6860__lifted(); return; }
    procedure = MEM32(PROCEDURES) + id * PROC_SIZE;
    if ((int32_t)id <= 0 || (MEM8(procedure + PROC_STATE) & 0x10u)) {
        g_esp += 4;
        return;
    }
    if (MEM16(procedure + PROC_INSTEAD) != 0 || !supported(procedure, lifted_only_run, sizeof lifted_only_run, "5C6860")) {
        sub_005C6860__lifted();
        return;
    }
    impl_run(id, MEM32(g_esp + 8), procedure);
}

static inline void result_to(uint32_t op, uint32_t slot, uint32_t to)
{
    value(op, slot, RESULT_1);
    storef(to, loadf(RESULT_1));
}

/* Did a period of the particle end in this step? Without a period: always. */
static inline int period_over(uint32_t it, int32_t period)
{
    int32_t age = (int32_t)MEM32(it + 100);
    return period == 0 || (int32_t)((int64_t)(int32_t)((uint32_t)age - MEM32(0x0877C520u)) / period) != (int32_t)((int64_t)age / period);
}

/* The place of the particle and the offset of the procedure, in `at`. */
static inline void place_of(uint32_t it, uint32_t offset, uint32_t at)
{
    memmove(GPTR(at), GPTR(it + 24), 12);
    push(offset);
    push(at);
    call(sub_00404386);
    g_esp += 8;
}

static inline void push_xyz(uint32_t from) { for (uint32_t k = 12; k; k -= 4) push(MEM32(from + k - 4)); }

/* As many new particles as the register says, at least one; they inherit three fields. */
static void emit(uint32_t op, uint32_t it, uint32_t offset, uint32_t at)
{
    int32_t n = to_int(loadf(named(0x0877D0ACu)));
    uint32_t first = MEM32(0x01BC0E84u);
    place_of(it, offset, at);
    for (n = n ? n : 1; n > 0; --n) {
        push(op + 4);
        push_xyz(at);
        push(MEM32(op + 0x1C));
        call(sub_0040463D);
        g_esp += 20;
    }
    for (int32_t k = (int32_t)first; k < (int32_t)MEM32(0x01BC0E84u); ++k) {
        static const uint8_t field[3] = { 0xE0, 0xE4, 0xD4 };
        for (int f = 0; f < 3; ++f) MEM32(MEM32(PARTICLES) + (uint32_t)k * 0x114u + field[f]) = MEM32(it + field[f]);
    }
    storef(named(0x0877D0ACu), 1.0f);
}

static inline void add_to(uint32_t op, uint32_t slot, uint32_t to)
{
    value(op, slot, RESULT_1);
    storef(to, loadf(RESULT_1) + loadf(to));
}

static void impl_event(uint32_t procedure, uint32_t it)
{
    const uint32_t sp = g_esp, slot = sp - 0x20, scratch = sp - 0x1C, offset = sp - 0x18, at = sp - 0xC, before = MEM32(PARAMETERS);
    uint32_t stays = 1;
    int32_t period = 0;
    int32_t i = 0;

    g_esp = sp - 0x40;
    MEM32(PARAMETERS) = procedure;
    MEM32(SHADER) = 0xFFFFFFFFu;
    for (uint32_t k = 0; k < 12; k += 4) MEM32(offset + k) = 0;
    for (; i < (int32_t)MEM32(procedure + OP_COUNT); ++i) {
        uint32_t op = MEM32(procedure + PROC_OPS) + (uint32_t)i * OP_SIZE, code = MEM32(op);
        ++g_backedges;
        MEM32(slot) = (uint32_t)i;
        if (!common_op(code, op, slot, procedure, 0xFFFFFFFFu)) switch (code) {
        case 142: MEM32(SHADER) = MEM32(op + 4) ? MEM32(op + 4) : find(SHADERS, MEM32(op + 0x1C), 0, 0); break;
        case 184: if (!in_range(op)) MEM32(slot) += MEM32(op + 8); break;
        case 194: stays = 0; goto done;
        case 195: MEM32(it + 100) = MEM32(it + 104) = 0xFFFFFFFFu; break;
        case 198: case 199: run_procedure(op, 1); break;
        case 80: call(sub_00409E44); MEM32(it + 8) = g_eax; break;
        case 115: MEM32(it + 4) |= 2u; break;
        case 129: MEM32(it + 4) |= 4u; break;
        case 130: MEM32(it + 4) |= 8u; break;
        case 131: MEM32(it + 4) |= 0x20u; break;
        case 196:
            push(0);
            push(MEM32(op + 0x1C));
            call(sub_00406B7C);
            g_esp += 8;
            break;
        case 197: call_op(sub_0040A529, MEM32(op + 0x1C)); break;
        case 221: add_to(op, slot, it + 24); break;
        case 222: add_to(op, slot, it + 28); break;
        case 223: add_to(op, slot, it + 32); break;
        case 224: for (uint32_t k = 0; k < 12; k += 4) MEM32(offset + k) = MEM32(op + 12 + k); break;
        case 225: for (uint32_t k = 0; k < 12; k += 4) MEM32(0x0877E444u + k) = MEM32(op + 12 + k); break;
        case 226: value(op, slot, it + 48); break;
        case 227: value(op, slot, it + 52); break;
        case 228: value(op, slot, it + 56); break;
        case 257:                                       /* times a second */
            period = loadf(op + 12) > loadf(0x0067A35Cu) ? to_int((float)(1000.0 / (double)loadf(op + 12))) : 0;
            break;
        case 258:
            if (!period_over(it, period)) break;
            place_of(it, offset, at);
            push(op + 4);
            push_xyz(0x006D9068u);
            push_xyz(at);
            push(MEM32(op + 0x1C));
            call(sub_0040B424);
            g_esp += 32;
            break;
        case 259: if (period_over(it, period)) emit(op, it, offset, at); break;
        case 206: {                                     /* lifetime, ms */
            int32_t ms;
            value(op, slot, RESULT_1);
            ms = to_int((float)((double)loadf(RESULT_1) * 1000.0));
            MEM32(it + 104) = ms ? (uint32_t)ms : 0xFFFFFFFFu;
            break;
        }
        case 207:                                       /* 2dsize */
            result_to(op, slot, it + 80);
            MEM32(it + 72) = MEM32(it + 76) = MEM32(it + 80);
            break;
        case 208: result_to(op, slot, it + 72); break;
        case 209: result_to(op, slot, it + 76); break;
        case 210: result_to(op, slot, it + 80); break;
        case 211: value(op, slot, it + 84); break;
        case 212: value(op, slot, it + 88); break;
        case 213: value(op, slot, it + 92); break;
        case 215:
            for (uint32_t k = 0; k < 12; k += 4) MEM32(it + 36 + k) = MEM32(op + 12 + k);
            break;
        case 216: value(op, slot, it + 36); break;
        case 217: value(op, slot, it + 40); break;
        case 218: value(op, slot, it + 44); break;
        case 220:
            for (uint32_t k = 0; k < 12; k += 4) storef(it + 24 + k, loadf(op + 12 + k) + loadf(it + 24 + k));
            break;
        case 273:                                       /* gravitation */
            storef(scratch, 0.0f);
            value(op, slot, scratch);
            storef(it + 40, (float)((double)loadf(it + 40) - (double)loadf(FRAME_SCALE) * (double)loadf(scratch) * 128.0));
            break;
        case 274: case 275: case 276: MEM32(0x0877C70Cu) = code; break;
        case 277:
            MEM32(0x0877C718u) = MEM32(op + 12);
            MEM32(0x0877C714u) = MEM32(op + 16);
            MEM32(0x0877C710u) = MEM32(op + 20);
            break;
        case 279: MEM32(it + 4) |= 1u; break;           /* $postwaterrender */
        case 339: case 340: {
            uint32_t to = it + (code == 339 ? 36u : 44u);
            storef(to, (float)((double)loadf(to) - 128.0 * ((double)loadf(op + 12) * (double)loadf(FRAME_SCALE))));
            break;
        }
        default: break;
        }
        i = (int32_t)MEM32(slot);
    }
done:
    MEM32(PARAMETERS) = before;
    g_eax = stays;
    g_esp = sp + 4;
    yield_point();
}

void sub_005B7410(void)
{
    uint32_t id = MEM32(g_esp + 4), procedure;
    if (!cryo_native_on(VA_EVENT)) { sub_005B7410__lifted(); return; }
    procedure = MEM32(PROCEDURES) + id * PROC_SIZE;
    if (id == 0 || MEM32(procedure + OP_COUNT) == 0 || (MEM8(procedure + PROC_STATE) & 0x10u)) {
        g_eax = 0;
        g_esp += 4;
        return;
    }
    if (!supported(procedure, lifted_only_event, sizeof lifted_only_event, "5B7410")) {
        sub_005B7410__lifted();
        return;
    }
    impl_event(procedure, MEM32(g_esp + 8));
}
