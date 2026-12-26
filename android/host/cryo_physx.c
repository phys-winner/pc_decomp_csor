/* PhysXLoader is not lifted. It only finds PhysXCore; the game's NxCooking.dll
 * and NxCharacter.dll are real images. Hardware scenes, cloth and fluids are
 * rewritten onto the original CPU solver (PhysX 2.7.3 descriptor layout shared
 * with the UT3 port). CUDA and the AGEIA PPU are reported absent. */
#include "host.h"
#include <string.h>

#define LOADER "physxloader.dll"
#define CUDA "cudart32_65.dll"
#define CUDA_NO_DEVICE 38u

static uint32_t core_module, physics_sdk, util_lib;

static uint32_t module_export(uint32_t module, const char *name)
{
    uint32_t guest = void_gstrdup(name);
    uint32_t va = void_module_proc(module, guest);
    void_gfree(guest);
    return va;
}

static uint32_t core(void)
{
    if (!core_module) core_module = void_module_load("PhysXCore.dll");
    return core_module;
}

static uint32_t core_call0(const char *name)
{
    uint32_t module = core();
    uint32_t fn = module ? module_export(module, name) : 0;
    return fn ? void_call_guest(fn, 0, NULL, 0) : 0;
}

/* PhysXCore image base 0x18000000. NpPhysicsSDK vtable is 0x182B6D04
 * (written by 0x18131E80, which NpCreatePhysicsSDK calls). Slot 4 is
 * 0x18130810: thiscall, one argument, ret 4, and it pushes the string
 * NpPhysicsSDK::createScene. NpScene vtable is 0x182B9A44 (RTTI .?AVNpScene@@).
 * Slot 104 is createFluid (0x18141600) and slot 113 is createCloth (0x18142F50). */
#define PHYSX_SCENE_SLOT 4u
#define PHYSX_SCENE_FN 0x18130810u
#define PHYSX_FLUID_SLOT 104u
#define PHYSX_CLOTH_SLOT 113u
#define PHYSX_FLUID_FN 0x18141600u
#define PHYSX_CLOTH_FN 0x18142F50u

static uint32_t scene_slot, cloth_slot, fluid_slot;
static uint32_t scene_original, cloth_original, fluid_original;
static int scene_methods_hooked;

/* scene.simType +0x38 == 1, cloth.flags +0x100 bit 0x2000, fluid.flags +0x11C bit 0x10.
 * The descriptor is restored after the call: the SDK copies it while creating. */
static void cpu_create(uint32_t original, uint32_t offset, uint32_t hardware, const char *kind)
{
    uint32_t descriptor = ARG(0);
    uint32_t previous = 0, previous_compartment = 0, compartment = 0, changed = 0;
    if (descriptor && descriptor <= 0xFFFFFFFCu - offset &&
        void_vm_readable(descriptor + offset, 4) && void_vm_writable(descriptor + offset, 4)) {
        uint32_t field = descriptor + offset;
        previous = MEM32(field);
        uint32_t cpu = hardware ? previous & ~hardware : previous == 1u ? 0u : previous;
        if (cpu != previous) {
            if (hardware == 0x2000u) {
                compartment = descriptor + 0x10Cu;
                if (void_vm_writable(compartment, 4)) {
                    previous_compartment = MEM32(compartment);
                    MEM32(compartment) = 0;
                } else compartment = 0;
            }
            MEM32(field) = cpu;
            changed = 1;
            void_log("[physx] %s hardware flag cleared for the original CPU solver", kind);
        }
    }
    g_eax = 0;
    if (original) g_eax = void_call_guest_this(original, g_ecx, 1, &descriptor);
    if (changed && void_vm_writable(descriptor + offset, 4)) {
        MEM32(descriptor + offset) = previous;
        if (compartment) MEM32(compartment) = previous_compartment;
    }
    /* thiscall: one stack argument, plus the return address the caller pushed. */
    g_esp += 8;
}

static void hook_scene(uint32_t scene);
static void cpu_scene(void)
{
    uint32_t created;
    cpu_create(scene_original, 0x38u, 0, "scene");
    created = g_eax;
    hook_scene(created);
    g_eax = created;
}
static void cpu_cloth(void) { cpu_create(cloth_original, 0x100u, 0x2000u, "cloth"); }
static void cpu_fluid(void) { cpu_create(fluid_original, 0x11Cu, 0x10u, "fluid"); }

