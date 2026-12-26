/* Changes of the text of the pixel shaders for CRYO_GLES_FRAGOPTS (see r10_fragopts.h). Plain string work, tests/test_fragopts.py runs it on the PC. */
#ifndef R10_FRAGTEXT_H
#define R10_FRAGTEXT_H

enum { FRAG_EARLY = 1, FRAG_A2C = 2, FRAG_LOOPS = 4, FRAG_CLAMP = 8, FRAG_CONTRACT = 16, FRAG_DARK = 32, FRAG_ZERO = 64, FRAG_BRANCH = 128, FRAG_BLUR = 256, FRAG_FOCUS = 512 };
enum { ZERO_NONE, ZERO_ALPHA, ZERO_ADD };        /* frag_zero_text: SRC_ALPHA blending without alpha write, ONE + ONE */

/* text with the first `from` replaced; NULL (and text freed) when it is not there exactly once */
static char *frag_replace(char *text, const char *from, const char *to)
{
    char *at = text ? strstr(text, from) : NULL;
    if (!at || strstr(at + 1, from)) { free(text); return NULL; }
    size_t head = (size_t)(at - text), n = strlen(text), cut = strlen(from), put = strlen(to);
    char *out = (char *)malloc(n - cut + put + 1);
    if (out) {
        memcpy(out, text, head);
        memcpy(out + head, to, put);
        memcpy(out + head + put, at + cut, n - head - cut + 1);
    }
    free(text);
    return out;
}

/* 0.00195 < 0.5 / 255 = 0.0019608: also after the rounding of the products that make the alpha */
static char *frag_early_text(char *text, int bits)
{
    if (bits & FRAG_BRANCH) {       /* the same tests as branches, the light map only where the fragment is blended */
        text = frag_replace(text, "void ps_main()\n{\n",
            "void ps_main()\n{\n"
            "    vec4 cryo_t1 = texture(bs_ps_t1_s1, shader_in[1].xyxx.xy);\n"
            "    precise vec2 cryo_uv2 = shader_in[2].xy / shader_in[2].ww;\n"
            "    vec2 cryo_dx = dFdx(cryo_uv2), cryo_dy = dFdy(cryo_uv2);\n"
            "    if (!(cryo_t1.w * abs(shader_in[4].w) < 0.00195)) {\n");
        text = frag_replace(text, "r0 = texture(bs_ps_t0_s0, r0.xyxx.xy);", "r0 = textureLod(bs_ps_t0_s0, r0.xyxx.xy, 0.0);");
        text = frag_replace(text, "r1 = texture(bs_ps_t1_s1, shader_in[1].xyxx.xy);", "if (!(r0.x * cryo_t1.w < 0.00195)) {\n    r1 = cryo_t1;");
        text = frag_replace(text, "r0 = texture(bs_ps_t2_s2, r0.xyxx.xy);", "r0 = textureGrad(bs_ps_t2_s2, cryo_uv2, cryo_dx, cryo_dy);");
        return frag_replace(text, "\n}\n\nvoid main()", "\n    return;\n    }\n    }\n    discard;\n}\n\nvoid main()");
    }
    text = frag_replace(text, "void ps_main()\n{\n",
        "void ps_main()\n{\n"
        "    vec4 cryo_t1 = texture(bs_ps_t1_s1, shader_in[1].xyxx.xy);\n"
        "    precise vec2 cryo_uv2 = shader_in[2].xy / shader_in[2].ww;\n"
        "    vec4 cryo_t2 = texture(bs_ps_t2_s2, cryo_uv2);\n"
        "    if (cryo_t1.w * abs(shader_in[4].w) < 0.00195) discard;\n");
    text = frag_replace(text, "r0 = texture(bs_ps_t0_s0, r0.xyxx.xy);", "r0 = textureLod(bs_ps_t0_s0, r0.xyxx.xy, 0.0);");
    text = frag_replace(text, "r1 = texture(bs_ps_t1_s1, shader_in[1].xyxx.xy);", "if (r0.x * cryo_t1.w < 0.00195) discard;\n    r1 = cryo_t1;");
    text = frag_replace(text, "r0 = texture(bs_ps_t2_s2, r0.xyxx.xy);", "r0 = cryo_t2;");
    return text;
}

