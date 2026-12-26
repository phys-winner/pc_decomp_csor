/* Direct3DCreate9 for the static import. Shader model 4 draws through the
 * native Direct3D 10 renderer (OpenGL ES and Vulkan). This object only has to
 * answer the COM probes the executable still makes. It does not draw. */
#include "host.h"
#include "com.h"
#include <stdlib.h>
#include <string.h>

#define D3DERR_INVALIDCALL_ 0x8876086Au

static void_com_object *factory;
static void_com_object *device_obj;
static void_com_object *dummy;

static void owned_destroy(void_com_object *object)
{
    if (object == factory) factory = NULL;
    if (object == device_obj) device_obj = NULL;
    if (object == dummy) dummy = NULL;
    free(object);
}

static uint32_t wrap_new(void_com_class *cls, void_com_object **slot)
{
    void_com_object *object = (void_com_object *)calloc(1, sizeof *object);
    uint32_t guest;
    if (!object) return 0;
    object->destroy = owned_destroy;
    guest = void_com_wrap(object, cls, 0);
    *slot = object;
    return guest;
}

static uint32_t dummy_guest(void)
{
    if (dummy && dummy->guest) return dummy->guest;
    return wrap_new(&(void_com_class){0}, &dummy);
}

static void res_qi(void)
{
    void_com_object *object = void_com_host(ARG(0));
    if (ARG(2) && void_vm_writable(ARG(2), 4)) {
        MEM32(ARG(2)) = object->guest;
        void_com_addref(object);
        g_eax = 0;
    } else g_eax = 0x80004002u;
    g_esp += 16;
}
static void res_add(void)
{
    g_eax = void_com_addref(void_com_host(ARG(0)));
    g_esp += 8;
}
static void res_rel(void)
{
    g_eax = void_com_release(void_com_host(ARG(0)));
    g_esp += 8;
}
static const void_fn res_methods[] = { res_qi, res_add, res_rel };
static void_com_class res_class = { "IDirect3DResource9", 3, res_methods, 0 };

static uint32_t ensure_dummy(void)
{
    uint32_t guest = dummy && dummy->guest ? dummy->guest : wrap_new(&res_class, &dummy);
    return guest;
}

static int dimension(const char *name, int fallback)
{
    const char *text = getenv(name);
    int value = text ? atoi(text) : 0;
    return value > 0 ? value : fallback;
}

static void fill_mode(uint8_t *mode)
{
    uint32_t *w = (uint32_t *)mode;
    memset(mode, 0, 16);
    w[0] = (uint32_t)dimension("UT3_RENDER_WIDTH", 1280);
    w[1] = (uint32_t)dimension("UT3_RENDER_HEIGHT", 720);
    w[2] = 60;
    w[3] = 22; /* D3DFMT_X8R8G8B8 */
}

static void fill_caps(uint8_t *caps)
{
    uint32_t *w = (uint32_t *)caps;
    float wide = 1.0e10f;
    memset(caps, 0, 304);
    w[0] = 1;             /* D3DDEVTYPE_HAL */
    w[20 / 4] = 0x80000001u;
    w[28 / 4] = 0x00010000u;
    w[88 / 4] = 4096;
    w[92 / 4] = 4096;
    w[96 / 4] = 2048;
    w[108 / 4] = 16;
    memcpy(caps + 112, &wide, 4);
    w[148 / 4] = 8;
    w[152 / 4] = 8;
    w[180 / 4] = 0xFFFFFFu;
    w[184 / 4] = 0xFFFFFFu;
    w[188 / 4] = 8;
    w[192 / 4] = 255;
    w[196 / 4] = 0xFFFE0300u; /* vs_3_0 */
    w[200 / 4] = 256;
    w[204 / 4] = 0xFFFF0300u; /* ps_3_0 */
    w[240 / 4] = 4;
    w[296 / 4] = 512;
    w[300 / 4] = 512;
}

/* kind: 0 ok, 1 write a dummy object, 2 caps, 3 display mode, 4 the factory, 5 zero a dword. */
static uint32_t d3d9_device(unsigned slot, int nargs, int kind)
{
    static uint8_t seen[128];
    uint32_t last = nargs > 0 ? ARG(nargs) : 0;
    if (slot < 128 && !seen[slot]) {
        seen[slot] = 1;
        void_log("[d3d9] device method %u (drawing stays on the native Direct3D 10 renderer)", slot);
    }
    if (kind == 4 && factory && last && void_vm_writable(last, 4)) {
        MEM32(last) = factory->guest;
        void_com_addref(factory);
    } else if (kind == 1 && last && void_vm_writable(last, 4)) {
        MEM32(last) = ensure_dummy();
    } else if (kind == 2 && last && void_vm_writable(last, 304)) {
        fill_caps((uint8_t *)GPTR(last));
    } else if (kind == 3 && last && void_vm_writable(last, 16)) {
        fill_mode((uint8_t *)GPTR(last));
    } else if (kind == 5 && last && void_vm_writable(last, 4)) {
        MEM32(last) = 0;
    }
    return 0;
}