static void hook_one(uint32_t vt, uint32_t index, uint32_t expect, void_fn wrapper,
                      const char *name, uint32_t *slot, uint32_t *original)
{
    uint32_t addr = vt + index * 4u;
    uint32_t fn = MEM32(addr);
    if (fn != expect) {
        void_log("[physx] %s slot %u is %08X, expected %08X", name, index, fn, expect);
        return;
    }
    *slot = addr;
    *original = fn;
    MEM32(addr) = void_thunk(wrapper, name);
    void_log("[physx] %s %08X -> CPU", name, fn);
}

static void hook_scene(uint32_t scene)
{
    if (!scene || scene_methods_hooked || !void_vm_readable(scene, 4)) return;
    uint32_t vt = MEM32(scene);
    if (!void_vm_readable(vt, (PHYSX_CLOTH_SLOT + 1u) * 4u)) return;
    scene_methods_hooked = 1;
    hook_one(vt, PHYSX_FLUID_SLOT, PHYSX_FLUID_FN, cpu_fluid, "physx_cpu_fluid", &fluid_slot, &fluid_original);
    hook_one(vt, PHYSX_CLOTH_SLOT, PHYSX_CLOTH_FN, cpu_cloth, "physx_cpu_cloth", &cloth_slot, &cloth_original);
}

static void hook_sdk(uint32_t sdk)
{
    if (!sdk || !void_vm_readable(sdk, 4)) return;
    uint32_t vt = MEM32(sdk);
    if (!void_vm_readable(vt, (PHYSX_SCENE_SLOT + 1u) * 4u)) return;
    hook_one(vt, PHYSX_SCENE_SLOT, PHYSX_SCENE_FN, cpu_scene,
             "physx_cpu_scene", &scene_slot, &scene_original);
    void_log("[physx] SDK %08X vtable %08X", sdk, vt);
}

CDECL_EXPORT(LOADER, NxCreatePhysicsSDK)
{
    uint32_t version = ARG(0), allocator = ARG(1), output = ARG(2), desc = ARG(3), error_out = ARG(4);
    void_log("[physx] NxCreatePhysicsSDK version %08X", version);
    uint32_t module = core();
    uint32_t create = module ? module_export(module, "NpCreatePhysicsSDK") : 0;
    if (!create) return 0;
    uint32_t args[5] = { version, allocator, output, desc, error_out };
    physics_sdk = void_call_guest(create, 5, args, 0);
    void_log("[physx] NpCreatePhysicsSDK = %08X", physics_sdk);
    hook_sdk(physics_sdk);
    return physics_sdk;
}

CDECL_EXPORT(LOADER, NxCreatePhysicsSDKWithID) { return 0; }
CDECL_EXPORT(LOADER, NxGetUtilLib)
{
    if (util_lib) return util_lib;
    uint32_t module = core();
    uint32_t get = module ? module_export(module, "NpGetUtilLib") : 0;
    if (get) util_lib = void_call_guest(get, 0, NULL, 0);
    return util_lib;
}
CDECL_EXPORT(LOADER, NxGetPhysicsSDK) { return core_call0("NpGetPhysicsSDK"); }
CDECL_EXPORT(LOADER, NxGetFoundationSDK) { return core_call0("NpGetFoundationSDK"); }
CDECL_EXPORT(LOADER, NxGetPhysicsSDKAllocator) { return core_call0("NpGetPhysicsSDKAllocator"); }
CDECL_EXPORT(LOADER, NxReleasePhysicsSDK)
{
    uint32_t module = core();
    uint32_t fn = module ? module_export(module, "NpReleasePhysicsSDK") : 0;
    uint32_t sdk = ARG(0);
    if (fn) void_call_guest(fn, 1, &sdk, 0);
    physics_sdk = 0;
    return 0;
}
CDECL_EXPORT(LOADER, NxGetCookingLib)
{
    uint32_t version = ARG(0);
    uint32_t cooking = void_module_load("NxCooking.dll");
    uint32_t get = cooking ? module_export(cooking, "NxGetCookingInterface") : 0;
    return get ? void_call_guest(get, 1, &version, 0) : 0;
}
CDECL_EXPORT(LOADER, NxGetCookingLibWithID) { return 0; }

