/* Cryostasis builds a throwaway fx_4_0 effect ("signature.fx") for every vertex format and
 * CreateInputLayout's the pass's vertex shader. D3DX10_39 parses only a D3DCompiler_39 FX10
 * container, so a library shader token is the wrong type and the game quits with
 * "Could not create the Input layout". The effect is never drawn: its shader returns a
 * constant. Only the ISGN changes with the format. These chunks are the constant parts of
 * an effect compiled by d3dcompiler_39.dll (HLSL Shader Compiler 9.24.949.2307); the ISGN
 * is filled in here and both DXBC checksums are the compiler's own hash. No HLSL compiler
 * runs on the device. */
#include "r10.h"
#include <stdio.h>
#include <stdlib.h>

static const uint8_t SIGFX_RDEF[] = {
    0x52,0x44,0x45,0x46,0x50,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x1c,0x00,0x00,0x00,0x00,0x04,0xfe,0xff,0x04,0x09,0x00,0x00,
    0x1c,0x00,0x00,0x00,0x4d,0x69,0x63,0x72,0x6f,0x73,0x6f,0x66,0x74,0x20,0x28,0x52,
    0x29,0x20,0x48,0x4c,0x53,0x4c,0x20,0x53,0x68,0x61,0x64,0x65,0x72,0x20,0x43,0x6f,
    0x6d,0x70,0x69,0x6c,0x65,0x72,0x20,0x39,0x2e,0x32,0x34,0x2e,0x39,0x34,0x39,0x2e,
    0x32,0x33,0x30,0x37,0x00,0xab,0xab,0xab,
};
static const uint8_t SIGFX_OSGN[] = {
    0x4f,0x53,0x47,0x4e,0x2c,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x08,0x00,0x00,0x00,
    0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x03,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x0f,0x00,0x00,0x00,0x53,0x56,0x5f,0x50,0x4f,0x53,0x49,0x54,
    0x49,0x4f,0x4e,0x00,
};
static const uint8_t SIGFX_SHDR[] = {
    0x53,0x48,0x44,0x52,0x3c,0x00,0x00,0x00,0x40,0x00,0x01,0x00,0x0f,0x00,0x00,0x00,
    0x67,0x00,0x00,0x04,0xf2,0x20,0x10,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
    0x36,0x00,0x00,0x08,0xf2,0x20,0x10,0x00,0x00,0x00,0x00,0x00,0x02,0x40,0x00,0x00,
    0x00,0x00,0x80,0x3f,0x00,0x00,0x80,0x3f,0x00,0x00,0x80,0x3f,0x00,0x00,0x80,0x3f,
    0x3e,0x00,0x00,0x01,
};
static const uint8_t SIGFX_STAT[] = {
    0x53,0x54,0x41,0x54,0x74,0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};
/* FX10 bytes before the embedded shader. Dwords at +32 and +100 track the shader size. */
static const uint8_t SIGFX_HDR[] = {
    0x01,0x10,0xff,0xfe,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
    0xd8,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x24,0x47,0x6c,0x6f,0x62,0x61,0x6c,0x73,0x00,0x44,0x65,0x66,0x61,0x75,0x6c,0x74,
    0x00,0x50,0x30,0x00,0xb4,0x01,0x00,0x00,
};
/* FX10 bytes after the embedded shader. The last dword tracks the shader size. */
static const uint8_t SIGFX_TAIL[] = {
    0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xff,0xff,0xff,0xff,0x00,0x00,0x00,0x00,
    0x0d,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x15,0x00,0x00,0x00,
    0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x07,0x00,0x00,0x00,0xd0,0x01,0x00,0x00,
};

/* DXBC checksum: MD5 over the container past the 20-byte magic+digest, with the compiler's
 * padding (vkd3d_compute_dxbc_checksum). The digest words are the MD5 state, not MD5_Final. */
