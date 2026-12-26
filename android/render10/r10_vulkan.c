/* Vulkan 1.1 backend of the native Direct3D 10 renderer.
 *
 * Core Vulkan 1.1 only, so it runs on the system drivers of 2019-2020 phones (Adreno 6xx, Vulkan
 * 1.1.128): render passes and framebuffers instead of dynamic rendering, fences instead of timeline
 * semaphores, full pipeline keys instead of extended dynamic state.  The same code drives Mesa
 * Turnip and PanVK, loaded through adrenotools (r10_vk_loader).
 *
 * - Direct3D's orientation is kept with a negative viewport height (VK_KHR_maintenance1, core 1.1).
 * - Render passes begin lazily at the first draw; a clear before it becomes the pass's load op, a
 *   clear inside it vkCmdClearAttachments, a clear of a target that is never drawn an empty pass.
 * - Image layouts are tracked per image; a draw whose shader resource is not readable ends the pass.
 * - Constant buffers are dynamic uniform buffers in the frame's ring, so a descriptor set survives
 *   constant changes; dynamic vertex/index buffers own a ring slice of their full size per
 *   WRITE_DISCARD and draws copy the bytes they read (the same scheme as r10_gles.c).
 * - Textures created with data are uploaded by a command buffer that runs before the frame's. */
#define _GNU_SOURCE
#define VK_NO_PROTOTYPES
#include "r10.h"
#include "cryo_loadstat.h"
#include "r10_shaderlib.h"
#include "r10_gpu_solid.h"
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include "r10_vk_shaders.h"

extern void *void_android_window_current(uint32_t *serial, int wait) __attribute__((weak));
extern void void_android_window_ack(uint32_t serial) __attribute__((weak));
extern void *ut3_dxvk_native_window(void) __attribute__((weak));
extern void void_android_gpu_strings(const char *renderer, const char *version) __attribute__((weak));
extern int void_bioshock_srgb_textures(void) __attribute__((weak));
PFN_vkGetInstanceProcAddr r10_vk_loader(char *error, size_t size);

/* ------------------------------------------------------------------ function table */
#define VK_INSTANCE_FUNCS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceFeatures) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceFormatProperties) \
    X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkEnumerateDeviceExtensionProperties) X(vkCreateAndroidSurfaceKHR) \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR) X(vkGetPhysicalDeviceProperties2)
#define VK_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkQueueSubmit) X(vkQueueWaitIdle) X(vkDeviceWaitIdle) X(vkAllocateMemory) \
    X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkInvalidateMappedMemoryRanges) X(vkCmdFillBuffer) X(vkBindBufferMemory) X(vkBindImageMemory) \
    X(vkGetBufferMemoryRequirements) X(vkGetImageMemoryRequirements) X(vkCreateFence) X(vkDestroyFence) X(vkResetFences) \
    X(vkWaitForFences) X(vkGetFenceStatus) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkCreateQueryPool) \
    X(vkDestroyQueryPool) X(vkGetQueryPoolResults) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkCreateImage) X(vkDestroyImage) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineCache) \
    X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateSampler) X(vkDestroySampler) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
    X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateFramebuffer) \
    X(vkDestroyFramebuffer) X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateCommandPool) X(vkDestroyCommandPool) \
    X(vkResetCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
    X(vkCmdBindPipeline) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetBlendConstants) X(vkCmdSetStencilReference) \
    X(vkCmdBindDescriptorSets) X(vkCmdBindIndexBuffer) X(vkCmdBindVertexBuffers) X(vkCmdDraw) X(vkCmdDrawIndexed) \
    X(vkCmdCopyBuffer) X(vkCmdCopyImage) X(vkCmdBlitImage) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) \
    X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) X(vkCmdClearAttachments) X(vkCmdResolveImage) \
    X(vkCmdPipelineBarrier) X(vkCmdBeginQuery) X(vkCmdEndQuery) X(vkCmdResetQueryPool) X(vkCmdPushConstants) X(vkCmdWriteTimestamp) \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) \
    X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)
#define DECLARE(name) static PFN_##name name;
VK_INSTANCE_FUNCS(DECLARE)
VK_DEVICE_FUNCS(DECLARE)
static PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr_;
static int half_shaders;   /* shaderFloat16 + shaderInt16 enabled */
static PFN_vkCreateInstance vkCreateInstance_;

/* ------------------------------------------------------------------ device globals */
static VkInstance instance;
static VkPhysicalDevice gpu;
static VkDevice device;
static VkQueue queue;
static uint32_t queue_family;
static VkPhysicalDeviceProperties gpu_props;
static VkPhysicalDeviceFeatures gpu_features;
static VkPhysicalDeviceMemoryProperties mem_props;
static VkPipelineCache pipeline_cache;
static char pipeline_cache_path[1200];
static int bc_ok, d24s8_ok;
static int robust_vertex_access;

/* ------------------------------------------------------------------ memory */
typedef struct vk_range { VkDeviceSize offset, size; } vk_range;
typedef struct vk_block {
    VkDeviceMemory memory;
    VkDeviceSize size, used;
    uint32_t type;
    int linear;
    uint8_t *map;
    vk_range *free; uint32_t free_count, free_cap;
    struct vk_block *next;
} vk_block;
typedef struct vk_alloc { vk_block *block; VkDeviceSize offset, size; uint8_t *map; } vk_alloc;
static vk_block *blocks;
#define BLOCK_SIZE (64ull << 20)

static int memory_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid)
{
    for (uint32_t i = 0; i < mem_props.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mem_props.memoryTypes[i].propertyFlags & want) == want &&
            !(mem_props.memoryTypes[i].propertyFlags & avoid)) return (int)i;
    for (uint32_t i = 0; i < mem_props.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mem_props.memoryTypes[i].propertyFlags & want) == want) return (int)i;
    return -1;
}

static void range_insert(vk_block *b, VkDeviceSize offset, VkDeviceSize size)
{
    uint32_t i = 0;
    while (i < b->free_count && b->free[i].offset < offset) ++i;
    /* merge with the neighbours */
    int left = i > 0 && b->free[i - 1].offset + b->free[i - 1].size == offset;
    int right = i < b->free_count && offset + size == b->free[i].offset;
    if (left && right) {
        b->free[i - 1].size += size + b->free[i].size;
        memmove(&b->free[i], &b->free[i + 1], (b->free_count - i - 1) * sizeof(vk_range));
        --b->free_count;
    } else if (left) b->free[i - 1].size += size;
    else if (right) { b->free[i].offset = offset; b->free[i].size += size; }
    else {
        if (b->free_count == b->free_cap) { b->free_cap = b->free_cap ? b->free_cap * 2 : 16; b->free = (vk_range *)realloc(b->free, b->free_cap * sizeof(vk_range)); }
        memmove(&b->free[i + 1], &b->free[i], (b->free_count - i) * sizeof(vk_range));
        b->free[i].offset = offset; b->free[i].size = size;
        ++b->free_count;
    }
}

static int block_take(vk_block *b, VkDeviceSize size, VkDeviceSize align, VkDeviceSize *out)
{
    for (uint32_t i = 0; i < b->free_count; ++i) {
        VkDeviceSize start = (b->free[i].offset + align - 1) & ~(align - 1), end = b->free[i].offset + b->free[i].size;
        if (start + size > end) continue;
        VkDeviceSize before = start - b->free[i].offset, after = end - (start + size);
        VkDeviceSize original = b->free[i].offset;
        memmove(&b->free[i], &b->free[i + 1], (b->free_count - i - 1) * sizeof(vk_range));
        --b->free_count;
        if (before) range_insert(b, original, before);
        if (after) range_insert(b, start + size, after);
        b->used += size;
        *out = start;
        return 1;
    }
    return 0;
}

/* Device memory held in vkAllocateMemory blocks, and bytes waiting on the frames' dead lists.
 * Logged at every 128 MiB step of the total (the Vulkan level load hit the low-memory killer). */
static uint64_t mem_total_bytes, mem_dead_bytes, mem_logged_step;

static void mem_account(int64_t delta)
{
    mem_total_bytes += (uint64_t)delta;
    uint64_t step = mem_total_bytes >> 27;
    if (step > mem_logged_step) {
        mem_logged_step = step;
        R10_LOG("Vulkan: device memory %llu MiB, dead lists %llu MiB",
                (unsigned long long)(mem_total_bytes >> 20), (unsigned long long)(mem_dead_bytes >> 20));
    } else if (step + 1 < mem_logged_step) mem_logged_step = step + 1;
}

static int mem_alloc(VkMemoryRequirements req, VkMemoryPropertyFlags want, int linear, vk_alloc *out)
{
    int type = memory_type(req.memoryTypeBits, want, 0);
    if (type < 0) type = memory_type(req.memoryTypeBits, want & ~(VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    if (type < 0) return 0;
    VkDeviceSize align = req.alignment > gpu_props.limits.nonCoherentAtomSize ? req.alignment : gpu_props.limits.nonCoherentAtomSize;
    if (align < 16) align = 16;
    if (req.size <= BLOCK_SIZE / 2) {
        for (vk_block *b = blocks; b; b = b->next) {
            if (b->type != (uint32_t)type || b->linear != linear || b->size != BLOCK_SIZE) continue;
            VkDeviceSize at;
            if (block_take(b, req.size, align, &at)) { out->block = b; out->offset = at; out->size = req.size; out->map = b->map ? b->map + at : NULL; return 1; }
        }
    }
    VkDeviceSize size = req.size <= BLOCK_SIZE / 2 ? BLOCK_SIZE : req.size;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, size, (uint32_t)type };
    VkDeviceMemory memory;
    if (vkAllocateMemory(device, &ai, NULL, &memory) != VK_SUCCESS) {
        R10_LOG("Vulkan: out of device memory (%llu bytes, type %d)", (unsigned long long)size, type);
        return 0;
    }
    mem_account((int64_t)size);
    vk_block *b = (vk_block *)calloc(1, sizeof *b);
    b->memory = memory; b->size = size; b->type = (uint32_t)type; b->linear = linear;
    if (mem_props.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
        vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&b->map);
    range_insert(b, 0, size);
    b->next = blocks;
    blocks = b;
    VkDeviceSize at;
    block_take(b, req.size, align, &at);
    out->block = b; out->offset = at; out->size = req.size; out->map = b->map ? b->map + at : NULL;
    return 1;
}

static void mem_free(vk_alloc *a)
{
    if (!a->block) return;
    vk_block *b = a->block;
    range_insert(b, a->offset, a->size);
    b->used -= a->size;
    a->block = NULL;
    if (b->used) return;
    if (b->size == BLOCK_SIZE) {
        /* An empty slab is returned when another empty one of its kind stays as the spare, so a
         * level unload gives its textures' memory back; the spare keeps the frame ring's overflow
         * chunks from reallocating a slab every frame. */
        const vk_block *spare = NULL;
        for (const vk_block *o = blocks; o && !spare; o = o->next)
            if (o != b && o->size == BLOCK_SIZE && !o->used && o->type == b->type && o->linear == b->linear) spare = o;
        if (!spare) return;
    }
    {   /* dedicated allocations go at once */
        for (vk_block **p = &blocks; *p; p = &(*p)->next) if (*p == b) { *p = b->next; break; }
        vkFreeMemory(device, b->memory, NULL);
        mem_account(-(int64_t)b->size);
        free(b->free);
        free(b);
    }
}

/* ------------------------------------------------------------------ deferred destruction */
typedef enum { DEAD_BUFFER, DEAD_IMAGE, DEAD_VIEW, DEAD_FRAMEBUFFER, DEAD_PIPELINE, DEAD_MEMORY, DEAD_SAMPLER, DEAD_QUERYPOOL } dead_kind;
typedef struct vk_dead { dead_kind kind; uint64_t handle; vk_alloc mem; struct vk_dead *next; } vk_dead;

/* ------------------------------------------------------------------ frames */
#define FRAMES 3
#define RING_SIZE (24u << 20)
typedef struct vk_chunk { VkBuffer buffer; vk_alloc mem; uint32_t size, used; struct vk_chunk *next; } vk_chunk;
typedef struct vk_frame {
    VkCommandPool pool;
    VkCommandBuffer cbs[2048]; uint32_t cb_count, cb_next;
    VkFence fences[16]; uint32_t fence_count;   /* one per submission of the frame */
    VkSemaphore acquire, done;
    VkDescriptorPool dpools[64]; uint32_t dpool_count, dpool_next;
    vk_chunk *ring;              /* the frame's ring chunk (the first) and overflow chunks */
    vk_dead *dead;
    uint64_t serial;             /* the last submission of this frame */
    int timed;                   /* GPU timestamps 2i (first command) and 2i+1 (before present) were written */
} vk_frame;
static vk_frame frames[FRAMES];
static uint32_t frame_index;
static uint64_t submit_serial = 1, completed_serial;
static VkCommandBuffer cmd, upload_cmd;   /* the frame's main and upload command buffers (recording) */
static int upload_used;
static VkPipeline bound;                   /* last pipeline bound in bound_cmd; a reclaimed command buffer reuses the handle */
static VkCommandBuffer bound_cmd;
static uint32_t ring_epoch = 1;            /* bumped when the frame ring is reset; cached slices die with it */

static void dead_push(dead_kind kind, uint64_t handle, const vk_alloc *mem)
{
    vk_dead *d = (vk_dead *)calloc(1, sizeof *d);
    d->kind = kind; d->handle = handle;
    if (mem) { d->mem = *mem; if (mem->block) mem_dead_bytes += mem->size; }
    vk_frame *f = &frames[frame_index];
    d->next = f->dead;
    f->dead = d;
}

static void dead_flush(vk_frame *f)
{
    while (f->dead) {
        vk_dead *d = f->dead;
        f->dead = d->next;
        switch (d->kind) {
        case DEAD_BUFFER: vkDestroyBuffer(device, (VkBuffer)d->handle, NULL); break;
        case DEAD_IMAGE: vkDestroyImage(device, (VkImage)d->handle, NULL); break;
        case DEAD_VIEW: vkDestroyImageView(device, (VkImageView)d->handle, NULL); break;
        case DEAD_FRAMEBUFFER: vkDestroyFramebuffer(device, (VkFramebuffer)d->handle, NULL); break;
        case DEAD_PIPELINE: vkDestroyPipeline(device, (VkPipeline)d->handle, NULL); break;
        case DEAD_SAMPLER: vkDestroySampler(device, (VkSampler)d->handle, NULL); break;
        case DEAD_QUERYPOOL: vkDestroyQueryPool(device, (VkQueryPool)d->handle, NULL); break;
        case DEAD_MEMORY: break;
        }
        if (d->mem.block) mem_dead_bytes -= d->mem.size;
        mem_free(&d->mem);
        free(d);
    }
}

static VkCommandBuffer new_cb(vk_frame *f)
{
    if (f->cb_next == f->cb_count) {
        static unsigned capture_limit;
        if (!capture_limit) { const char *e = getenv("CRYO_FRAMEDUMP"); capture_limit = e && atoi(e) > 0 ? 2048u : 16u; }
        if (f->cb_count == capture_limit) void_fatal("[r10] Vulkan: too many command buffers in one frame");
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, f->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        vkAllocateCommandBuffers(device, &ai, &f->cbs[f->cb_count++]);
    }
    VkCommandBuffer c = f->cbs[f->cb_next++];
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    vkBeginCommandBuffer(c, &bi);
    return c;
}

/* The ring: host-visible chunks of the frame, reclaimed when its fences signal. */
static int ring_chunk(vk_frame *f, uint32_t size)
{
    vk_chunk *c = (vk_chunk *)calloc(1, sizeof *c);
    c->size = size;
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (vkCreateBuffer(device, &bi, NULL, &c->buffer) != VK_SUCCESS) { free(c); return 0; }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, c->buffer, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &c->mem) || !c->mem.map) {
        vkDestroyBuffer(device, c->buffer, NULL);
        free(c);
        return 0;
    }
    vkBindBufferMemory(device, c->buffer, c->mem.block->memory, c->mem.offset);
    c->next = f->ring;
    f->ring = c;
    return 1;
}

typedef struct vk_slice { VkBuffer buffer; uint32_t offset; uint8_t *map; } vk_slice;

static int ring_alloc(uint32_t bytes, uint32_t align, vk_slice *out)
{
    vk_frame *f = &frames[frame_index];
    vk_chunk *c = f->ring;
    uint32_t at = c ? (c->used + align - 1) & ~(align - 1) : 0;
    if (!c || at + bytes > c->size) {
        uint32_t size = bytes > RING_SIZE / 2 ? (bytes + 0xFFFFu) & ~0xFFFFu : RING_SIZE;
        if (!ring_chunk(f, size)) return 0;
        c = f->ring;
        at = 0;
        static unsigned grown;
        if (c->next && grown++ < 8) R10_LOG("Vulkan: frame ring grows by %u KiB", size >> 10);
    }
    c->used = at + bytes;
    out->buffer = c->buffer;
    out->offset = at;
    out->map = c->mem.map + at;
    return 1;
}

static void frame_reset_ring(vk_frame *f)
{
    /* Keep the first chunk of the normal size, free the overflow chunks. */
    vk_chunk *keep = NULL;
    while (f->ring) {
        vk_chunk *c = f->ring;
        f->ring = c->next;
        if (!keep && c->size == RING_SIZE) { keep = c; keep->next = NULL; keep->used = 0; continue; }
        vkDestroyBuffer(device, c->buffer, NULL);
        mem_free(&c->mem);
        free(c);
    }
    f->ring = keep;
    ++ring_epoch;
}

/* ------------------------------------------------------------------ backend objects */
typedef struct vk_image {
    VkImage image;
    vk_alloc mem;
    VkFormat format, unorm_format;
    VkImageAspectFlags aspect;
    VkImageLayout layout;
    uint32_t width, height, depth, mips, layers;
    int depth_kind, decoded, cube, srgb, substituted;
    r10_solid_rgb solid;
    int converted;               /* the converted pack's blocks (r10_pack.c): ASTC 4x4 or ETC2 RGBA8 EAC */
    uint32_t generation;         /* bumped when the storage is recreated (vk_resource_store): views follow */
    uint64_t gpu_use;
} vk_image;

typedef struct vk_buffer {
    VkBuffer buffer;             /* static home (never discarded buffers) */
    vk_alloc mem;
    uint64_t gpu_use;
    /* streaming slice of the current WRITE_DISCARD version */
    uint64_t slice_version, slice_frame;
    vk_slice slice;
    uint32_t slice_lo, slice_hi;
    /* constant buffer upload of the current version */
    uint64_t cb_version, cb_frame;
    uint32_t slice_epoch, cb_epoch;  /* ring_epoch the slices were taken from */
    vk_slice cb_slice;
    uint8_t *data;               /* DEFAULT constant buffers: what UpdateSubresource wrote */
    uint64_t data_version;
} vk_buffer;

typedef struct vk_view {
    VkImageView view, view_unorm;    /* view_unorm: the UNORM view of an sRGB image ("HDR off") */
    VkImageViewType type;
    uint32_t generation;             /* of the image storage the views were made for */
    uint32_t width, height;
    int pending_clear;
    VkClearValue clear;
    uint32_t clear_aspects;
} vk_view;

typedef struct vk_shader { VkShaderModule module, solid_module[8]; VkBuffer icb; vk_alloc icb_mem; } vk_shader;
typedef struct vk_sampler { VkSampler sampler; } vk_sampler;

static vk_image *img(r10_resource *r) { return (vk_image *)r->be; }
static vk_buffer *buf(r10_resource *r) { return (vk_buffer *)r->be; }

/* Independent, picture-preserving A/B switches. 1: retain unused lazy clears across Present;
 * 2: scope dependencies to accessing stages; 4: omit an unused depth/stencil attachment.
 * 8 (opt-in): read-only depth/stencil passes (STORE_OP_NONE when supported);
 * 16 (opt-in): replace a particle texture sample only for proven solid 0/1 RGB mips.
 * 0 restores the old path. */
static int gpu_opts(void)
{
    static int flags = -1;
    if (flags < 0) { const char *e = getenv("CRYO_GPU_OPTS"); flags = e ? atoi(e) : 7; }
    return flags;
}

/* ------------------------------------------------------------------ barriers */
static VkAccessFlags layout_access(VkImageLayout l)
{
    switch (l) {
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL: return VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL: return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: return VK_ACCESS_SHADER_READ_BIT;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL: return VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return VK_ACCESS_TRANSFER_READ_BIT;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: return VK_ACCESS_TRANSFER_WRITE_BIT;
    case VK_IMAGE_LAYOUT_GENERAL: return VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    default: return 0;
    }
}

static VkPipelineStageFlags layout_stages(VkImageLayout l)
{
    switch (l) {
    case VK_IMAGE_LAYOUT_UNDEFINED: return VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL: return VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        return VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
        return VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return VK_PIPELINE_STAGE_TRANSFER_BIT;
    default: return VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    }
}

static void transition(VkCommandBuffer c, vk_image *im, VkImageLayout to)
{
    if (im->layout == to) return;
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, layout_access(im->layout), layout_access(to),
                               im->layout, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im->image,
                               { im->aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS } };
    vkCmdPipelineBarrier(c, (gpu_opts() & 2) ? layout_stages(im->layout) : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                        (gpu_opts() & 2) ? layout_stages(to) : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                        0, 0, NULL, 0, NULL, 1, &b);
    im->layout = to;
}

static VkImageLayout read_layout(const vk_image *im)
{
    return im->depth_kind ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

/* ------------------------------------------------------------------ render passes */
static int store_op_none; /* enabled device extension, never inferred from API version */
typedef struct pass_key { uint32_t color[8], color_count, depth; uint8_t color_load[8], depth_load, stencil_load, depth_readonly; } pass_key;
typedef struct pass_entry { pass_key key; VkRenderPass pass; struct pass_entry *next; } pass_entry;
static pass_entry *passes;

static VkRenderPass render_pass(const pass_key *k)
{
    for (pass_entry *e = passes; e; e = e->next) if (!memcmp(&e->key, k, sizeof *k)) return e->pass;
    VkAttachmentDescription att[9];
    VkAttachmentReference refs[8], depth_ref;
    uint32_t n = 0;
    for (uint32_t i = 0; i < k->color_count; ++i) {
        refs[i].attachment = k->color[i] ? n : VK_ATTACHMENT_UNUSED;
        refs[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (!k->color[i]) continue;
        VkAttachmentDescription a = { 0, (VkFormat)k->color[i], VK_SAMPLE_COUNT_1_BIT, (VkAttachmentLoadOp)k->color_load[i],
                                      VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        att[n++] = a;
    }
    if (k->depth) {
        VkImageLayout layout = k->depth_readonly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentStoreOp store = k->depth_readonly && store_op_none ? VK_ATTACHMENT_STORE_OP_NONE_EXT : VK_ATTACHMENT_STORE_OP_STORE;
        VkAttachmentDescription a = { 0, (VkFormat)k->depth, VK_SAMPLE_COUNT_1_BIT, (VkAttachmentLoadOp)k->depth_load,
                                      store, (VkAttachmentLoadOp)k->stencil_load, store, layout, layout };
        depth_ref.attachment = n;
        depth_ref.layout = layout;
        att[n++] = a;
    }
    VkSubpassDescription sub = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, k->color_count, refs, NULL, k->depth ? &depth_ref : NULL, 0, NULL };
    VkSubpassDependency deps[2] = {
        { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,
          VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, 0 },
        { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, 0 } };
    uint32_t dep_count = 2;
    if (gpu_opts() & 2) {
        /* Layout transitions explicitly handle shader/transfer consumers and producers. Between
         * passes in the same attachment layout only attachment accesses need ordering. Keeping
         * this dependency framebuffer-local also avoids a whole-graphics-pipeline drain per pass. */
        VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        deps[0] = (VkSubpassDependency){ VK_SUBPASS_EXTERNAL, 0, stages, stages,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_DEPENDENCY_BY_REGION_BIT };
        dep_count = 1;
    }
    VkRenderPassCreateInfo ci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, n, att, 1, &sub, dep_count, deps };
    pass_entry *e = (pass_entry *)calloc(1, sizeof *e);
    e->key = *k;
    if (vkCreateRenderPass(device, &ci, NULL, &e->pass) != VK_SUCCESS) R10_LOG("Vulkan: render pass creation failed");
    e->next = passes;
    passes = e;
    return e->pass;
}

typedef struct fb_entry { VkImageView views[9]; uint32_t count, width, height; VkRenderPass pass; VkFramebuffer fb; struct fb_entry *next; } fb_entry;
#define FB_BUCKETS 256
static fb_entry *framebuffers[FB_BUCKETS];

static VkFramebuffer framebuffer(VkRenderPass pass, const VkImageView *views, uint32_t count, uint32_t w, uint32_t h)
{
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t i = 0; i < count; ++i) { hash ^= (uint64_t)views[i]; hash *= 1099511628211ull; }
    unsigned b = (unsigned)(hash % FB_BUCKETS);
    for (fb_entry *e = framebuffers[b]; e; e = e->next)
        if (e->count == count && e->width == w && e->height == h && e->pass == pass && !memcmp(e->views, views, count * sizeof *views)) return e->fb;
    fb_entry *e = (fb_entry *)calloc(1, sizeof *e);
    memcpy(e->views, views, count * sizeof *views);
    e->count = count; e->width = w; e->height = h; e->pass = pass;
    VkFramebufferCreateInfo ci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, pass, count, views, w, h, 1 };
    vkCreateFramebuffer(device, &ci, NULL, &e->fb);
    e->next = framebuffers[b];
    framebuffers[b] = e;
    return e->fb;
}

static void forget_framebuffers(VkImageView view)
{
    for (unsigned b = 0; b < FB_BUCKETS; ++b)
        for (fb_entry **p = &framebuffers[b]; *p;) {
            int uses = 0;
            for (uint32_t i = 0; i < (*p)->count; ++i) if ((*p)->views[i] == view) uses = 1;
            if (uses) { fb_entry *e = *p; *p = e->next; dead_push(DEAD_FRAMEBUFFER, (uint64_t)e->fb, NULL); free(e); }
            else p = &(*p)->next;
        }
}

/* The pass being recorded. */
static struct {
    int active, depth_readonly;
    r10_view *rtv[8]; uint32_t rtv_count; r10_view *dsv;
    VkRenderPass pass;           /* compatible pass of the formats (LOAD) for the pipelines */
    uint32_t width, height;      /* the render area (top-left); the scene area when `limited` */
    int limited;
    uint32_t first_draw, last_draw;
    r10_query *occlusion;        /* an occlusion query running in this pass */
} cur;

/* The render scale draws the scene into the top-left of full-size targets (android/host/bioshock_render10.c).
 * While the host reports that scene area, passes on targets of the full size get it as their render area, so
 * a tiler bins, clears, loads and stores only that region: every pass of the Adreno 618 at 50 % covered all
 * 2400x1080 (an empty clear pass 1.8 ms).  A draw reaching outside restarts its pass on the whole target. */
static int area_full_next;
static unsigned area_restarts;

static void pending_clear_flush(r10_view *v);
static void occlusion_pass_end(void);
static void occlusion_pass_begin(void);
static void harvest(uint32_t frame);
static r10_query *active_occlusion;
#define QUERY_POOL_SIZE 2048
static VkQueryPool occlusion_pools[3];
static uint32_t occlusion_used[3];

static int debug_flags(void)
{
    static int flags = -1;
    if (flags < 0) { const char *e = getenv("BIOSHOCK_R10_DEBUG"); flags = e ? atoi(e) : 0; }
    return flags;
}

/* GPU time of a frame: timestamps around its commands, read when its fences have signalled. */
static VkQueryPool gpu_timer_pool;
static double gpu_timer_ns_per_tick;

/* Traced frames: GPU time of every render pass (timestamps before its begin and after its end). */
#define PASS_TIMERS 64
static VkQueryPool pass_timer_pool;
static struct { uint32_t color, depth, w, h, load_color, load_depth, first_draw, last_draw; const char *op; } pass_info[PASS_TIMERS];
static uint32_t pass_timer_count;
static int pass_timer_open;

static void end_pass(void)
{
    if (!cur.active) return;
    if (r10_dev && r10_dev->tracing) {
        /* who ends the pass: offsets in the library (llvm-addr2line -f -i -e libbioshock.so) */
        Dl_info a = { 0 };
        void *r0 = __builtin_return_address(0);
        dladdr(r0, &a);
        R10_LOG("PASS end after draw %u from +%lx", r10_dev->stats.draws, (unsigned long)((uintptr_t)r0 - (uintptr_t)a.dli_fbase));
    }
    occlusion_pass_end();
    vkCmdEndRenderPass(cmd);
    cur.active = 0;
    if (pass_timer_open) {
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pass_timer_pool, 2 * pass_timer_count + 1);
        pass_info[pass_timer_count].first_draw = cur.first_draw;
        pass_info[pass_timer_count].last_draw = cur.last_draw;
        ++pass_timer_count;
        pass_timer_open = 0;
    }
}