static uint32_t fat_handle;
WINAPI_EXPORT(CUDA, __cudaRegisterFatBinary, 1)
{
    if (!fat_handle) fat_handle = void_galloc(16);
    return fat_handle;
}
WINAPI_EXPORT(CUDA, __cudaUnregisterFatBinary, 1) { return 0; }
WINAPI_EXPORT(CUDA, __cudaRegisterFunction, 10) { return 0; }
WINAPI_EXPORT(CUDA, __cudaRegisterVar, 8) { return 0; }
WINAPI_EXPORT(CUDA, __cudaRegisterTexture, 7) { return 0; }
WINAPI_EXPORT(CUDA, cudaGetDeviceProperties, 2) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaGetLastError, 0) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaThreadSynchronize, 0) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaEventElapsedTime, 3) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaEventQuery, 1) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaEventRecord, 2) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaEventCreate, 1) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaEventSynchronize, 1) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMemcpyToSymbol, 5) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMemcpyToSymbolAsync, 6) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMalloc, 2) { if (ARG(0)) MEM32(ARG(0)) = 0; return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMallocHost, 2) { if (ARG(0)) MEM32(ARG(0)) = 0; return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaFree, 1) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaFreeHost, 1) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMemcpy, 4) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMemcpyAsync, 5) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaMemset, 3) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaLaunch, 1) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaSetupArgument, 3) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaConfigureCall, 8) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaBindTexture, 5) { return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaUnbindTexture, 1) { return CUDA_NO_DEVICE; }
/* 20-byte cudaChannelFormatDesc via the hidden stdcall slot. PhysXCore
 * 0x182A3500 allocates the struct, pushes kind,w,z,y,x and the pointer, and
 * only releases that local after the callee pops the six arguments. */
WINAPI_EXPORT(CUDA, cudaCreateChannelDesc, 6)
{
    uint32_t out = ARG(0);
    static int logged;
    if (!logged++)
        void_log("[physx] cudaCreateChannelDesc (no CUDA device; CPU solver)");
    if (!out || !void_vm_writable(out, 20)) return 0;
    for (int i = 0; i < 5; ++i) MEM32(out + 4u * (uint32_t)i) = ARG(1 + i);
    return out;
}
WINAPI_EXPORT(CUDA, cudaGetDeviceCount, 1) { if (ARG(0)) MEM32(ARG(0)) = 0; return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaGetDevice, 1) { if (ARG(0)) MEM32(ARG(0)) = 0; return CUDA_NO_DEVICE; }
WINAPI_EXPORT(CUDA, cudaSetDevice, 1) { return CUDA_NO_DEVICE; }

/* PhysXCore probes an AGEIA PPU through these. There is no card. */
WINAPI_EXPORT("kernel32.dll", DeviceIoControl, 8)
{
    static int logged;
    if (!logged++) void_log("[physx] DeviceIoControl refused (no PPU)");
    void_set_last_error(ERROR_NOT_SUPPORTED_);
    return 0;
}
WINAPI_EXPORT("kernel32.dll", HeapWalk, 2)
{
    void_set_last_error(ERROR_NO_MORE_ITEMS_);
    return 0;
}
WINAPI_EXPORT("kernel32.dll", OpenProcess, 3)
{
    void_set_last_error(ERROR_ACCESS_DENIED_);
    return 0;
}

/* Cloth and fluid wrappers stay available for the scene vtable once its slots
 * are identified. They are installed by cryo_physx_note_scene from a trace. */
void cryo_physx_note_scene(uint32_t scene, uint32_t cloth_index, uint32_t fluid_index)
{
    if (!scene || !void_vm_readable(scene, 4)) return;
    uint32_t vt = MEM32(scene);
    if (cloth_index && void_vm_readable(vt + cloth_index * 4u, 8)) {
        cloth_slot = vt + cloth_index * 4u;
        cloth_original = MEM32(cloth_slot);
        MEM32(cloth_slot) = void_thunk(cpu_cloth, "physx_cpu_cloth");
    }
    if (fluid_index && void_vm_readable(vt + fluid_index * 4u, 8)) {
        fluid_slot = vt + fluid_index * 4u;
        fluid_original = MEM32(fluid_slot);
        MEM32(fluid_slot) = void_thunk(cpu_fluid, "physx_cpu_fluid");
    }
    (void)cloth_slot; (void)fluid_slot;
}