static const uint32_t MD5_S[64] = {
    7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
    5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
    4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
    6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
};
static const uint32_t MD5_K[64] = {
    0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
    0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
    0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
    0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
    0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
    0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
    0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
    0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391
};
typedef struct md5 { uint32_t a, b, c, d, nbuf; uint8_t buf[64]; } md5;
static uint32_t rotl(uint32_t x, uint32_t n) { return (x << n) | (x >> (32u - n)); }
static void md5_block(md5 *m, const uint8_t blk[64])
{
    uint32_t w[16], a = m->a, b = m->b, c = m->c, d = m->d;
    for (int i = 0; i < 16; ++i) memcpy(&w[i], blk + 4 * i, 4);
    for (int i = 0; i < 64; ++i) {
        uint32_t f, g;
        if (i < 16) { f = (b & c) | (~b & d); g = (uint32_t)i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5u * (uint32_t)i + 1u) % 16u; }
        else if (i < 48) { f = b ^ c ^ d; g = (3u * (uint32_t)i + 5u) % 16u; }
        else { f = c ^ (b | ~d); g = (7u * (uint32_t)i) % 16u; }
        f += a + MD5_K[i] + w[g];
        a = d; d = c; c = b; b += rotl(f, MD5_S[i]);
    }
    m->a += a; m->b += b; m->c += c; m->d += d;
}
static void md5_update(md5 *m, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    while (len) {
        uint32_t room = 64u - m->nbuf, n = len < room ? len : room;
        memcpy(m->buf + m->nbuf, p, n);
        m->nbuf += n; p += n; len -= n;
        if (m->nbuf == 64u) { md5_block(m, m->buf); m->nbuf = 0; }
    }
}
static void dxbc_checksum(const uint8_t *blob, uint32_t size, uint8_t out[16])
{
    const uint8_t *data = blob + 20;
    uint32_t length = size - 20, num_bits = length * 8u, num_bits2 = (num_bits >> 2) | 1u, leftover = length % 64u;
    md5 m;
    uint8_t block[64];
    memset(&m, 0, sizeof m);
    m.a = 0x67452301u; m.b = 0xefcdab89u; m.c = 0x98badcfeu; m.d = 0x10325476u;
    md5_update(&m, data, length - leftover);
    data += length - leftover;
    if (leftover >= 56u) {
        md5_update(&m, data, leftover);
        memset(block, 0, 64); block[0] = 0x80;
        md5_update(&m, block, 64u - leftover);
        memset(block, 0, 64);
        memcpy(block, &num_bits, 4);
        memcpy(block + 60, &num_bits2, 4);
        md5_update(&m, block, 64);
    } else {
        md5_update(&m, &num_bits, 4);
        if (leftover) md5_update(&m, data, leftover);
        memset(block, 0, 64);
        block[0] = 0x80;
        memcpy(block + (64u - leftover - 4u) - 4u, &num_bits2, 4);
        md5_update(&m, block, 64u - leftover - 4u);
    }
    memcpy(out + 0, &m.a, 4); memcpy(out + 4, &m.b, 4);
    memcpy(out + 8, &m.c, 4); memcpy(out + 12, &m.d, 4);
}

typedef struct sig_in { char name[16]; uint32_t index; uint8_t mask; } sig_in;
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