/* Traced frames: GPU time of work outside the passes (copies, mips, the present pass). */
static int op_timer_begin(const char *op, uint32_t w, uint32_t h)
{
    if (!r10_dev || !r10_dev->tracing || !pass_timer_pool || pass_timer_count >= PASS_TIMERS) return 0;
    end_pass();
    vkCmdResetQueryPool(cmd, pass_timer_pool, 2 * pass_timer_count, 2);
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pass_timer_pool, 2 * pass_timer_count);
    memset(&pass_info[pass_timer_count], 0, sizeof pass_info[0]);
    pass_info[pass_timer_count].op = op; pass_info[pass_timer_count].w = w; pass_info[pass_timer_count].h = h;
    return 1;
}
static void op_timer_end(int open)
{
    if (!open) return;
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pass_timer_pool, 2 * pass_timer_count + 1);
    ++pass_timer_count;
}

static pass_key targets_key(r10_view **rtv, uint32_t count, r10_view *dsv, int with_loads)
{
    pass_key k;
    memset(&k, 0, sizeof k);
    k.color_count = count;
    for (uint32_t i = 0; i < count; ++i) {
        if (!rtv[i]) continue;
        k.color[i] = img(rtv[i]->res)->format;
        vk_view *v = (vk_view *)rtv[i]->be;
        k.color_load[i] = (uint8_t)(with_loads && v->pending_clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD);
    }
    if (dsv) {
        k.depth = img(dsv->res)->format;
        vk_view *v = (vk_view *)dsv->be;
        k.depth_load = (uint8_t)(with_loads && v->pending_clear && (v->clear_aspects & VK_IMAGE_ASPECT_DEPTH_BIT) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD);
        k.stencil_load = (uint8_t)(with_loads && v->pending_clear && (v->clear_aspects & VK_IMAGE_ASPECT_STENCIL_BIT) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD);
        if (!img(dsv->res)->depth_kind || !dsv->fmt->stencil) k.stencil_load = (uint8_t)VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    }
    return k;
}

/* Begins a pass on the views; their pending clears become load ops. */
static int begin_pass(r10_view **rtv, uint32_t count, r10_view *dsv, int readonly)
{
    end_pass();
    uint32_t w = 0xFFFFFFFFu, h = 0xFFFFFFFFu;
    VkImageView views[9];
    VkClearValue clears[9];
    uint32_t n = 0;
    memset(clears, 0, sizeof clears);
    for (uint32_t i = 0; i < count; ++i) {
        if (!rtv[i]) continue;
        vk_image *im = img(rtv[i]->res);
        vk_view *v = (vk_view *)rtv[i]->be;
        transition(cmd, im, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        im->gpu_use = submit_serial;
        if (v->width < w) w = v->width;
        if (v->height < h) h = v->height;
        if (v->pending_clear) clears[n] = v->clear;
        views[n++] = v->view;
    }
    if (dsv) {
        vk_image *im = img(dsv->res);
        vk_view *v = (vk_view *)dsv->be;
        transition(cmd, im, readonly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        im->gpu_use = submit_serial;
        if (v->width < w) w = v->width;
        if (v->height < h) h = v->height;
        if (v->pending_clear) clears[n] = v->clear;
        views[n++] = v->view;
    }
    if (!n) return 0;
    pass_key k = targets_key(rtv, count, dsv, 1), compatible = targets_key(rtv, count, dsv, 0);
    k.depth_readonly = readonly;
    VkRenderPass pass = render_pass(&k);
    cur.depth_readonly = readonly;
    cur.pass = render_pass(&compatible);
    VkFramebuffer fb = framebuffer(cur.pass, views, n, w, h);
    uint32_t rw = w, rh = h;
    int limited = r10_area.w && w == r10_area.full_w && h == r10_area.full_h && !area_full_next;
    area_full_next = 0;
    if (limited) { rw = r10_area.w; rh = r10_area.h; }
    VkRenderPassBeginInfo bi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, pass, fb, { { 0, 0 }, { rw, rh } }, n, clears };
    if (r10_dev && r10_dev->tracing && gpu_timer_pool) {
        if (!pass_timer_pool) {
            VkQueryPoolCreateInfo qi = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_TIMESTAMP, 2 * PASS_TIMERS, 0 };
            if (vkCreateQueryPool(device, &qi, NULL, &pass_timer_pool) != VK_SUCCESS) pass_timer_pool = VK_NULL_HANDLE;
        }
        if (pass_timer_pool && pass_timer_count < PASS_TIMERS) {
            vkCmdResetQueryPool(cmd, pass_timer_pool, 2 * pass_timer_count, 2);
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pass_timer_pool, 2 * pass_timer_count);
            memset(&pass_info[pass_timer_count], 0, sizeof pass_info[0]);
            pass_info[pass_timer_count].color = count && rtv[0] ? (uint32_t)img(rtv[0]->res)->format : 0;
            pass_info[pass_timer_count].depth = dsv ? (uint32_t)img(dsv->res)->format : 0;
            pass_info[pass_timer_count].w = rw; pass_info[pass_timer_count].h = rh;
            pass_info[pass_timer_count].load_color = k.color_load[0]; pass_info[pass_timer_count].load_depth = k.depth_load;
            pass_info[pass_timer_count].first_draw = r10_dev->stats.draws + 1;
            pass_timer_open = 1;
            for (uint32_t i = 0; i < count; ++i) if (rtv[i])
                R10_LOG("PASS %u attachment c%u: fmt %u %ux%u@%04x load %u store %u samples 1", pass_timer_count, i,
                        k.color[i], ((vk_view *)rtv[i]->be)->width, ((vk_view *)rtv[i]->be)->height,
                        (unsigned)(((uintptr_t)rtv[i]->res >> 4) & 0xFFFF), k.color_load[i], VK_ATTACHMENT_STORE_OP_STORE);
            if (dsv)
                R10_LOG("PASS %u attachment ds: fmt %u %ux%u@%04x load %u/%u store %u/%u samples 1 readonly %d", pass_timer_count,
                        k.depth, ((vk_view *)dsv->be)->width, ((vk_view *)dsv->be)->height,
                        (unsigned)(((uintptr_t)dsv->res >> 4) & 0xFFFF), k.depth_load, k.stencil_load,
                        readonly && store_op_none ? VK_ATTACHMENT_STORE_OP_NONE_EXT : VK_ATTACHMENT_STORE_OP_STORE,
                        readonly && store_op_none ? VK_ATTACHMENT_STORE_OP_NONE_EXT : VK_ATTACHMENT_STORE_OP_STORE, readonly);
        }
    }
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
    for (uint32_t i = 0; i < count; ++i) if (rtv[i]) ((vk_view *)rtv[i]->be)->pending_clear = 0;
    if (dsv) ((vk_view *)dsv->be)->pending_clear = 0;
    cur.active = 1;
    cur.first_draw = cur.last_draw = 0;
    memcpy(cur.rtv, rtv, count * sizeof *rtv);
    cur.rtv_count = count;
    cur.dsv = dsv;
    cur.width = rw;
    cur.height = rh;
    cur.limited = limited;
    if (r10_dev) ++r10_dev->stats.passes;
    occlusion_pass_begin();
    return 1;
}

/* A clear nobody drew into: an empty pass with the clear as its load op. */
static void pending_clear_flush(r10_view *v)
{
    vk_view *bv = (vk_view *)v->be;
    if (!bv || !bv->pending_clear) return;
    if (v->obj.kind == R10_KIND_RTV) begin_pass(&v, 1, NULL, 0);
    else begin_pass(NULL, 0, v, 0);
    end_pass();
}

static int is_attachment(const r10_view *v)
{
    if (!cur.active) return 0;
    for (uint32_t i = 0; i < cur.rtv_count; ++i) if (cur.rtv[i] == v) return 1;
    return cur.dsv == v;
}

static int image_in_pass(const vk_image *im)
{
    if (!cur.active) return 0;
    for (uint32_t i = 0; i < cur.rtv_count; ++i) if (cur.rtv[i] && img(cur.rtv[i]->res) == im) return 1;
    return cur.dsv && img(cur.dsv->res) == im;
}

/* Views with pending clears of one resource (before it is read, copied or destroyed). */
#define MAX_PENDING 64
static r10_view *pending[MAX_PENDING];
static uint32_t pending_count;

static void pending_add(r10_view *v)
{
    for (uint32_t i = 0; i < pending_count; ++i) if (pending[i] == v) return;
    if (pending_count == MAX_PENDING) { pending_clear_flush(pending[0]); memmove(pending, pending + 1, --pending_count * sizeof *pending); }
    pending[pending_count++] = v;
}

static void pending_flush_resource(r10_resource *r)
{
    for (uint32_t i = 0; i < pending_count;) {
        if (pending[i]->res == r || !r) {
            r10_view *v = pending[i];
            memmove(pending + i, pending + i + 1, (--pending_count - i) * sizeof *pending);
            pending_clear_flush(v);
        } else ++i;
    }
}

static void pending_forget(r10_view *v)
{
    for (uint32_t i = 0; i < pending_count; ++i)
        if (pending[i] == v) { memmove(pending + i, pending + i + 1, (--pending_count - i) * sizeof *pending); return; }
}

/* A different attachment view of a resource must see its older logical clears before it writes.
 * This matters when an unused clear survives Present and the next frame binds an alias view. */
static void pending_flush_aliases(r10_view *v)
{
    if (!v || !(gpu_opts() & 1)) return;
    for (uint32_t i = 0; i < pending_count;) {
        if (pending[i] != v && pending[i]->res == v->res) {
            r10_view *other = pending[i];
            memmove(pending + i, pending + i + 1, (--pending_count - i) * sizeof *pending);
            pending_clear_flush(other);
        } else ++i;
    }
}

/* ------------------------------------------------------------------ submission */
/* Whether Direct3D work was recorded since the last submission: an EVENT query ended before any
 * completes with that submission (ReduceMouseLag ends one right after Present and waits for it a frame
 * later; tying it to the next submission would serialise the CPU and the GPU). */
static int work_recorded;

static void begin_frame_commands(void)
{
    vk_frame *f = &frames[frame_index];
    cmd = new_cb(f);
    work_recorded = 0;
    if (gpu_timer_pool && !f->timed && f->fence_count == 0) {
        vkCmdResetQueryPool(cmd, gpu_timer_pool, 2 * frame_index, 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, gpu_timer_pool, 2 * frame_index);
        f->timed = 1;
    }
    upload_cmd = VK_NULL_HANDLE;
    upload_used = 0;
}

static VkCommandBuffer uploads(void)
{
    if (!upload_cmd) upload_cmd = new_cb(&frames[frame_index]);
    upload_used = 1;
    return upload_cmd;
}

/* A lost device ends this start (the launcher's renderer failure policy, r10_failure.c): nothing drawn after it
 * reaches the screen, and the launcher offers another renderer when the loss came early. */
static void vk_lost(VkResult r, const char *what)
{
    if (r != VK_ERROR_DEVICE_LOST) return;
    char reason[160];
    snprintf(reason, sizeof reason, "%s: VK_ERROR_DEVICE_LOST (%d)", what, (int)r);
    r10_renderer_failed(1, reason);
}

/* A surface or swap chain the driver refuses before the first presented frame: the renderer did not start. A
 * surface that went away meanwhile (Home during the start) is no failure; the next window tries again. */
static void vk_present_refused(VkResult r, const char *what)
{
    vk_lost(r, what);
    if (r == VK_SUCCESS || r10_renderer_has_presented() || r == VK_ERROR_SURFACE_LOST_KHR || r == VK_ERROR_OUT_OF_DATE_KHR ||
        r == VK_ERROR_NATIVE_WINDOW_IN_USE_KHR) return;
    char reason[160];
    snprintf(reason, sizeof reason, "%s: %d", what, (int)r);
    r10_renderer_failed(0, reason);
}

static void wait_frame(vk_frame *f)
{
    if (!f->fence_count) return;
    VkResult r;
    unsigned tries = 0;
    uint64_t wait_start = r10_now_ns();
    void_machine_lend_begin();   /* the audio producer may render meanwhile (threads.c, Loans) */
    do { r = vkWaitForFences(device, f->fence_count, f->fences, VK_TRUE, 5000000000ull); }
    while ((r == VK_TIMEOUT || r == VK_ERROR_INITIALIZATION_FAILED) && ++tries < 100);
    void_machine_lend_end();
    if (r10_dev || void_spike_flag) {
        uint64_t waited = r10_now_ns() - wait_start;
        if (r10_dev) r10_dev->stats.wait_us += (uint32_t)(waited / 1000);
        if (void_spike_flag) void_spike_add(SPIKE_FENCE, waited, 1);
    }
    if (r != VK_SUCCESS) R10_LOG("Vulkan: frame fence wait %d", r);
    vk_lost(r, "vkWaitForFences");
    for (uint32_t i = 0; i < f->fence_count; ++i) vkDestroyFence(device, f->fences[i], NULL);
    f->fence_count = 0;
    if (f->serial > completed_serial) completed_serial = f->serial;
}

/* Submits what was recorded; `wait`/`signal` are the present semaphores of the frame's last submit. */
/* Completion marker: each submission ends with a write of its serial into a small host-visible buffer, so
 * whether the GPU finished it is a memory read.  vkGetFenceStatus of Turnip (PurpleVK) on KGSL waits for the
 * GPU (KGSL_IOCTL_DEVICE_WAITTIMESTAMP_CTXTID): 6.7 ms per frame of the game's query polls on the RMX3851,
 * the CPU and the GPU ran one after the other.  Fences stay for the waits that must block. */
static VkBuffer done_buf;
static VkDeviceMemory done_mem;
static volatile uint32_t *done_map;
static int done_coherent, done_tried;

static void done_marker_init(void)
{
    done_tried = 1;
    if (debug_flags() & 16384) { R10_LOG("Vulkan: completion marker off (fence status polling)"); return; }
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 64, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (vkCreateBuffer(device, &bi, NULL, &done_buf) != VK_SUCCESS) { done_buf = VK_NULL_HANDLE; return; }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, done_buf, &req);
    const VkMemoryPropertyFlags vis = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, coh = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                cached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    int type = memory_type(req.memoryTypeBits, vis | coh | cached, 0);
    if (type < 0) type = memory_type(req.memoryTypeBits, vis | coh, 0);
    if (type < 0) type = memory_type(req.memoryTypeBits, vis, 0);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, (uint32_t)(type < 0 ? 0 : type) };
    void *map = NULL;
    if (type < 0 || vkAllocateMemory(device, &ai, NULL, &done_mem) != VK_SUCCESS ||
        vkBindBufferMemory(device, done_buf, done_mem, 0) != VK_SUCCESS ||
        vkMapMemory(device, done_mem, 0, VK_WHOLE_SIZE, 0, &map) != VK_SUCCESS) {
        R10_LOG("Vulkan: no completion marker, fence status polling");
        vkDestroyBuffer(device, done_buf, NULL); done_buf = VK_NULL_HANDLE;
        if (done_mem) { vkFreeMemory(device, done_mem, NULL); done_mem = VK_NULL_HANDLE; }
        return;
    }
    done_coherent = (mem_props.memoryTypes[type].propertyFlags & coh) != 0;
    done_map = (volatile uint32_t *)map;
    *done_map = 0;
    R10_LOG("Vulkan: completion marker in memory type %d (%s)", type, done_coherent ? "coherent" : "invalidated");
}

/* The last serial the marker reports finished (0 without a marker). */
static uint64_t done_marker_read(void)
{
    if (!done_map) return 0;
    if (!done_coherent) {
        VkMappedMemoryRange range = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, done_mem, 0, VK_WHOLE_SIZE };
        vkInvalidateMappedMemoryRanges(device, 1, &range);
    }
    return __atomic_load_n(done_map, __ATOMIC_ACQUIRE);
}

static void present_drain(void);
static void submit(VkSemaphore wait, VkSemaphore signal)
{
    end_pass();
    present_drain();
    if (!done_tried) done_marker_init();
    if (done_buf) {
        /* after every command of the submission: its serial (f->serial below) */
        VkMemoryBarrier before = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, NULL, 0, NULL);
        vkCmdFillBuffer(cmd, done_buf, 0, 4, (uint32_t)submit_serial);
        VkMemoryBarrier after = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after, 0, NULL, 0, NULL);
    }
    vk_frame *f = &frames[frame_index];
    VkCommandBuffer list[2];
    uint32_t n = 0;
    if (upload_used) { vkEndCommandBuffer(upload_cmd); list[n++] = upload_cmd; }
    vkEndCommandBuffer(cmd);
    list[n++] = cmd;
    VkFence fence;
    VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, 0 };
    vkCreateFence(device, &fi, NULL, &fence);
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, wait ? 1u : 0u, wait ? &wait : NULL, &stage, n, list,
                        signal ? 1u : 0u, signal ? &signal : NULL };
    uint64_t submit_start = r10_now_ns();
    VkResult r = vkQueueSubmit(queue, 1, &si, fence);
    if (r10_dev) { ++r10_dev->stats.submits; r10_dev->stats.submit_us += (uint32_t)((r10_now_ns() - submit_start) / 1000); }
    if (r != VK_SUCCESS) R10_LOG("Vulkan: vkQueueSubmit %d", r);
    vk_lost(r, "vkQueueSubmit");
    if (f->fence_count == 16) wait_frame(f);
    f->fences[f->fence_count++] = fence;
    f->serial = submit_serial++;
    if (r10_dev) r10_dev->submitted = f->serial;
}

/* A submit in the middle of a frame (a query or a readback waits for it); the frame continues in a new
 * command buffer of the same frame slot. */
static void submit_partial(void)
{
    submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
    begin_frame_commands();
    if (r10_dev) { ++r10_dev->effect_binding_epoch; r10_dev->st.dirty = R10_DIRTY_ALL; }
}

static void wait_serial(uint64_t serial)
{
    if (serial <= completed_serial) return;
    for (int i = 0; i < FRAMES; ++i)
        if (frames[i].fence_count && frames[i].serial >= serial && serial > completed_serial) {
            /* wait for the frame's fences in order */
            vk_frame *f = &frames[i];
            uint64_t wait_start = r10_now_ns();
            void_machine_lend_begin();
            VkResult r = vkWaitForFences(device, f->fence_count, f->fences, VK_TRUE, 5000000000ull);
            void_machine_lend_end();
            if (r10_dev || void_spike_flag) {
                uint64_t waited = r10_now_ns() - wait_start;
                if (r10_dev) r10_dev->stats.wait_us += (uint32_t)(waited / 1000);
                if (void_spike_flag) void_spike_add(SPIKE_FENCE, waited, 1);
            }
            vk_lost(r, "vkWaitForFences");
            if (r == VK_SUCCESS && f->serial > completed_serial) completed_serial = f->serial;
        }
}

static void next_frame(void)
{
    frame_index = (frame_index + 1) % FRAMES;
    vk_frame *f = &frames[frame_index];
    wait_frame(f);
    if (f->timed == 2 && r10_dev) {
        uint64_t t[2];
        if (vkGetQueryPoolResults(device, gpu_timer_pool, 2 * frame_index, 2, sizeof t, t, sizeof t[0], VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && t[1] > t[0]) {
            r10_dev->stats.gpu_us += (uint32_t)((double)(t[1] - t[0]) * gpu_timer_ns_per_tick / 1000.0);
            ++r10_dev->stats.gpu_frames;
        }
    }
    f->timed = 0;
    harvest(frame_index);
    dead_flush(f);
    vkResetCommandPool(device, f->pool, 0);
    f->cb_next = 0;
    for (uint32_t i = 0; i < f->dpool_count; ++i) vkResetDescriptorPool(device, f->dpools[i], 0);
    f->dpool_next = 0;
    frame_reset_ring(f);
    begin_frame_commands();
    if (occlusion_pools[frame_index]) { vkCmdResetQueryPool(cmd, occlusion_pools[frame_index], 0, QUERY_POOL_SIZE); occlusion_used[frame_index] = 0; }
}

/* ------------------------------------------------------------------ dummies */
static VkImage dummy_image[4];
static vk_alloc dummy_mem[4];
static VkImageView dummy_view[8];   /* by VkImageViewType */
static VkSampler dummy_sampler;
static VkBuffer dummy_ubo;
static vk_alloc dummy_ubo_mem;

static int create_dummies(void)
{
    /* 2D (also 2D array view), cube (6 layers), 3D */
    struct { VkImageType type; uint32_t layers; VkImageCreateFlags flags; } kinds[3] = {
        { VK_IMAGE_TYPE_2D, 1, 0 }, { VK_IMAGE_TYPE_2D, 6, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT }, { VK_IMAGE_TYPE_3D, 1, 0 } };
    VkCommandBuffer c = uploads();
    for (int i = 0; i < 3; ++i) {
        VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, kinds[i].flags, kinds[i].type, VK_FORMAT_R8G8B8A8_UNORM,
                                 { 1, 1, 1 }, 1, kinds[i].layers, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                                 VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                                 VK_IMAGE_LAYOUT_UNDEFINED };
        if (vkCreateImage(device, &ci, NULL, &dummy_image[i]) != VK_SUCCESS) return 0;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, dummy_image[i], &req);
        if (!mem_alloc(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &dummy_mem[i])) return 0;
        vkBindImageMemory(device, dummy_image[i], dummy_mem[i].block->memory, dummy_mem[i].offset);
        vk_image tmp = { 0 };
        tmp.image = dummy_image[i]; tmp.aspect = VK_IMAGE_ASPECT_COLOR_BIT; tmp.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        transition(c, &tmp, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkClearColorValue zero = { { 0, 0, 0, 0 } };
        VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, kinds[i].layers };
        vkCmdClearColorImage(c, dummy_image[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
        transition(c, &tmp, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    VkImageViewType types[] = { VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_IMAGE_VIEW_TYPE_CUBE, VK_IMAGE_VIEW_TYPE_3D };
    int image_of[] = { 0, 0, 1, 2 };
    uint32_t layers_of[] = { 1, 1, 6, 1 };
    for (int i = 0; i < 4; ++i) {
        VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, dummy_image[image_of[i]], types[i],
                                     VK_FORMAT_R8G8B8A8_UNORM, { 0, 0, 0, 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers_of[i] } };
        if (vkCreateImageView(device, &vi, NULL, &dummy_view[types[i]]) != VK_SUCCESS) return 0;
    }
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = VK_LOD_CLAMP_NONE;
    vkCreateSampler(device, &si, NULL, &dummy_sampler);
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 65536, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    vkCreateBuffer(device, &bi, NULL, &dummy_ubo);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, dummy_ubo, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &dummy_ubo_mem)) return 0;
    memset(dummy_ubo_mem.map, 0, 65536);
    vkBindBufferMemory(device, dummy_ubo, dummy_ubo_mem.block->memory, dummy_ubo_mem.offset);
    return 1;
}

/* ------------------------------------------------------------------ swap chain */
static VkSurfaceKHR surface;
static VkSwapchainKHR swapchain;
static VkImage swap_images[8];
static VkImageView swap_views[8];
static VkFramebuffer swap_fbs[8];
/* Render-done semaphores per swap chain image: the presentation engine holds one until that image is
 * acquired again, which a per-frame-slot semaphore cannot guarantee. */
static VkSemaphore swap_done[8];
static uint32_t swap_count, swap_w, swap_h;
static VkFormat swap_format;
static VkSurfaceTransformFlagBitsKHR swap_transform;
static VkRenderPass present_pass;
static VkPipeline present_pipeline;
static VkPipelineLayout present_layout;
static VkDescriptorSetLayout present_set_layout;
static VkSampler present_sampler;
static ANativeWindow *swap_window;
static uint32_t window_serial = 0xFFFFFFFFu;
static int swap_broken;

/* Present on its own thread: vkQueuePresentKHR of the Adreno 618's driver took 1.48 ms of the game thread every
 * frame, a CPU-bound game's time.  The game thread hands over the image and goes on; every other use of the
 * queue or the swap chain (submits, acquires, waits for idle, swap chain changes) first waits for that present
 * (Vulkan's external synchronisation), which has long finished by then.  BIOSHOCK_R10_DEBUG bit 65536 presents
 * on the game thread. */
static pthread_mutex_t present_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t present_cond = PTHREAD_COND_INITIALIZER;
static int present_pending, present_started, present_async = -1;
static uint32_t present_index;
static VkSemaphore present_wait;
static uint32_t present_worker_us;

static void *present_main(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&present_lock);
    for (;;) {
        while (!present_pending) pthread_cond_wait(&present_cond, &present_lock);
        uint32_t index = present_index;
        VkSemaphore wait = present_wait;
        pthread_mutex_unlock(&present_lock);
        VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, NULL, 1, &wait, 1, &swapchain, &index, NULL };
        uint64_t start = r10_now_ns();
        VkResult r = vkQueuePresentKHR(queue, &pi);
        __atomic_add_fetch(&present_worker_us, (uint32_t)((r10_now_ns() - start) / 1000), __ATOMIC_RELAXED);
        /* The launcher's first presented frame, and a lost device ends the start (r10_failure.c). */
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) r10_renderer_presented();
        else vk_lost(r, "vkQueuePresentKHR");
        pthread_mutex_lock(&present_lock);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) swap_broken = 1;
        else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) R10_LOG("Vulkan: present %d", r);
        present_pending = 0;
        pthread_cond_broadcast(&present_cond);
    }
    return NULL;
}

/* Waits until no present is in flight (before the queue or the swap chain is used). */
static void present_drain(void)
{
    if (!present_started) return;
    uint64_t t = void_spike_time();
    pthread_mutex_lock(&present_lock);
    if (present_pending) {
        pthread_mutex_unlock(&present_lock);
        void_machine_lend_begin();
        pthread_mutex_lock(&present_lock);
        while (present_pending) pthread_cond_wait(&present_cond, &present_lock);
        pthread_mutex_unlock(&present_lock);
        void_machine_lend_end();
        if (t) void_spike_add(SPIKE_DRAIN, void_perf_now_ns() - t, 1);
        return;
    }
    pthread_mutex_unlock(&present_lock);
}

/* 1 when the present was handed to the worker; 0 to present here. */
static int present_handoff(uint32_t index, VkSemaphore wait)
{
    if (present_async < 0) {
        present_async = !(debug_flags() & 65536);
        R10_LOG("Vulkan: present on %s", present_async ? "its own thread" : "the game thread");
    }
    if (!present_async) return 0;
    if (!present_started) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, present_main, NULL)) { present_async = 0; return 0; }
        pthread_detach(thread);
        present_started = 1;
    }
    pthread_mutex_lock(&present_lock);
    while (present_pending) pthread_cond_wait(&present_cond, &present_lock);
    present_index = index;
    present_wait = wait;
    present_pending = 1;
    pthread_cond_broadcast(&present_cond);
    pthread_mutex_unlock(&present_lock);
    return 1;
}

static void destroy_swapchain(void)
{
    present_drain();
    if (device) vkDeviceWaitIdle(device);
    for (uint32_t i = 0; i < swap_count; ++i) {
        if (swap_fbs[i]) vkDestroyFramebuffer(device, swap_fbs[i], NULL);
        if (swap_views[i]) vkDestroyImageView(device, swap_views[i], NULL);
        if (swap_done[i]) vkDestroySemaphore(device, swap_done[i], NULL);
        swap_fbs[i] = VK_NULL_HANDLE; swap_views[i] = VK_NULL_HANDLE; swap_done[i] = VK_NULL_HANDLE;
    }
    swap_count = 0;
    if (swapchain) vkDestroySwapchainKHR(device, swapchain, NULL);
    swapchain = VK_NULL_HANDLE;
}

static void destroy_surface(void)
{
    destroy_swapchain();
    if (surface) vkDestroySurfaceKHR(instance, surface, NULL);
    surface = VK_NULL_HANDLE;
    if (swap_window) ANativeWindow_release(swap_window);
    swap_window = NULL;
}

