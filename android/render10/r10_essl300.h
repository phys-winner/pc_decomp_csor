/* The offline translator emits ES 3.20. Lower only its declaration grammar and
 * the arithmetic features it uses, after all game-specific source rewrites.
 * The 3.00 linker matches varyings by name and has no binding qualifiers.
 * Keep the original variable names in the body via short preprocessor aliases. */
#ifndef R10_ESSL300_H
#define R10_ESSL300_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static char *r10_lower_essl(const char *text, int vertex, int minor)
{
    const char *line = strchr(text, '\n');
    if (!line || strncmp(text, "#version ", 9)) return NULL;
    size_t n = strlen(text);
    if (n > (SIZE_MAX - 256) / 4) return NULL;
    char *out = malloc(4 * n + 256);
    if (!out) return NULL;
    char *o = out + sprintf(out, "#version %s es\n#define fma(a,b,c) (((a)*(b))+(c))\n",
                            minor ? "310" : "300");
    for (++line; *line;) {
        const char *end = strchr(line, '\n');
        if (!end) end = line + strlen(line);
        const char *p = line;
        if (!minor && !strncmp(p, "layout(", 7)) {
            unsigned number;
            const char *close = strchr(p, ')');
            if (!close || close >= end) { free(out); return NULL; }
            const char *decl = close + 1;
            while (*decl == ' ') ++decl;
            if (sscanf(p, "layout( binding = %u", &number) == 1) {
                if (memchr(p, ',', close - p)) {
                    memcpy(o, "layout(std140) ", 15);
                    o += 15;
                } else if (number) {
                    const char *semi = strchr(decl, ';');
                    if (!semi || semi > end || number > 15) { free(out); return NULL; }
                    const char *name = semi;
                    while (name > decl && name[-1] != ' ') --name;
                    o += sprintf(o, "#define %.*s cryo_unit%u\n", (int)(semi - name), name, number);
                }
                p = decl;
            } else if (sscanf(p, "layout( location = %u", &number) == 1) {
                if (!strncmp(decl, vertex ? "out " : "in ", vertex ? 4 : 3)) {
                    const char *semi = strchr(decl, ';');
                    if (!semi || semi > end) { free(out); return NULL; }
                    const char *name = semi;
                    while (name > decl && name[-1] != ' ') --name;
                    o += sprintf(o, "#define %.*s cryo_link%u\n", (int)(semi - name), name, number);
                    p = decl;
                } else if (!strncmp(decl, "uniform ", 8)) p = decl;
            }
        }
        while (p < end) {
            /* Integer mix is ES 3.10. DXVK uses it to form uint comparison masks. */
            if (!strncmp(p, "mix(uvec", 8) &&
                p[8] >= '2' && p[8] <= '4' && !strncmp(p + 9, "(0u), uvec", 10) &&
                p[19] == p[8] && !strncmp(p + 20, "(4294967295u), ", 15)) {
                o += sprintf(o, "-uvec%c(", p[8]);
                p += 35;
            }
            else if (!minor && !strncmp(p, "layout(binding=0)", 17)) p += 17;
            else if (!strncmp(p, "precise gl_Position;", 20)) p += 20;
            else if (!strncmp(p, "precise ", 8)) p += 8;
            else *o++ = *p++;
        }
        *o++ = '\n';
        line = *end ? end + 1 : end;
    }
    *o = 0;
    return out;
}
#endif