static uint8_t *build_effect(const sig_in *els, int count, uint32_t *size)
{
    if (count < 1 || count > 16) return NULL;
    char names[16][16];
    int name_of[16], nnames = 0;
    for (int i = 0; i < count; ++i) {
        int found = -1;
        for (int j = 0; j < nnames; ++j) if (!strcmp(names[j], els[i].name)) { found = j; break; }
        if (found < 0) {
            memcpy(names[nnames], els[i].name, 16);
            found = nnames++;
        }
        name_of[i] = found;
    }
    uint32_t str_bytes = 0;
    for (int j = 0; j < nnames; ++j) str_bytes += (uint32_t)strlen(names[j]) + 1u;
    uint32_t raw = 8u + (uint32_t)count * 24u + str_bytes;
    uint32_t payload = (raw + 3u) & ~3u;
    uint32_t isgn_len = 8u + payload;
    uint32_t inner_size = 52u + (uint32_t)sizeof SIGFX_RDEF + isgn_len + (uint32_t)sizeof SIGFX_OSGN
        + (uint32_t)sizeof SIGFX_SHDR + (uint32_t)sizeof SIGFX_STAT;
    uint32_t total = 220u + inner_size;
    uint8_t *isgn = (uint8_t *)calloc(1, isgn_len);
    uint8_t *out = (uint8_t *)calloc(1, total);
    if (!isgn || !out) { free(isgn); free(out); return NULL; }
    memcpy(isgn, "ISGN", 4);
    wr32(isgn + 4, payload);
    wr32(isgn + 8, (uint32_t)count);
    wr32(isgn + 12, 8u);
    uint32_t cursor = 8u + (uint32_t)count * 24u;
    uint32_t stroff[16];
    for (int j = 0; j < nnames; ++j) {
        stroff[j] = cursor;
        size_t n = strlen(names[j]) + 1u;
        memcpy(isgn + 8 + cursor, names[j], n);
        cursor += (uint32_t)n;
    }
    while (cursor < payload) isgn[8 + cursor++] = 0xab;   /* D3DCompiler_39's alignment fill */
    for (int i = 0; i < count; ++i) {
        uint8_t *e = isgn + 16 + (uint32_t)i * 24u;
        wr32(e + 0, stroff[name_of[i]]);
        wr32(e + 4, els[i].index);
        wr32(e + 8, 0);
        wr32(e + 12, 3u);                  /* D3D_REGISTER_COMPONENT_FLOAT32 */
        wr32(e + 16, (uint32_t)i);         /* register = declaration order, same as fxc */
        e[20] = els[i].mask;
    }
    uint8_t *inner = out + 148;
    const uint8_t *parts[5] = { SIGFX_RDEF, isgn, SIGFX_OSGN, SIGFX_SHDR, SIGFX_STAT };
    uint32_t plens[5] = { (uint32_t)sizeof SIGFX_RDEF, isgn_len, (uint32_t)sizeof SIGFX_OSGN,
                          (uint32_t)sizeof SIGFX_SHDR, (uint32_t)sizeof SIGFX_STAT };
    uint32_t at = 52;
    for (int i = 0; i < 5; ++i) {
        wr32(inner + 32 + 4 * i, at);
        memcpy(inner + at, parts[i], plens[i]);
        at += plens[i];
    }
    free(isgn);
    memcpy(inner, "DXBC", 4);
    wr32(inner + 20, 1u);
    wr32(inner + 24, inner_size);
    wr32(inner + 28, 5u);
    uint8_t sum[16];
    dxbc_checksum(inner, inner_size, sum);
    memcpy(inner + 4, sum, 16);
    memcpy(out + 44, SIGFX_HDR, sizeof SIGFX_HDR);
    wr32(out + 44 + 32, inner_size + 36u);
    wr32(out + 44 + 100, inner_size);
    memcpy(out + 44 + 104 + inner_size, SIGFX_TAIL, sizeof SIGFX_TAIL);
    wr32(out + 44 + 104 + inner_size + 68, inner_size + 28u);
    memcpy(out, "DXBC", 4);
    wr32(out + 20, 1u);
    wr32(out + 24, total);
    wr32(out + 28, 1u);
    wr32(out + 32, 0x24u);
    memcpy(out + 36, "FX10", 4);
    wr32(out + 40, 176u + inner_size);
    dxbc_checksum(out, total, sum);
    memcpy(out + 4, sum, 16);
    *size = total;
    return out;
}

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}
static int is_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* The game's struct body. -1 when this is not that shader, else the element count. */
static int parse_signature(const char *text, sig_in *els, int cap)
{
    const char *s = strstr(text, "struct VS_INPUT");
    if (!s) return -1;
    const char *brace = strchr(s, '{');
    if (!brace) return -1;
    const char *end = strstr(brace, "};");
    if (!end) return -1;
    const char *p = brace + 1;
    int n = 0;
    while (p < end) {
        p = skip_ws(p);
        if (p >= end) break;
        if (strncmp(p, "float", 5) != 0) return -1;
        uint8_t mask = p[5] == '2' ? 3 : p[5] == '3' ? 7 : p[5] == '4' ? 0x0f : 0;
        if (!mask) return -1;
        p = skip_ws(p + 6);
        while (is_alpha(*p) || (*p >= '0' && *p <= '9') || *p == '_') ++p;
        p = skip_ws(p);
        if (*p != ':') return -1;
        p = skip_ws(p + 1);
        const char *ns = p;
        while (is_alpha(*p)) ++p;
        size_t nl = (size_t)(p - ns);
        if (!nl || nl >= sizeof els[0].name) return -1;
        uint32_t index = 0;
        while (*p >= '0' && *p <= '9') { index = index * 10u + (uint32_t)(*p - '0'); ++p; }
        p = skip_ws(p);
        if (*p == ';') ++p;
        if (n >= cap) return -1;
        memcpy(els[n].name, ns, nl);
        els[n].name[nl] = 0;
        els[n].index = index;
        els[n].mask = mask;
        ++n;
    }
    return n;
}