static int create_swapchain(void)
{
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps) != VK_SUCCESS) return 0;
    uint32_t n = 0;
    VkSurfaceFormatKHR formats[32];
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &n, NULL);
    if (n > 32) n = 32;
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &n, formats);
    swap_format = VK_FORMAT_R8G8B8A8_UNORM;
    int found = 0;
    for (uint32_t i = 0; i < n; ++i) if (formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) found = 1;
    if (!found && n) swap_format = formats[0].format;
    swap_transform = caps.currentTransform;
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) { extent.width = (uint32_t)ANativeWindow_getWidth(swap_window); extent.height = (uint32_t)ANativeWindow_getHeight(swap_window); }
    if (!extent.width || !extent.height) return 0;
    /* Pre-rotation: Android reports the extent in the window's orientation; a swap chain that takes
     * over a 90/270 degree rotation has the display's native orientation, and the present pass rotates. */
    if (swap_transform & (VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR)) {
        uint32_t w = extent.width;
        extent.width = extent.height;
        extent.height = w;
    }
    uint32_t images = caps.minImageCount < 3 ? 3 : caps.minImageCount;
    if (caps.maxImageCount && images > caps.maxImageCount) images = caps.maxImageCount;
    VkCompositeAlphaFlagBitsKHR alpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                      : (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR) ? VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
                                      : VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, NULL, 0, surface, images, swap_format,
                                    VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, extent, 1, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                    VK_SHARING_MODE_EXCLUSIVE, 0, NULL, swap_transform, alpha, VK_PRESENT_MODE_FIFO_KHR, VK_TRUE,
                                    VK_NULL_HANDLE };
    VkResult r = vkCreateSwapchainKHR(device, &ci, NULL, &swapchain);
    if (r != VK_SUCCESS) {
        R10_LOG("Vulkan: vkCreateSwapchainKHR %d", r);
        swapchain = VK_NULL_HANDLE;
        vk_present_refused(r, "vkCreateSwapchainKHR");
        return 0;
    }
    swap_w = extent.width; swap_h = extent.height;
    swap_count = 8;
    vkGetSwapchainImagesKHR(device, swapchain, &swap_count, swap_images);
    for (uint32_t i = 0; i < swap_count; ++i) {
        VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, swap_images[i], VK_IMAGE_VIEW_TYPE_2D, swap_format,
                                     { 0, 0, 0, 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        vkCreateImageView(device, &vi, NULL, &swap_views[i]);
        VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, present_pass, 1, &swap_views[i], swap_w, swap_h, 1 };
        vkCreateFramebuffer(device, &fi, NULL, &swap_fbs[i]);
        VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(device, &sci, NULL, &swap_done[i]);
    }
    R10_LOG("Vulkan: swap chain %ux%u, %u images, transform %u", swap_w, swap_h, swap_count, (unsigned)swap_transform);
    return 1;
}

/* Follows the activity's window; 0 while there is none (the caller skips the present). */
static int follow_window(void)
{
    uint32_t serial = 0;
    void *current = void_android_window_current ? void_android_window_current(&serial, 0) : NULL;
    present_drain();
    if (serial == window_serial && swapchain && !swap_broken) return 1;
    if (serial != window_serial || !current) {
        destroy_surface();
        window_serial = serial;
        if (void_android_window_ack) void_android_window_ack(serial);
        if (!current) {
            R10_LOG("Vulkan: surface gone, the game waits for the activity");
            void_blocking_begin();
            current = void_android_window_current(&serial, 1);
            void_blocking_end();
            window_serial = serial;
        }
        swap_window = ut3_dxvk_native_window ? (ANativeWindow *)ut3_dxvk_native_window() : NULL;
        if (!swap_window) return 0;
        VkAndroidSurfaceCreateInfoKHR si = { VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, NULL, 0, swap_window };
        VkResult created = vkCreateAndroidSurfaceKHR(instance, &si, NULL, &surface);
        if (created != VK_SUCCESS) {
            R10_LOG("Vulkan: surface creation failed %d", created);
            surface = VK_NULL_HANDLE;
            vk_present_refused(created, "vkCreateAndroidSurfaceKHR");
            return 0;
        }
        VkBool32 ok = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(gpu, queue_family, surface, &ok);
        if (void_android_window_ack) void_android_window_ack(serial);
    } else destroy_swapchain();
    swap_broken = 0;
    return create_swapchain();
}

/* ------------------------------------------------------------------ init */
static int load_instance_funcs(void)
{
    int ok = 1;
#define LOAD_I(name) name = (PFN_##name)vkGetInstanceProcAddr_(instance, #name); if (!name && strcmp(#name, "vkGetPhysicalDeviceProperties2")) { R10_LOG("Vulkan: missing %s", #name); ok = 0; }
    VK_INSTANCE_FUNCS(LOAD_I)
#undef LOAD_I
    return ok;
}

static int load_device_funcs(void)
{
    int ok = 1;
#define LOAD_D(name) name = (PFN_##name)vkGetDeviceProcAddr(device, #name); if (!name) { R10_LOG("Vulkan: missing %s", #name); ok = 0; }
    VK_DEVICE_FUNCS(LOAD_D)
#undef LOAD_D
    return ok;
}

static VkShaderModule module_from(const uint32_t *code, size_t bytes)
{
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, bytes, code };
    VkShaderModule m = VK_NULL_HANDLE;
    uint64_t t = void_spike_time();
    CRYO_LS_CALL(CLS_PIPE, vkCreateShaderModule(device, &ci, NULL, &m));
    if (t) void_spike_add(SPIKE_SHADER, void_perf_now_ns() - t, 1);
    return m;
}

static int create_present_pipeline(void)
{
    VkAttachmentDescription a = { 0, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
                                  VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED,
                                  VK_IMAGE_LAYOUT_PRESENT_SRC_KHR };
    a.format = swap_format ? swap_format : VK_FORMAT_R8G8B8A8_UNORM;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 1, &ref, NULL, NULL, 0, NULL };
    VkSubpassDependency dep = { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 };
    VkRenderPassCreateInfo rp = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &a, 1, &sub, 1, &dep };
    if (vkCreateRenderPass(device, &rp, NULL, &present_pass) != VK_SUCCESS) return 0;
    VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo sl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &b };
    vkCreateDescriptorSetLayout(device, &sl, NULL, &present_set_layout);
    VkPushConstantRange pr = { VK_SHADER_STAGE_VERTEX_BIT, 0, 32 };
    VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &present_set_layout, 1, &pr };
    CRYO_LS_CALL(CLS_PIPE, vkCreatePipelineLayout(device, &pl, NULL, &present_layout));
    VkShaderModule vs = module_from(r10_present_vert, sizeof r10_present_vert), fs = module_from(r10_present_frag, sizeof r10_present_frag);
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba = { 0 };
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE, VK_LOGIC_OP_COPY, 1, &cba };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dyn };
    VkGraphicsPipelineCreateInfo pi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 2, stages, &vi, &ia, NULL, &vp, &rs, &ms, NULL, &cb, &ds,
                                        present_layout, present_pass, 0, VK_NULL_HANDLE, -1 };
    VkResult r = CRYO_LS_CALL(CLS_PIPE, vkCreateGraphicsPipelines(device, pipeline_cache, 1, &pi, NULL, &present_pipeline));
    vkDestroyShaderModule(device, vs, NULL);
    vkDestroyShaderModule(device, fs, NULL);
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(device, &si, NULL, &present_sampler);
    return r == VK_SUCCESS;
}

static void load_pipeline_cache(void)
{
    const char *dir = void_data_dir();
    const char *driver = getenv("BIOSHOCK_VULKAN_DRIVER");
    snprintf(pipeline_cache_path, sizeof pipeline_cache_path, "%s/r10-pipeline-cache-%s.bin", dir ? dir : ".", driver && *driver ? driver : "system");
    void *data = NULL;
    size_t size = 0;
    FILE *f = fopen(pipeline_cache_path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n > 32 && n < (64l << 20)) {
            data = malloc((size_t)n);
            if (fread(data, 1, (size_t)n, f) == (size_t)n) size = (size_t)n;
        }
        fclose(f);
    }
    /* A cache of another driver or GPU is ignored by the driver itself (header check). */
    VkPipelineCacheCreateInfo ci = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, NULL, 0, size, data };
    if (vkCreatePipelineCache(device, &ci, NULL, &pipeline_cache) != VK_SUCCESS) {
        ci.initialDataSize = 0; ci.pInitialData = NULL;
        vkCreatePipelineCache(device, &ci, NULL, &pipeline_cache);
    }
    R10_LOG("Vulkan: pipeline cache %s (%zu bytes)", pipeline_cache_path, size);
    free(data);
}

static void save_pipeline_cache(void);
extern void void_native_worker_affinity_begin(void);   /* threads.c */
extern void void_native_worker_affinity_end(void);
static uint32_t pipelines_since_save;   /* pipelines created since the cache was last written */
static int save_running;                /* a background save is writing the cache */

static void *save_worker(void *arg)
{
    (void)arg;
    uint64_t start = r10_now_ns();
    save_pipeline_cache();
    static unsigned logged;
    if (logged++ < 8) R10_LOG("Vulkan: pipeline cache saved in the background in %.1f ms", (r10_now_ns() - start) / 1e6);
    __atomic_store_n(&save_running, 0, __ATOMIC_RELEASE);
    return NULL;
}

/* The periodic save runs beside the game: vkGetPipelineCacheData is internally synchronized with the pipeline
 * creations of the game thread (no VK_PIPELINE_CACHE_CREATE_EXTERNALLY_SYNCHRONIZED_BIT), and the serialization
 * and file writes took 80-280 ms of the game thread every minute (POCO X3 NFC).  Only new pipelines start one. */
static void save_pipeline_cache_async(void)
{
    if (!pipeline_cache || !pipeline_cache_path[0] || !__atomic_load_n(&pipelines_since_save, __ATOMIC_RELAXED)) return;
    if (__atomic_exchange_n(&save_running, 1, __ATOMIC_ACQ_REL)) return;
    __atomic_store_n(&pipelines_since_save, 0, __ATOMIC_RELAXED);
    pthread_t t;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    void_native_worker_affinity_begin();   /* a native worker: Android's mask, not the guest's core */
    int error = pthread_create(&t, &attr, save_worker, NULL);
    void_native_worker_affinity_end();
    pthread_attr_destroy(&attr);
    if (error) { __atomic_store_n(&save_running, 0, __ATOMIC_RELEASE); save_pipeline_cache(); }
}

/* Shutdown: a background save finishes first (the device and the cache outlive it). */
static void save_pipeline_cache_wait(void)
{
    for (int i = 0; i < 2000 && __atomic_load_n(&save_running, __ATOMIC_ACQUIRE); ++i) usleep(1000);
}

static void save_pipeline_cache(void)
{
    if (!pipeline_cache || !pipeline_cache_path[0]) return;
    size_t size = 0;
    if (vkGetPipelineCacheData(device, pipeline_cache, &size, NULL) != VK_SUCCESS || !size) return;
    void *data = malloc(size);
    if (vkGetPipelineCacheData(device, pipeline_cache, &size, data) == VK_SUCCESS) {
        char tmp[1220];
        snprintf(tmp, sizeof tmp, "%s.tmp", pipeline_cache_path);
        FILE *f = fopen(tmp, "wb");
        if (f && fwrite(data, 1, size, f) == size && !fclose(f)) rename(tmp, pipeline_cache_path);
        else if (f) fclose(f);
    }
    free(data);
}

/* Sampled and linearly filtered as it is.  Per format, not per feature: textureCompressionBC promises every one
 * of BC1-7, and a driver without BC6H/BC7 (PowerVR D-Series) still samples BC1-3, which its format queries
 * report - the specification's way to use single formats. */
static int texture_format_ok(VkFormat f)
{
    static VkFormat checked[32];
    static int result[32];
    static unsigned count;
    for (unsigned i = 0; i < count; ++i) if (checked[i] == f) return result[i];
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(gpu, f, &fp);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    int ok = (fp.optimalTilingFeatures & need) == need;
    if (count < 32) { checked[count] = f; result[count] = ok; ++count; }
    return ok;
}

static int vk_test_no_bc(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_TEST_NO_BC"); on = e && !strcmp(e, "1"); }
    return on;
}

static int vk_init(r10_device *d)
{
    (void)d;
    char error[512] = "";
    /* Every `return 0` below names its cause for the launcher (r10_start_error; r10_device_create reports it). */
    vkGetInstanceProcAddr_ = r10_vk_loader(error, sizeof error);
    if (!vkGetInstanceProcAddr_) { R10_LOG("Vulkan: %s", error); r10_start_error("%s", error); return 0; }
    vkCreateInstance_ = (PFN_vkCreateInstance)vkGetInstanceProcAddr_(NULL, "vkCreateInstance");
    const char *exts[] = { "VK_KHR_surface", "VK_KHR_android_surface", "VK_KHR_get_physical_device_properties2" };
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "BioShock", 1, "BioShock native D3D10", 1, VK_API_VERSION_1_1 };
    VkInstanceCreateInfo ii = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 3, exts };
    VkResult r = vkCreateInstance_ ? vkCreateInstance_(&ii, NULL, &instance) : VK_ERROR_INITIALIZATION_FAILED;
    if (r != VK_SUCCESS) { ii.enabledExtensionCount = 2; r = vkCreateInstance_ ? vkCreateInstance_(&ii, NULL, &instance) : r; }
    if (r != VK_SUCCESS) { R10_LOG("Vulkan: vkCreateInstance %d", r); r10_start_error("vkCreateInstance: %d", r); return 0; }
    if (!load_instance_funcs()) { r10_start_error("the Vulkan driver lacks instance functions (see cryostasis.log)"); return 0; }
    uint32_t count = 1;
    if (vkEnumeratePhysicalDevices(instance, &count, &gpu) < 0 || !count) {
        R10_LOG("Vulkan: no GPU");
        r10_start_error("vkEnumeratePhysicalDevices: no GPU");
        return 0;
    }
    vkGetPhysicalDeviceProperties(gpu, &gpu_props);
    vkGetPhysicalDeviceFeatures(gpu, &gpu_features);
    vkGetPhysicalDeviceMemoryProperties(gpu, &mem_props);
    if (VK_API_VERSION_MINOR(gpu_props.apiVersion) < 1 && VK_API_VERSION_MAJOR(gpu_props.apiVersion) == 1) {
        R10_LOG("Vulkan: the driver offers %u.%u, 1.1 is required", VK_API_VERSION_MAJOR(gpu_props.apiVersion), VK_API_VERSION_MINOR(gpu_props.apiVersion));
        r10_start_error("%s offers Vulkan %u.%u, 1.1 is required", gpu_props.deviceName,
                        VK_API_VERSION_MAJOR(gpu_props.apiVersion), VK_API_VERSION_MINOR(gpu_props.apiVersion));
        return 0;
    }
    uint32_t families = 16;
    VkQueueFamilyProperties qf[16];
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, qf);
    queue_family = UINT32_MAX;
    for (uint32_t i = 0; i < families; ++i) if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { queue_family = i; break; }
    uint32_t timestamp_bits = queue_family < families ? qf[queue_family].timestampValidBits : 0;
    if (queue_family == UINT32_MAX) { r10_start_error("%s: no graphics queue", gpu_props.deviceName); return 0; }
    VkPhysicalDeviceFeatures enable = { 0 };
    /* Direct3D reads past the end of a bound constant or vertex buffer as zero, and the game binds
     * constant buffers smaller than its shaders declare: without robust access that is undefined (no
     * picture on Adreno's driver, a GPU fault on Turnip).  DXVK requires the feature for the same reason. */
    enable.robustBufferAccess = gpu_features.robustBufferAccess;
    { const char *e = getenv("BIOSHOCK_R10_DEBUG"); if (e && (atoi(e) & 128)) enable.robustBufferAccess = VK_FALSE; }   /* measurements */
    enable.shaderClipDistance = gpu_features.shaderClipDistance;
    enable.samplerAnisotropy = gpu_features.samplerAnisotropy;
    enable.textureCompressionBC = gpu_features.textureCompressionBC;
    /* The converted texture pack (r10_pack.c) is ASTC 4x4 or ETC2; single formats are also checked as below. */
    enable.textureCompressionASTC_LDR = gpu_features.textureCompressionASTC_LDR;
    enable.textureCompressionETC2 = gpu_features.textureCompressionETC2;
    enable.depthClamp = gpu_features.depthClamp;
    enable.depthBiasClamp = gpu_features.depthBiasClamp;
    enable.independentBlend = gpu_features.independentBlend;
    enable.fillModeNonSolid = gpu_features.fillModeNonSolid;
    enable.fragmentStoresAndAtomics = gpu_features.fragmentStoresAndAtomics;
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, queue_family, 1, &priority };
    const char *dexts[3] = { "VK_KHR_swapchain", NULL };
    uint32_t dext_count = 1;
    /* FP16 arithmetic (the FSR1 EASU filter in half precision, double rate on mobile GPUs). */
    VkPhysicalDeviceShaderFloat16Int8FeaturesKHR f16 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES_KHR };
    {
        uint32_t n = 0;
        vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, NULL);
        VkExtensionProperties *ext = n ? (VkExtensionProperties *)calloc(n, sizeof *ext) : NULL;
        int has_f16 = 0;
        if (ext && vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, ext) >= 0)
            for (uint32_t i = 0; i < n; ++i) {
                if (!strcmp(ext[i].extensionName, "VK_KHR_shader_float16_int8")) has_f16 = 1;
                if (!strcmp(ext[i].extensionName, "VK_EXT_load_store_op_none")) store_op_none = 1;
            }
        if (store_op_none) dexts[dext_count++] = "VK_EXT_load_store_op_none";
        R10_LOG("Vulkan: read-only depth store-op-none %d, GPU opts %d", store_op_none, gpu_opts());
        free(ext);
        PFN_vkGetPhysicalDeviceFeatures2 features2 = (PFN_vkGetPhysicalDeviceFeatures2)vkGetInstanceProcAddr_(instance, "vkGetPhysicalDeviceFeatures2");
        if (!features2) features2 = (PFN_vkGetPhysicalDeviceFeatures2)vkGetInstanceProcAddr_(instance, "vkGetPhysicalDeviceFeatures2KHR");
        /* Requested for measurements only: Adreno 618's driver runs the fp16 EASU at half the speed of fp32. */
        if (has_f16 && features2 && gpu_features.shaderInt16 && (debug_flags() & 8192)) {
            VkPhysicalDeviceFeatures2 all = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f16 };
            features2(gpu, &all);
            if (f16.shaderFloat16) {
                f16.shaderInt8 = VK_FALSE;
                f16.pNext = NULL;
                enable.shaderInt16 = VK_TRUE;
                dexts[dext_count++] = "VK_KHR_shader_float16_int8";
                half_shaders = 1;
            }
        }
    }
    VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, half_shaders ? &f16 : NULL, 0, 1, &qi, 0, NULL, dext_count, dexts, &enable };
    r = vkCreateDevice(gpu, &di, NULL, &device);
    if (r != VK_SUCCESS) { R10_LOG("Vulkan: vkCreateDevice %d", r); r10_start_error("%s: vkCreateDevice: %d", gpu_props.deviceName, r); return 0; }
    if (!load_device_funcs()) { r10_start_error("the Vulkan driver lacks device functions (see cryostasis.log)"); return 0; }
    robust_vertex_access = enable.robustBufferAccess != 0;
    vkGetDeviceQueue(device, queue_family, 0, &queue);
    if (timestamp_bits && gpu_props.limits.timestampPeriod > 0.0f) {
        VkQueryPoolCreateInfo qi2 = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_TIMESTAMP, 2 * FRAMES, 0 };
        if (vkCreateQueryPool(device, &qi2, NULL, &gpu_timer_pool) != VK_SUCCESS) gpu_timer_pool = VK_NULL_HANDLE;
        gpu_timer_ns_per_tick = gpu_props.limits.timestampPeriod;
    }
    VkFormatProperties fp;
    /* BC per format (vk_samples): "BC" in the line below counts BC1-3 sampled as they are, whatever the
     * textureCompressionBC feature says (it promises all of BC1-7; PowerVR samples BC1-3 without it). */
    bc_ok = 1;
    static const VkFormat bc13[6] = { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, VK_FORMAT_BC1_RGBA_SRGB_BLOCK, VK_FORMAT_BC2_UNORM_BLOCK,
                                      VK_FORMAT_BC2_SRGB_BLOCK, VK_FORMAT_BC3_UNORM_BLOCK, VK_FORMAT_BC3_SRGB_BLOCK };
    for (int i = 0; i < 6; ++i) bc_ok &= texture_format_ok(bc13[i]);
    if (vk_test_no_bc()) bc_ok = 0;
    vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_BC3_SRGB_BLOCK, &fp);
    uint32_t bc_features = fp.optimalTilingFeatures;
    vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_D24_UNORM_S8_UINT, &fp);
    d24s8_ok = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
    r10_vulkan_backend.bc_supported = bc_ok;
    r10_vulkan_backend.pack_formats =
        (texture_format_ok(VK_FORMAT_ASTC_4x4_UNORM_BLOCK) && texture_format_ok(VK_FORMAT_ASTC_4x4_SRGB_BLOCK) ? R10_PACK_ASTC : 0) |
        (texture_format_ok(VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK) && texture_format_ok(VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK) ? R10_PACK_ETC2 : 0);
    R10_LOG("Vulkan: textureCompressionBC %u (BC3 sRGB features %08X), ASTC LDR %u, ETC2 %u; converted pack formats %d%s",
            gpu_features.textureCompressionBC, bc_features, gpu_features.textureCompressionASTC_LDR, gpu_features.textureCompressionETC2,
            r10_vulkan_backend.pack_formats, (debug_flags() & 131072) ? "; BC decoded on the CPU (BIOSHOCK_R10_DEBUG 131072)" : "");
    char version[96];
    snprintf(version, sizeof version, "Vulkan %u.%u.%u, driver %08X", VK_API_VERSION_MAJOR(gpu_props.apiVersion),
             VK_API_VERSION_MINOR(gpu_props.apiVersion), VK_API_VERSION_PATCH(gpu_props.apiVersion), gpu_props.driverVersion);
    R10_LOG("Vulkan: %s, %s; BC %d, D24S8 %d, robustBufferAccess supported=%u enabled=%u, fp16 %d, clip distance %d, anisotropy %d, depth clamp %d, UBO alignment %llu",
            gpu_props.deviceName, version, bc_ok, d24s8_ok, gpu_features.robustBufferAccess, enable.robustBufferAccess, half_shaders, gpu_features.shaderClipDistance, gpu_features.samplerAnisotropy,
            gpu_features.depthClamp, (unsigned long long)gpu_props.limits.minUniformBufferOffsetAlignment);
    if (void_android_gpu_strings) void_android_gpu_strings(gpu_props.deviceName, version);
    for (int i = 0; i < FRAMES; ++i) {
        VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, queue_family };
        vkCreateCommandPool(device, &pi, NULL, &frames[i].pool);
        VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(device, &si, NULL, &frames[i].acquire);
        vkCreateSemaphore(device, &si, NULL, &frames[i].done);
    }
    load_pipeline_cache();
    begin_frame_commands();
    if (!create_dummies()) { R10_LOG("Vulkan: dummy resources failed"); r10_start_error("Vulkan default resources could not be created"); return 0; }
    swap_format = VK_FORMAT_R8G8B8A8_UNORM;
    if (!create_present_pipeline()) { R10_LOG("Vulkan: present pipeline failed"); r10_start_error("the Vulkan present pipeline could not be created"); return 0; }
    return 1;
}

static void vk_shutdown(r10_device *d) { (void)d; save_pipeline_cache_wait(); save_pipeline_cache(); }

/* ------------------------------------------------------------------ resources */
static int vk_samples(const r10_format *f);

/* What the image stores: the format itself, the converted pack's blocks (r10_pack.c) or decoded RGBA8. */
static VkFormat store_format(const r10_resource *r, int *decoded, int *converted)
{
    const r10_format *f = r->fmt;
    *decoded = *converted = 0;
    if (f->kind == R10_FMT_BC && r->converted) {
        *converted = 1;
        if (r10_pack_family() == R10_PACK_ETC2) return f->srgb ? VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK : VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK;
        return f->srgb ? VK_FORMAT_ASTC_4x4_SRGB_BLOCK : VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
    }
    if (f->kind == R10_FMT_BC && !vk_samples(f)) { *decoded = 1; return f->srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM; }
    if ((VkFormat)f->vk == VK_FORMAT_D24_UNORM_S8_UINT && !d24s8_ok) return VK_FORMAT_D32_SFLOAT_S8_UINT;
    return (VkFormat)f->vk;
}

/* Render target formats need COLOR_ATTACHMENT and BLEND (the game blends into its HDR target), which
 * Vulkan does not require for every format; one without them is stored in a wider format of the same
 * channels, which views, clears and draws then use as well. */
static VkFormat color_target_format(VkFormat f)
{
    static VkFormat checked[16], result[16];
    static unsigned count;
    for (unsigned i = 0; i < count; ++i) if (checked[i] == f) return result[i];
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(gpu, f, &fp);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
                                      VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    VkFormat use = f;
    if (f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 && (debug_flags() & 1024)) fp.optimalTilingFeatures = 0;   /* measurements */
    if ((fp.optimalTilingFeatures & need) != need) {
        switch (f) {
        case VK_FORMAT_B10G11R11_UFLOAT_PACK32: case VK_FORMAT_R16G16_SFLOAT: case VK_FORMAT_R16_SFLOAT:
        case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: use = VK_FORMAT_R16G16B16A16_SFLOAT; break;
        case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_R16G16B16A16_UNORM: use = VK_FORMAT_R16G16B16A16_SFLOAT; break;
        default: use = VK_FORMAT_R8G8B8A8_UNORM; break;
        }
        R10_LOG("Vulkan: format %d cannot be a blended render target (features %08X); stored as %d", (int)f,
                (unsigned)fp.optimalTilingFeatures, (int)use);
    }
    if (count < 16) { checked[count] = f; result[count] = use; ++count; }
    return use;
}

static VkFormat unorm_of(VkFormat f)
{
    switch (f) {
    case VK_FORMAT_R8G8B8A8_SRGB: return VK_FORMAT_R8G8B8A8_UNORM;
    case VK_FORMAT_B8G8R8A8_SRGB: return VK_FORMAT_B8G8R8A8_UNORM;
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case VK_FORMAT_BC2_SRGB_BLOCK: return VK_FORMAT_BC2_UNORM_BLOCK;
    case VK_FORMAT_BC3_SRGB_BLOCK: return VK_FORMAT_BC3_UNORM_BLOCK;
    case VK_FORMAT_ASTC_4x4_SRGB_BLOCK: return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
    case VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK: return VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK;
    default: return f;
    }
}

/* BC formats sampled as they are; sRGB ones need their UNORM twin too (the view of "HDR off"). */
static int vk_samples(const r10_format *f)
{
    if (f->kind != R10_FMT_BC) return 1;
    if (vk_test_no_bc()) return 0;
    if (debug_flags() & 131072) return 0;   /* measurements: BC decoded on the CPU as before 2026-11-21 */
    VkFormat own = (VkFormat)f->vk, unorm = unorm_of(own);
    return texture_format_ok(own) && (unorm == own || texture_format_ok(unorm));
}

static VkCommandBuffer upload_image(VkCommandBuffer c, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h,
                                    uint32_t depth, const void *data, uint32_t pitch, uint32_t slice);
static int image_create(r10_resource *r, vk_image *im);

static int create_buffer_home(r10_resource *r, vk_buffer *b)
{
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, r->desc.width,
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (vkCreateBuffer(device, &bi, NULL, &b->buffer) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, b->buffer, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 1, &b->mem) &&
        !mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &b->mem)) {
        vkDestroyBuffer(device, b->buffer, NULL);
        b->buffer = VK_NULL_HANDLE;
        return 0;
    }
    vkBindBufferMemory(device, b->buffer, b->mem.block->memory, b->mem.offset);
    return 1;
}

static int vk_resource_create(r10_device *d, r10_resource *r, const uint32_t *init)
{
    (void)d;
    if (r->desc.dim == R10_DIM_BUFFER) {
        vk_buffer *b = (vk_buffer *)calloc(1, sizeof *b);
        r->be = b;
        if (r->desc.bind & D3D10_BIND_CONSTANT_BUFFER) {
            if (r->desc.usage != D3D10_USAGE_DYNAMIC) {
                b->data = (uint8_t *)calloc(1, r->desc.width);
                if (init && init[0]) memcpy(b->data, GPTR(init[0]), r->desc.width);
            }
            return 1;
        }
        if (r->desc.usage == D3D10_USAGE_STAGING || r->desc.usage == D3D10_USAGE_DYNAMIC) return 1;   /* homes appear at the first static upload */
        if (!create_buffer_home(r, b)) return 0;
        if (init && init[0]) memcpy(b->mem.map, GPTR(init[0]), r->desc.width);
        return 1;
    }
    vk_image *im = (vk_image *)calloc(1, sizeof *im);
    r->be = im;
    if (r->desc.usage == D3D10_USAGE_STAGING) return 1;   /* staging textures live in their shadow */
    if (!image_create(r, im)) return 0;
    if (init) {
        VkCommandBuffer c = uploads();
        for (uint32_t s = 0; s < r->subresources; ++s) {
            const uint32_t *sd = init + 3 * s;
            if (!sd[0]) continue;
            uint32_t w, h, dd;
            r10_subresource_size(r, s, &w, &h, &dd);
            c = upload_image(c, r, s, 0, 0, 0, w, h, dd, GPTR(sd[0]), sd[1], sd[2]);
        }
        transition(c, im, read_layout(im));
    }
    return 1;
}