/* Half size particles (r10_halfpart.h). The early text with the scene depth of one texel in the middle of the 2 x 2 pixels, not of a mixture of four
 * packed depths; hidden: the shader does what the depth test did. low: the texture is the small scene depth, of the target's size; (depth, 0) in it gives the same
 * numbers as the two packed bytes. */
static char *frag_half_text(char *text, int hidden, int low)
{
    static const char *const fetch[4] = {
        "r0 = texelFetch(bs_ps_t0_s0, ivec2(r0.xy * vec2(textureSize(bs_ps_t0_s0, 0)) - 0.5), 0);",
        "r0 = texelFetch(bs_ps_t0_s0, ivec2(r0.xy * vec2(textureSize(bs_ps_t0_s0, 0)) - 0.5), 0);\n    if (shader_in[1].w > r0.y * 256.0 + r0.x) discard;",
        "r0 = texelFetch(bs_ps_t0_s0, ivec2(gl_FragCoord.xy), 0);",
        "r0 = texelFetch(bs_ps_t0_s0, ivec2(gl_FragCoord.xy), 0);\n    if (shader_in[1].w > r0.y * 256.0 + r0.x) discard;" };
    return frag_replace(text, "r0 = textureLod(bs_ps_t0_s0, r0.xyxx.xy, 0.0);", fetch[2 * low + hidden]);
}
static const char frag_half_near[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(binding = 0) uniform highp sampler2D image;\n"
    "layout(binding = 1) uniform highp sampler2D scene;\n"
    "layout(location = 0) out vec4 color;\n"
    "float depth_at(ivec2 p) { vec2 t = texelFetch(scene, p, 0).xy; return t.y * 256.0 + t.x; }\n"
    "void main() {\n"
    "    ivec2 small = textureSize(image, 0), full = textureSize(scene, 0), last = small - 1;\n"
    "    vec2 scale = mix(vec2(full) / vec2(small), vec2(2.0), equal(full, 2 * small)), h = gl_FragCoord.xy / scale - 0.5, f = fract(h);\n"
    "    ivec2 b = ivec2(floor(h));\n"
    "    float z = depth_at(ivec2(gl_FragCoord.xy)), total = 0.0;\n"
    "    vec4 weight = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y), sum = vec4(0.0);\n"
    "    for (int i = 0; i < 4; ++i) {\n"
    "        ivec2 q = clamp(b + ivec2(i & 1, i >> 1), ivec2(0), last);\n"
    "        float v = weight[i] / (abs(depth_at(ivec2((vec2(q) + 0.5) * scale - 0.5)) - z) + 0.01 * z + 0.01);\n"
    "        sum += texelFetch(image, q, 0) * v;\n"
    "        total += v;\n"
    "    }\n"
    "    color = sum / total;\n"
    "}\n";

/* Quarter size. First the scene depth of each 4 x 4 block goes into a small picture (same coding as the scene depth): where the block is flat, a pixel from its
 * middle; where it holds an edge, the nearest and the farthest pixel in turn like a chessboard. So next to an edge there is haze for both sides of it.
 * highp int, here and in the other texts: whole numbers are mediump otherwise, also when they become floats, and 300 * 1200 does not fit into 16 bits. The Adreno then
 * took the last column of the picture for everything right of pixel 220: a hard edge over the whole width at the height where something near begins at the right end. */
#define QUARTER_DEPTH(type, part) \
    "#version 320 es\n" \
    "precision highp float;\n" \
    "precision highp int;\n" \
    "layout(binding = 0) uniform highp sampler2D scene;\n" \
    "layout(location = 0) out " type " texel;\n" \
    "vec3 at(ivec2 p) { vec2 t = texelFetch(scene, p, 0).xy; return vec3(t, t.y * 256.0 + t.x); }\n" \
    "void main() {\n" \
    "    ivec2 full = textureSize(scene, 0), q = ivec2(gl_FragCoord.xy);\n" \
    "    ivec2 b = ivec2((vec2(q) + 0.001) * vec2(full) / vec2((full + 3) / 4));\n" \
    "    vec3 near = vec3(0.0, 0.0, 1e9), far = vec3(0.0, 0.0, -1.0);\n" \
    "    for (int i = 0; i < 16; ++i) {\n" \
    "        vec3 t = at(min(b + ivec2(i & 3, i >> 2), full - 1));\n" \
    "        if (t.z < near.z) near = t;\n" \
    "        if (t.z > far.z) far = t;\n" \
    "    }\n" \
    "    texel = (far.z - near.z < 0.1 * near.z ? at(min(b + 1, full - 1)) : ((q.x + q.y) & 1) == 0 ? near : far)" part ";\n" \
    "}\n"
static const char frag_quarter_depth[] = QUARTER_DEPTH("vec2", ".xy");
static const char frag_quarter_depth_float[] = QUARTER_DEPTH("float", ".z");
/* Half size: the depth of the pixel that the haze shader takes for this texel without a small depth. */
static const char frag_half_depth_float[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(binding = 0) uniform highp sampler2D scene;\n"
    "layout(location = 0) out float texel;\n"
    "void main() {\n"
    "    ivec2 full = textureSize(scene, 0), small = (full + 1) / 2;\n"
    "    vec2 t = texelFetch(scene, ivec2(gl_FragCoord.xy * mix(vec2(full) / vec2(small), vec2(2.0), equal(full, 2 * small)) - 0.5), 0).xy;\n"
    "    texel = t.y * 256.0 + t.x;\n"
    "}\n";
/* Over the picture, for both sizes, with the small depth as one number: 3 reads for a pixel, 7 at an edge. size: target / picture, 1 / target. */
static const char frag_haze_over[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(binding = 0) uniform highp sampler2D image;\n"
    "layout(binding = 1) uniform highp sampler2D scene;\n"
    "layout(binding = 2) uniform highp sampler2D low;\n"
    "layout(location = 0) uniform vec4 size;\n"
    "layout(location = 0) out vec4 color;\n"
    "vec4 texel(vec2 at) { return textureLod(image, (at + 0.5) * size.zw, 0.0); }\n"
    "void main() {\n"
    "    vec2 at = gl_FragCoord.xy * size.xy, b = floor(at - 0.5), f = at - 0.5 - b, t = texelFetch(scene, ivec2(gl_FragCoord.xy), 0).xy;\n"
    "    float z = t.y * 256.0 + t.x;\n"
    "    vec4 d = max(abs(textureGather(low, (b + 1.0) * size.zw) - z) - 0.02 * z, 0.0);\n"
    "    if (d.x + d.y + d.z + d.w == 0.0) color = textureLod(image, at * size.zw, 0.0);\n"
    "    else {\n"
    "        vec4 e = d + 0.01 * z + 0.01;\n"
    "        vec4 w = vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y)) / (e * e);\n"
    "        color = (texel(b + vec2(0.0, 1.0)) * w.x + texel(b + 1.0) * w.y + texel(b + vec2(1.0, 0.0)) * w.z + texel(b) * w.w) / (w.x + w.y + w.z + w.w);\n"
    "    }\n"
    "}\n";
/* Then over the picture: bilinear where the four depths are like the one of the pixel, otherwise the four by weight of their difference, without a step between both. */
static const char frag_quarter_near[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "layout(binding = 0) uniform highp sampler2D image;\n"
    "layout(binding = 1) uniform highp sampler2D scene;\n"
    "layout(binding = 2) uniform highp sampler2D low;\n"
    "layout(location = 0) out vec4 color;\n"
    "void main() {\n"
    "    vec2 size = vec2(textureSize(image, 0)), at = gl_FragCoord.xy * size / vec2(textureSize(scene, 0)), h = at - 0.5, f = fract(h), t = texelFetch(scene, ivec2(gl_FragCoord.xy), 0).xy;\n"
    "    ivec2 b = ivec2(floor(h)), last = ivec2(size) - 1;\n"
    "    float z = t.y * 256.0 + t.x, same = 0.02 * z;\n"
    "    vec2 g = (vec2(b) + 1.0) / size;\n"
    "    vec4 d = max(abs(textureGather(low, g, 1) * 256.0 + textureGather(low, g, 0) - z) - same, 0.0);\n"
    "    if (d.x + d.y + d.z + d.w == 0.0) color = texture(image, at / size);\n"
    "    else {\n"
    "        vec4 w = vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y)) / (d + 0.01 * z + 0.01);\n"
    "        color = (texelFetch(image, clamp(b + ivec2(0, 1), ivec2(0), last), 0) * w.x + texelFetch(image, clamp(b + ivec2(1, 1), ivec2(0), last), 0) * w.y +\n"
    "                 texelFetch(image, clamp(b + ivec2(1, 0), ivec2(0), last), 0) * w.z + texelFetch(image, clamp(b, ivec2(0), last), 0) * w.w) / (w.x + w.y + w.z + w.w);\n"
    "    }\n"
    "}\n";

/* A colour below half a step of 8 bits changes nothing: dropped before the blend. text freed and NULL when it has another form. */
static char *frag_zero_text(char *text, int kind)
{
    const char *test = kind == ZERO_ADD ? "    if (all(lessThan(o0, vec4(0.00195)))) discard;\n" : "    if (o0.w < 0.00195) discard;\n";
    char *end = text && strstr(text, "out vec4 o0;\n") ? strrchr(text, '}') : NULL;
    char *out = end ? (char *)malloc(strlen(text) + strlen(test) + 1) : NULL;
    if (out) {
        size_t head = (size_t)(end - text), n = strlen(test);
        memcpy(out, text, head);
        memcpy(out + head, test, n);
        memcpy(out + head + n, end, strlen(end) + 1);
    }
    free(text);
    return out;
}

static const uint64_t frag_two_passes[] = {
#include "r10_fragloops.inc"
};

static const uint64_t frag_dark[] = {
#include "r10_fragdark.inc"
};

static int frag_listed(const uint64_t *list, size_t n, uint64_t hash)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (list[mid] < hash) lo = mid + 1; else hi = mid;
    }
    return lo < n && list[lo] == hash;
}
static int frag_has_two_passes(uint64_t hash) { return frag_listed(frag_two_passes, sizeof frag_two_passes / sizeof *frag_two_passes, hash); }

/* The projected image of the light is read first; where it is black for the whole 2 x 2 group (a difference of the flag in the group: go on, the
 * others need this pixel for their level of detail) the outputs are 0. The text stays as it is if it has another form. */
static char *frag_dark_text(char *text)
{
    char *body = strstr(text, "void ps_main()\n{\n"), *first = body ? strstr(body, " = texture(") : NULL, *div = first ? strstr(body, "].xy / shader_in[") : NULL;
    char *l2 = div ? strchr(div, '\n') : NULL, *l3 = l2 ? strchr(l2 + 1, '\n') : NULL;
    if (!l3 || strncmp(div + 18, "].ww;\n    r", 11) || strncmp(l3 + 7, " = texture(bs_ps_t", 18) || l3 < first - 7) return text;
    while (first > text && first[-1] != '\n') --first;
    char *name = l3 + 18, *comma = strchr(name, ','), *end = comma ? strchr(comma, ';') : NULL;
    if (!end || comma - name > 24) return text;
    static const char a[] = "    precise vec2 cryo_at = shader_in[", b[] = "].xy / shader_in[", c[] = "].ww;\n    vec4 cryo_dark = texture(",
        d[] = ", cryo_at);\n    {\n        float cryo_lit = cryo_dark.xyz == vec3(0.0) ? 0.0 : 1.0;\n"
              "        if (cryo_lit + abs(dFdx(cryo_lit)) + abs(dFdy(cryo_lit)) == 0.0) { o0 = vec4(0.0); return; }\n    }\n", image[] = "cryo_dark";
    char *out = (char *)malloc(strlen(text) + sizeof a + sizeof b + sizeof c + sizeof d + sizeof image + 32), *o = out;
    if (!out) return text;
#define PUT(from, n) (memcpy(o, from, n), o += (n))
    PUT(text, (size_t)(first - text));
    PUT(a, sizeof a - 1); PUT(div + 17, 1); PUT(b, sizeof b - 1); PUT(div + 17, 1); PUT(c, sizeof c - 1); PUT(name, (size_t)(comma - name)); PUT(d, sizeof d - 1);
    PUT(first, (size_t)(l3 + 10 - first)); PUT(image, sizeof image - 1); PUT(end, strlen(end) + 1);
#undef PUT
    free(text);
    return out;
}

/* for (;;) { A; if (x) break; B; continue; } that makes two passes -> { A B } { A B } { A } */
static char *frag_loops_text(char *text)
{
    static const char open[] = "\n    for (;;)\n    {\n", stop[] = "        if (floatBitsToUint(", leave[] = "            break;\n        }\n", tail[] = "        continue;\n    }\n";
    static const char limit[] = " >= uintBitsToFloat(1073741824u)) ? 4294967295u : 0u);\n", next[] = "    }\n    {\n";
    const char *loop = strstr(text, open), *a = loop ? loop + sizeof open - 1 : NULL, *a_end = a ? strstr(a, stop) : NULL, *test = a ? strstr(a, limit) : NULL;
    const char *b = a_end ? strstr(a_end, leave) : NULL, *b_end = b ? strstr(b, tail) : NULL;
    if (!b_end || !test || test > a_end || strstr(a, "for (;;)")) return text;
    b += sizeof leave - 1;
    size_t head = (size_t)(loop - text), an = (size_t)(a_end - a), bn = (size_t)(b_end - b), rest = strlen(b_end + sizeof tail - 1);
    char *out = (char *)malloc(head + 3 * an + 2 * bn + rest + 64), *o = out;
    if (!out) return text;
#define PUT(from, n) (memcpy(o, (from), (n)), o += (n))
    PUT(text, head); PUT("\n    {\n", 7);
    PUT(a, an); PUT(b, bn); PUT(next, sizeof next - 1);
    PUT(a, an); PUT(b, bn); PUT(next, sizeof next - 1);
    PUT(a, an); PUT("    }\n", 6);
    PUT(b_end + sizeof tail - 1, rest + 1);
#undef PUT
    free(text);
    return out;
}

/* the pieces p[0] name p[1] name ... p[n - 1] at `at`: the end, or NULL */
static const char *frag_match(const char *at, const char *const *p, int n, const char *name, size_t size)
{
    for (int i = 0; i < n; ++i) {
        size_t k = strlen(p[i]);
        if (strncmp(at, p[i], k)) return NULL;
        at += k;
        if (i + 1 < n) {
            if (strncmp(at, name, size)) return NULL;
            at += size;
        }
    }
    return at;
}

/* saturate: float X = isnan(0.0) ? A : (isnan(A) ? 0.0 : max(A, 0.0)); ... isnan(1.0) ? X : (isnan(X) ? 1.0 : min(X, 1.0)) -> clamp(A, 0.0, 1.0). Never longer, so in place.
 * The same for every number; for NaN the old text gives 0, clamp leaves it open. */
static int frag_clamp_text(char *text)
{
    static const char *const low[] = { "isnan(0.0) ? ", " : (isnan(", ") ? 0.0 : max(", ", 0.0));" }, *const high[] = { "isnan(1.0) ? ", " : (isnan(", ") ? 1.0 : min(", ", 1.0))" };
    int count = 0;
    for (char *lo = text; (lo = strstr(lo, low[0])) != NULL; ++lo) {
        const char *a = lo + strlen(low[0]), *a_end = strchr(a, ' '), *x = lo - 3;
        const char *lo_end = a_end ? frag_match(lo, low, 4, a, (size_t)(a_end - a)) : NULL;
        if (!lo_end || lo - text < 16 || strncmp(x, " = ", 3)) continue;
        const char *x_end = x;
        while (x > text && x[-1] != ' ') --x;
        if (x - text < 6 || strncmp(x - 6, "float ", 6)) continue;
        size_t xn = (size_t)(x_end - x), an = (size_t)(a_end - a);
        char *hi = lo;
        const char *hi_end = NULL;
        while ((hi = strstr(hi, high[0])) != NULL && !(hi_end = frag_match(hi, high, 4, x, xn))) ++hi;
        if (!hi) continue;
        /* the later place first: clamp(X, 0.0, 1.0) */
        size_t rest = strlen(hi_end) + 1;
        char *o = hi;
        memcpy(o, "clamp(", 6); o += 6;
        memcpy(o, x, xn); o += xn;
        memcpy(o, ", 0.0, 1.0)", 11); o += 11;
        memmove(o, hi_end, rest);
        memmove(lo, a, an);
        lo[an] = ';';
        memmove(lo + an + 1, lo_end, strlen(lo_end) + 1);
        ++count;
    }
    return count;
}

/* without `precise` the compiler may join a product and a sum into one instruction: other rounding in the last bits */
static void frag_contract_text(char *text)
{
    static const char word[] = "    precise ";
    char *o = text;
    for (const char *p = text; ; ++p) {
        if (*p == ' ' && !strncmp(p, word, sizeof word - 1)) { memcpy(o, "    ", 4); o += 4; p += sizeof word - 2; continue; }
        *o++ = *p;
        if (!*p) return;
    }
}

/* bits 4, 8 and 16 */
/* The blur of the glow and of the bloom (13 texels in a row or column, one apart) with 7 reads: a read between two texels gives both of them, weighted by
 * the filter. Each place keeps its own limit (0.01 to 0.99 of the picture), as in the game's text. */
#define FRAG_BLUR_ROWS UINT64_C(0x2bfe3b04b2d54d95)
#define FRAG_BLUR_COLUMNS UINT64_C(0xebf8a4cccdd70436)
static char *frag_blur_text(char *text, uint64_t hash)
{
    static const char body[] =
        "vec4 cryo_two(vec2 a, vec2 b, float wa, float wb) { return texture(bs_ps_t0_s0, mix(a, b, wb / (wa + wb))) * (wa + wb); }\n"
        "vec2 cryo_hi(vec2 p) { return vec2(%s); }\n"
        "vec2 cryo_lo(vec2 p) { return vec2(%s); }\n"
        "void main()\n{\n"
        "    o0 = texture(bs_ps_t0_s0, v5) * (5.0 / 35.0)\n"
        "        + cryo_two(cryo_hi(v2.xy), cryo_hi(v2.zw), 4.5 / 35.0, 4.0 / 35.0) + cryo_two(cryo_lo(v6.xy), cryo_lo(v6.zw), 4.5 / 35.0, 4.0 / 35.0)\n"
        "        + cryo_two(cryo_hi(v3.xy), cryo_hi(v3.zw), 3.5 / 35.0, 3.0 / 35.0) + cryo_two(cryo_lo(v7.xy), cryo_lo(v7.zw), 3.5 / 35.0, 3.0 / 35.0)\n"
        "        + cryo_two(cryo_hi(v4.xy), cryo_hi(v4.zw), 2.5 / 35.0, 1.5 / 35.0) + cryo_two(cryo_lo(v8.xy), cryo_lo(v8.zw), 2.5 / 35.0, 1.5 / 35.0);\n"
        "}\n";
    const int rows = hash == FRAG_BLUR_ROWS;
    char *at = text ? strstr(text, "vec4 shader_in[") : NULL;
    if (!at || (!rows && hash != FRAG_BLUR_COLUMNS)) { free(text); return NULL; }
    *at = 0;
    char *out = (char *)malloc(strlen(text) + sizeof body + 80);
    if (out) {
        const char *hi = rows ? "min(p.x, 0.99), p.y" : "p.x, min(p.y, 0.99)", *lo = rows ? "max(p.x, 0.01), p.y" : "p.x, max(p.y, 0.01)";
        const char *first = strstr(body, "%s"), *second = strstr(first + 2, "%s");
        char *o = out;
        size_t n = strlen(text);
        memcpy(o, text, n); o += n;
        memcpy(o, body, (size_t)(first - body)); o += first - body;
        memcpy(o, hi, strlen(hi)); o += strlen(hi);
        memcpy(o, first + 2, (size_t)(second - first - 2)); o += second - first - 2;
        memcpy(o, lo, strlen(lo)); o += strlen(lo);
        memcpy(o, second + 2, strlen(second + 2) + 1);
    }
    free(text);
    return out;
}

/* Depth of field: rows, then columns, 13 reads each at -6 .. 6 texels times a factor k from the scene depth: 0 where the picture is sharp, 1 where it is
 * blurred in full. k = 0: all 13 reads are the same texel, one read. k = 1: whole texels, so 7 reads as in frag_blur_text when the sampler filters (`linear`).
 * In between, and at k = 1 without a filter: the game's 13 reads.
 * The kernel is a constant buffer in the game; frag_wants_focus() compares it with these numbers before the shader is used. */
#define FRAG_FOCUS_ROWS UINT64_C(0x3ff0183826a9285d)
#define FRAG_FOCUS_COLUMNS UINT64_C(0xb30d571786a9bb25)
#define FRAG_FOCUS_KERNEL 39            /* first register of the 13 (offset, weight) */
static const float frag_focus_weight[7] = { 0.199471f, 0.176033f, 0.120985f, 0.064759f, 0.026995f, 0.008764f, 0.002216f };    /* of the texel 0 to 6 away */
static char *frag_focus_text(char *text, uint64_t hash, int linear)
{
    static const char body[] =
        "const float w0 = 0.199471, w1 = 0.176033, w2 = 0.120985, w3 = 0.064759, w4 = 0.026995, w5 = 0.008764, w6 = 0.002216;\n"
        "vec4 cryo_at(float d) { return textureLod(bs_ps_t1_s1, v2.xy + d * CRYO_STEP, 0.0); }\n"
        "vec4 cryo_two(float a, float wa, float wb) { float d = a + wb / (wa + wb); return (cryo_at(d) + cryo_at(-d)) * (wa + wb); }\n"
        "void main()\n{\n"
        "    vec4 z = textureLod(bs_ps_t0_s0, v2.xy, 0.0);\n"
        "    float n = cb0.m[5].y - (z.y * 256.0 + z.x) * cb0.m[8].w * 0.00390625;\n"
        "    float k = n > 0.0 ? clamp(n / cb0.m[5].y, 0.0, 1.0) : min(max(-n - cb0.m[5].z, 0.0) * 0.0009765625, 1.0);\n"
        "    if (k <= 0.0) { o0 = cryo_at(0.0) * (w0 + 2.0 * (w1 + w2 + w3 + w4 + w5 + w6)); return; }\n"
        "    if (CRYO_LINEAR && k >= 1.0) { o0 = cryo_at(0.0) * w0 + cryo_two(1.0, w1, w2) + cryo_two(3.0, w3, w4) + cryo_two(5.0, w5, w6); return; }\n"
        "    o0 = cryo_at(0.0) * w0 + (cryo_at(k) + cryo_at(-k)) * w1 + (cryo_at(2.0 * k) + cryo_at(-2.0 * k)) * w2 + (cryo_at(3.0 * k) + cryo_at(-3.0 * k)) * w3\n"
        "        + (cryo_at(4.0 * k) + cryo_at(-4.0 * k)) * w4 + (cryo_at(5.0 * k) + cryo_at(-5.0 * k)) * w5 + (cryo_at(6.0 * k) + cryo_at(-6.0 * k)) * w6;\n"
        "}\n";
    const char *step = hash == FRAG_FOCUS_ROWS ? linear ? "#define CRYO_LINEAR true\n#define CRYO_STEP vec2(v2.z, 0.0)\n" : "#define CRYO_LINEAR false\n#define CRYO_STEP vec2(v2.z, 0.0)\n"
                                               : linear ? "#define CRYO_LINEAR true\n#define CRYO_STEP vec2(0.0, v2.w)\n" : "#define CRYO_LINEAR false\n#define CRYO_STEP vec2(0.0, v2.w)\n";
    char *at = text ? strstr(text, "vec4 shader_in[") : NULL;
    if (!at || (hash != FRAG_FOCUS_ROWS && hash != FRAG_FOCUS_COLUMNS)) { free(text); return NULL; }
    *at = 0;
    size_t n = strlen(text), s = strlen(step);
    char *out = (char *)malloc(n + s + sizeof body);
    if (out) { memcpy(out, text, n); memcpy(out + n, step, s); memcpy(out + n + s, body, sizeof body); }
    free(text);
    return out;
}

/* The light accumulators have half the width and height (r10_lighthalf.h): in the place of the game's one read, the four small texels around the pixel, bilinear when
 * their depths are like the pixel's, otherwise by weight of the difference (as frag_haze_over). Scene depth: y * 256 + x. */
static char *frag_light_text(char *text)
{
    static const char read[] = "texture(bs_ps_t0_s0, shader_in[1].xyxx.xy)", call[] = "cryo_light(shader_in[1].xy)", body[] =
        "layout(binding = 40) uniform highp sampler2D cryo_image;\n"
        "layout(binding = 41) uniform highp sampler2D cryo_scene;\n"
        "layout(binding = 42) uniform highp sampler2D cryo_low;\n"
        "vec4 cryo_light(vec2 uv) {\n"
        "    vec2 size = vec2(textureSize(cryo_image, 0)), at = uv * size, b = floor(at - 0.5), f = at - 0.5 - b, g = (b + 1.0) / size;\n"
        "    vec2 t = texelFetch(cryo_scene, ivec2(uv * vec2(textureSize(cryo_scene, 0))), 0).xy;\n"
        "    float z = t.y * 256.0 + t.x;\n"
        "    vec4 d = max(abs(textureGather(cryo_low, g, 1) * 256.0 + textureGather(cryo_low, g, 0) - z) - 0.02 * z, 0.0);\n"
        "    if (d.x + d.y + d.z + d.w == 0.0) return textureLod(cryo_image, uv, 0.0);\n"
        "    vec4 e = d + 0.01 * z + 0.01, w = vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y)) / (e * e);\n"
        "    b = (b + 0.5) / size; size = 1.0 / size;\n"
        "    return (textureLod(cryo_image, b + vec2(0.0, size.y), 0.0) * w.x + textureLod(cryo_image, b + size, 0.0) * w.y + textureLod(cryo_image, b + vec2(size.x, 0.0), 0.0) * w.z\n"
        "        + textureLod(cryo_image, b, 0.0) * w.w) / (w.x + w.y + w.z + w.w);\n"
        "}\n";
    char *at = text ? strstr(text, "vec4 shader_in[") : NULL, *use = at ? strstr(at, read) : NULL;
    if (!use || strstr(use + 1, read)) { free(text); return NULL; }
    const size_t head = (size_t)(at - text), middle = (size_t)(use - at), tail = strlen(use + sizeof read - 1) + 1;
    char *out = (char *)malloc(head + sizeof body - 1 + middle + sizeof call - 1 + tail), *o = out;
    if (out) {
        memcpy(o, text, head); o += head;
        memcpy(o, body, sizeof body - 1); o += sizeof body - 1;
        memcpy(o, at, middle); o += middle;
        memcpy(o, call, sizeof call - 1); o += sizeof call - 1;
        memcpy(o, use + sizeof read - 1, tail);
    }
    free(text);
    return out;
}

static char *frag_text(char *text, uint64_t hash, int bits)
{
    if (!text) return NULL;
    if ((bits & FRAG_DARK) && frag_listed(frag_dark, sizeof frag_dark / sizeof *frag_dark, hash)) text = frag_dark_text(text);
    if (!text) return NULL;
    if ((bits & FRAG_LOOPS) && frag_has_two_passes(hash)) text = frag_loops_text(text);
    if (bits & FRAG_CLAMP) frag_clamp_text(text);
    if (bits & FRAG_CONTRACT) frag_contract_text(text);
    return text;
}
#endif
