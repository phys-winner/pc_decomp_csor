/* Proof of a solid BC1 or converted ASTC RGB sample. Only exact 0/1 channels qualify. Alpha is not
 * used by the particle shader's third sample. Unknown or modified data falls back. */
#ifndef R10_GPU_SOLID_H
#define R10_GPU_SOLID_H

typedef struct r10_solid_rgb { uint32_t valid; uint8_t rgb[32]; } r10_solid_rgb;

static void r10_solid_upload(r10_solid_rgb *solid, const r10_resource *r, uint32_t sub,
                            uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h,
                            uint32_t depth, const void *data, uint32_t pitch)
{
    if (sub >= 32) { solid->valid = 0; return; }
    solid->valid &= ~(1u << sub);
    if (!data || (r->converted && r10_pack_family() != R10_PACK_ASTC) ||
        r->desc.dim != R10_DIM_TEXTURE2D || r->desc.layers != 1 ||
        r->desc.mips > 32 || r->desc.width > 64 || r->desc.height > 64 ||
        (r->desc.format != 70 && r->desc.format != 71 && r->desc.format != 72) ||
        (r->desc.bind & (D3D10_BIND_RENDER_TARGET | D3D10_BIND_DEPTH_STENCIL)) || x || y || z || depth != 1)
        return;
    uint32_t lw = r->desc.width >> sub, lh = r->desc.height >> sub;
    if (!lw) lw = 1;
    if (!lh) lh = 1;
    uint32_t block_bytes = r->converted ? 16 : 8;
    if (w != lw || h != lh || pitch < ((w + 3) / 4) * block_bytes) return;
    int common = -1;
    if (r->converted) {
        /* ASTC LDR constant-colour blocks: UNORM16 channels, ignored void extent.
         * Check every stored block; no inference from the original BC input or
         * from lossy ASTC endpoints is used. HDR and other encodings fall back. */
        for (uint32_t by = 0; by < (h + 3) / 4; ++by)
            for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
                const uint8_t *b = (const uint8_t *)data + by * pitch + bx * 16;
                uint64_t header; uint16_t color[4];
                memcpy(&header, b, 8); memcpy(color, b + 8, 8);
                if (header != UINT64_C(0xfffffffffffffdfc)) return;
                for (unsigned i = 0; i < 3; ++i) if (color[i] && color[i] != 65535) return;
                int rgb = (color[0] ? 1 : 0) | (color[1] ? 2 : 0) | (color[2] ? 4 : 0);
                if (common >= 0 && common != rgb) return;
                common = rgb;
            }
        if (common < 0) return;
        solid->rgb[sub] = (uint8_t)(common + 1);
        solid->valid |= 1u << sub;
        return;
    }
    for (uint32_t by = 0; by < (h + 3) / 4; ++by)
        for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
            const uint8_t *b = (const uint8_t *)data + by * pitch + bx * 8;
            uint16_t c[2]; uint32_t indices;
            memcpy(c, b, 4); memcpy(&indices, b + 4, 4);
            for (unsigned i = 0; i < 16; ++i) {
                unsigned index = (indices >> (2 * i)) & 3;
                uint16_t color;
                if (index < 2) color = c[index];
                else if (index == 3 && c[0] <= c[1]) color = 0;
                else if (c[0] == c[1]) color = c[0];
                else return; /* An interpolated colour is deliberately not inferred. */
                unsigned red = color >> 11, green = (color >> 5) & 63, blue = color & 31;
                if ((red && red != 31) || (green && green != 63) || (blue && blue != 31)) return;
                int rgb = (red ? 1 : 0) | (green ? 2 : 0) | (blue ? 4 : 0);
                if (common >= 0 && common != rgb) return;
                common = rgb;
            }
        }
    if (common < 0) return;
    solid->rgb[sub] = (uint8_t)(common + 1);
    solid->valid |= 1u << sub;
}

static unsigned r10_particle_solid(const r10_state *st, const r10_solid_rgb *solid)
{
    if (!st->ps.shader || st->ps.shader->hash != UINT64_C(0x815176b653e34a22)) return 0;
    const r10_view *v = st->ps.srv[2];
    const r10_state_object *sampler = st->ps.sampler[2];
    if (!v || !solid || !sampler || v->dimension != 4 || /* D3D10_SRV_DIMENSION_TEXTURE2D */
        (v->format != 71 && v->format != 72)) return 0;
    const r10_sampler_desc *sd = &sampler->d.sampler;
    if ((sd->filter & 0x80) || sd->address_u == D3D10_TEXTURE_ADDRESS_BORDER ||
        sd->address_v == D3D10_TEXTURE_ADDRESS_BORDER) return 0;
    const r10_resource *r = v->res;
    if (!r->desc.mips || r->desc.mips > 32) return 0;
    uint32_t mask = r->desc.mips == 32 ? UINT32_MAX : (1u << r->desc.mips) - 1;
    if ((solid->valid & mask) != mask) return 0;
    unsigned rgb = solid->rgb[0];
    for (uint32_t i = 1; i < r->desc.mips; ++i) if (solid->rgb[i] != rgb) return 0;
    return rgb;
}
#endif