/* The image of a texture for its current storage (vk_resource_create, vk_resource_store). */
static int image_create(r10_resource *r, vk_image *im)
{
    const r10_format *f = r->fmt;
    im->format = store_format(r, &im->decoded, &im->converted);
    if ((r->desc.bind & D3D10_BIND_RENDER_TARGET) && f->kind != R10_FMT_DEPTH && !im->decoded) {
        VkFormat use = color_target_format(im->format);
        im->substituted = use != im->format;
        im->format = use;
    }
    im->unorm_format = unorm_of(im->format);
    im->srgb = im->unorm_format != im->format;
    im->depth_kind = f->kind == R10_FMT_DEPTH;
    im->aspect = im->depth_kind ? (f->stencil ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT) : VK_IMAGE_ASPECT_COLOR_BIT;
    im->width = r->desc.width; im->height = r->desc.height; im->depth = r->desc.depth;
    im->mips = r->desc.mips; im->layers = r->desc.layers;
    im->cube = (r->desc.misc & D3D10_RESOURCE_MISC_TEXTURECUBE) != 0;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if ((debug_flags() & 4096) && !(r->desc.bind & (D3D10_BIND_RENDER_TARGET | D3D10_BIND_DEPTH_STENCIL)))   /* measurements */
        usage &= ~(VkImageUsageFlags)VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (r->desc.bind & D3D10_BIND_RENDER_TARGET) usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (im->depth_kind) usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    VkImageCreateFlags flags = im->cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    VkFormat list[2] = { im->format, im->unorm_format };
    VkImageFormatListCreateInfo fl = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, NULL, 2, list };
    if (im->srgb && !(debug_flags() & 4096)) flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, (flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) ? &fl : NULL, flags,
                             r->desc.dim == R10_DIM_TEXTURE3D ? VK_IMAGE_TYPE_3D : r->desc.dim == R10_DIM_TEXTURE1D ? VK_IMAGE_TYPE_1D : VK_IMAGE_TYPE_2D,
                             im->format, { r->desc.width, r->desc.height, r->desc.depth }, r->desc.mips, r->desc.layers,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                             VK_IMAGE_LAYOUT_UNDEFINED };
    if (r->desc.dim == R10_DIM_TEXTURE1D) { ci.imageType = VK_IMAGE_TYPE_2D; }
    VkResult res = vkCreateImage(device, &ci, NULL, &im->image);
    if (res != VK_SUCCESS) { R10_LOG("Vulkan: vkCreateImage %s %ux%u: %d", f->name, r->desc.width, r->desc.height, res); return 0; }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, im->image, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &im->mem)) {
        vkDestroyImage(device, im->image, NULL);
        im->image = VK_NULL_HANDLE;
        return 0;
    }
    vkBindImageMemory(device, im->image, im->mem.block->memory, im->mem.offset);
    im->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return 1;
}

/* A converted texture leaves the pack (r10_pack.c): a new image for its storage, the old one is destroyed
 * when the frames recorded with it are done; views are rebuilt where they are bound (view_current). */
static int vk_resource_store(r10_device *d, r10_resource *r)
{
    (void)d;
    vk_image *im = img(r);
    if (!im || r->desc.dim == R10_DIM_BUFFER || r->desc.usage == D3D10_USAGE_STAGING) return 0;
    pending_flush_resource(r);
    if (im->image) dead_push(DEAD_IMAGE, (uint64_t)im->image, &im->mem);
    uint32_t generation = im->generation + 1;
    memset(im, 0, sizeof *im);
    im->generation = generation;
    return image_create(r, im);
}

static void vk_resource_destroy(r10_device *d, r10_resource *r)
{
    (void)d;
    pending_flush_resource(r);
    if (r->desc.dim == R10_DIM_BUFFER) {
        vk_buffer *b = buf(r);
        if (!b) return;
        if (b->buffer) dead_push(DEAD_BUFFER, (uint64_t)b->buffer, &b->mem);
        free(b->data);
        free(b);
    } else {
        vk_image *im = img(r);
        if (!im) return;
        if (im->image) dead_push(DEAD_IMAGE, (uint64_t)im->image, &im->mem);
        free(im);
    }
    r->be = NULL;
}

static uint32_t ring_committed(const vk_frame *f)
{
    uint32_t n = 0;
    for (const vk_chunk *c = f->ring; c; c = c->next) n += c->size;
    return n;
}

/* BIOS20's load uploads about 1 GiB in one frame. The ring holds every copy until the
 * frame slot is reused, and 24 MiB chunks live in 64 MiB slabs that are not returned.
 * The phone's low-memory killer SIGKILLed that (pid 25005) after the buffer-view fix.
 * Submit the copies, wait, and free the overflow once the ring passes 48 MiB. */
static void reclaim_upload_ring(void)
{
    vk_frame *f = &frames[frame_index];
    uint32_t bytes = ring_committed(f);
    if (upload_used || work_recorded || cur.active) submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
    /* Textures the load destroys wait on a frame's dead list until its slot comes round again.
     * Cryostasis' level load stays in one frame and held ~1 GiB there (device memory 2.5 GiB,
     * SIGKILL by the low-memory killer). Once every frame's fences have signalled nothing can
     * use them, so free them here too and let the blocks take the next textures. */
    for (uint32_t i = 0; i < FRAMES; ++i) { wait_frame(&frames[i]); dead_flush(&frames[i]); }
    frame_reset_ring(f);
    vkResetCommandPool(device, f->pool, 0);
    f->cb_next = 0;
    bound = VK_NULL_HANDLE;
    bound_cmd = VK_NULL_HANDLE;
    begin_frame_commands();
    if (r10_dev) { ++r10_dev->effect_binding_epoch; r10_dev->st.dirty = R10_DIRTY_ALL; }
    static unsigned logged;
    if (logged++ < 32 || !(logged & 63))
        R10_LOG("Vulkan: reclaimed upload staging %u KiB (#%u; device memory %llu MiB, dead lists %llu MiB)", bytes >> 10, logged,
                (unsigned long long)(mem_total_bytes >> 20), (unsigned long long)(mem_dead_bytes >> 20));
}

/* One subresource (or a box of it) from host memory through the frame ring into the image.
 * Returns the command buffer the copy was recorded on. A reclaim ends the caller's buffer. */
static VkCommandBuffer upload_image(VkCommandBuffer c, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h,
                                    uint32_t depth, const void *data, uint32_t pitch, uint32_t slice)
{
    CRYO_LS_SCOPE(CLS_UPLOAD, 0);
    CRYO_LS_SITE("render.upload", 0, 0);
    vk_image *im = img(r);
    const r10_format *f = r->fmt;
    if (im->substituted) {
        static unsigned logged;
        if (logged++ < 4) R10_LOG("Vulkan: upload into a %s render target stored in another format is skipped", f->name);
        return c;
    }
    uint32_t mip = sub % r->desc.mips, layer = sub / r->desc.mips;
    uint32_t lw, lh, ld;
    r10_subresource_size(r, sub, &lw, &lh, &ld);
    if (x >= lw || y >= lh || z >= ld) {
        static unsigned logged;
        if (logged < 32) {
            ++logged;
            R10_LOG("Vulkan: bounds upload_origin sub=%u xyz=%u,%u,%u extent=%ux%ux%u limit=%ux%ux%u VS=%016llx PS=%016llx",
                    sub, x, y, z, w, h, depth, lw, lh, ld,
                    (unsigned long long)(r10_dev && r10_dev->st.vs.shader ? r10_dev->st.vs.shader->hash : 0),
                    (unsigned long long)(r10_dev && r10_dev->st.ps.shader ? r10_dev->st.ps.shader->hash : 0));
        }
        return c;
    }
    /* Check origins before subtraction; pack exactly the clamped copy dimensions. */
    if (w > lw - x) w = lw - x;
    if (h > lh - y) h = lh - y;
    if (depth > ld - z) depth = ld - z;
    if (!w || !h || !depth) return c;
    r10_solid_upload(&im->solid, r, sub, x, y, z, w, h, depth, data, pitch);
    uint32_t rows, row_bytes, texel_w = w, texel_h = h;
    if (im->converted) { rows = (h + 3) / 4; row_bytes = ((w + 3) / 4) * R10_PACK_BLOCK_BYTES; }   /* the pack's blocks */
    else if (f->block > 1 && !im->decoded) { rows = (h + 3) / 4; row_bytes = ((w + 3) / 4) * f->bytes; }
    else if (im->decoded) { rows = h; row_bytes = w * 4; }
    else { rows = h; row_bytes = w * f->bytes; }
    uint32_t bytes = rows * row_bytes * depth;
    /* BIOS20 CreateTexture initial data is this path (0 UpdateSubresource calls, ~1 GiB).
     * Pid 26167 held every copy until LMK. Flush once the ring passes 48 MiB and keep recording
     * on the buffer begin_frame_commands just opened (the handle the caller still has was ended). */
    uint64_t t = void_spike_time();
    if (ring_committed(&frames[frame_index]) >= (48u << 20)) {
        reclaim_upload_ring();
        c = uploads();
    } else if (c != cmd && c != upload_cmd)
        c = uploads();
    vk_slice s;
    if (!ring_alloc(bytes ? bytes : 4, 16, &s)) {
        if (t) void_spike_add(SPIKE_UPLOAD, void_perf_now_ns() - t, 0);
        return c;
    }
    for (uint32_t k = 0; k < depth; ++k) {
        const uint8_t *src = (const uint8_t *)data + (size_t)k * slice;
        uint8_t *dst = s.map + (size_t)k * rows * row_bytes;
        if (im->decoded) r10_bc_decode(f->bc, f->dxgi == 81 || f->dxgi == 84, src, w, h, pitch, dst, row_bytes);
        else for (uint32_t row = 0; row < rows; ++row) memcpy(dst + (size_t)row * row_bytes, src + (size_t)row * pitch, row_bytes);
    }
    if (r10_dev) r10_dev->stats.uploads_kb += bytes >> 10;
    transition(c, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region = { s.offset, 0, 0,
                                 { im->depth_kind ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, mip,
                                   r->desc.dim == R10_DIM_TEXTURE3D ? 0 : layer, 1 },
                                 { (int32_t)x, (int32_t)y, (int32_t)z }, { texel_w, texel_h, depth } };
    vkCmdCopyBufferToImage(c, s.buffer, im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    loadstat.bytes = bytes;
    if (t) void_spike_add(SPIKE_UPLOAD, void_perf_now_ns() - t, bytes);
    return c;
}

static void vk_resource_update(r10_device *d, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w,
                               uint32_t h, uint32_t depth, const void *data, uint32_t row_pitch, uint32_t slice_pitch)
{
    (void)d;
    if (r->desc.dim == R10_DIM_BUFFER) {
        vk_buffer *b = buf(r);
        if (!b) return;
        if (b->data) { memcpy(b->data + x, data, w); ++b->data_version; return; }
        /* A static home is written in place unless frames in flight still read it: then it is renamed
         * and gets the whole content (the game's mapped memory holds all of it). */
        int fresh = 0;
        if (b->buffer && b->gpu_use > completed_serial) { dead_push(DEAD_BUFFER, (uint64_t)b->buffer, &b->mem); b->buffer = VK_NULL_HANDLE; }
        if (!b->buffer) { if (!create_buffer_home(r, b)) return; fresh = 1; }
        if (fresh && r->shadow) memcpy(b->mem.map, GPTR(r->shadow), r->desc.width);
        else memcpy(b->mem.map + x, data, w);
        return;
    }
    if (r->desc.usage == D3D10_USAGE_STAGING || !img(r) || !img(r)->image || !w) return;
    vk_image *im = img(r);
    pending_flush_resource(r);
    /* The game loads every texture with UpdateSubresource.  One that the commands being recorded do
     * not use yet is written by the upload command buffer (it runs first), so no pass is split.
     * upload_image may reclaim the ring and return the buffer that still accepts commands. */
    if (im->gpu_use < submit_serial && im->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
        im->layout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
        VkCommandBuffer c = uploads();
        c = upload_image(c, r, sub, x, y, z, w, h, depth, data, row_pitch, slice_pitch);
        transition(c, im, read_layout(im));
        return;
    }
    end_pass();
    VkCommandBuffer c = upload_image(cmd, r, sub, x, y, z, w, h, depth, data, row_pitch, slice_pitch);
    transition(c, im, read_layout(im));
}

/* Staging textures: copies into them are recorded into a buffer, Map(READ) waits for it. */
typedef struct staging_read { r10_resource *dst; uint32_t sub; VkBuffer buffer; vk_alloc mem; uint64_t serial; uint32_t row_bytes, rows; } staging_read;
static staging_read reads[16];

static int vk_resource_read(r10_device *d, r10_resource *r, uint32_t sub, void *out, uint32_t row_pitch, uint32_t slice_pitch)
{
    (void)d; (void)slice_pitch;
    for (int i = 0; i < 16; ++i) {
        staging_read *s = &reads[i];
        if (s->dst != r || s->sub != sub || !s->buffer) continue;
        if (s->serial >= submit_serial) submit_partial();
        wait_serial(s->serial);
        for (uint32_t row = 0; row < s->rows; ++row)
            memcpy((uint8_t *)out + (size_t)row * row_pitch, s->mem.map + (size_t)row * s->row_bytes, s->row_bytes < row_pitch ? s->row_bytes : row_pitch);
        dead_push(DEAD_BUFFER, (uint64_t)s->buffer, &s->mem);
        s->buffer = VK_NULL_HANDLE;
        s->dst = NULL;
        return 1;
    }
    return 1;
}

static void vk_copy_inner(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src,
                          uint32_t src_sub, const uint32_t *box);
static void vk_copy(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src,
                    uint32_t src_sub, const uint32_t *box)
{
    int open = op_timer_begin(box ? "copy region" : "copy", box ? box[3] - box[0] : src->desc.width, box ? box[4] - box[1] : src->desc.height);
    if (d->tracing) {
        const r10_format *sf = r10_format_get(src->desc.format), *df = r10_format_get(dst->desc.format);
        R10_LOG("TRACE copy after draw %u: %s %ux%u sub %u -> %s %ux%u sub %u at %u,%u box %s", d->stats.draws,
                sf ? sf->name : "?", src->desc.width, src->desc.height, src_sub, df ? df->name : "?", dst->desc.width,
                dst->desc.height, dst_sub, x, y, box ? "yes" : "whole");
    }
    vk_copy_inner(d, dst, dst_sub, x, y, z, src, src_sub, box);
    op_timer_end(open);
}
static void vk_copy_inner(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src,
                          uint32_t src_sub, const uint32_t *box)
{
    work_recorded = 1;
    if (dst->desc.dim == R10_DIM_BUFFER) {
        vk_buffer *bs = buf(src), *bd = buf(dst);
        uint32_t sx = box ? box[0] : 0, w = box ? box[3] - box[0] : src->desc.width;
        if (!bs || !bd || sx > src->desc.width || w > src->desc.width - sx || x > dst->desc.width || w > dst->desc.width - x) return;
        const uint8_t *host = bs->data ? bs->data : r10_buffer_shadow(src);
        if (host) {
            if (dst->shadow) memcpy(GPTR(dst->shadow + x), host + sx, w);
            vk_resource_update(d, dst, 0, x, 0, 0, w, 1, 1, host + sx, w, w);
        }
        return;
    }
    if (img(dst)) img(dst)->solid.valid = 0;
    pending_flush_resource(src);
    pending_flush_resource(dst);
    uint32_t w, h, dd;
    r10_subresource_size(src, src_sub, &w, &h, &dd);
    uint32_t sx = 0, sy = 0, sz = 0;
    if (box) { sx = box[0]; sy = box[1]; sz = box[2]; w = box[3] - box[0]; h = box[4] - box[1]; dd = box[5] - box[2]; }
    if (src->desc.usage == D3D10_USAGE_STAGING) {
        if (!src->shadow) return;
        const uint8_t *base = (const uint8_t *)GPTR(src->shadow + src->sub_offset[src_sub]);
        uint32_t pitch = src->sub_pitch[src_sub];
        vk_resource_update(d, dst, dst_sub, x, y, z, w, h, dd,
                           base + (size_t)(sy / src->fmt->block) * pitch + (size_t)(sx / src->fmt->block) * src->fmt->bytes,
                           pitch, src->sub_slice[src_sub]);
        return;
    }
    vk_image *is = img(src);
    if (!is || !is->image) return;
    end_pass();
    uint32_t smip = src_sub % src->desc.mips, slayer = src_sub / src->desc.mips;
    if (dst->desc.usage == D3D10_USAGE_STAGING) {
        /* GPU -> CPU: into a host buffer that Map(READ) copies to the shadow. */
        if (is->decoded || is->converted || is->depth_kind) return;
        uint32_t row_bytes = r10_format_row_pitch(src->fmt, w), rows = r10_format_rows(src->fmt, h);
        staging_read *s = NULL;
        for (int i = 0; i < 16 && !s; ++i) if (!reads[i].buffer || (reads[i].dst == dst && reads[i].sub == dst_sub)) s = &reads[i];
        if (!s) s = &reads[0];
        if (s->buffer) { dead_push(DEAD_BUFFER, (uint64_t)s->buffer, &s->mem); s->buffer = VK_NULL_HANDLE; }
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, (VkDeviceSize)row_bytes * rows, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        vkCreateBuffer(device, &bi, NULL, &s->buffer);
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, s->buffer, &req);
        if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 1, &s->mem) &&
            !mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &s->mem)) {
            vkDestroyBuffer(device, s->buffer, NULL); s->buffer = VK_NULL_HANDLE; return;
        }
        vkBindBufferMemory(device, s->buffer, s->mem.block->memory, s->mem.offset);
        transition(cmd, is, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy region = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, smip, slayer, 1 }, { (int32_t)sx, (int32_t)sy, (int32_t)sz }, { w, h, 1 } };
        vkCmdCopyImageToBuffer(cmd, is->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->buffer, 1, &region);
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        s->dst = dst; s->sub = dst_sub; s->serial = submit_serial; s->row_bytes = row_bytes; s->rows = rows;
        is->gpu_use = submit_serial;
        return;
    }
    vk_image *id = img(dst);
    if (!id || !id->image) return;
    uint32_t dmip = dst_sub % dst->desc.mips, dlayer = dst_sub / dst->desc.mips;
    if (is == id) { R10_LOG("Vulkan: copy within one image skipped"); return; }
    transition(cmd, is, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(cmd, id, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageAspectFlags aspect = is->aspect & id->aspect;
    if (is->format == id->format || (is->decoded == id->decoded && src->fmt->bytes == dst->fmt->bytes && src->fmt->block == dst->fmt->block)) {
        VkImageCopy region = { { aspect, smip, src->desc.dim == R10_DIM_TEXTURE3D ? 0 : slayer, 1 }, { (int32_t)sx, (int32_t)sy, (int32_t)sz },
                               { aspect, dmip, dst->desc.dim == R10_DIM_TEXTURE3D ? 0 : dlayer, 1 }, { (int32_t)x, (int32_t)y, (int32_t)z }, { w, h, dd } };
        vkCmdCopyImage(cmd, is->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, id->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    } else {
        VkImageBlit blit = { { aspect, smip, slayer, 1 }, { { (int32_t)sx, (int32_t)sy, 0 }, { (int32_t)(sx + w), (int32_t)(sy + h), 1 } },
                             { aspect, dmip, dlayer, 1 }, { { (int32_t)x, (int32_t)y, 0 }, { (int32_t)(x + w), (int32_t)(y + h), 1 } } };
        vkCmdBlitImage(cmd, is->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, id->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
    }
    is->gpu_use = id->gpu_use = submit_serial;
    transition(cmd, is, read_layout(is));
    transition(cmd, id, read_layout(id));
}

static void vk_resolve(r10_device *d, r10_resource *dst, uint32_t dst_sub, r10_resource *src, uint32_t src_sub)
{
    work_recorded = 1;
    vk_copy(d, dst, dst_sub, 0, 0, 0, src, src_sub, NULL);
}

static void vk_generate_mips_inner(r10_device *d, r10_view *v);
static void vk_generate_mips(r10_device *d, r10_view *v)
{
    int open = op_timer_begin("mips", v->res->desc.width, v->res->desc.height);
    vk_generate_mips_inner(d, v);
    op_timer_end(open);
}
static void vk_generate_mips_inner(r10_device *d, r10_view *v)
{
    if (img(v->res)) img(v->res)->solid.valid = 0;
    work_recorded = 1;
    (void)d;
    /* A buffer's backend is a vk_buffer. img() would read its VkBuffer as a VkImage. */
    if (!v->res || v->res->desc.dim == R10_DIM_BUFFER) return;
    vk_image *im = img(v->res);
    if (!im || !im->image || im->mips < 2 || im->decoded || v->res->fmt->kind == R10_FMT_BC) return;
    pending_flush_resource(v->res);
    end_pass();
    for (uint32_t m = 1; m < im->mips; ++m) {
        VkImageMemoryBarrier b[2] = {
            { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, layout_access(im->layout), VK_ACCESS_TRANSFER_READ_BIT, im->layout,
              VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im->image, { im->aspect, m - 1, 1, 0, im->layers } },
            { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, layout_access(im->layout), VK_ACCESS_TRANSFER_WRITE_BIT, im->layout,
              VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im->image, { im->aspect, m, 1, 0, im->layers } } };
        if (m > 1) b[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, b[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, b);
        int32_t sw = (int32_t)(im->width >> (m - 1)), sh = (int32_t)(im->height >> (m - 1)), dw = (int32_t)(im->width >> m), dh = (int32_t)(im->height >> m);
        VkImageBlit blit = { { im->aspect, m - 1, 0, im->layers }, { { 0, 0, 0 }, { sw ? sw : 1, sh ? sh : 1, 1 } },
                             { im->aspect, m, 0, im->layers }, { { 0, 0, 0 }, { dw ? dw : 1, dh ? dh : 1, 1 } } };
        vkCmdBlitImage(cmd, im->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    }
    /* Levels are now SRC (0..n-2) and DST (n-1): one barrier brings all to the read layout. */
    VkImageMemoryBarrier all[2] = {
        { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          read_layout(im), VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im->image, { im->aspect, 0, im->mips - 1, 0, im->layers } },
        { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
          read_layout(im), VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im->image, { im->aspect, im->mips - 1, 1, 0, im->layers } } };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 2, all);
    im->layout = read_layout(im);
    im->gpu_use = submit_serial;
}

/* ------------------------------------------------------------------ views */
static VkImageViewType srv_view_type(const r10_view *v, const vk_image *im)
{
    switch (v->dimension) {
    case D3D10_SRV_DIMENSION_TEXTURE1D: case D3D10_SRV_DIMENSION_TEXTURE2D: case D3D10_SRV_DIMENSION_TEXTURE2DMS: return VK_IMAGE_VIEW_TYPE_2D;
    case D3D10_SRV_DIMENSION_TEXTURE1DARRAY: case D3D10_SRV_DIMENSION_TEXTURE2DARRAY: case D3D10_SRV_DIMENSION_TEXTURE2DMSARRAY: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    case D3D10_SRV_DIMENSION_TEXTURE3D: return VK_IMAGE_VIEW_TYPE_3D;
    case D3D10_SRV_DIMENSION_TEXTURECUBE: return VK_IMAGE_VIEW_TYPE_CUBE;
    default: (void)im; return VK_IMAGE_VIEW_TYPE_2D;
    }
}

static VkComponentMapping swizzle_of(const r10_format *f)
{
    VkComponentMapping m = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY };
    if (f->gl_r_to_a) { m.r = m.g = m.b = VK_COMPONENT_SWIZZLE_ZERO; m.a = VK_COMPONENT_SWIZZLE_R; }
    if (f->gl_alpha_one) m.a = VK_COMPONENT_SWIZZLE_ONE;
    return m;
}

static int view_build(r10_view *v, vk_view *bv, vk_image *im);

static int vk_view_create(r10_device *d, r10_view *v)
{
    (void)d;
    vk_view *bv = (vk_view *)calloc(1, sizeof *bv);
    v->be = bv;
    /* A buffer SRV has no VkImage. img() casts vk_buffer to vk_image, and the live
     * VkBuffer handle is non-null, so the old "!im->image" check did not skip it.
     * vkCreateImageView on that handle SIGSEGVs inside Mali (BIOS20 load, 864-byte
     * shader-resource buffer). GLES never makes a texture for this view. */
    if (!v->res || v->res->desc.dim == R10_DIM_BUFFER) {
        static unsigned logged;
        if (v->res && logged++ < 4)
            R10_LOG("Vulkan: buffer view %u bytes kind %d has no image view", v->res->desc.width, v->obj.kind);
        return 1;
    }
    vk_image *im = img(v->res);
    if (!im || !im->image) return 1;   /* staging textures have nothing to view */
    return view_build(v, bv, im);
}

/* A view of a texture whose storage was recreated (vk_resource_store: it left the converted pack) is made
 * again for the new image where it is bound; the old image views go when their frames are done. */
static vk_view *view_current(r10_view *v)
{
    vk_view *bv = v ? (vk_view *)v->be : NULL;
    if (!v || !bv || !v->res || v->res->desc.dim == R10_DIM_BUFFER) return bv;
    vk_image *im = img(v->res);
    if (!im || bv->generation == im->generation) return bv;
    if (bv->view) { forget_framebuffers(bv->view); dead_push(DEAD_VIEW, (uint64_t)bv->view, NULL); }
    if (bv->view_unorm) dead_push(DEAD_VIEW, (uint64_t)bv->view_unorm, NULL);
    bv->view = bv->view_unorm = VK_NULL_HANDLE;
    bv->generation = im->generation;
    if (im->image) view_build(v, bv, im);
    return bv;
}

static int view_build(r10_view *v, vk_view *bv, vk_image *im)
{
    bv->generation = im->generation;
    uint32_t mip = v->first_mip;
    bv->width = im->width >> mip ? im->width >> mip : 1;
    bv->height = im->height >> mip ? im->height >> mip : 1;
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, im->image, VK_IMAGE_VIEW_TYPE_2D, im->format,
                                 swizzle_of(v->fmt), { im->aspect, v->first_mip, v->mips, v->first_layer, v->layers } };
    if (v->obj.kind == R10_KIND_SRV) {
        bv->type = srv_view_type(v, im);
        vi.viewType = bv->type;
        if (im->depth_kind) vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (bv->type == VK_IMAGE_VIEW_TYPE_CUBE) vi.subresourceRange.layerCount = 6;
        if (bv->type == VK_IMAGE_VIEW_TYPE_3D) { vi.subresourceRange.baseArrayLayer = 0; vi.subresourceRange.layerCount = 1; }
        /* The view's own sRGB-ness: an sRGB view of an sRGB image decodes, a UNORM view does not. */
        if (im->srgb && !v->fmt->srgb && !(debug_flags() & 4096)) vi.format = im->unorm_format;
    } else {
        vi.components.r = vi.components.g = vi.components.b = vi.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        vi.subresourceRange.levelCount = 1;
        vi.viewType = v->layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        if (v->layers == 1) vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        if (v->res->desc.dim == R10_DIM_TEXTURE3D) { vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.subresourceRange.baseArrayLayer = 0; vi.subresourceRange.layerCount = 1; }
        bv->type = vi.viewType;
    }
    if (bv->type == VK_IMAGE_VIEW_TYPE_CUBE) {
        static unsigned cubes;
        if (cubes++ < 4)
            R10_LOG("Vulkan: cube view %s %ux%u layers %u mips %u", v->fmt->name, im->width, im->height,
                    vi.subresourceRange.layerCount, vi.subresourceRange.levelCount);
    }
    if (vkCreateImageView(device, &vi, NULL, &bv->view) != VK_SUCCESS) { R10_LOG("Vulkan: image view of %s failed", v->fmt->name); return 0; }
    if (v->obj.kind == R10_KIND_SRV && im->srgb && v->fmt->srgb && !(debug_flags() & 4096)) {
        vi.format = im->unorm_format;
        vkCreateImageView(device, &vi, NULL, &bv->view_unorm);
    }
    return 1;
}

static void vk_view_destroy(r10_device *d, r10_view *v)
{
    (void)d;
    vk_view *bv = (vk_view *)v->be;
    if (!bv) return;
    if (bv->pending_clear) pending_clear_flush(v);
    pending_forget(v);
    if (is_attachment(v)) end_pass();
    if (bv->view) { forget_framebuffers(bv->view); dead_push(DEAD_VIEW, (uint64_t)bv->view, NULL); }
    if (bv->view_unorm) dead_push(DEAD_VIEW, (uint64_t)bv->view_unorm, NULL);
    free(bv);
    v->be = NULL;
}

/* ------------------------------------------------------------------ samplers */
static VkSamplerAddressMode vk_address(uint32_t a)
{
    switch (a) {
    case D3D10_TEXTURE_ADDRESS_MIRROR: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case D3D10_TEXTURE_ADDRESS_CLAMP: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case D3D10_TEXTURE_ADDRESS_BORDER: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    case D3D10_TEXTURE_ADDRESS_MIRROR_ONCE: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
    default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }
}
static VkCompareOp vk_compare(uint32_t f)
{
    static const VkCompareOp t[] = { VK_COMPARE_OP_ALWAYS, VK_COMPARE_OP_NEVER, VK_COMPARE_OP_LESS, VK_COMPARE_OP_EQUAL, VK_COMPARE_OP_LESS_OR_EQUAL,
                                     VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NOT_EQUAL, VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS };
    return f < 9 ? t[f] : VK_COMPARE_OP_ALWAYS;
}

static int vk_sampler_create(r10_device *d, r10_state_object *s)
{
    (void)d;
    const r10_sampler_desc *sd = &s->d.sampler;
    uint32_t max_anisotropy, f = r10_sampler_filter(sd, &max_anisotropy);
    int anisotropic = (f & 0x40) != 0;
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    si.magFilter = (f & 0x04) || anisotropic ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.minFilter = (f & 0x10) || anisotropic ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.mipmapMode = (f & 0x01) || anisotropic ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = vk_address(sd->address_u);
    si.addressModeV = vk_address(sd->address_v);
    si.addressModeW = vk_address(sd->address_w);
    si.mipLodBias = sd->mip_lod_bias;
    si.anisotropyEnable = anisotropic && gpu_features.samplerAnisotropy;
    float a = (float)max_anisotropy;
    si.maxAnisotropy = a > gpu_props.limits.maxSamplerAnisotropy ? gpu_props.limits.maxSamplerAnisotropy : a;
    si.compareEnable = (f & 0x80) != 0;
    si.compareOp = vk_compare(sd->comparison);
    si.minLod = sd->min_lod;
    si.maxLod = sd->max_lod > 1000.0f ? VK_LOD_CLAMP_NONE : sd->max_lod;
    si.borderColor = sd->border[3] == 0.0f ? VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK
                   : sd->border[0] == 0.0f ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    vk_sampler *vs = (vk_sampler *)calloc(1, sizeof *vs);
    if (vkCreateSampler(device, &si, NULL, &vs->sampler) != VK_SUCCESS) { free(vs); return 0; }
    s->be = vs;
    return 1;
}

static void vk_sampler_destroy(r10_device *d, r10_state_object *s)
{
    (void)d;
    vk_sampler *vs = (vk_sampler *)s->be;
    if (vs) { dead_push(DEAD_SAMPLER, (uint64_t)vs->sampler, NULL); free(vs); }
    s->be = NULL;
}

/* ------------------------------------------------------------------ shaders and programs */
static int vk_shader_create(r10_device *d, r10_shader *s)
{
    (void)d;
    if (s->type > 1) return 0;
    uint32_t words = 0;
    static int debug = -1;
    if (debug < 0) { const char *e = getenv("BIOSHOCK_R10_DEBUG"); debug = e ? atoi(e) : 0; }
    uint32_t *code = r10_shaderlib_spirv(s->lib, !gpu_features.shaderClipDistance || (debug & 32), &words);
    if (!code) return 0;
    vk_shader *vs = (vk_shader *)calloc(1, sizeof *vs);
    if ((debug & 64) && s->type == 0 && __builtin_popcount(s->lib->input_mask) >= 4)   /* scene shaders, not the copies */
        vs->module = module_from(r10_debug_frag, sizeof r10_debug_frag);
    else vs->module = module_from(code, (size_t)words * 4);
    free(code);
    if (s->lib->icb_size) {
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, s->lib->icb_size, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        vkCreateBuffer(device, &bi, NULL, &vs->icb);
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, vs->icb, &req);
        if (mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &vs->icb_mem)) {
            memcpy(vs->icb_mem.map, r10_lib_at(s->lib->icb), s->lib->icb_size);
            vkBindBufferMemory(device, vs->icb, vs->icb_mem.block->memory, vs->icb_mem.offset);
        }
    }
    s->be = vs;
    return vs->module != VK_NULL_HANDLE;
}