#define DEV(slot, nargs, kind) \
    static void dev_##slot(void) { \
        g_eax = d3d9_device(slot, nargs, kind); \
        g_esp += 4u + 4u * ((nargs) + 1u); \
    }

static void dev_qi(void) { res_qi(); }
static void dev_add(void) { res_add(); }
static void dev_rel(void) { res_rel(); }

DEV(3, 0, 0) DEV(4, 0, 0) DEV(5, 0, 0)
DEV(6, 1, 4) DEV(7, 1, 2) DEV(8, 2, 3) DEV(9, 1, 5)
DEV(10, 3, 0) DEV(11, 3, 0) DEV(12, 1, 0)
DEV(13, 2, 1) DEV(14, 2, 1) DEV(15, 0, 0)
DEV(16, 1, 0) DEV(17, 4, 0) DEV(18, 4, 1)
DEV(19, 2, 0) DEV(20, 1, 0) DEV(21, 3, 0) DEV(22, 2, 5)
DEV(23, 8, 1) DEV(24, 9, 1) DEV(25, 7, 1) DEV(26, 6, 1) DEV(27, 6, 1)
DEV(28, 8, 1) DEV(29, 8, 1)
DEV(30, 4, 0) DEV(31, 2, 0) DEV(32, 2, 0) DEV(33, 2, 0) DEV(34, 5, 0) DEV(35, 3, 0)
DEV(36, 6, 1) DEV(37, 2, 0) DEV(38, 2, 1) DEV(39, 1, 0) DEV(40, 1, 1)
DEV(41, 0, 0) DEV(42, 0, 0) DEV(43, 6, 0)
DEV(44, 2, 0) DEV(45, 2, 5) DEV(46, 2, 0) DEV(47, 1, 0) DEV(48, 1, 5)
DEV(49, 1, 0) DEV(50, 1, 5) DEV(51, 2, 0) DEV(52, 2, 5) DEV(53, 2, 0) DEV(54, 2, 5)
DEV(55, 2, 0) DEV(56, 2, 5) DEV(57, 2, 0) DEV(58, 2, 5)
DEV(59, 2, 1) DEV(60, 0, 0) DEV(61, 1, 1) DEV(62, 1, 0) DEV(63, 1, 5)
DEV(64, 2, 5) DEV(65, 2, 0) DEV(66, 3, 5) DEV(67, 4, 0) DEV(68, 3, 5) DEV(69, 4, 0)
DEV(70, 1, 5) DEV(71, 2, 0) DEV(72, 2, 5) DEV(73, 1, 0) DEV(74, 1, 5)
DEV(75, 1, 0) DEV(76, 1, 5) DEV(77, 1, 0) DEV(78, 0, 0) DEV(79, 1, 0) DEV(80, 0, 0)
DEV(81, 3, 0) DEV(82, 5, 0) DEV(83, 4, 0) DEV(84, 8, 0) DEV(85, 6, 0)
DEV(86, 2, 1) DEV(87, 1, 0) DEV(88, 1, 1) DEV(89, 1, 0) DEV(90, 1, 5)
DEV(91, 2, 1) DEV(92, 1, 0) DEV(93, 1, 1)
DEV(94, 3, 0) DEV(95, 3, 0) DEV(96, 3, 0) DEV(97, 3, 0) DEV(98, 3, 0) DEV(99, 3, 0)
DEV(100, 4, 0) DEV(101, 4, 5) DEV(102, 2, 0) DEV(103, 2, 5)
DEV(104, 1, 0) DEV(105, 1, 1) DEV(106, 2, 1) DEV(107, 1, 0) DEV(108, 1, 1)
DEV(109, 3, 0) DEV(110, 3, 0) DEV(111, 3, 0) DEV(112, 3, 0) DEV(113, 3, 0) DEV(114, 3, 0)
DEV(115, 3, 0) DEV(116, 3, 0) DEV(117, 1, 0) DEV(118, 2, 1)

