/* Exercise the real publisher with a counting backend; no graphics/device API.
 * The host COM lookup is inlined in com.h; this test supplies its own symbols. */
#define CRYO_COM_EXTERNAL
#include "../android/render10/r10_effect.c"
#include <assert.h>
#include <stdarg.h>
#include <sys/mman.h>

ptrdiff_t g_mem_base;
r10_device *r10_dev;
static unsigned updates, adds, releases, allocations;
#define TEST_MEMORY_SIZE (16u * 1024u * 1024u)
static uint8_t *memory;
static void_com_object *objects[32];
static r10_resource buffers[4];
static r10_view views[4];
static r10_state_object sampler;
static void_com_class srv_class = { "ID3D10ShaderResourceView" };
static void_com_class samp_class = { "ID3D10SamplerState" };
static uint32_t heap = 0x1000;
static int screen_readable;
void void_log(const char *fmt, ...) { (void)fmt; }
int void_vm_readable(uint32_t a, uint32_t n) { return screen_readable && a < TEST_MEMORY_SIZE && n <= TEST_MEMORY_SIZE - a; }
uint32_t void_galloc(uint32_t n) { uint32_t a = heap; heap += (n + 15) & ~15u; return a; }
void void_gfree(uint32_t a) { (void)a; }
void *void_com_try(uint32_t a) { return a < 32 ? objects[a] : NULL; }
void *void_com_host(uint32_t a) { assert(a < 32 && objects[a]); return objects[a]; }
uint32_t void_com_addref(void_com_object *o) { ++adds; return ++o->refs; }
uint32_t void_com_release(void_com_object *o) { ++releases; assert(o->refs > 0); return --o->refs; }
void r10_object_addref_guest(uint32_t a) { if (a) void_com_addref(void_com_host(a)); }
void r10_object_release_guest(uint32_t a) { if (a) void_com_release(void_com_host(a)); }
r10_resource *r10_resource_from(uint32_t a) { return void_com_host(a); }
uint32_t r10_create_buffer(r10_device *d, uint32_t desc, uint32_t init, uint32_t *out) { (void)d;(void)desc;(void)init;(void)out; return 1; }
uint32_t r10_create_texture(r10_device *d, int dim, uint32_t desc, uint32_t init, uint32_t *out) { (void)d;(void)dim;(void)desc;(void)init;(void)out; return 1; }
uint32_t r10_create_view(r10_device *d, r10_kind kind, uint32_t res, uint32_t desc, uint32_t *out) { (void)d;(void)kind;(void)res;(void)desc;(void)out; return 1; }
uint32_t r10_create_state(r10_device *d, r10_kind kind, uint32_t desc, uint32_t *out) { (void)d;(void)kind;(void)desc; ++allocations; *out = 20; return 0; }
static void update(r10_device *d, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t dep, const void *data, uint32_t pitch, uint32_t slice)
{ (void)d;(void)sub;(void)x;(void)y;(void)z;(void)w;(void)h;(void)dep;(void)data;(void)pitch;(void)slice; memcpy(r->host_copy, data, w); ++updates; }
static r10_backend backend = { .resource_update = update };
static uint8_t bytes[2][64], gpu_bytes[4][64];
static void setup(cryo_effect *e)
{
    memset(e, 0, sizeof *e);
    for (unsigned i = 0; i < 2; ++i) {
        e->cb_size[0][i] = 64; e->cb_bytes[0][i] = bytes[i]; e->cb_guest[0][i] = i + 1;
        mark_cb(e, 0, i);
    }
}
int main(void)
{
    int all = publish_all();
    memory = mmap((void *)VOID_GUEST_BASE, TEST_MEMORY_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    assert(memory == (void *)VOID_GUEST_BASE);
    g_mem_base = (ptrdiff_t)memory;
    for (unsigned i = 0; i < 4; ++i) {
        buffers[i].host_copy = gpu_bytes[i]; buffers[i].obj.com.guest = i + 1; buffers[i].obj.com.refs = 1; objects[i+1] = &buffers[i].obj.com;
        views[i].obj.com = (void_com_object){ .guest = i + 10, .refs = 1, .cls = &srv_class }; objects[i+10] = &views[i].obj.com;
    }
    sampler.obj.com = (void_com_object){ .guest = 20, .refs = 1, .cls = &samp_class }; objects[20] = &sampler.obj.com;
    r10_device d = { .be = &backend }; r10_dev = &d;
    cryo_effect e; setup(&e);
    effect_publish(&e, &d); assert(updates == 2);
    d.st.dirty = 0; unsigned before = adds;
    effect_publish(&e, &d); assert(updates == 2 && adds == before);
    assert(all ? d.st.dirty != 0 : d.st.dirty == 0);
    cryo_var num = { .effect = &e, .kind = CRYO_NUM, .size = 64 }; num.first_binding = &num;
    float matrix[16] = {1,2,3};
    write_numeric(&num, matrix, 64); effect_publish(&e, &d); assert(updates == 3);
    write_numeric(&num, matrix, 64); effect_publish(&e, &d); assert(updates == (all ? 4u : 3u));
    d.st.dirty = 0; ++d.effect_binding_epoch; effect_publish(&e, &d); assert(d.st.dirty & R10_DIRTY_PS_CB);
    d.st.dirty = 0; e.cur = &e.pass[1]; effect_publish(&e, &d); assert(d.st.dirty & R10_DIRTY_PS_CB);
    cryo_effect other; setup(&other); other.cb_guest[0][0] = 3; other.cb_guest[0][1] = 4;
    effect_publish(&other, &d); assert(d.st.ps.cb[0] == &buffers[2]); effect_publish(&e, &d); assert(d.st.ps.cb[0] == &buffers[0]);
    /* Aliases retain the final binding in parse order after an earlier setter. */
    cryo_var tex = { .effect = &e, .kind = CRYO_TEX, .srv = 10, .index = 0 };
    cryo_var alias = { .effect = &e, .kind = CRYO_TEX, .srv = 11, .index = 1 };
    e.vars[0] = &tex; e.vars[1] = &alias; e.var_count = 2;
    e.resource_vars[0] = &tex; e.resource_vars[1] = &alias; e.resource_count = 2; e.published = 0;
    effect_publish(&e, &d); assert(d.st.ps.srv[0] == &views[1]);
    assign_srv(&tex, 12, 0); effect_publish(&e, &d); assert(d.st.ps.srv[0] == &views[1]);
    /* Clearing the later alias must replay the earlier alias in both stages. */
    if (!getenv("CRYO_TEST_EXTERNAL_ONLY")) {
        for (unsigned stage = 0; stage < 2; ++stage) {
            tex.stage = alias.stage = stage; e.published = 0;
            assign_srv(&alias, 11, 0); effect_publish(&e, &d);
            assign_srv(&alias, 0, 0); effect_publish(&e, &d);
            assert((stage ? d.st.vs.srv[0] : d.st.ps.srv[0]) == &views[2]);
        }
        tex.stage = alias.stage = 0;
    }
    /* Model device content writes: UpdateSubresource/Unmap advance version.
     * An equal partial setter must restore the ENTIRE effect-owned buffer. */
    for (unsigned stage = 0; stage < 2; ++stage) {
        e.cb_size[stage][0] = 64; e.cb_bytes[stage][0] = bytes[0]; e.cb_guest[stage][0] = 1;
        num.stage = stage; mark_cb(&e, stage, 0); effect_publish(&e, &d);
        for (unsigned partial = 0; partial < 2; ++partial) {
            memset(buffers[0].host_copy, 0x5a, 64);
            ++buffers[0].version; ++d.effect_binding_epoch;
            effect_publish(&e, &d); /* No setter: external data must remain visible. */
            assert(buffers[0].host_copy[63] == 0x5a);
            if (partial) publish_at(&num, 4, (uint8_t *)matrix + 4, 4);
            else { write_numeric(&num, matrix, 64); effect_publish(&e, &d); }
            assert(!memcmp(buffers[0].host_copy, matrix, 64));
            unsigned restored = updates;
            write_numeric(&num, matrix, 64); effect_publish(&e, &d);
            assert(updates == restored + (all ? 1u : 0u));
        }
    }
    num.stage = 0;
    /* Numeric updates must not dirty/rebind textures, or the fallback sampler. */
    d.st.dirty = 0; matrix[0] = 9; write_numeric(&num, matrix, 64); effect_publish(&e, &d);
    if (!all) assert(!(d.st.dirty & R10_DIRTY_PS_RESOURCES));
    /* Screen seeding runs before the fast return and observes late viewport changes. */
    e.world_view_proj = &num; e.has_default_map = 1; num.next_binding = NULL;
    screen_readable = 1; MEM32(0x6DC890) = 0x200; MEM32(0x21c) = 800; MEM32(0x220) = 600;
    effect_publish(&e, &d); float first; memcpy(&first, bytes[0], 4); assert(first == 2.f/800.f);
    MEM32(0x21c) = 400; effect_publish(&e, &d); memcpy(&first, bytes[0], 4); assert(first == 2.f/400.f);
    /* Failed fallback creation must not make a publication cacheable. */
    tex.srv = alias.srv = 0; d.st.ps.srv[0] = NULL; e.published = 0;
    effect_publish(&e, &d); assert(!e.published);
    puts(all ? "effect publisher: always-publish checks passed" : "effect publisher: cached checks passed");
    return 0;
}