/* A program is the pair of shaders: its descriptor set layout, pipeline layout and pipelines. */
typedef struct vk_binding { uint32_t binding, type, stage, slot, view_type; } vk_binding;
typedef struct vk_pipeline { uint8_t key[320]; uint32_t key_size; uint32_t hash; VkPipeline pipeline; struct vk_pipeline *next; } vk_pipeline;
typedef struct vk_program {
    r10_shader *vs, *ps;
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout layout;
    vk_binding bindings[96]; uint32_t binding_count;
    uint32_t dynamic_count;
    vk_pipeline *pipelines[64];
    vk_pipeline *last;           /* the pipeline of the program's previous draw */
    struct vk_program *next;
    /* the last descriptor set and what it held */
    VkDescriptorSet set; uint64_t set_frame; uint64_t set_hash;
} vk_program;
#define PROGRAM_BUCKETS 4096
static vk_program *programs[PROGRAM_BUCKETS];

static void program_destroy(vk_program *p)
{
    for (int i = 0; i < 64; ++i)
        while (p->pipelines[i]) { vk_pipeline *e = p->pipelines[i]; p->pipelines[i] = e->next; dead_push(DEAD_PIPELINE, (uint64_t)e->pipeline, NULL); free(e); }
    /* Layouts may still be used by recorded commands: they are tiny, keep them. */
    free(p);
}

static void vk_shader_destroy(r10_device *d, r10_shader *s)
{
    (void)d;
    vk_shader *vs = (vk_shader *)s->be;
    for (unsigned b = 0; b < PROGRAM_BUCKETS; ++b)
        for (vk_program **p = &programs[b]; *p;) {
            if ((*p)->vs == s || (*p)->ps == s) { vk_program *e = *p; *p = e->next; program_destroy(e); }
            else p = &(*p)->next;
        }
    if (vs) {
        if (vs->module) vkDestroyShaderModule(device, vs->module, NULL);
        for (unsigned i = 0; i < 8; ++i) if (vs->solid_module[i]) vkDestroyShaderModule(device, vs->solid_module[i], NULL);
        if (vs->icb) dead_push(DEAD_BUFFER, (uint64_t)vs->icb, &vs->icb_mem);
        free(vs);
    }
    s->be = NULL;
}

static vk_program *program_for(r10_shader *vs, r10_shader *ps)
{
    unsigned bucket = (unsigned)((((uintptr_t)vs >> 4) * 31u) ^ ((uintptr_t)ps >> 4)) % PROGRAM_BUCKETS;
    for (vk_program *p = programs[bucket]; p; p = p->next) if (p->vs == vs && p->ps == ps) return p;
    vk_program *p = (vk_program *)calloc(1, sizeof *p);
    p->vs = vs; p->ps = ps;
    VkDescriptorSetLayoutBinding lb[96];
    uint32_t n = 0;
    r10_shader *stages[2] = { vs, ps };
    uint32_t max_dynamic = gpu_props.limits.maxDescriptorSetUniformBuffersDynamic;
    for (int s = 0; s < 2; ++s) {
        if (!stages[s] || !stages[s]->lib) continue;
        const r10_lib_binding *b = (const r10_lib_binding *)r10_lib_at(stages[s]->lib->bindings);
        uint32_t stage_offset = stages[s]->type * 160u;
        for (uint32_t i = 0; i < stages[s]->lib->binding_count && n < 96; ++i) {
            uint32_t type = b[i].descriptor_type;
            if (type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && p->dynamic_count < max_dynamic) { type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; ++p->dynamic_count; }
            lb[n].binding = b[i].binding;
            lb[n].descriptorType = (VkDescriptorType)type;
            lb[n].descriptorCount = 1;
            lb[n].stageFlags = stages[s]->type == 1 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
            lb[n].pImmutableSamplers = NULL;
            uint32_t local = b[i].binding - stage_offset;
            p->bindings[n].binding = b[i].binding;
            p->bindings[n].type = type;
            p->bindings[n].stage = stages[s]->type;
            p->bindings[n].slot = local < 16 ? local : local < 32 ? local - 16 : local - 32;
            p->bindings[n].view_type = b[i].view_type;
            ++n;
        }
    }
    p->binding_count = n;
    /* Dynamic offsets apply in increasing binding number, and vk_draw fills them in the order of
     * p->bindings: the vertex stage's buffers (160+) must not come first. */
    for (uint32_t i = 1; i < n; ++i)
        for (uint32_t j = i; j > 0 && p->bindings[j].binding < p->bindings[j - 1].binding; --j) {
            vk_binding t = p->bindings[j]; p->bindings[j] = p->bindings[j - 1]; p->bindings[j - 1] = t;
        }
    VkDescriptorSetLayoutCreateInfo sl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, n, lb };
    vkCreateDescriptorSetLayout(device, &sl, NULL, &p->set_layout);
    VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &p->set_layout, 0, NULL };
    CRYO_LS_CALL(CLS_PIPE, vkCreatePipelineLayout(device, &pl, NULL, &p->layout));
    p->next = programs[bucket];
    programs[bucket] = p;
    return p;
}

/* ------------------------------------------------------------------ pipelines */
static const r10_blend_desc default_blend = { 0, { 0 }, D3D10_BLEND_ONE, D3D10_BLEND_ZERO, D3D10_BLEND_OP_ADD, D3D10_BLEND_ONE,
                                              D3D10_BLEND_ZERO, D3D10_BLEND_OP_ADD, { 15, 15, 15, 15, 15, 15, 15, 15 } };
static const r10_depth_desc default_depth = { 1, 1, D3D10_COMPARISON_LESS, 0, 0xFF, 0xFF, { 0, 0 },
                                              { 1, 1, 1, D3D10_COMPARISON_ALWAYS }, { 1, 1, 1, D3D10_COMPARISON_ALWAYS } };
static const r10_raster_desc default_raster = { D3D10_FILL_SOLID, D3D10_CULL_BACK, 0, 0, 0, 0, 1, 0, 0, 0 };

typedef struct pipe_key {
    uint64_t layout_id;
    uint32_t topology;
    uint32_t strides[R10_VB_SLOTS];
    r10_blend_desc blend;
    r10_depth_desc depth;
    r10_raster_desc raster;
    pass_key pass;
    uint32_t sample_mask, particle_rgb, vm_fill;
} pipe_key;

static VkBlendFactor vk_blend(uint32_t b, int alpha)
{
    switch (b) {
    case D3D10_BLEND_ZERO: return VK_BLEND_FACTOR_ZERO;
    case D3D10_BLEND_ONE: return VK_BLEND_FACTOR_ONE;
    case D3D10_BLEND_SRC_COLOR: return alpha ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_SRC_COLOR;
    case D3D10_BLEND_INV_SRC_COLOR: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case D3D10_BLEND_SRC_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
    case D3D10_BLEND_INV_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case D3D10_BLEND_DEST_ALPHA: return VK_BLEND_FACTOR_DST_ALPHA;
    case D3D10_BLEND_INV_DEST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case D3D10_BLEND_DEST_COLOR: return alpha ? VK_BLEND_FACTOR_DST_ALPHA : VK_BLEND_FACTOR_DST_COLOR;
    case D3D10_BLEND_INV_DEST_COLOR: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case D3D10_BLEND_SRC_ALPHA_SAT: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case D3D10_BLEND_BLEND_FACTOR: return alpha ? VK_BLEND_FACTOR_CONSTANT_ALPHA : VK_BLEND_FACTOR_CONSTANT_COLOR;
    case D3D10_BLEND_INV_BLEND_FACTOR: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case D3D10_BLEND_SRC1_COLOR: return VK_BLEND_FACTOR_SRC1_COLOR;
    case D3D10_BLEND_INV_SRC1_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
    case D3D10_BLEND_SRC1_ALPHA: return VK_BLEND_FACTOR_SRC1_ALPHA;
    case D3D10_BLEND_INV_SRC1_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
    default: return VK_BLEND_FACTOR_ONE;
    }
}
static VkBlendOp vk_blend_op(uint32_t op)
{
    switch (op) {
    case D3D10_BLEND_OP_SUBTRACT: return VK_BLEND_OP_SUBTRACT;
    case D3D10_BLEND_OP_REV_SUBTRACT: return VK_BLEND_OP_REVERSE_SUBTRACT;
    case D3D10_BLEND_OP_MIN: return VK_BLEND_OP_MIN;
    case D3D10_BLEND_OP_MAX: return VK_BLEND_OP_MAX;
    default: return VK_BLEND_OP_ADD;
    }
}
static VkStencilOp vk_stencil_op(uint32_t op)
{
    static const VkStencilOp t[] = { VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_INCREMENT_AND_CLAMP,
                                     VK_STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_INVERT, VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP };
    return op < 9 ? t[op] : VK_STENCIL_OP_KEEP;
}

/* This shader uses only RGB from its third texture. Its data proof covers every
 * mip and filtering edge; replace just that sample, preserving all arithmetic.
 * Original modules remain available for any unproven binding. */
static VkShaderModule particle_solid_module(r10_shader *s, unsigned rgb)
{
    vk_shader *sh = s->be;
    if (!rgb || rgb > 8 || s->hash != UINT64_C(0x815176b653e34a22)) return VK_NULL_HANDLE;
    if (sh->solid_module[rgb - 1]) return sh->solid_module[rgb - 1];
    uint32_t words = 0;
    uint32_t *code = r10_shaderlib_spirv(s->lib, 0, &words);
    if (!code || words < 5) { free(code); return VK_NULL_HANDLE; }
    uint32_t variable = 0, float_type = 0, vector_type = 0, function_at = 0;
    for (uint32_t at = 5; at < words;) {
        uint32_t n = code[at] >> 16, op = code[at] & 65535;
        if (!n || n > words - at) { free(code); return VK_NULL_HANDLE; }
        if (op == 71 && n == 4 && code[at+2] == 33 && code[at+3] == 34) variable = code[at+1];
        if (op == 22 && n == 3 && code[at+2] == 32) float_type = code[at+1];
        if (op == 23 && n == 4 && code[at+2] == float_type && code[at+3] == 4) vector_type = code[at+1];
        if (op == 54 && !function_at) function_at = at;
        at += n;
    }
    uint32_t image = 0, sampled = 0, sample_at = 0, matches = 0;
    for (uint32_t at = 5; at < words; at += code[at] >> 16) {
        uint32_t n = code[at] >> 16, op = code[at] & 65535;
        if (op == 61 && n >= 4 && code[at+3] == variable) image = code[at+2];
        if (op == 86 && n == 5 && code[at+3] == image && image) sampled = code[at+2];
        if (op == 87 && n >= 5 && code[at+3] == sampled && sampled && code[at+1] == vector_type) {
            sample_at = at; ++matches;
        }
    }
    if (!variable || !float_type || !vector_type || !function_at || matches != 1) { free(code); return VK_NULL_HANDLE; }
    uint32_t zero = code[3], one = zero + 1, color = zero + 2, out_words = words + 19 - (code[sample_at] >> 16);
    uint32_t *out = malloc((size_t)out_words * 4);
    if (!out) { free(code); return VK_NULL_HANDLE; }
    uint32_t used = 0, bits = rgb - 1;
    for (uint32_t at = 0; at < words;) {
        if (at == function_at) {
            uint32_t constants[] = { (4u<<16)|43, float_type, zero, 0,
                (4u<<16)|43, float_type, one, 0x3f800000,
                (7u<<16)|44, vector_type, color, bits & 1 ? one : zero,
                bits & 2 ? one : zero, bits & 4 ? one : zero, one };
            memcpy(out + used, constants, sizeof constants); used += 15;
        }
        if (at == sample_at) {
            uint32_t copy[] = { (4u<<16)|83, vector_type, code[at+2], color };
            memcpy(out + used, copy, sizeof copy); used += 4; at += code[at] >> 16;
        } else {
            uint32_t n = at < 5 ? 1 : code[at] >> 16;
            memcpy(out + used, code + at, (size_t)n * 4); used += n; at += n;
        }
    }
    out[3] = zero + 3;
    if (used == out_words) sh->solid_module[rgb - 1] = module_from(out, (size_t)used * 4);
    free(out); free(code);
    R10_LOG("Vulkan: particle solid RGB %u module %s", bits, sh->solid_module[rgb - 1] ? "ready" : "fallback");
    return sh->solid_module[rgb - 1];
}

/* Same light-pass hashes as the GLES path. A constant fill replaces a black write;
 * the albedo shaders are not in this list, so the weapon texture still draws. */
static int viewmodel_light_ps(uint64_t hash)
{
    return hash == UINT64_C(0x6cc377b4e54c8b37) || hash == UINT64_C(0xa8ccdd4244078ad5)
        || hash == UINT64_C(0x08c314f2c8e41ea3) || hash == UINT64_C(0x5a4f1148d4295bf2)
        || hash == UINT64_C(0x3a2b10a36f0ffbd1);
}

static VkShaderModule viewmodel_fill_module(void)
{
    static VkShaderModule m;
    static int tried;
    if (tried) return m;
    tried = 1;
    /* Fragment main writes (0.06, 0.06, 0.06, 0). Cloned from r10_debug_frag with the
     * constant and the composite operands changed. */
    static const uint32_t code[] = {
        0x07230203,0x00010300,0x000d000a,0x0000000d,
        0x00000000,0x00020011,0x00000001,0x0006000b,
        0x00000001,0x4c534c47,0x6474732e,0x3035342e,
        0x00000000,0x0003000e,0x00000000,0x00000001,
        0x0006000f,0x00000004,0x00000004,0x6e69616d,
        0x00000000,0x00000009,0x00030010,0x00000004,
        0x00000007,0x00040047,0x00000009,0x0000001e,
        0x00000000,0x00020013,0x00000002,0x00030021,
        0x00000003,0x00000002,0x00030016,0x00000006,
        0x00000020,0x00040017,0x00000007,0x00000006,
        0x00000004,0x00040020,0x00000008,0x00000003,
        0x00000007,0x0004003b,0x00000008,0x00000009,
        0x00000003,0x0004002b,0x00000006,0x0000000a,
        0x3d75c28f,0x0004002b,0x00000006,0x0000000b,
        0x00000000,0x0007002c,0x00000007,0x0000000c,
        0x0000000a,0x0000000a,0x0000000a,0x0000000b,
        0x00050036,0x00000002,0x00000004,0x00000000,
        0x00000003,0x000200f8,0x00000005,0x0003003e,
        0x00000009,0x0000000c,0x000100fd,0x00010038
    };
    m = module_from(code, sizeof code);
    R10_LOG("Vulkan: viewmodel fill module %s", m ? "ready" : "failed");
    return m;
}

/* QA A/B switch shared by both view-model workarounds; cached per process. */
static int viewmodel_workaround_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("CRYO_VM_WORKAROUND");
        enabled = e ? atoi(e) != 0 : 1;
        R10_LOG("viewmodel workarounds %d", enabled);
    }
    return enabled;
}

static int viewmodel_wants_fill(const r10_state *st, const r10_shader *ps)
{
    if (!viewmodel_workaround_enabled()) return 0;
    if (!ps || !st->viewports || !viewmodel_light_ps(ps->hash)) return 0;
    float maxz = st->viewport[0].maxz;
    if (!(maxz > 0.01f && maxz <= 0.51f)) return 0;
    r10_resource *cb = st->vs.cb[0] ? st->vs.cb[0] : st->ps.cb[0];
    if (!cb || (cb->desc.width != 3840 && cb->desc.width != 3856)) return 0;
    vk_buffer *b = buf(cb);
    if (!b || !b->data || cb->desc.width < 256) return 0;
    float L[4];
    memcpy(L, b->data + 240, 16);
    if (L[0] * L[0] + L[1] * L[1] + L[2] * L[2] + L[3] * L[3] >= 1.0e-8f) return 0;
    static int logged;
    if (!logged) { logged = 1; R10_LOG("Vulkan: viewmodel light fill, viewport z .. %g", maxz); }
    return 1;
}

static void viewmodel_albedo_color(r10_state *st, const r10_shader *ps)
{
    if (!ps || !st->viewports) return;
    if (ps->hash != UINT64_C(0x16a1ce981fe5089a) && ps->hash != UINT64_C(0xefc31b47a301f008)) return;
    float maxz = st->viewport[0].maxz;
    if (!(maxz > 0.01f && maxz <= 0.51f)) return;
    r10_resource *cb = st->ps.cb[0] ? st->ps.cb[0] : st->vs.cb[0];
    if (!cb || (cb->desc.width != 3840 && cb->desc.width != 3856) || cb->desc.width < 288) return;
    vk_buffer *b = buf(cb);
    if (!b || !b->data) return;
    float c[4];
    memcpy(c, b->data + 272, 16);
    static int logged;
    if (!logged) {
        logged = 1;
        R10_LOG("Vulkan: viewmodel albedo m17 %g %g %g %g cb %u", c[0], c[1], c[2], c[3], cb->desc.width);
    }
    if (c[0] > 0.2f || c[1] > 0.2f || c[2] > 0.2f) return;
    c[0] = c[1] = c[2] = c[3] = 1.0f;
    memcpy(b->data + 272, c, 16);
    ++b->data_version;
    static int fixed;
    if (!fixed) { fixed = 1; R10_LOG("Vulkan: viewmodel albedo color 0 -> 1"); }
}

static void viewmodel_overlay_alpha(r10_state *st)
{
    if (!viewmodel_workaround_enabled()) return;
    /* Gauge glass only: the Mosin flash shares this shader, but uses
     * SRC_ALPHA/ONE. Preserve its scripted zero alpha while idle. */
    if (!st->ps.shader || st->ps.shader->hash != UINT64_C(0x10a21baea5ca01b3)) return;
    if (!st->blend || !st->blend->d.blend.enable[0] ||
        st->blend->d.blend.src != D3D10_BLEND_SRC_ALPHA ||
        st->blend->d.blend.dst != D3D10_BLEND_INV_SRC_ALPHA) return;
    if (!st->viewports) return;
    float maxz = st->viewport[0].maxz;
    if (!(maxz > 0.01f && maxz <= 0.51f)) return;
    r10_resource *cbs[2] = { st->vs.cb[0], st->ps.cb[0] };
    for (int i = 0; i < 2; ++i) {
        r10_resource *cb = cbs[i];
        if (!cb || cb->desc.width != 3680) continue;
        vk_buffer *b = buf(cb);
        if (!b || !b->data) continue;
        float c[4];
        memcpy(c, b->data + 96, 16);
        if (!(c[0] > 0.5f && c[1] > 0.5f && c[2] > 0.5f && c[3] < 0.01f)) continue;
        c[3] = 1.0f;
        memcpy(b->data + 108, &c[3], 4);
        ++b->data_version;
        static int logged;
        if (!logged) { logged = 1; R10_LOG("Vulkan: viewmodel overlay alpha 0 -> 1"); }
    }
}

/* A layout made for another pass can omit inputs of the current shader. GLES
 * supplies disabled attributes as (0,0,0,1); Vulkan requires explicit fetches
 * even with robustBufferAccess. A zero-stride binding keeps these constant. */
static uint32_t missing_vertex_inputs(const r10_state *st)
{
    uint32_t supplied = 0;
    if (st->layout) for (uint32_t i = 0; i < st->layout->count; ++i)
        if (st->layout->el[i].location < 32) supplied |= 1u << st->layout->el[i].location;
    return st->vs.shader->lib->input_mask & ~supplied;
}

static uint32_t default_vertex_binding(const r10_state *st)
{
    uint32_t used = st->layout ? st->layout->slot_mask : 0;
    for (uint32_t i = 0; i < R10_VB_SLOTS && i < gpu_props.limits.maxVertexInputBindings; ++i)
        if (!(used & (1u << i))) return i;
    return UINT32_MAX;
}

