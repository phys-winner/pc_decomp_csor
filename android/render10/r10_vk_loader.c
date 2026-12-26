/* The Vulkan driver of the native renderer (BIOSHOCK_VULKAN_DRIVER):
 *   system  the platform's libvulkan.so;
 *   turnip  Mesa Turnip for Adreno 6xx/7xx through adrenotools (the port's libut3_turnip.so, or the
 *           player's own driver chosen in the launcher: PORT_TURNIP_DRIVER, a full path);
 *   panvk   Mesa PanVK for Mali through adrenotools' custom loader (libvulkan_panfrost.so, or
 *           PORT_PANVK_DRIVER), confirmed by its driver ID and its mapping in the process.
 * The system driver stays loaded beside a custom one; nothing is unloaded. */
#define _GNU_SOURCE
#define VK_NO_PROTOTYPES
#include "r10.h"
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define PANVK_DRIVER "libvulkan_panfrost.so"
#define TURNIP_DRIVER "libut3_turnip.so"

static int native_directory(char *out, size_t size)
{
    Dl_info info;
    if (!dladdr((void *)&native_directory, &info) || !info.dli_fname) return 0;
    const char *slash = strrchr(info.dli_fname, '/');
    if (!slash || (size_t)(slash - info.dli_fname) + 2 > size) return 0;
    memcpy(out, info.dli_fname, (size_t)(slash - info.dli_fname) + 1);
    out[slash - info.dli_fname + 1] = 0;
    return 1;
}

static int library_mapped(const char *path)
{
    struct stat driver;
    if (stat(path, &driver)) return 0;
    FILE *maps = fopen("/proc/self/maps", "re");
    if (!maps) return 0;
    char line[4096];
    int found = 0;
    while (fgets(line, sizeof line, maps)) {
        unsigned int dmaj, dmin;
        unsigned long long inode;
        char perms[5];
        if (sscanf(line, "%*s %4s %*s %x:%x %llu", perms, &dmaj, &dmin, &inode) == 4 && perms[2] == 'x' &&
            inode == (unsigned long long)driver.st_ino && dmaj == major(driver.st_dev) && dmin == minor(driver.st_dev)) { found = 1; break; }
    }
    fclose(maps);
    return found;
}

/* adrenotools_open_libvulkan with ADRENOTOOLS_DRIVER_CUSTOM: hooks from `hooks`, the driver `name` in `folder`. */
static PFN_vkGetInstanceProcAddr open_custom(const char *hooks, const char *folder, const char *name, char *error, size_t size)
{
    typedef void *(*open_fn)(int, int, const char *, const char *, const char *, const char *, const char *, void **);
    char tools[PATH_MAX];
    snprintf(tools, sizeof tools, "%slibadrenotools.so", hooks);
    void *helper = dlopen(tools, RTLD_NOW | RTLD_LOCAL);
    if (!helper) helper = dlopen("libadrenotools.so", RTLD_NOW | RTLD_LOCAL);
    open_fn open = helper ? (open_fn)dlsym(helper, "adrenotools_open_libvulkan") : NULL;
    void *loader = open ? open(RTLD_NOW | RTLD_LOCAL, 1, NULL, hooks, folder, name, NULL, NULL) : NULL;
    PFN_vkGetInstanceProcAddr get = loader ? (PFN_vkGetInstanceProcAddr)dlsym(loader, "vkGetInstanceProcAddr") : NULL;
    if (!get) {
        const char *detail = dlerror();
        snprintf(error, size, "adrenotools: %s", detail ? detail : helper ? "the custom driver did not load" : "libadrenotools.so missing");
    }
    return get;
}

static int driver_identity(PFN_vkGetInstanceProcAddr get, uint32_t *vendor, uint32_t *driver_id, uint32_t *api, char *name, size_t name_size)
{
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "BioShock driver check", 1, NULL, 0, VK_API_VERSION_1_1 };
    VkInstanceCreateInfo ci = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    VkInstance instance = VK_NULL_HANDLE;
    if (!create || create(&ci, NULL, &instance) != VK_SUCCESS) return 0;
    PFN_vkEnumeratePhysicalDevices enumerate = (PFN_vkEnumeratePhysicalDevices)get(instance, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties props = (PFN_vkGetPhysicalDeviceProperties)get(instance, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceProperties2 props2 = (PFN_vkGetPhysicalDeviceProperties2)get(instance, "vkGetPhysicalDeviceProperties2");
    PFN_vkDestroyInstance destroy = (PFN_vkDestroyInstance)get(instance, "vkDestroyInstance");
    uint32_t count = 1;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    int ok = 0;
    VkResult r = enumerate ? enumerate(instance, &count, &gpu) : VK_ERROR_INITIALIZATION_FAILED;
    if ((r == VK_SUCCESS || r == VK_INCOMPLETE) && count && gpu && props) {
        VkPhysicalDeviceProperties p;
        props(gpu, &p);
        *vendor = p.vendorID;
        *api = p.apiVersion;
        snprintf(name, name_size, "%s", p.deviceName);
        *driver_id = 0;
        if (props2 && p.apiVersion >= VK_API_VERSION_1_2) {
            VkPhysicalDeviceDriverProperties d = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
            VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &d };
            props2(gpu, &p2);
            *driver_id = d.driverID;
        }
        ok = 1;
    }
    if (destroy) destroy(instance, NULL);
    return ok;
}