static const void_fn dev_methods[] = {
    dev_qi, dev_add, dev_rel,
    dev_3, dev_4, dev_5, dev_6, dev_7, dev_8, dev_9, dev_10, dev_11, dev_12, dev_13, dev_14, dev_15,
    dev_16, dev_17, dev_18, dev_19, dev_20, dev_21, dev_22, dev_23, dev_24, dev_25, dev_26, dev_27,
    dev_28, dev_29, dev_30, dev_31, dev_32, dev_33, dev_34, dev_35, dev_36, dev_37, dev_38, dev_39,
    dev_40, dev_41, dev_42, dev_43, dev_44, dev_45, dev_46, dev_47, dev_48, dev_49, dev_50, dev_51,
    dev_52, dev_53, dev_54, dev_55, dev_56, dev_57, dev_58, dev_59, dev_60, dev_61, dev_62, dev_63,
    dev_64, dev_65, dev_66, dev_67, dev_68, dev_69, dev_70, dev_71, dev_72, dev_73, dev_74, dev_75,
    dev_76, dev_77, dev_78, dev_79, dev_80, dev_81, dev_82, dev_83, dev_84, dev_85, dev_86, dev_87,
    dev_88, dev_89, dev_90, dev_91, dev_92, dev_93, dev_94, dev_95, dev_96, dev_97, dev_98, dev_99,
    dev_100, dev_101, dev_102, dev_103, dev_104, dev_105, dev_106, dev_107, dev_108, dev_109, dev_110,
    dev_111, dev_112, dev_113, dev_114, dev_115, dev_116, dev_117, dev_118
};
static void_com_class dev_class = { "IDirect3DDevice9", 119, dev_methods, 0 };
_Static_assert(sizeof dev_methods / sizeof dev_methods[0] == 119, "IDirect3DDevice9 slot count");

static uint32_t ensure_device(void)
{
    if (device_obj && device_obj->guest) return device_obj->guest;
    return wrap_new(&dev_class, &device_obj);
}

#define FACT(name, nargs, body) \
    static void d9_##name(void) { body; g_esp += 4u + 4u * (nargs); }

static void d9_qi(void) { res_qi(); }
static void d9_add(void) { res_add(); }
static void d9_rel(void) { res_rel(); }
FACT(reg, 2, g_eax = D3DERR_INVALIDCALL_)
FACT(count, 1, g_eax = 1)
FACT(ident, 4, {
    g_eax = 0;
    if (ARG(3) && void_vm_writable(ARG(3), 1100)) memset(GPTR(ARG(3)), 0, 1100);
})
FACT(modecount, 3, g_eax = 1)
FACT(enummode, 4, {
    g_eax = 0;
    if (ARG(3) && void_vm_writable(ARG(3), 16)) fill_mode((uint8_t *)GPTR(ARG(3)));
})
FACT(getmode, 3, {
    g_eax = 0;
    if (ARG(2) && void_vm_writable(ARG(2), 16)) fill_mode((uint8_t *)GPTR(ARG(2)));
})
FACT(check5, 6, g_eax = 0)
FACT(check6, 7, g_eax = 0)
FACT(checkconv, 6, g_eax = 0)
FACT(caps, 4, {
    g_eax = 0;
    if (ARG(3) && void_vm_writable(ARG(3), 304)) fill_caps((uint8_t *)GPTR(ARG(3)));
})
FACT(monitor, 2, g_eax = 1)
FACT(createdevice, 7, {
    uint32_t guest = ensure_device();
    void_log("[d3d9] CreateDevice adapter %u behavior %08X", ARG(1), ARG(4));
    if (ARG(6) && void_vm_writable(ARG(6), 4) && guest) {
        MEM32(ARG(6)) = guest;
        g_eax = 0;
    } else g_eax = D3DERR_INVALIDCALL_;
})

static const void_fn d9_methods[] = {
    d9_qi, d9_add, d9_rel, d9_reg, d9_count, d9_ident, d9_modecount, d9_enummode, d9_getmode,
    d9_check5, d9_check6, d9_check6, d9_check6, d9_checkconv, d9_caps, d9_monitor, d9_createdevice
};
static void_com_class d9_class = { "IDirect3D9", 17, d9_methods, 0 };
_Static_assert(sizeof d9_methods / sizeof d9_methods[0] == 17, "IDirect3D9 slot count");

WINAPI_EXPORT("d3d9.dll", Direct3DCreate9, 1)
{
    void_log("[d3d9] Direct3DCreate9(%u): compatibility object, not a renderer", ARG(0));
    if (factory && factory->guest) {
        void_com_addref(factory);
        return factory->guest;
    }
    return wrap_new(&d9_class, &factory);
}