static VkPipeline pipeline_for(r10_device *d, vk_program *p)
{
    r10_state *st = &d->st;
    pipe_key k;
    memset(&k, 0, sizeof k);
    k.layout_id = st->layout ? st->layout->obj.id : 0;
    k.topology = st->topology;
    if (st->layout) for (int i = 0; i < R10_VB_SLOTS; ++i) if (st->layout->slot_mask & (1u << i)) k.strides[i] = st->vb[i].stride;
    k.blend = st->blend ? st->blend->d.blend : default_blend;
    k.depth = st->depth ? st->depth->d.depth : default_depth;
    k.raster = st->raster ? st->raster->d.raster : default_raster;
    k.pass = targets_key(cur.rtv, cur.rtv_count, cur.dsv, 0);
    k.sample_mask = st->sample_mask;
    r10_view *solid_view = st->ps.srv[2];
    if ((gpu_opts() & 16) && !(debug_flags() & 64) && solid_view && solid_view->res->desc.dim != R10_DIM_BUFFER) {
        k.particle_rgb = r10_particle_solid(st, &img(solid_view->res)->solid);
        if (k.particle_rgb && !particle_solid_module(p->ps, k.particle_rgb)) k.particle_rgb = 0;
    }
    if (p->ps && viewmodel_wants_fill(st, p->ps) && viewmodel_fill_module()) k.vm_fill = 1;
    if (!cur.dsv) { k.depth.depth_enable = 0; k.depth.depth_write_mask = 0; k.depth.stencil_enable = 0; }
    if (d->tracing && p->ps && p->ps->hash == UINT64_C(0x815176b653e34a22))
        R10_LOG("TRACE particle solid %u valid %08x", k.particle_rgb,
            solid_view && img(solid_view->res) ? img(solid_view->res)->solid.valid : 0);
    /* Most draws repeat their program's previous state: compare with it before hashing.  The key was hashed one
     * byte per step before (296 multiplies per draw, the hottest loop of vk_draw on the Adreno 618's CPU). */
    if (p->last && !memcmp(p->last->key, &k, sizeof k)) return p->last->pipeline;
    uint64_t h64 = 0x9E3779B97F4A7C15ull;
    const uint8_t *kb = (const uint8_t *)&k;
    size_t i = 0;
    for (; i + 8 <= sizeof k; i += 8) { uint64_t w; memcpy(&w, kb + i, 8); h64 = (h64 ^ w) * 0xFF51AFD7ED558CCDull; h64 ^= h64 >> 32; }
    for (; i < sizeof k; ++i) { h64 = (h64 ^ kb[i]) * 0x100000001B3ull; }
    uint32_t hash = (uint32_t)(h64 ^ (h64 >> 29));
    for (vk_pipeline *e = p->pipelines[hash & 63]; e; e = e->next)
        if (e->hash == hash && !memcmp(e->key, &k, sizeof k)) { p->last = e; return e->pipeline; }
    /* Create */
    vk_shader *vs = (vk_shader *)p->vs->be, *fs = p->ps ? (vk_shader *)p->ps->be : NULL;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs->module, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs ? fs->module : VK_NULL_HANDLE, "main", NULL } };
    if (k.vm_fill) stages[1].module = viewmodel_fill_module();
    else if (k.particle_rgb) stages[1].module = fs->solid_module[k.particle_rgb - 1];
    VkVertexInputBindingDescription vb[R10_VB_SLOTS];
    VkVertexInputAttributeDescription va[32];
    uint32_t nb = 0, na = 0;
    if (st->layout) {
        for (uint32_t slot = 0; slot < R10_VB_SLOTS; ++slot) {
            if (!(st->layout->slot_mask & (1u << slot))) continue;
            int instanced = 0;
            for (uint32_t i = 0; i < st->layout->count; ++i) if (st->layout->el[i].slot == slot && st->layout->el[i].instanced) instanced = 1;
            vb[nb].binding = slot; vb[nb].stride = st->vb[slot].stride;
            vb[nb].inputRate = instanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
            ++nb;
        }
        for (uint32_t i = 0; i < st->layout->count && na < 32; ++i) {
            const r10_element *e = &st->layout->el[i];
            const r10_format *f = r10_format_get(e->format);
            va[na].location = e->location; va[na].binding = e->slot;
            va[na].format = f ? (VkFormat)f->vk : VK_FORMAT_R32G32B32A32_SFLOAT;
            va[na].offset = e->offset;
            ++na;
        }
    }
    uint32_t missing = missing_vertex_inputs(st);
    if (missing) {
        uint32_t slot = default_vertex_binding(st);
        if (slot == UINT32_MAX || nb == R10_VB_SLOTS) return VK_NULL_HANDLE;
        vb[nb++] = (VkVertexInputBindingDescription){ slot, 0, VK_VERTEX_INPUT_RATE_VERTEX };
        for (uint32_t loc = 0; loc < 32; ++loc) if (missing & (1u << loc)) {
            if (na == 32) return VK_NULL_HANDLE;
            uint32_t comp = 3;
            for (uint32_t i = 0; i < p->vs->input_count; ++i)
                if (p->vs->inputs[i].reg == loc) { comp = p->vs->inputs[i].comp; break; }
            /* Three zero components; Vulkan supplies the absent fourth as 1. */
            VkFormat format = comp == 1 ? VK_FORMAT_R32G32B32_UINT :
                              comp == 2 ? VK_FORMAT_R32G32B32_SINT : VK_FORMAT_R32G32B32_SFLOAT;
            va[na++] = (VkVertexInputAttributeDescription){ loc, slot, format, 0 };
        }
        static unsigned logged;
        if (logged++ < 16) R10_LOG("Vulkan: default vertex inputs mask=%08x binding=%u VS=%016llx", missing, slot,
                                  (unsigned long long)p->vs->hash);
    }
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, NULL, 0, nb, vb, na, va };
    VkPrimitiveTopology topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    switch (k.topology) {
    case D3D10_PRIMITIVE_TOPOLOGY_POINTLIST: topo = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
    case D3D10_PRIMITIVE_TOPOLOGY_LINELIST: topo = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
    case D3D10_PRIMITIVE_TOPOLOGY_LINESTRIP: topo = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; break;
    case D3D10_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP: topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
    default: break;
    }
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0, topo,
                                                  topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.depthClampEnable = !k.raster.depth_clip && gpu_features.depthClamp;
    rs.polygonMode = k.raster.fill == D3D10_FILL_WIREFRAME && gpu_features.fillModeNonSolid ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    rs.cullMode = k.raster.cull == D3D10_CULL_FRONT ? VK_CULL_MODE_FRONT_BIT : k.raster.cull == D3D10_CULL_BACK ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    rs.frontFace = k.raster.front_ccw ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    rs.depthBiasEnable = k.raster.depth_bias || k.raster.slope_scaled_depth_bias != 0.0f;
    rs.depthBiasConstantFactor = (float)k.raster.depth_bias;
    rs.depthBiasClamp = gpu_features.depthBiasClamp ? k.raster.depth_bias_clamp : 0.0f;
    rs.depthBiasSlopeFactor = k.raster.slope_scaled_depth_bias;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    ms.pSampleMask = &k.sample_mask;
    /* Single-sampled targets: Direct3D hardware turns alpha to coverage into an alpha test (the game's
     * snow and foliage cards rely on it); Vulkan keeps the same rule with one sample. */
    ms.alphaToCoverageEnable = k.blend.alpha_to_coverage ? VK_TRUE : VK_FALSE;
    VkStencilOpState front = { vk_stencil_op(k.depth.front.fail), vk_stencil_op(k.depth.front.pass), vk_stencil_op(k.depth.front.depth_fail),
                               vk_compare(k.depth.front.func), k.depth.stencil_read_mask, k.depth.stencil_write_mask, 0 };
    VkStencilOpState back = { vk_stencil_op(k.depth.back.fail), vk_stencil_op(k.depth.back.pass), vk_stencil_op(k.depth.back.depth_fail),
                              vk_compare(k.depth.back.func), k.depth.stencil_read_mask, k.depth.stencil_write_mask, 0 };
    VkPipelineDepthStencilStateCreateInfo dss = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, NULL, 0,
        (VkBool32)(k.depth.depth_enable != 0), (VkBool32)(k.depth.depth_enable && k.depth.depth_write_mask), vk_compare(k.depth.depth_func),
        VK_FALSE, (VkBool32)(k.depth.stencil_enable && cur.dsv && cur.dsv->fmt->stencil), front, back, 0.0f, 1.0f };
    /* BIOSHOCK_R10_DEBUG (QA profiles' perf-flags.env): 1 no depth test, 2 no culling. */
    static int debug = -1;
    if (debug < 0) { const char *e = getenv("BIOSHOCK_R10_DEBUG"); debug = e ? atoi(e) : 0; if (debug) R10_LOG("Vulkan: debug flags %d", debug); }
    if (debug & 1) dss.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    if (debug & 2) rs.cullMode = VK_CULL_MODE_NONE;
    static const uint32_t all_samples = 0xFFFFFFFFu;
    if (debug & 16) ms.pSampleMask = &all_samples;
    VkPipelineColorBlendAttachmentState att[8];
    for (uint32_t i = 0; i < 8; ++i) {
        const r10_blend_desc *b = &k.blend;
        att[i].blendEnable = b->enable[i] != 0;
        att[i].srcColorBlendFactor = vk_blend(b->src, 0);
        att[i].dstColorBlendFactor = vk_blend(b->dst, 0);
        att[i].colorBlendOp = vk_blend_op(b->op);
        att[i].srcAlphaBlendFactor = vk_blend(b->src_alpha, 1);
        att[i].dstAlphaBlendFactor = vk_blend(b->dst_alpha, 1);
        att[i].alphaBlendOp = vk_blend_op(b->op_alpha);
        att[i].colorWriteMask = b->mask[i] & 0xF;
        if (!gpu_features.independentBlend && i) att[i] = att[0];
    }
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE, VK_LOGIC_OP_COPY,
                                               cur.rtv_count, att, { 0, 0, 0, 0 } };
    VkDynamicState dyn[4] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 4, dyn };
    VkGraphicsPipelineCreateInfo pi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, fs ? 2u : 1u, stages, &vi, &ia, NULL, &vp, &rs, &ms,
                                        &dss, &cb, &ds, p->layout, cur.pass, 0, VK_NULL_HANDLE, -1 };
    VkPipeline pipeline = VK_NULL_HANDLE;
    uint64_t start = r10_now_ns();
    VkResult r = CRYO_LS_CALL(CLS_PIPE, vkCreateGraphicsPipelines(device, pipeline_cache, 1, &pi, NULL, &pipeline));
    void_perf_add(VOID_PERF_PROGRAM_LINK, r10_now_ns() - start, 0);
    __atomic_add_fetch(&pipelines_since_save, 1, __ATOMIC_RELAXED);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) {
        static unsigned logged;
        if (logged++ < 16) R10_LOG("Vulkan: pipeline of %016llx + %016llx failed: %d", (unsigned long long)p->vs->hash,
                                   (unsigned long long)(p->ps ? p->ps->hash : 0), r);
        pipeline = VK_NULL_HANDLE;
    }
    ++d->stats.pipelines;
    vk_pipeline *e = (vk_pipeline *)calloc(1, sizeof *e);
    memcpy(e->key, &k, sizeof k);
    e->key_size = sizeof k;
    e->hash = hash;
    e->pipeline = pipeline;
    e->next = p->pipelines[hash & 63];
    p->pipelines[hash & 63] = e;
    p->last = e;
    return pipeline;
}
_Static_assert(sizeof(pipe_key) <= 320, "pipeline key fits its slot");

/* ------------------------------------------------------------------ draws */
static VkDescriptorSet allocate_set(VkDescriptorSetLayout layout)
{
    vk_frame *f = &frames[frame_index];
    for (;;) {
        if (f->dpool_next == f->dpool_count) {
            if (f->dpool_count == 64) { R10_LOG("Vulkan: descriptor pools exhausted"); return VK_NULL_HANDLE; }
            /* COMBINED_IMAGE_SAMPLER: the present pass's set comes from these pools as well. */
            VkDescriptorPoolSize sizes[6] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 4096 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2048 },
                                              { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8192 }, { VK_DESCRIPTOR_TYPE_SAMPLER, 8192 },
                                              { VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 256 }, { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64 } };
            VkDescriptorPoolCreateInfo ci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 2048, 6, sizes };
            if (vkCreateDescriptorPool(device, &ci, NULL, &f->dpools[f->dpool_count]) != VK_SUCCESS) return VK_NULL_HANDLE;
            ++f->dpool_count;
        }
        VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, f->dpools[f->dpool_next], 1, &layout };
        VkDescriptorSet set;
        VkResult r = vkAllocateDescriptorSets(device, &ai, &set);
        if (r == VK_SUCCESS) return set;
        ++f->dpool_next;
    }
}

static int srgb_wanted(void) { return !void_bioshock_srgb_textures || void_bioshock_srgb_textures(); }

/* A dynamic buffer's bytes [lo, hi) in its ring slice of the current WRITE_DISCARD version. */
static int stream_buffer(r10_resource *r, uint32_t lo, uint32_t hi, vk_slice *out)
{
    vk_buffer *b = buf(r);
    const uint8_t *src = r10_buffer_shadow(r);
    if (hi > r->desc.width) hi = r->desc.width;
    if (lo >= hi) lo = hi = 0;
    uint64_t frame = r10_dev->frame;
    if (b->slice_version != r->version || b->slice_frame != frame || b->slice_epoch != ring_epoch || !b->slice.buffer) {
        /* A slice lives for its frame: a version still in use later is copied again into this frame's ring. */
        int same = b->slice_version == r->version && b->slice.buffer;
        uint32_t keep_lo = b->slice_lo, keep_hi = b->slice_hi;
        if (!ring_alloc(r->desc.width, 256, &b->slice)) return 0;
        b->slice_frame = frame;
        b->slice_epoch = ring_epoch;
        b->slice_lo = b->slice_hi = 0;
        if (same && src && keep_hi > keep_lo) { memcpy(b->slice.map + keep_lo, src + keep_lo, keep_hi - keep_lo); b->slice_lo = keep_lo; b->slice_hi = keep_hi; }
        b->slice_version = r->version;
    }
    if (src && hi > lo) {
        if (b->slice_hi <= b->slice_lo) { memcpy(b->slice.map + lo, src + lo, hi - lo); b->slice_lo = lo; b->slice_hi = hi; }
        else {
            if (lo < b->slice_lo) { memcpy(b->slice.map + lo, src + lo, b->slice_lo - lo); b->slice_lo = lo; }
            if (hi > b->slice_hi) { memcpy(b->slice.map + b->slice_hi, src + b->slice_hi, hi - b->slice_hi); b->slice_hi = hi; }
        }
        r10_dev->stats.uploads_kb += (hi - lo) >> 10;
    }
    *out = b->slice;
    return 1;
}

static int cb_slice(r10_resource *cb, vk_slice *out)
{
    vk_buffer *b = buf(cb);
    const uint8_t *data = b->data ? b->data : r10_buffer_shadow(cb);
    if (!data) return 0;
    uint64_t version = b->data ? b->data_version : cb->version;
    if (b->cb_version != version || b->cb_frame != r10_dev->frame || b->cb_epoch != ring_epoch || !b->cb_slice.buffer) {
        if (!ring_alloc(cb->desc.width, (uint32_t)gpu_props.limits.minUniformBufferOffsetAlignment, &b->cb_slice)) return 0;
        memcpy(b->cb_slice.map, data, cb->desc.width);
        b->cb_version = version;
        b->cb_frame = r10_dev->frame;
        b->cb_epoch = ring_epoch;
    }
    *out = b->cb_slice;
    return 1;
}

static void prepare_srv(r10_view *v)
{
    if (!v || !v->res || v->res->desc.dim == R10_DIM_BUFFER) return;
    vk_image *im = img(v->res);
    if (!im || !im->image) return;
    pending_flush_resource(v->res);
    if (image_in_pass(im)) {
        static unsigned logged;
        if (logged < 32) {
            ++logged;
            R10_LOG("Vulkan: bounds image_in_pass format=%s size=%ux%u layout=%d VS=%016llx PS=%016llx",
                    v->fmt->name, v->res->desc.width, v->res->desc.height, im->layout,
                    (unsigned long long)(r10_dev->st.vs.shader ? r10_dev->st.vs.shader->hash : 0),
                    (unsigned long long)(r10_dev->st.ps.shader ? r10_dev->st.ps.shader->hash : 0));
        }
        /* Read-only depth attachments can already be sampled legally in this pass. */
        if (im->layout != read_layout(im)) return;
    }
    if (im->layout != read_layout(im)) {
        end_pass();
        transition(cmd, im, read_layout(im));
    }
    im->gpu_use = submit_serial;
}

static void probe_draw(r10_device *d);
static void probe_report(void);
static void dump_draw(r10_device *d);
static VkBuffer probe_vb, probe_ib;
static VkDeviceSize probe_vb_at, probe_ib_at;
static uint32_t probe_vb_stride, probe_ib_size;

/* A draw that cannot be recorded: counted, and named in traced frames. */
#define DRAW_SKIP(why) do { static unsigned skips; if (d->tracing || skips++ < 8) R10_LOG("Vulkan: draw %u skipped: %s", d->stats.draws, why); } while (0)

static void vk_draw_inner(r10_device *d, const r10_draw *dr);
static r10_view *draw_dsv(const r10_state *st)
{
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (!(gpu_opts() & 4) || !st->dsv || z->depth_enable || z->stencil_enable) return st->dsv;
    /* Keep an already running pass. Omitting its depth now would introduce a needless split. */
    if (cur.active && cur.dsv == st->dsv && cur.rtv_count == st->rtv_count &&
        !memcmp(cur.rtv, st->rtv, st->rtv_count * sizeof *st->rtv)) return st->dsv;
    uint32_t w = UINT32_MAX, h = UINT32_MAX;
    for (uint32_t i = 0; i < st->rtv_count; ++i) if (st->rtv[i]) {
        const vk_view *v = st->rtv[i]->be;
        if (v->width < w) w = v->width;
        if (v->height < h) h = v->height;
    }
    const vk_view *zv = st->dsv->be;
    /* Preserve attachmentless occlusion draws and the old render area for mismatched sizes. */
    return w == UINT32_MAX || zv->width < w || zv->height < h ? st->dsv : NULL;
}

/* No future-frame prediction: every draw is checked before it joins a read-only pass.
 * Packed depth/stencil is read-only only if neither aspect can be changed. Clears always
 * end the read-only pass and execute in a writable pass. Unsupported drivers retain STORE. */
static int draw_depth_readonly(const r10_state *st, r10_view *dsv)
{
    if (!(gpu_opts() & 8) || !dsv || ((vk_view *)dsv->be)->pending_clear) return 0;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (z->depth_enable && z->depth_write_mask) return 0;
    if (z->stencil_enable && dsv->fmt->stencil && z->stencil_write_mask) {
        if (z->front.fail != D3D10_STENCIL_OP_KEEP || z->front.pass != D3D10_STENCIL_OP_KEEP ||
            z->front.depth_fail != D3D10_STENCIL_OP_KEEP || z->back.fail != D3D10_STENCIL_OP_KEEP ||
            z->back.pass != D3D10_STENCIL_OP_KEEP || z->back.depth_fail != D3D10_STENCIL_OP_KEEP) return 0;
    }
    return 1;
}

static void vk_draw(r10_device *d, const r10_draw *dr)
{
    uint64_t start = r10_now_ns();
    vk_draw_inner(d, dr);
    d->stats.draw_ns += (uint32_t)(r10_now_ns() - start);
}
/* Keep fetches inside the D3D resource, including slices of the shared upload ring.
 * Offsets are folded only for per-vertex inputs: instance fetches ignore BaseVertex. */
/* Robust access bounds a static home by its VkBuffer size, exactly the D3D width.
 * Shared upload-ring slices still require the CPU scan and full fetch bounds below.
 * Keep all nonzero bases on the full path, including negative-base folding. */
int r10_vulkan_robust_static(r10_device *d, int32_t base)
{
    if (!robust_vertex_access || base || d->tracing || !d->st.layout) return 0;
    r10_layout *l = d->st.layout;
    for (uint32_t slot = 0; slot < R10_VB_SLOTS; ++slot) {
        if (!(l->slot_mask & (1u << slot))) continue;
        r10_resource *vb = d->st.vb[slot].buf;
        if (!vb || vb->desc.dim != R10_DIM_BUFFER || vb->discards || d->st.vb[slot].offset >= vb->desc.width) return 0;
        vk_buffer *b = buf(vb);
        if (!b || !b->buffer) return 0;
    }
    return 1;
}

typedef struct vk_fetch_range { uint32_t bind, lo, hi; } vk_fetch_range;
static int draw_fetch_bounds(r10_device *d, r10_draw *dr, vk_fetch_range fetch[R10_VB_SLOTS])
{
    r10_state *st = &d->st;
    unsigned long long vs = st->vs.shader ? st->vs.shader->hash : 0;
    unsigned long long ps = st->ps.shader ? st->ps.shader->hash : 0;
    int64_t vlo = dr->first, vhi = (int64_t)dr->first + dr->count;
    if (dr->indexed) {
        if (!st->ib) { DRAW_SKIP("no index buffer"); return 0; }
        uint32_t size = st->ib_format == 42 ? 4 : 2;
        uint64_t begin = (uint64_t)st->ib_offset + (uint64_t)dr->first * size;
        uint64_t end = begin + (uint64_t)dr->count * size;
        if (end > st->ib->desc.width) {
            static unsigned logged;
            if (logged < 32) {
                ++logged;
                R10_LOG("Vulkan: bounds index_bytes draw=%u first=%u count=%u base=%d offset=%u size=%u end=%llu width=%u VS=%016llx PS=%016llx",
                        d->stats.draws, dr->first, dr->count, dr->base_vertex, st->ib_offset, size,
                        (unsigned long long)end, st->ib->desc.width, vs, ps);
            }
            dr->count = begin < st->ib->desc.width ? (uint32_t)((st->ib->desc.width - begin) / size) : 0;
        }
        if (!dr->count) { DRAW_SKIP("index bytes exhausted"); return 0; }
        if (r10_vulkan_robust_static(d, dr->base_vertex)) {
            for (uint32_t slot = 0; slot < R10_VB_SLOTS; ++slot) {
                if (!(st->layout->slot_mask & (1u << slot))) continue;
                fetch[slot] = (vk_fetch_range){ st->vb[slot].offset, st->vb[slot].offset, st->vb[slot].buf->desc.width };
            }
            static int logged;
            if (!logged) { logged = 1; R10_LOG("Vulkan: robust static vertex fetches skip CPU index scans (base 0); streamed and nonzero-base draws retain full bounds"); }
            return 1;
        }
        uint32_t lo, hi;
        r10_index_range(d, dr->count, dr->first, &lo, &hi);
        if (dr->base_vertex < 0) {
            static unsigned logged;
            if (logged < 32) {
                ++logged;
                R10_LOG("Vulkan: bounds negative_base draw=%u count=%u base=%d index_lo=%u index_hi=%u VS=%016llx PS=%016llx",
                        d->stats.draws, dr->count, dr->base_vertex, lo, hi, vs, ps);
            }
        }
        if (hi == UINT32_MAX) { DRAW_SKIP("unknown index range"); return 0; }
        vlo = (int64_t)lo + dr->base_vertex;
        vhi = (int64_t)hi + dr->base_vertex;
    }
    r10_layout *l = st->layout;
    int fold_base = dr->indexed && dr->base_vertex < 0;
    if (!l) { if (fold_base) dr->base_vertex = 0; return 1; }
    /* A negative native base is legal when every raw index + base is nonnegative.
     * If folding would require a negative bind, retain that validated native base
     * for ALL per-vertex slots so valid shared-IB draws keep their geometry. */
    if (fold_base) for (uint32_t slot = 0; slot < R10_VB_SLOTS; ++slot) {
        if (!(l->slot_mask & (1u << slot))) continue;
        int instanced = 0;
        for (uint32_t i = 0; i < l->count; ++i)
            if (l->el[i].slot == slot && l->el[i].instanced) instanced = 1;
        if (!instanced && (int64_t)st->vb[slot].offset + (int64_t)dr->base_vertex * st->vb[slot].stride < 0)
            fold_base = 0;
    }
    for (uint32_t slot = 0; slot < R10_VB_SLOTS; ++slot) {
        if (!(l->slot_mask & (1u << slot))) continue;
        r10_resource *vb = st->vb[slot].buf;
        uint32_t stride = st->vb[slot].stride, offset = st->vb[slot].offset;
        int instanced = 0;
        uint64_t attr_end = 0;
        for (uint32_t i = 0; i < l->count; ++i) if (l->el[i].slot == slot) {
            const r10_element *e = &l->el[i];
            const r10_format *f = r10_format_get(e->format);
            uint64_t end = (uint64_t)e->offset + f->bytes;
            if (end > attr_end) attr_end = end;
            if (e->instanced) instanced = 1;
        }
        int64_t lo = instanced ? (int64_t)dr->first_instance : vlo;
        int64_t hi = instanced ? (int64_t)dr->first_instance + dr->instances : vhi;
        int64_t bind = offset;
        if (fold_base && !instanced) bind += (int64_t)dr->base_vertex * stride;
        /* With a folded base the GPU consumes raw indices at the adjusted bind offset. */
        if (fold_base && !instanced) {
            lo -= dr->base_vertex;
            hi -= dr->base_vertex;
        }
        /* hi is exclusive. Saturate corrupt ranges before additions can overflow. */
        int bad = bind < 0 || lo < 0 || hi <= lo || hi > (int64_t)UINT32_MAX + 1;
        uint64_t begin = bad ? UINT64_MAX : (uint64_t)bind + (uint64_t)lo * stride;
        uint64_t last = bad ? UINT64_MAX : (uint64_t)(hi - 1) * stride;
        uint64_t tail = (uint64_t)(bind < 0 ? 0 : bind) + attr_end;
        uint64_t end = last > UINT64_MAX - tail ? UINT64_MAX : last + tail;
        uint32_t width = vb ? vb->desc.width : 65536; /* dummy_ubo for an unbound slot */
        if (bad || end > width || (uint64_t)bind >= width) {
            static unsigned logged;
            if (logged < 32) {
                ++logged;
                R10_LOG("Vulkan: bounds vertex_range draw=%u slot=%u count=%u base=%d lo=%lld hi=%lld stride=%u offset=%u attr_end=%llu end=%llu width=%u bind=%lld VS=%016llx PS=%016llx",
                        d->stats.draws, slot, dr->count, dr->base_vertex, (long long)lo, (long long)hi,
                        stride, offset, (unsigned long long)attr_end, (unsigned long long)end, width, (long long)bind, vs, ps);
            }
            DRAW_SKIP("vertex fetch outside buffer"); return 0;
        }
        fetch[slot] = (vk_fetch_range){ (uint32_t)bind, (uint32_t)begin, (uint32_t)end };
    }
    if (fold_base) dr->base_vertex = 0;
    return 1;
}