PFN_vkGetInstanceProcAddr r10_vk_loader(char *error, size_t size)
{
    const char *mode = getenv("BIOSHOCK_VULKAN_DRIVER");
    char dir[PATH_MAX];
    if (!mode || !*mode || !strcmp(mode, "system")) {
        void *system = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        PFN_vkGetInstanceProcAddr get = system ? (PFN_vkGetInstanceProcAddr)dlsym(system, "vkGetInstanceProcAddr") : NULL;
        if (!get) snprintf(error, size, "system Vulkan loader: %s", dlerror() ? dlerror() : "unavailable");
        else R10_LOG("VULKAN_DRIVER system");
        return get;
    }
    if (!native_directory(dir, sizeof dir)) { snprintf(error, size, "native library directory unknown"); return NULL; }
    /* The system loader stays resident: custom drivers resolve the platform's WSI through it. */
    dlopen("libvulkan.so", RTLD_NOW | RTLD_GLOBAL);
    if (!strcmp(mode, "turnip")) {
        const char *custom = getenv("PORT_TURNIP_DRIVER");
        char folder[PATH_MAX], name[PATH_MAX];
        snprintf(folder, sizeof folder, "%s", dir);
        snprintf(name, sizeof name, "%s", TURNIP_DRIVER);
        if (custom && custom[0] == '/') {
            const char *slash = strrchr(custom, '/');
            snprintf(folder, sizeof folder, "%.*s", (int)(slash - custom + 1), custom);
            snprintf(name, sizeof name, "%s", slash + 1);
        }
        PFN_vkGetInstanceProcAddr get = open_custom(dir, folder, name, error, size);
        if (!get) return NULL;
        uint32_t vendor = 0, id = 0, api = 0;
        char device[256] = "";
        if (!driver_identity(get, &vendor, &id, &api, device, sizeof device) || vendor != 0x5143 ||
            (id && id != VK_DRIVER_ID_MESA_TURNIP && !strstr(device, "Turnip"))) {
            snprintf(error, size, "Turnip did not expose a Qualcomm GPU (vendor %04X, driver %u, %s)", vendor, id, device);
            return NULL;
        }
        R10_LOG("VULKAN_DRIVER turnip %s (%s%s) Vulkan %u.%u", device, folder, name, VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api));
        return get;
    }
    if (!strcmp(mode, "panvk")) {
        if (sysconf(_SC_PAGESIZE) != 4096) { snprintf(error, size, "PanVK requires a 4 KiB kernel page size"); return NULL; }
        if (access("/dev/mali0", R_OK | W_OK)) { snprintf(error, size, "PanVK requires an accessible Mali GPU (/dev/mali0)"); return NULL; }
        const char *custom = getenv("PORT_PANVK_DRIVER");
        char bundled[PATH_MAX];
        snprintf(bundled, sizeof bundled, "%s%s", dir, PANVK_DRIVER);
        const char *path = custom && custom[0] == '/' ? custom : bundled;
        if (access(path, R_OK)) { snprintf(error, size, "cannot read PanVK driver %s", path); return NULL; }
        const char *slash = strrchr(path, '/');
        char folder[PATH_MAX];
        snprintf(folder, sizeof folder, "%.*s", (int)(slash - path + 1), path);
        PFN_vkGetInstanceProcAddr get = open_custom(dir, folder, slash + 1, error, size);
        if (!get) return NULL;
        uint32_t vendor = 0, id = 0, api = 0;
        char device[256] = "";
        if (!driver_identity(get, &vendor, &id, &api, device, sizeof device) || vendor != 0x13B5 ||
            id != VK_DRIVER_ID_MESA_PANVK || !library_mapped(path)) {
            snprintf(error, size, "PanVK driver not active (vendor %04X, driver %u, mapped %d)", vendor, id, library_mapped(path));
            return NULL;
        }
        R10_LOG("VULKAN_DRIVER panvk %s (%s) Vulkan %u.%u", device, path, VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api));
        return get;
    }
    snprintf(error, size, "unknown Vulkan driver mode %s", mode);
    return NULL;
}
