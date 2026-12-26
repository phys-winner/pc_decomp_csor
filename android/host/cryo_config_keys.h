#ifndef CRYO_CONFIG_KEYS_H
#define CRYO_CONFIG_KEYS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline int config_has_key(const char *text, size_t size, const char *key)
{
    size_t key_n = strlen(key);
    for (size_t at = 0; at < size;) {
        size_t end = at;
        while (end < size && text[end] != '\n' && text[end] != '\r') ++end;
        size_t token = at;
        while (token < end && (text[token] == ' ' || text[token] == '\t')) ++token;
        if (token < end && text[token] == '@') ++token;
        if (token + key_n <= end && !memcmp(text + token, key, key_n) &&
            (token + key_n == end || text[token + key_n] == ' ' || text[token + key_n] == '\t' || text[token + key_n] == '='))
            return 1;
        at = end;
        while (at < size && (text[at] == '\n' || text[at] == '\r')) ++at;
    }
    return 0;
}

/* Adds "@key = value" when the key is absent. The buffer always grows by what this line needs. 1 = there or added. */
static inline int append_config_assignment(char **text, size_t *size, const char *key, const char *value, const char *nl)
{
    if (config_has_key(*text, *size, key)) return 1;
    size_t extra = strlen(key) + strlen(value) + 8;
    char *next = (char *)realloc(*text, *size + extra + 1);
    if (!next) return 0;
    *text = next;
    if (*size && (*text)[*size - 1] != '\n' && (*text)[*size - 1] != '\r') *size += (size_t)sprintf(*text + *size, "%s", nl);
    *size += (size_t)sprintf(*text + *size, "@%s = %s%s", key, value, nl);
    return 1;
}

static inline const char *config_line_end(const char *text, size_t size)
{
    for (size_t i = 0; i + 1 < size; ++i) if (text[i] == '\r' && text[i + 1] == '\n') return "\r\n";
    return "\n";
}
#endif