static void vk_draw_inner(r10_device *d, const r10_draw *original)
{
    r10_draw safe = *original;
    const r10_draw *dr = &safe;
    vk_fetch_range fetch[R10_VB_SLOTS] = { 0 };
    if (!draw_fetch_bounds(d, &safe, fetch)) return;
    work_recorded = 1;
    r10_state *st = &d->st;
    r10_shader *vs = st->vs.shader, *ps = st->ps.shader;
    if (!vs->be || (ps && !ps->be)) { DRAW_SKIP("no shader module"); return; }
    vk_program *p = program_for(vs, ps);
    r10_view *dsv = draw_dsv(st);
    for (uint32_t i = 0; i < st->rtv_count; ++i) pending_flush_aliases(st->rtv[i]);
    pending_flush_aliases(dsv);
    int readonly = draw_depth_readonly(st, dsv);
    /* A pass of other targets ends first; shader resources must be readable before the pass starts. */
    int same = cur.active && cur.dsv == dsv && cur.rtv_count == st->rtv_count && !memcmp(cur.rtv, st->rtv, st->rtv_count * sizeof *st->rtv);
    if (!same || (cur.depth_readonly && !readonly)) end_pass();
    for (uint32_t i = 0; i < p->binding_count; ++i) {
        if (p->bindings[i].type != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) continue;
        r10_stage_state *stage = p->bindings[i].stage ? &st->vs : &st->ps;
        if (p->bindings[i].slot < R10_SRV_SLOTS) prepare_srv(stage->srv[p->bindings[i].slot]);
    }
    if (!cur.active) {
        if (!begin_pass(st->rtv, st->rtv_count, dsv, readonly)) { DRAW_SKIP("render pass"); return; }
        st->dirty |= R10_DIRTY_VIEWPORT | R10_DIRTY_SCISSOR | R10_DIRTY_BLEND_FACTOR | R10_DIRTY_STENCIL_REF | R10_DIRTY_SHADERS;
    }
    if (cur.limited) {
        /* the draw's reach: its viewport, cut by an enabled scissor */
        const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
        int64_t x1 = st->viewports ? (int64_t)st->viewport[0].x + st->viewport[0].w : (int64_t)r10_area.full_w;
        int64_t y1 = st->viewports ? (int64_t)st->viewport[0].y + st->viewport[0].h : (int64_t)r10_area.full_h;
        if (r->scissor && st->scissors) {
            if (st->scissor[0].r < x1) x1 = st->scissor[0].r;
            if (st->scissor[0].b < y1) y1 = st->scissor[0].b;
        }
        if (x1 > (int64_t)cur.width || y1 > (int64_t)cur.height) {
            if (area_restarts++ < 8 || d->tracing)
                R10_LOG("Vulkan: draw %u reaches %lldx%lld outside the scene area %ux%u: the pass restarts on the whole target",
                        d->stats.draws, (long long)x1, (long long)y1, cur.width, cur.height);
            area_full_next = 1;
            if (!begin_pass(st->rtv, st->rtv_count, dsv, readonly)) { DRAW_SKIP("render pass"); return; }
            st->dirty |= R10_DIRTY_VIEWPORT | R10_DIRTY_SCISSOR | R10_DIRTY_BLEND_FACTOR | R10_DIRTY_STENCIL_REF | R10_DIRTY_SHADERS;
        }
    }
    VkPipeline pipeline = pipeline_for(d, p);
    if (!pipeline) { DRAW_SKIP("pipeline"); return; }
    if (bound_cmd != cmd) { bound = VK_NULL_HANDLE; bound_cmd = cmd; st->dirty |= R10_DIRTY_VIEWPORT | R10_DIRTY_SCISSOR | R10_DIRTY_BLEND_FACTOR | R10_DIRTY_STENCIL_REF; }
    if (pipeline != bound) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
    if (st->dirty & R10_DIRTY_VIEWPORT) {
        const r10_viewport *v = &st->viewport[0];
        VkViewport vp = { (float)v->x, (float)v->y + (float)v->h, (float)v->w, -(float)v->h, v->minz, v->maxz };
        if (!st->viewports) { vp.x = 0; vp.y = (float)cur.height; vp.width = (float)cur.width; vp.height = -(float)cur.height; vp.minDepth = 0; vp.maxDepth = 1; }
        vkCmdSetViewport(cmd, 0, 1, &vp);
    }
    if (st->dirty & (R10_DIRTY_SCISSOR | R10_DIRTY_RASTER | R10_DIRTY_VIEWPORT)) {
        const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
        VkRect2D sc = { { 0, 0 }, { cur.width, cur.height } };
        if (r->scissor && st->scissors) {
            const r10_rect *s = &st->scissor[0];
            int32_t l = s->l < 0 ? 0 : s->l, t = s->t < 0 ? 0 : s->t, rr = s->r, b = s->b;
            if (rr > (int32_t)cur.width) rr = (int32_t)cur.width;
            if (b > (int32_t)cur.height) b = (int32_t)cur.height;
            sc.offset.x = l; sc.offset.y = t;
            sc.extent.width = rr > l ? (uint32_t)(rr - l) : 0; sc.extent.height = b > t ? (uint32_t)(b - t) : 0;
        }
        vkCmdSetScissor(cmd, 0, 1, &sc);
    }
    if (st->dirty & R10_DIRTY_BLEND_FACTOR) vkCmdSetBlendConstants(cmd, st->blend_factor);
    if (st->dirty & R10_DIRTY_STENCIL_REF) vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, st->stencil_ref);
    viewmodel_albedo_color(st, p->ps);
    viewmodel_overlay_alpha(st);
    /* Descriptors */
    if (p->binding_count) {
        VkWriteDescriptorSet writes[96];
        VkDescriptorBufferInfo binfo[96];
        VkDescriptorImageInfo iinfo[96];
        uint32_t offsets[96], noffsets = 0, nw = 0;
        uint64_t h = 1469598103934665603ull;
        int srgb = srgb_wanted();
        for (uint32_t i = 0; i < p->binding_count; ++i) {
            const vk_binding *bd = &p->bindings[i];
            r10_stage_state *stage = bd->stage ? &st->vs : &st->ps;
            r10_shader *shader = bd->stage ? vs : ps;
            VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, VK_NULL_HANDLE, bd->binding, 0, 1, (VkDescriptorType)bd->type, NULL, NULL, NULL };
            if (bd->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC || bd->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
                vk_slice s = { dummy_ubo, 0, NULL };
                VkDeviceSize range = 65536;
                if (bd->slot == 14 && shader->lib->icb_size) { s.buffer = ((vk_shader *)shader->be)->icb; range = shader->lib->icb_size; }
                else if (bd->slot < R10_CB_SLOTS && stage->cb[bd->slot] && cb_slice(stage->cb[bd->slot], &s)) range = stage->cb[bd->slot]->desc.width;
                if (range > gpu_props.limits.maxUniformBufferRange) range = gpu_props.limits.maxUniformBufferRange;
                if (bd->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) { binfo[i] = (VkDescriptorBufferInfo){ s.buffer, 0, range }; offsets[noffsets++] = s.offset; }
                else binfo[i] = (VkDescriptorBufferInfo){ s.buffer, s.offset, range };
                w.pBufferInfo = &binfo[i];
                h ^= (uint64_t)s.buffer + (bd->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? s.offset : 0) + range * 31; h *= 1099511628211ull;
            } else if (bd->type == VK_DESCRIPTOR_TYPE_SAMPLER) {
                r10_state_object *smp = bd->slot < R10_SAMPLER_SLOTS ? stage->sampler[bd->slot] : NULL;
                iinfo[i] = (VkDescriptorImageInfo){ smp && smp->be ? ((vk_sampler *)smp->be)->sampler : dummy_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
                w.pImageInfo = &iinfo[i];
                h ^= (uint64_t)iinfo[i].sampler; h *= 1099511628211ull;
            } else if (bd->type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
                r10_view *v = bd->slot < R10_SRV_SLOTS ? stage->srv[bd->slot] : NULL;
                int image_srv = v && v->res && v->res->desc.dim != R10_DIM_BUFFER;
                vk_view *bv = image_srv ? view_current(v) : NULL;
                vk_image *im = image_srv ? img(v->res) : NULL;
                VkImageView view = bv && bv->view ? (!srgb && bv->view_unorm ? bv->view_unorm : bv->view) : VK_NULL_HANDLE;
                VkImageLayout layout = im ? read_layout(im) : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                if (view && bv->type != (VkImageViewType)bd->view_type) {
                    static unsigned logged;
                    if (logged++ < 8) R10_LOG("Vulkan: view type %d bound where the shader declares %u", bv->type, bd->view_type);
                    view = VK_NULL_HANDLE;
                }
                if (view && im && im->layout != layout) {   /* a target of this pass */
                    static unsigned logged;
                    if (logged++ < 8) R10_LOG("Vulkan: %s texture %ux%u in layout %d is not readable here", v->fmt->name, v->res->desc.width,
                                              v->res->desc.height, im->layout);
                    view = VK_NULL_HANDLE;
                }
                if (!view) { view = dummy_view[bd->view_type < 8 ? bd->view_type : 1] ? dummy_view[bd->view_type < 8 ? bd->view_type : 1] : dummy_view[1]; layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; }
                iinfo[i] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, view, layout };
                w.pImageInfo = &iinfo[i];
                h ^= (uint64_t)view; h *= 1099511628211ull;
            } else {
                continue;   /* texel buffers are not used by the game */
            }
            writes[nw++] = w;
        }
        if (p->set_frame != d->frame + 1 || p->set_hash != h || !p->set) {
            uint64_t set_start = r10_now_ns();
            VkDescriptorSet set = allocate_set(p->set_layout);
            if (!set) { DRAW_SKIP("descriptor set"); return; }
            for (uint32_t i = 0; i < nw; ++i) writes[i].dstSet = set;
            vkUpdateDescriptorSets(device, nw, writes, 0, NULL);
            d->stats.set_ns += (uint32_t)(r10_now_ns() - set_start);
            ++d->stats.sets; d->stats.set_writes += nw;
            p->set = set;
            p->set_hash = h;
            p->set_frame = d->frame + 1;
        }
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 0, 1, &p->set, noffsets, offsets);
    }
    /* Vertex buffers */
    r10_layout *l = st->layout;
    if (l) {
        for (uint32_t slot = 0; slot < R10_VB_SLOTS; ++slot) {
            if (!(l->slot_mask & (1u << slot))) continue;
            r10_resource *vb = st->vb[slot].buf;
            uint32_t stride = st->vb[slot].stride, offset = fetch[slot].bind;
            VkBuffer handle = dummy_ubo;
            VkDeviceSize at = 0;
            if (vb) {
                vk_buffer *b = buf(vb);
                if (b->buffer && !vb->discards) { handle = b->buffer; at = offset; b->gpu_use = submit_serial; }
                else {
                    uint32_t lo = fetch[slot].lo, hi = fetch[slot].hi;
                    vk_slice s;
                    if (!stream_buffer(vb, lo, hi, &s)) { DRAW_SKIP("vertex stream"); return; }
                    handle = s.buffer;
                    at = s.offset + offset;
                }
            }
            vkCmdBindVertexBuffers(cmd, slot, 1, &handle, &at);
            if (slot == 0) { probe_vb = handle; probe_vb_at = at; probe_vb_stride = stride; }
        }
    }
    if (missing_vertex_inputs(st)) {
        uint32_t slot = default_vertex_binding(st);
        VkDeviceSize zero = 0;
        if (slot == UINT32_MAX) { DRAW_SKIP("no default vertex binding"); return; }
        vkCmdBindVertexBuffers(cmd, slot, 1, &dummy_ubo, &zero);
    }
    if (dr->indexed) {
        r10_resource *ib = st->ib;
        if (!ib) { DRAW_SKIP("no index buffer"); return; }
        vk_buffer *b = buf(ib);
        int wide = st->ib_format == 42;
        uint32_t isize = wide ? 4 : 2;
        VkBuffer handle;
        VkDeviceSize at;
        if (b->buffer && !ib->discards) { handle = b->buffer; at = st->ib_offset; b->gpu_use = submit_serial; }
        else {
            uint32_t lo = st->ib_offset + dr->first * isize;
            vk_slice s;
            if (!stream_buffer(ib, lo, lo + dr->count * isize, &s)) { DRAW_SKIP("index stream"); return; }
            handle = s.buffer;
            at = s.offset + st->ib_offset;
        }
        vkCmdBindIndexBuffer(cmd, handle, at, wide ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
        probe_ib = handle; probe_ib_at = at; probe_ib_size = isize;
        vkCmdDrawIndexed(cmd, dr->count, dr->instances, dr->first, dr->base_vertex, dr->first_instance);
    } else {
        vkCmdDraw(cmd, dr->count, dr->instances, dr->first, dr->first_instance);
    }
    if (!cur.first_draw) cur.first_draw = d->stats.draws;
    cur.last_draw = d->stats.draws;
    st->dirty = 0;
    if (d->tracing && (debug_flags() & 512)) probe_draw(d);   /* probes split passes: opt-in */
    /* Timing-only traces preserve normal pass boundaries; per-draw readbacks split them. */
    if (d->tracing && !(debug_flags() & 65536)) dump_draw(d);
}

/* ------------------------------------------------------------------ trace probes */
/* In a traced frame every draw is followed by copies of five texels (centre and quarter points) of
 * render target 0 and of the depth buffer into a host buffer; after the frame completes they are logged
 * as "PROBE draw <n> <rt|ds> <format> <hex texels>" (tools decode the formats). */
#define PROBE_POINTS 32   /* an 8x4 grid of texel centres */
typedef struct probe_rec { uint32_t draw, format, bytes, offset; char what; uint8_t expect[16]; } probe_rec;
static VkBuffer probe_buffer;
static vk_alloc probe_mem;
static probe_rec probe_recs[1024];
static uint32_t probe_count, probe_used;

static int probe_buffer_ok(void);
static uint32_t texel_bytes(VkFormat f)
{
    switch (f) {
    case VK_FORMAT_R8_UNORM: return 1;
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: case VK_FORMAT_R16G16B16A16_UNORM: return 8;
    case VK_FORMAT_R32G32B32A32_SFLOAT: return 16;
    case VK_FORMAT_R16_SFLOAT: case VK_FORMAT_R16_UNORM: case VK_FORMAT_R8G8_UNORM: return 2;
    default: return 4;
    }
}

static int probe_buffer_ok(void)
{
    if (!probe_buffer) {
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 1 << 20, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        if (vkCreateBuffer(device, &bi, NULL, &probe_buffer) != VK_SUCCESS) return 0;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, probe_buffer, &req);
        if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &probe_mem)) return 0;
        vkBindBufferMemory(device, probe_buffer, probe_mem.block->memory, probe_mem.offset);
    }
    return probe_count < 1024 && probe_used + PROBE_POINTS * 16 <= (1u << 20);
}

static void probe_image(vk_image *im, uint32_t draw, char what, uint32_t mip, uint32_t layer)
{
    if (!probe_buffer) {
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 1 << 20, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        if (vkCreateBuffer(device, &bi, NULL, &probe_buffer) != VK_SUCCESS) return;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, probe_buffer, &req);
        if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &probe_mem)) return;
        vkBindBufferMemory(device, probe_buffer, probe_mem.block->memory, probe_mem.offset);
    }
    if (probe_count >= 1024 || probe_used + PROBE_POINTS * 16 > (1u << 20)) return;
    uint32_t w = im->width >> mip ? im->width >> mip : 1, h = im->height >> mip ? im->height >> mip : 1;
    uint32_t bytes = im->depth_kind ? 4 : texel_bytes(im->format);
    uint32_t px[PROBE_POINTS][2];
    for (int i = 0; i < PROBE_POINTS; ++i) { px[i][0] = (2 * (i % 8) + 1) * w / 16; px[i][1] = (2 * (i / 8) + 1) * h / 8; }
    end_pass();
    VkImageLayout old = im->layout;
    transition(cmd, im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    probe_rec *p = &probe_recs[probe_count++];
    p->draw = draw; p->format = (uint32_t)im->format; p->bytes = bytes; p->offset = probe_used; p->what = what;
    for (int i = 0; i < PROBE_POINTS; ++i) {
        VkBufferImageCopy c = { probe_used, 0, 0, { im->depth_kind ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 },
                                { (int32_t)px[i][0], (int32_t)px[i][1], 0 }, { 1, 1, 1 } };
        vkCmdCopyImageToBuffer(cmd, im->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, probe_buffer, 1, &c);
        probe_used += 16;
    }
    transition(cmd, im, old == VK_IMAGE_LAYOUT_UNDEFINED ? read_layout(im) : old);
}

static void probe_bytes(VkBuffer from, VkDeviceSize at, uint32_t draw, char what, const uint8_t *expect)
{
    if (!probe_buffer_ok() || !from) return;
    end_pass();
    probe_rec *p = &probe_recs[probe_count++];
    p->draw = draw; p->format = 0; p->bytes = 16; p->offset = probe_used; p->what = what;
    memcpy(p->expect, expect, 16);
    VkBufferCopy c = { at, probe_used, 16 };
    vkCmdCopyBuffer(cmd, from, probe_buffer, 1, &c);
    probe_used += PROBE_POINTS * 16;
}

static void probe_draw(r10_device *d)
{
    r10_state *st = &d->st;
    if (probe_ib && st->ib && r10_buffer_shadow(st->ib)) {
        const uint8_t *ishadow = r10_buffer_shadow(st->ib);
        uint32_t first_byte = (uint32_t)st->ib_offset + d->probe_first * probe_ib_size;
        uint8_t expect[16] = { 0 };
        if (first_byte + 16 <= st->ib->desc.width) memcpy(expect, ishadow + first_byte, 16);
        probe_bytes(probe_ib, probe_ib_at + d->probe_first * probe_ib_size, d->stats.draws, 'i', expect);
        uint32_t index = probe_ib_size == 4 ? *(const uint32_t *)expect : *(const uint16_t *)expect;
        r10_resource *vb = st->vb[0].buf;
        if (probe_vb && vb && r10_buffer_shadow(vb)) {
            uint64_t vbyte = (uint64_t)st->vb[0].offset + (uint64_t)((int64_t)index + d->probe_base) * probe_vb_stride;
            uint8_t vexp[16] = { 0 };
            if (vbyte + 16 <= vb->desc.width) memcpy(vexp, r10_buffer_shadow(vb) + vbyte, 16);
            probe_bytes(probe_vb, probe_vb_at + (VkDeviceSize)((int64_t)index + d->probe_base) * probe_vb_stride, d->stats.draws, 'v', vexp);
        }
    }
    probe_ib = probe_vb = VK_NULL_HANDLE;
    /* Shader resources: once per image and frame, those copyable texel by texel. */
    static VkImage seen[256];
    static uint32_t seen_count;
    static uint64_t seen_frame = ~0ull;
    if (seen_frame != d->frame) { seen_frame = d->frame; seen_count = 0; }
    for (uint32_t i = 0; i < 4; ++i) {
        r10_view *v = st->ps.srv[i];
        if (!v || !v->res || v->res->desc.dim == R10_DIM_BUFFER) continue;
        vk_image *im = img(v->res);
        if (!im || !im->image || (v->res->fmt->kind == R10_FMT_BC && !im->decoded) || im->depth_kind) continue;
        int dup = 0;
        for (uint32_t k = 0; k < seen_count; ++k) if (seen[k] == im->image) dup = 1;
        if (dup || seen_count >= 256) continue;
        seen[seen_count++] = im->image;
        probe_image(im, d->stats.draws, (char)('0' + i), v->first_mip, v->first_layer);
    }
    if (st->rtv_count && st->rtv[0] && img(st->rtv[0]->res) && img(st->rtv[0]->res)->image)
        probe_image(img(st->rtv[0]->res), d->stats.draws, 'c', st->rtv[0]->first_mip, st->rtv[0]->first_layer);
    if (st->dsv && img(st->dsv->res) && img(st->dsv->res)->image)
        probe_image(img(st->dsv->res), d->stats.draws, 'd', st->dsv->first_mip, st->dsv->first_layer);
}

/* Traced frames: after each draw, render target 0 is blitted at 1/8 scale (nearest) into a scratch image
 * and copied into a host buffer; after the frame the samples go to <data>/rtdump/dNNN.ppm with a
 * "TRACE   dump draw N: <fmt> WxH@id mean r g b a" line, as in the GLES backend (r10_gles.c
 * trace_dump_target), so the dumps of both backends compare draw by draw. */
#define DUMP_MAX 512
#define DUMP_BUFFER (32u << 20)
typedef struct dump_rec { uint32_t draw, w, h, sw, sh, id; VkDeviceSize offset; const char *fmt; } dump_rec;
static VkBuffer dump_buffer;
static vk_alloc dump_mem;
static vk_image dump_image;
static dump_rec dump_recs[512];
static uint32_t dump_count;
static VkDeviceSize dump_used;
static int dump_state;   /* 0 not tried, 1 ready, -1 failed */

static int dump_ready(void)
{
    if (dump_state) return dump_state > 0;
    dump_state = -1;
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, DUMP_BUFFER, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (vkCreateBuffer(device, &bi, NULL, &dump_buffer) != VK_SUCCESS) { R10_LOG("TRACE   dump: buffer failed"); return 0; }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, dump_buffer, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 1, &dump_mem) || !dump_mem.map) {
        R10_LOG("TRACE   dump: host memory failed");
        return 0;
    }
    vkBindBufferMemory(device, dump_buffer, dump_mem.block->memory, dump_mem.offset);
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { DUMP_MAX, DUMP_MAX, 1 },
                             1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                             VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                             VK_IMAGE_LAYOUT_UNDEFINED };
    if (vkCreateImage(device, &ii, NULL, &dump_image.image) != VK_SUCCESS) { R10_LOG("TRACE   dump: image failed"); return 0; }
    vkGetImageMemoryRequirements(device, dump_image.image, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &dump_image.mem)) { R10_LOG("TRACE   dump: image memory failed"); return 0; }
    vkBindImageMemory(device, dump_image.image, dump_image.mem.block->memory, dump_image.mem.offset);
    dump_image.format = dump_image.unorm_format = VK_FORMAT_R8G8B8A8_UNORM;
    dump_image.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    dump_image.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    dump_image.width = dump_image.height = DUMP_MAX;
    dump_image.depth = dump_image.mips = dump_image.layers = 1;
    dump_state = 1;
    return 1;
}