static int effect_is(const sig_in *els, int n, uint32_t expect_len, const uint8_t expect[16])
{
    uint32_t len = 0;
    uint8_t *b = build_effect(els, n, &len);
    int ok = b && len == expect_len && !memcmp(b + 4, expect, 16);
    free(b);
    return ok;
}

static void sigfx_selftest(void)
{
    static int done;
    if (done) return;
    done = 1;
    static const uint8_t sum_pos[16] = {
        0xf9,0xf3,0xed,0xa1,0xac,0x1d,0xb2,0x19,0xed,0x88,0xbb,0xfd,0x98,0x73,0x93,0x13 };
    static const uint8_t sum_sig[16] = {
        0x1d,0x06,0x32,0xbc,0xb5,0x46,0x8c,0xdd,0x0a,0x99,0x19,0x7d,0x46,0xe2,0x6f,0x7f };
    sig_in pos = { "POSITION", 0, 7 };
    sig_in sig[3] = { { "POSITION", 0, 7 }, { "COLOR", 0, 0x0f }, { "TEXCOORD", 0, 3 } };
    const char *sample =
        "struct VS_INPUT\n"
        "{\n"
        "float3 Position : POSITION0;\n"
        "float4 Color : COLOR;\n"
        "float2 TexCoord0 : TEXCOORD0;\n"
        "};\n"
        "float4 VS(VS_INPUT IN):SV_POSITION {return 1;}\n"
        " technique10 Default {pass P0 {SetVertexShader(CompileShader(vs_4_0,VS()));}}";
    sig_in parsed[16];
    int np = parse_signature(sample, parsed, 16);
    int pos_ok = effect_is(&pos, 1, 656, sum_pos);
    int sig_ok = effect_is(sig, 3, 716, sum_sig);
    int parse_ok = np == 3
        && !strcmp(parsed[0].name, "POSITION") && parsed[0].mask == 7
        && !strcmp(parsed[1].name, "COLOR") && parsed[1].mask == 0x0f
        && !strcmp(parsed[2].name, "TEXCOORD") && parsed[2].index == 0 && parsed[2].mask == 3
        ;
    int parsed_ok = parse_ok && effect_is(parsed, np, 716, sum_sig);
    int ok = pos_ok && sig_ok && parse_ok && parsed_ok;
    R10_LOG("signature effect selftest %s (position=%d signature=%d parse=%d parsed_effect=%d)",
        ok ? "PASSED" : "FAILED", pos_ok, sig_ok, parse_ok, parsed_ok);
}

/* The vertex shader of an effect made here (SHDR and STAT are its last two chunks): it exists only for
 * CreateInputLayout and is never drawn, so it is not missing from the shader library. */
int cryo_signature_shader(const uint8_t *dxbc, uint32_t size)
{
    const uint32_t tail = (uint32_t)(sizeof SIGFX_SHDR + sizeof SIGFX_STAT);
    return size > tail && !memcmp(dxbc + size - tail, SIGFX_SHDR, sizeof SIGFX_SHDR);
}

uint8_t *cryo_signature_effect(const char *text, uint32_t *out_size)
{
    sigfx_selftest();
    if (!text || !out_size || !strstr(text, "struct VS_INPUT") || !strstr(text, "SetVertexShader")) return NULL;
    sig_in els[16];
    int n = parse_signature(text, els, 16);
    if (n <= 0) return NULL;
    uint8_t *b = build_effect(els, n, out_size);
    if (!b) return NULL;
    static unsigned logged;
    if (logged < 12) {
        char line[192];
        size_t at = 0;
        line[0] = 0;
        for (int i = 0; i < n && at + 24 < sizeof line; ++i) {
            int w = snprintf(line + at, sizeof line - at, "%s%s%u", i ? " " : "", els[i].name, els[i].index);
            if (w < 0) break;
            at += (size_t)w;
        }
        R10_LOG("signature effect %d inputs %u bytes: %s", n, *out_size, line);
        ++logged;
    }
    return b;
}