static void dump_draw(r10_device *d)
{
    r10_view *v = d->st.rtv_count ? d->st.rtv[0] : NULL;
    vk_image *im = v && v->res ? img(v->res) : NULL;
    if (!im || !im->image || im->depth_kind || dump_count >= 512 || !dump_ready()) return;
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(gpu, im->format, &fp);
    if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT)) {
        R10_LOG("TRACE   dump draw %u: format %u cannot be blitted", d->stats.draws, (unsigned)im->format);
        return;
    }
    uint32_t mip = v->first_mip, layer = v->first_layer;
    uint32_t w = im->width >> mip ? im->width >> mip : 1, h = im->height >> mip ? im->height >> mip : 1;
    uint32_t sw = w / 8 ? w / 8 : 1, sh = h / 8 ? h / 8 : 1;
    if (sw > DUMP_MAX) sw = DUMP_MAX;
    if (sh > DUMP_MAX) sh = DUMP_MAX;
    VkDeviceSize bytes = (VkDeviceSize)sw * sh * 4;
    if (dump_used + bytes > DUMP_BUFFER) return;
    end_pass();
    VkImageLayout old = im->layout;
    transition(cmd, im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(cmd, &dump_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit b = { { VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 }, { { 0, 0, 0 }, { (int32_t)w, (int32_t)h, 1 } },
                      { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { { 0, 0, 0 }, { (int32_t)sw, (int32_t)sh, 1 } } };
    vkCmdBlitImage(cmd, im->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dump_image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b,
                   VK_FILTER_NEAREST);
    transition(cmd, &dump_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy c = { dump_used, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { sw, sh, 1 } };
    vkCmdCopyImageToBuffer(cmd, dump_image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dump_buffer, 1, &c);
    transition(cmd, im, old == VK_IMAGE_LAYOUT_UNDEFINED ? read_layout(im) : old);
    dump_rec *r = &dump_recs[dump_count++];
    r->draw = d->stats.draws; r->w = w; r->h = h; r->sw = sw; r->sh = sh; r->offset = dump_used;
    r->id = (unsigned)(((uintptr_t)v->res >> 4) & 0xFFFF);
    r->fmt = v->fmt ? v->fmt->name : "?";
    dump_used += bytes;
}

static void dump_report(void)
{
    if (!dump_count) return;
    present_drain();
    vkQueueWaitIdle(queue);
    const char *dir = void_data_dir() ? void_data_dir() : ".";
    for (uint32_t i = 0; i < dump_count; ++i) {
        const dump_rec *r = &dump_recs[i];
        const uint8_t *px = dump_mem.map + r->offset;
        char path[512];
        snprintf(path, sizeof path, "%s/rtdump/d%03u.ppm", dir, r->draw);
        FILE *fp = fopen(path, "wb");
        if (fp) fprintf(fp, "P6\n%u %u\n255\n", r->sw, r->sh);
        double sum[4] = { 0 }, n = (double)r->sw * r->sh;
        for (uint32_t k = 0; k < r->sw * r->sh; ++k) {
            for (int c = 0; c < 4; ++c) sum[c] += px[4 * k + c] / 255.0;
            if (fp) fwrite(px + 4 * k, 1, 3, fp);
        }
        if (fp) fclose(fp);
        R10_LOG("TRACE   dump draw %u: %s %ux%u@%04x mean %.3f %.3f %.3f %.3f%s", r->draw, r->fmt, r->w, r->h, r->id, sum[0] / n, sum[1] / n,
                sum[2] / n, sum[3] / n, fp ? "" : " (ppm open failed)");
    }
    dump_count = 0;
    dump_used = 0;
}

static void probe_report(void)
{
    dump_report();
    if (pass_timer_count) {
        present_drain();
        vkQueueWaitIdle(queue);
        uint64_t t[2 * PASS_TIMERS];
        if (vkGetQueryPoolResults(device, pass_timer_pool, 0, 2 * pass_timer_count, sizeof t, t, sizeof t[0], VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            for (uint32_t i = 0; i < pass_timer_count; ++i) {
                if (pass_info[i].op) {
                    R10_LOG("PASS %u: %s %ux%u: %.3f ms", i, pass_info[i].op, pass_info[i].w, pass_info[i].h,
                            (double)(t[2 * i + 1] - t[2 * i]) * gpu_timer_ns_per_tick / 1e6);
                } else {
                    R10_LOG("PASS %u: color %u depth %u %ux%u load %u/%u draws %u-%u: %.3f ms", i, pass_info[i].color, pass_info[i].depth,
                            pass_info[i].w, pass_info[i].h, pass_info[i].load_color, pass_info[i].load_depth, pass_info[i].first_draw,
                            pass_info[i].last_draw, (double)(t[2 * i + 1] - t[2 * i]) * gpu_timer_ns_per_tick / 1e6);
                }
            }
        }
        pass_timer_count = 0;
    }
    if (!probe_count) return;
    present_drain();
    vkQueueWaitIdle(queue);
    const uint8_t *m = (const uint8_t *)probe_mem.map;
    for (uint32_t i = 0; i < probe_count; ++i) {
        const probe_rec *p = &probe_recs[i];
        char line[1600];
        if (p->what == 'i' || p->what == 'v') {
            char got[40], want[40];
            for (int b = 0; b < 16; ++b) { snprintf(got + 2 * b, 3, "%02x", m[p->offset + b]); snprintf(want + 2 * b, 3, "%02x", p->expect[b]); }
            R10_LOG("PROBE draw %u %s gpu %s cpu %s%s", p->draw, p->what == 'i' ? "ib" : "vb", got, want, strcmp(got, want) ? "  MISMATCH" : "");
            continue;
        }
        char what[4] = { 't', p->what, 0, 0 };
        size_t n = (size_t)snprintf(line, sizeof line, "PROBE draw %u %s fmt %u:", p->draw, p->what == 'c' ? "rt" : p->what == 'd' ? "ds" : what,
                                    p->format);
        for (int k = 0; k < PROBE_POINTS && n < sizeof line - 40; ++k) {
            n += (size_t)snprintf(line + n, sizeof line - n, " ");
            for (uint32_t b = 0; b < p->bytes && b < 16; ++b) n += (size_t)snprintf(line + n, sizeof line - n, "%02x", m[p->offset + 16 * k + b]);
        }
        R10_LOG("%s", line);
    }
    probe_count = 0;
    probe_used = 0;
}

/* ------------------------------------------------------------------ clears */
static void vk_clear_rtv(r10_device *d, r10_view *v, const float color[4])
{
    work_recorded = 1;
    (void)d;
    pending_flush_aliases(v);
    vk_view *bv = (vk_view *)v->be;
    if (!bv || !bv->view) return;
    VkClearValue value;
    memcpy(value.color.float32, color, 16);
    {
        static int debug = -1;
        if (debug < 0) { const char *e = getenv("BIOSHOCK_R10_DEBUG"); debug = e ? atoi(e) : 0; }
        if ((debug & 8) && !v->res->is_backbuffer) { value.color.float32[0] = 0.5f; value.color.float32[1] = 0.25f; value.color.float32[2] = 0.1f; }
    }
    if (v->fmt->is_int) for (int i = 0; i < 4; ++i) value.color.uint32[i] = (uint32_t)color[i];
    if (is_attachment(v)) {
        uint32_t index = 0;
        for (uint32_t i = 0; i < cur.rtv_count; ++i) { if (cur.rtv[i] == v) break; if (cur.rtv[i]) ++index; }
        VkClearAttachment a = { VK_IMAGE_ASPECT_COLOR_BIT, index, value };
        VkClearRect rect = { { { 0, 0 }, { bv->width < cur.width ? bv->width : cur.width, bv->height < cur.height ? bv->height : cur.height } }, 0, 1 };
        vkCmdClearAttachments(cmd, 1, &a, 1, &rect);
        return;
    }
    bv->pending_clear = 1;
    bv->clear = value;
    bv->clear_aspects = VK_IMAGE_ASPECT_COLOR_BIT;
    pending_add(v);
}

static void vk_clear_dsv(r10_device *d, r10_view *v, uint32_t flags, float depth, uint8_t stencil)
{
    work_recorded = 1;
    (void)d;
    pending_flush_aliases(v);
    vk_view *bv = (vk_view *)v->be;
    if (!bv || !bv->view) return;
    VkImageAspectFlags aspects = ((flags & D3D10_CLEAR_DEPTH) ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                                 ((flags & D3D10_CLEAR_STENCIL) && v->fmt->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
    if (!aspects) return;
    VkClearValue value;
    value.depthStencil.depth = depth;
    value.depthStencil.stencil = stencil;
    if (is_attachment(v) && cur.depth_readonly) end_pass();
    if (is_attachment(v)) {
        VkClearAttachment a = { aspects, 0, value };
        VkClearRect rect = { { { 0, 0 }, { bv->width < cur.width ? bv->width : cur.width, bv->height < cur.height ? bv->height : cur.height } }, 0, 1 };
        vkCmdClearAttachments(cmd, 1, &a, 1, &rect);
        return;
    }
    if (bv->pending_clear && bv->clear_aspects != aspects) {
        /* Merge with an earlier clear of the other aspect. */
        if (!(aspects & VK_IMAGE_ASPECT_DEPTH_BIT)) value.depthStencil.depth = bv->clear.depthStencil.depth;
        if (!(aspects & VK_IMAGE_ASPECT_STENCIL_BIT)) value.depthStencil.stencil = bv->clear.depthStencil.stencil;
        aspects |= bv->clear_aspects;
    }
    bv->pending_clear = 1;
    bv->clear = value;
    bv->clear_aspects = aspects;
    pending_add(v);
}

/* ------------------------------------------------------------------ queries */
/* Occlusion queries: one pool per frame slot, reset when the slot is reused; a Direct3D Begin/End may
 * span render passes, so a query is one Vulkan query per pass of its interval, summed. */
typedef struct vk_query {
    uint32_t slots[16]; uint32_t slot_count, frame;
    uint64_t serial;
    int running, ready;          /* ready: 1 result known, 2 no samples were recorded (zero once submitted) */
    struct vk_query *next_pending;
    r10_query *owner;
} vk_query;
static vk_query *pending_queries[FRAMES];

static void harvest(uint32_t frame)
{
    while (pending_queries[frame]) {
        vk_query *vq = pending_queries[frame];
        uint64_t total = 0;
        for (uint32_t i = 0; i < vq->slot_count; ++i) {
            uint64_t v = 0;
            if (vkGetQueryPoolResults(device, occlusion_pools[frame], vq->slots[i], 1, sizeof v, &v, sizeof v, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) total += v;
        }
        vq->owner->samples = total;
        vq->ready = 1;
        vq->slot_count = 0;
        pending_queries[frame] = vq->next_pending;
        vq->next_pending = NULL;
    }
}

static void unlink_pending(vk_query *vq)
{
    for (int f = 0; f < FRAMES; ++f)
        for (vk_query **p = &pending_queries[f]; *p; p = &(*p)->next_pending)
            if (*p == vq) { *p = vq->next_pending; vq->next_pending = NULL; return; }
}

static int vk_query_create(r10_device *d, r10_query *q)
{
    (void)d;
    vk_query *vq = (vk_query *)calloc(1, sizeof(vk_query));
    vq->owner = q;
    q->be = vq;
    if ((q->type == D3D10_QUERY_OCCLUSION || q->type == D3D10_QUERY_OCCLUSION_PREDICATE) && !occlusion_pools[0]) {
        for (int f = 0; f < FRAMES; ++f) {
            VkQueryPoolCreateInfo ci = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_OCCLUSION, QUERY_POOL_SIZE, 0 };
            vkCreateQueryPool(device, &ci, NULL, &occlusion_pools[f]);
            occlusion_used[f] = QUERY_POOL_SIZE;   /* the other slots' pools are reset when their frame comes */
        }
        /* The current slot's pool is reset by the upload commands, which run before the frame's. */
        vkCmdResetQueryPool(uploads(), occlusion_pools[frame_index], 0, QUERY_POOL_SIZE);
        occlusion_used[frame_index] = 0;
    }
    return 1;
}

static void vk_query_destroy(r10_device *d, r10_query *q)
{
    (void)d;
    vk_query *vq = (vk_query *)q->be;
    if (active_occlusion == q) { if (cur.active) occlusion_pass_end(); active_occlusion = NULL; }
    if (vq) unlink_pending(vq);
    free(vq);
}

static void occlusion_pass_begin(void)
{
    if (!active_occlusion || !occlusion_pools[0]) return;
    vk_query *vq = (vk_query *)active_occlusion->be;
    if (vq->slot_count == 16 || occlusion_used[frame_index] >= QUERY_POOL_SIZE) return;
    uint32_t s = occlusion_used[frame_index]++;
    vkCmdBeginQuery(cmd, occlusion_pools[frame_index], s, 0);
    vq->slots[vq->slot_count++] = s;
    vq->running = 1;
    cur.occlusion = active_occlusion;
}

static void occlusion_pass_end(void)
{
    if (!cur.occlusion) return;
    vk_query *vq = (vk_query *)cur.occlusion->be;
    if (vq->running) { vkCmdEndQuery(cmd, occlusion_pools[frame_index], vq->slots[vq->slot_count - 1]); vq->running = 0; }
    cur.occlusion = NULL;
}

static void vk_query_begin(r10_device *d, r10_query *q)
{
    (void)d;
    if (q->type != D3D10_QUERY_OCCLUSION && q->type != D3D10_QUERY_OCCLUSION_PREDICATE) return;
    vk_query *vq = (vk_query *)q->be;
    if (debug_flags() & 2048) { vq->slot_count = 0; vq->frame = frame_index; return; }   /* measurements: no GPU queries */
    if (active_occlusion && cur.active) occlusion_pass_end();
    unlink_pending(vq);
    vq->slot_count = 0;
    vq->running = 0;
    vq->ready = 0;
    vq->frame = frame_index;
    active_occlusion = q;
    if (cur.active) occlusion_pass_begin();
}

static void vk_query_end(r10_device *d, r10_query *q)
{
    (void)d;
    vk_query *vq = (vk_query *)q->be;
    vq->serial = q->type == D3D10_QUERY_EVENT && !work_recorded ? submit_serial - 1 : submit_serial;
    vq->ready = 0;
    if (q->type == D3D10_QUERY_OCCLUSION || q->type == D3D10_QUERY_OCCLUSION_PREDICATE) {
        if (active_occlusion == q) { if (cur.active) occlusion_pass_end(); active_occlusion = NULL; }
        if (vq->frame != frame_index) vq->slot_count = 0;   /* begun in another frame: its slots belong to that pool */
        if (debug_flags() & 2048) { q->samples = 1000; vq->ready = 1; return; }
        if (!vq->slot_count) { q->samples = 0; vq->ready = 2; return; }
        vq->next_pending = pending_queries[frame_index];
        pending_queries[frame_index] = vq;
    }
}

/* Whether the GPU finished submission `serial` (polls the fences, never waits). */
static int serial_done(uint64_t serial)
{
    if (serial <= completed_serial) return 1;
    if (done_map) {
        uint64_t done = done_marker_read();
        if (done > completed_serial && done < submit_serial) completed_serial = done;
        return serial <= completed_serial;
    }
    for (int i = 0; i < FRAMES; ++i) {
        vk_frame *f = &frames[i];
        if (!f->fence_count) continue;
        /* the fences of a frame signal in submission order: the last one completes the frame */
        uint64_t status_start = r10_now_ns();
        VkResult r = vkGetFenceStatus(device, f->fences[f->fence_count - 1]);
        if (r10_dev) r10_dev->stats.status_us += (uint32_t)((r10_now_ns() - status_start) / 1000);
        vk_lost(r, "vkGetFenceStatus");
        if (r == VK_SUCCESS && f->serial > completed_serial) completed_serial = f->serial;
    }
    return serial <= completed_serial;
}

static int vk_query_poll(r10_device *d, r10_query *q, int flush)
{
    (void)d;
    vk_query *vq = (vk_query *)q->be;
    if (q->type == D3D10_QUERY_TIMESTAMP) { q->samples = r10_now_ns(); return 1; }
    if (vq->ready == 1) return 1;
    if (vq->serial >= submit_serial) {
        if (!flush) return 0;
        submit_partial();
    }
    if (!serial_done(vq->serial)) return 0;
    if (vq->ready == 2) return 1;
    if (q->type == D3D10_QUERY_OCCLUSION || q->type == D3D10_QUERY_OCCLUSION_PREDICATE) {
        uint64_t total = 0;
        for (uint32_t i = 0; i < vq->slot_count; ++i) {
            uint64_t v = 0;
            if (vkGetQueryPoolResults(device, occlusion_pools[vq->frame], vq->slots[i], 1, sizeof v, &v, sizeof v, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) total += v;
        }
        unlink_pending(vq);
        vq->slot_count = 0;
        q->samples = total;
    }
    vq->ready = 1;
    return 1;
}

static void vk_flush(r10_device *d) { (void)d; }

/* ------------------------------------------------------------------ present */
/* DXGI gamma is implemented in GLES' existing present shader. Vulkan is not
 * shipped; its SPIR-V present pipeline needs a shader/layout variant first. */
static VkDescriptorSet present_set;

static uint32_t vk_present_inner(r10_device *d, r10_resource *bb, uint32_t interval);
static uint32_t vk_present(r10_device *d, r10_resource *bb, uint32_t interval)
{
    uint64_t start = r10_now_ns();
    uint32_t r = vk_present_inner(d, bb, interval);
    d->stats.present_ns += (uint32_t)(r10_now_ns() - start);
    return r;
}
static uint32_t vk_present_inner(r10_device *d, r10_resource *bb, uint32_t interval)
{
    (void)interval;
    /* A clear is logical content until a draw/read/copy needs it. Present observes only the
     * backbuffer: materializing unrelated clears here creates otherwise unused tiler passes.
     * View/resource destruction still flushes them, so pending[] never outlives its objects. */
    pending_flush_resource((gpu_opts() & 1) ? bb : NULL);
    end_pass();
    vk_image *im = img(bb);
    transition(cmd, im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    vk_frame *f = &frames[frame_index];
    uint32_t index = 0;
    int have_image = follow_window();
    VkResult r = VK_ERROR_OUT_OF_DATE_KHR;
    if (have_image) {
        uint64_t acquire_start = r10_now_ns();
        void_machine_lend_begin();
        r = vkAcquireNextImageKHR(device, swapchain, 2000000000ull, f->acquire, VK_NULL_HANDLE, &index);
        void_machine_lend_end();
        d->stats.wait_us += (uint32_t)((r10_now_ns() - acquire_start) / 1000);
        d->stats.acquire_us += (uint32_t)((r10_now_ns() - acquire_start) / 1000);
        vk_lost(r, "vkAcquireNextImageKHR");
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) { swap_broken = 1; have_image = 0; }
        else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { R10_LOG("Vulkan: acquire %d", r); have_image = 0; }
    }
    if (have_image) {
        /* The present pass: letterboxed and rotated for the pre-transform. */
        VkDescriptorSet set = allocate_set(present_set_layout);
        VkDescriptorImageInfo ii = { present_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        /* A view of the back buffer (created once per back buffer image). */
        static VkImage bb_image;
        static VkImageView bb_view;
        if (bb_image != im->image) {
            if (bb_view) dead_push(DEAD_VIEW, (uint64_t)bb_view, NULL);
            VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, im->image, VK_IMAGE_VIEW_TYPE_2D, im->format,
                                         { 0, 0, 0, 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
            vkCreateImageView(device, &vi, NULL, &bb_view);
            bb_image = im->image;
        }
        ii.imageView = bb_view;
        VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii, NULL, NULL };
        vkUpdateDescriptorSets(device, 1, &w, 0, NULL);
        present_set = set;
        int rotated = swap_transform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR || swap_transform == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR;
        uint32_t lw = rotated ? swap_h : swap_w, lh = rotated ? swap_w : swap_h;
        int32_t x, y, w2, h2;
        r10_fit(bb->desc.width, bb->desc.height, lw, lh, &x, &y, &w2, &h2);
        float pc[8];
        float sx = (float)w2 / (float)lw, sy = (float)h2 / (float)lh;
        float ox = ((float)x + (float)w2 * 0.5f) / (float)lw * 2.0f - 1.0f, oy = ((float)y + (float)h2 * 0.5f) / (float)lh * 2.0f - 1.0f;
        switch (swap_transform) {
        case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR: pc[0] = 0; pc[1] = -1; pc[2] = 1; pc[3] = 0; break;
        case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR: pc[0] = -1; pc[1] = 0; pc[2] = 0; pc[3] = -1; break;
        case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR: pc[0] = 0; pc[1] = 1; pc[2] = -1; pc[3] = 0; break;
        default: pc[0] = 1; pc[1] = 0; pc[2] = 0; pc[3] = 1; break;
        }
        pc[4] = sx; pc[5] = sy; pc[6] = ox; pc[7] = oy;
        VkClearValue black = { { { 0, 0, 0, 1 } } };
        VkRenderPassBeginInfo bi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, present_pass, swap_fbs[index], { { 0, 0 }, { swap_w, swap_h } }, 1, &black };
        int open = op_timer_begin("present pass", swap_w, swap_h);
        vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, present_pipeline);
        VkViewport vp = { 0, 0, (float)swap_w, (float)swap_h, 0, 1 };
        VkRect2D sc = { { 0, 0 }, { swap_w, swap_h } };
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, present_layout, 0, 1, &set, 0, NULL);
        vkCmdPushConstants(cmd, present_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 32, pc);
        vkCmdDraw(cmd, 4, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
        op_timer_end(open);
        im->gpu_use = submit_serial;
        if (gpu_timer_pool && f->timed == 1) {
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, gpu_timer_pool, 2 * frame_index + 1);
            f->timed = 2;
        }
        submit(f->acquire, swap_done[index]);
        /* The limiter below gives the machine to every guest thread (r10_pace_frame sleeps inside
         * void_blocking_begin), and the game's texture streaming thread issues CopySubresourceRegion at any
         * time: what it records goes to a new command buffer of this frame slot, never into the one just
         * submitted (recording into a pending command buffer crashed the Adreno 650's driver, RMX3371). */
        begin_frame_commands();
        ++d->effect_binding_epoch;
        d->st.dirty = R10_DIRTY_ALL;
        probe_report();
        r10_pace_frame(0);
        if (!present_handoff(index, swap_done[index])) {
            VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, NULL, 1, &swap_done[index], 1, &swapchain, &index, NULL };
            uint64_t present_start = r10_now_ns();
            r = vkQueuePresentKHR(queue, &pi);
            d->stats.wait_us += (uint32_t)((r10_now_ns() - present_start) / 1000);
            d->stats.queue_present_us += (uint32_t)((r10_now_ns() - present_start) / 1000);
            if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) r10_renderer_presented();
            else vk_lost(r, "vkQueuePresentKHR");
            if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) swap_broken = 1;
            else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) R10_LOG("Vulkan: present %d", r);
        } else d->stats.queue_present_us += __atomic_exchange_n(&present_worker_us, 0, __ATOMIC_RELAXED);
    } else {
        submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
        begin_frame_commands();
        ++d->effect_binding_epoch;
        d->st.dirty = R10_DIRTY_ALL;
        r10_pace_frame(0);
    }
    /* Work other threads recorded meanwhile is submitted before the next frame's; an empty command buffer is
     * reset with its frame slot. */
    if (work_recorded || upload_used) submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
    next_frame();
    ++d->effect_binding_epoch;
    d->st.dirty = R10_DIRTY_ALL;
    static uint64_t saved;
    if (d->frame - saved >= 900 || (saved == 0 && d->frame == 600)) {
        /* New pipelines since the last save go to the file on a worker (save_pipeline_cache_async). */
        save_pipeline_cache_async();
        saved = d->frame;
    }
    return have_image ? 0 : DXGI_STATUS_OCCLUDED_;
}

static uint8_t *vk_read_rgba(r10_device *d, r10_resource *r, uint32_t sub, uint32_t *w, uint32_t *h)
{
    (void)d; (void)r; (void)sub; (void)w; (void)h;
    return NULL;
}

static void vk_layout_destroy(r10_device *d, r10_layout *l) { (void)d; (void)l; }
static void vk_state_destroy(r10_device *d, r10_state_object *s) { (void)d; (void)s; }

/* ------------------------------------------------------------------ AMD FSR1 */
/* The render scale draws the scene's tonemap into the top-left sw x sh of the back buffer; EASU upscales it
 * into an image of the back buffer's size, RCAS sharpens that back into the back buffer before the HUD. */
static VkDescriptorSetLayout fsr_set_layout;
static VkPipelineLayout fsr_layout;
static VkPipeline fsr_easu_pipe, fsr_rcas_pipe;
static VkRenderPass fsr_pass;
static VkSampler fsr_sampler;
static VkFormat fsr_format;
static int fsr_failed;
static vk_image fsr_temp;
static VkImageView fsr_temp_view, fsr_bb_view;
static VkFramebuffer fsr_temp_fb, fsr_bb_fb;
static VkImage fsr_bb_image;

static VkPipeline fsr_pipeline(VkShaderModule vs, VkShaderModule fs)
{
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState att = { 0 };
    att.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE,
                                               VK_LOGIC_OP_COPY, 1, &att, { 0, 0, 0, 0 } };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dyn };
    VkGraphicsPipelineCreateInfo pi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 2, stages, &vi, &ia, NULL, &vp,
                                        &rs, &ms, &ds, &cb, &dy, fsr_layout, fsr_pass, 0, VK_NULL_HANDLE, -1 };
    VkPipeline pipe = VK_NULL_HANDLE;
    int spike = void_spike_flag;
    uint64_t start = spike ? r10_now_ns() : 0;
    VkResult r = CRYO_LS_CALL(CLS_PIPE, vkCreateGraphicsPipelines(device, pipeline_cache, 1, &pi, NULL, &pipe));
    if (spike) void_perf_add(VOID_PERF_PROGRAM_LINK, r10_now_ns() - start, 0);
    return r == VK_SUCCESS ? pipe : VK_NULL_HANDLE;
}

static int fsr_prepare(VkFormat format)
{
    if (fsr_easu_pipe && fsr_format == format) return 1;
    if (fsr_failed) return 0;
    if (!fsr_set_layout) {
        VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
        VkDescriptorSetLayoutCreateInfo sl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &b };
        VkPushConstantRange range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64 };
        VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &fsr_set_layout, 1, &range };
        VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        si.magFilter = si.minFilter = VK_FILTER_LINEAR;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.maxLod = 0.25f;
        if (vkCreateDescriptorSetLayout(device, &sl, NULL, &fsr_set_layout) != VK_SUCCESS ||
            CRYO_LS_CALL(CLS_PIPE, vkCreatePipelineLayout(device, &pl, NULL, &fsr_layout)) != VK_SUCCESS ||
            vkCreateSampler(device, &si, NULL, &fsr_sampler) != VK_SUCCESS) {
            fsr_failed = 1;
            return 0;
        }
    }
    pass_key k;
    memset(&k, 0, sizeof k);
    k.color[0] = (uint32_t)format;
    k.color_count = 1;
    k.color_load[0] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    fsr_pass = render_pass(&k);
    VkShaderModule vs = module_from(r10_fsr_vert, sizeof r10_fsr_vert);
    VkShaderModule easu = half_shaders && (debug_flags() & 8192) ? module_from(r10_fsr_easu_half_frag, sizeof r10_fsr_easu_half_frag)
                                                                 : module_from(r10_fsr_easu_frag, sizeof r10_fsr_easu_frag);
    VkShaderModule rcas = module_from(r10_fsr_rcas_frag, sizeof r10_fsr_rcas_frag);
    if (fsr_easu_pipe) { present_drain(); vkDeviceWaitIdle(device); vkDestroyPipeline(device, fsr_easu_pipe, NULL); vkDestroyPipeline(device, fsr_rcas_pipe, NULL); }
    fsr_easu_pipe = vs && easu ? fsr_pipeline(vs, easu) : VK_NULL_HANDLE;
    fsr_rcas_pipe = vs && rcas ? fsr_pipeline(vs, rcas) : VK_NULL_HANDLE;
    if (vs) vkDestroyShaderModule(device, vs, NULL);
    if (easu) vkDestroyShaderModule(device, easu, NULL);
    if (rcas) vkDestroyShaderModule(device, rcas, NULL);
    if (!fsr_easu_pipe || !fsr_rcas_pipe || !fsr_pass) {
        fsr_failed = 1;
        R10_LOG("Vulkan: FSR1 unavailable; the render scale stretches the scene bilinearly");
        return 0;
    }
    fsr_format = format;
    R10_LOG("Vulkan: FSR1 EASU (%s)/RCAS ready (format %d)", half_shaders && (debug_flags() & 8192) ? "fp16" : "fp32", (int)format);
    return 1;
}

static VkImageView fsr_view(VkImage image, VkFormat format)
{
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, image, VK_IMAGE_VIEW_TYPE_2D, format,
                                 { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                                   VK_COMPONENT_SWIZZLE_IDENTITY }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView view = VK_NULL_HANDLE;
    vkCreateImageView(device, &vi, NULL, &view);
    return view;
}

/* Images of the back buffer's size: the temporary EASU target and the framebuffers of both passes. */
static int fsr_targets(vk_image *bb)
{
    if (fsr_bb_image == bb->image && fsr_temp.image && fsr_temp.width == bb->width && fsr_temp.height == bb->height &&
        fsr_temp.format == bb->format)
        return 1;
    present_drain();
    vkDeviceWaitIdle(device);   /* a resize: nothing of the old targets may be in flight */
    if (fsr_temp_fb) vkDestroyFramebuffer(device, fsr_temp_fb, NULL);
    if (fsr_bb_fb) vkDestroyFramebuffer(device, fsr_bb_fb, NULL);
    if (fsr_temp_view) vkDestroyImageView(device, fsr_temp_view, NULL);
    if (fsr_bb_view) vkDestroyImageView(device, fsr_bb_view, NULL);
    if (fsr_temp.image) { vkDestroyImage(device, fsr_temp.image, NULL); mem_free(&fsr_temp.mem); }
    memset(&fsr_temp, 0, sizeof fsr_temp);
    fsr_temp_fb = fsr_bb_fb = VK_NULL_HANDLE;
    fsr_temp_view = fsr_bb_view = VK_NULL_HANDLE;
    fsr_bb_image = VK_NULL_HANDLE;
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, bb->format, { bb->width, bb->height, 1 },
                             1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                             VK_IMAGE_LAYOUT_UNDEFINED };
    if (vkCreateImage(device, &ci, NULL, &fsr_temp.image) != VK_SUCCESS) { fsr_temp.image = VK_NULL_HANDLE; return 0; }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, fsr_temp.image, &req);
    if (!mem_alloc(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &fsr_temp.mem)) {
        vkDestroyImage(device, fsr_temp.image, NULL);
        fsr_temp.image = VK_NULL_HANDLE;
        return 0;
    }
    vkBindImageMemory(device, fsr_temp.image, fsr_temp.mem.block->memory, fsr_temp.mem.offset);
    fsr_temp.format = bb->format;
    fsr_temp.unorm_format = bb->format;
    fsr_temp.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    fsr_temp.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    fsr_temp.width = bb->width; fsr_temp.height = bb->height; fsr_temp.depth = 1; fsr_temp.mips = 1; fsr_temp.layers = 1;
    fsr_temp_view = fsr_view(fsr_temp.image, bb->format);
    fsr_bb_view = fsr_view(bb->image, bb->format);
    VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, fsr_pass, 1, &fsr_temp_view, bb->width, bb->height, 1 };
    vkCreateFramebuffer(device, &fi, NULL, &fsr_temp_fb);
    fi.pAttachments = &fsr_bb_view;
    vkCreateFramebuffer(device, &fi, NULL, &fsr_bb_fb);
    fsr_bb_image = bb->image;
    return fsr_temp_view && fsr_bb_view && fsr_temp_fb && fsr_bb_fb;
}

static int fsr_pass_run(VkFramebuffer fb, VkPipeline pipe, VkImageView source, uint32_t w, uint32_t h, const uint32_t *con)
{
    VkDescriptorSet set = allocate_set(fsr_set_layout);
    if (!set) return 0;
    VkDescriptorImageInfo ii = { fsr_sampler, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w1 = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii, NULL, NULL };
    vkUpdateDescriptorSets(device, 1, &w1, 0, NULL);
    VkRenderPassBeginInfo bi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, fsr_pass, fb, { { 0, 0 }, { w, h } }, 0, NULL };
    int timed = r10_dev && r10_dev->tracing && pass_timer_pool && pass_timer_count < PASS_TIMERS;
    if (timed) {
        vkCmdResetQueryPool(cmd, pass_timer_pool, 2 * pass_timer_count, 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pass_timer_pool, 2 * pass_timer_count);
        memset(&pass_info[pass_timer_count], 0, sizeof pass_info[0]);
        pass_info[pass_timer_count].color = 9999; pass_info[pass_timer_count].w = w; pass_info[pass_timer_count].h = h;
    }
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    VkViewport vp = { 0, 0, (float)w, (float)h, 0, 1 };
    VkRect2D sc = { { 0, 0 }, { w, h } };
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fsr_layout, 0, 1, &set, 0, NULL);
    vkCmdPushConstants(cmd, fsr_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64, con);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    if (timed) { vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pass_timer_pool, 2 * pass_timer_count + 1); ++pass_timer_count; }
    return 1;
}

static int vk_upscale(r10_device *d, r10_resource *bb, uint32_t sw, uint32_t sh, float sharpness)
{
    if (!bb) return fsr_failed ? 0 : fsr_prepare(VK_FORMAT_R8G8B8A8_UNORM);
    vk_image *im = img(bb);
    if (!im || !im->image || im->depth_kind || !fsr_prepare(im->format) || !fsr_targets(im)) return 0;
    work_recorded = 1;
    pending_flush_resource(bb);
    end_pass();
    uint32_t easu[16], rcas[16] = { 0 };
    r10_fsr_constants(easu, rcas, (float)sw, (float)sh, (float)im->width, (float)im->height, (float)im->width, (float)im->height,
                      sharpness);
    transition(cmd, im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd, &fsr_temp, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (!fsr_pass_run(fsr_temp_fb, fsr_easu_pipe, fsr_bb_view, im->width, im->height, easu)) return 0;
    fsr_temp.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    transition(cmd, &fsr_temp, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd, im, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (!fsr_pass_run(fsr_bb_fb, fsr_rcas_pipe, fsr_temp_view, im->width, im->height, rcas)) return 0;
    im->gpu_use = submit_serial;
    bound = VK_NULL_HANDLE;
    ++d->effect_binding_epoch;
    d->st.dirty = R10_DIRTY_ALL;
    return 1;
}


static float fd_half(uint16_t h)
{
    unsigned exp=(h>>10)&31,m=h&1023;if(exp==31)return m?NAN:(h&32768?-INFINITY:INFINITY);float f=exp?ldexpf(1+m/1024.f,(int)exp-15):ldexpf((float)m,-24);return h&32768?-f:f;
}
static float fd_ufloat(unsigned v,unsigned mant)
{
    unsigned e=v>>mant,m=v&((1u<<mant)-1);return e?ldexpf(1+(float)m/(1u<<mant),(int)e-15):ldexpf((float)m,-14-(int)mant);
}
static float *fd_read(r10_device *d,r10_view *v,uint32_t *w,uint32_t *h,unsigned *error)
{
    (void)d;vk_image *im=img(v->res);*w=v->res->desc.width>>v->first_mip;*h=v->res->desc.height>>v->first_mip;if(!*w)*w=1;if(!*h)*h=1;
    if(!im||!im->image||im->converted){*error=0xffffffffu;return NULL;}
    unsigned bpp=0,channels=4,kind=0;
    switch(im->format){
    case VK_FORMAT_D24_UNORM_S8_UINT:bpp=4;channels=1;kind=5;break;
    case VK_FORMAT_D32_SFLOAT:case VK_FORMAT_D32_SFLOAT_S8_UINT:bpp=4;channels=1;kind=2;break;
    case VK_FORMAT_D16_UNORM:bpp=2;channels=1;kind=4;break;
    case VK_FORMAT_R8G8B8A8_UNORM:case VK_FORMAT_R8G8B8A8_SRGB:case VK_FORMAT_B8G8R8A8_UNORM:case VK_FORMAT_B8G8R8A8_SRGB:bpp=4;break;
    case VK_FORMAT_R8_UNORM:bpp=channels=1;break;case VK_FORMAT_R8G8_UNORM:bpp=channels=2;break;
    case VK_FORMAT_R16G16B16A16_SFLOAT:bpp=8;kind=1;break;case VK_FORMAT_R16G16_SFLOAT:bpp=4;channels=2;kind=1;break;case VK_FORMAT_R16_SFLOAT:bpp=2;channels=1;kind=1;break;
    case VK_FORMAT_R32G32B32A32_SFLOAT:bpp=16;kind=2;break;case VK_FORMAT_R32G32_SFLOAT:bpp=8;channels=2;kind=2;break;case VK_FORMAT_R32_SFLOAT:bpp=4;channels=1;kind=2;break;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32:bpp=4;kind=3;break;
    case VK_FORMAT_R16_UNORM:bpp=2;channels=1;kind=4;break;case VK_FORMAT_R16G16_UNORM:bpp=4;channels=2;kind=4;break;case VK_FORMAT_R16G16B16A16_UNORM:bpp=8;kind=4;break;
    default:*error=(unsigned)im->format|0x80000000u;return NULL;}
    pending_flush_resource(v->res);end_pass();
    VkDeviceSize bytes=(VkDeviceSize)*w * *h*bpp;
    VkBuffer buffer=VK_NULL_HANDLE;vk_alloc mem={0};
    VkBufferCreateInfo bi={VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,NULL,0,bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_SHARING_MODE_EXCLUSIVE,0,NULL};
    *error=(unsigned)vkCreateBuffer(device,&bi,NULL,&buffer);if(*error)return NULL;
    VkMemoryRequirements req;vkGetBufferMemoryRequirements(device,buffer,&req);
    if(!mem_alloc(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,1,&mem)||!mem.map){vkDestroyBuffer(device,buffer,NULL);*error=0xfffffffeu;return NULL;}
    vkBindBufferMemory(device,buffer,mem.block->memory,mem.offset);
    VkImageLayout old=im->layout;transition(cmd,im,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy c={0,0,0,{im->depth_kind?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT,v->first_mip,v->first_layer,1},{0,0,0},{*w,*h,1}};
    vkCmdCopyImageToBuffer(cmd,im->image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&c);
    VkMemoryBarrier mb={VK_STRUCTURE_TYPE_MEMORY_BARRIER,NULL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,NULL,0,NULL);
    transition(cmd,im,old==VK_IMAGE_LAYOUT_UNDEFINED?read_layout(im):old);
    work_recorded=1;submit_partial();present_drain();vkQueueWaitIdle(queue);
    float *p=malloc((size_t)*w * *h*16);
    if(p)for(size_t i=0;i<(size_t)*w * *h;++i){
        const uint8_t *b=mem.map+i*bpp;float *o=p+i*4;o[0]=o[1]=o[2]=0;o[3]=1;
        if(kind==3){uint32_t t;memcpy(&t,b,4);o[0]=fd_ufloat(t&2047,6);o[1]=fd_ufloat((t>>11)&2047,6);o[2]=fd_ufloat(t>>22,5);}
        else if(kind==5){uint32_t t;memcpy(&t,b,4);o[0]=(t&0xffffffu)/16777215.f;}
        else for(unsigned k=0;k<channels;++k){if(kind==1){uint16_t t;memcpy(&t,b+2*k,2);o[k]=fd_half(t);}else if(kind==2)memcpy(o+k,b+4*k,4);else if(kind==4){uint16_t t;memcpy(&t,b+2*k,2);o[k]=t/65535.f;}else o[k]=b[k]/255.f;}
        if(im->depth_kind)o[1]=o[2]=o[0];
        if(im->format==VK_FORMAT_B8G8R8A8_UNORM||im->format==VK_FORMAT_B8G8R8A8_SRGB){float t=o[0];o[0]=o[2];o[2]=t;}
    }
    vkDestroyBuffer(device,buffer,NULL);mem_free(&mem);if(!p)*error=0xfffffffeu;return p;
}
static void fd_actual(FILE *f) { fputs("null",f); }
static const uint8_t *fd_cb(r10_resource *r) { vk_buffer *b=buf(r);return b&&b->data?b->data:r10_buffer_shadow(r); }
#define FD_BACKEND "vk"
#define FD_CALL(name) vk_##name
#include "r10_framedump.h"

r10_backend r10_vulkan_backend = {
    "Vulkan", vk_init, vk_shutdown, 0,
    vk_resource_create, vk_resource_destroy, vk_resource_update, vk_resource_read, fd_copy, fd_resolve, fd_generate_mips,
    vk_view_create, vk_view_destroy, vk_sampler_create, vk_sampler_destroy, vk_shader_create, vk_shader_destroy,
    vk_layout_destroy, vk_state_destroy, fd_clear_rtv, fd_clear_dsv, fd_draw, vk_query_create, vk_query_destroy,
    vk_query_begin, vk_query_end, vk_query_poll, vk_flush, fd_present, vk_read_rgba, vk_upscale,
    vk_samples, 0, vk_resource_store,
};
