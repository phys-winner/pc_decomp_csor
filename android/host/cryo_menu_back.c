/* Menu back-stack corrections kept separate from the other script patches. */
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int replace_unique(char **text, size_t *size, const char *old, const char *replacement)
{
    size_t old_n = strlen(old), new_n = strlen(replacement), count = 0;
    char *at = *text, *found = NULL;
    while ((at = strstr(at, old)) != NULL) { ++count; found = at; at += old_n; }
    if (count != 1) return -1;
    size_t offset = (size_t)(found - *text), next_n = *size - old_n + new_n;
    char *next = (char *)malloc(next_n + 1);
    if (!next) return -1;
    memcpy(next, *text, offset);
    memcpy(next + offset, replacement, new_n);
    memcpy(next + offset + new_n, *text + offset + old_n, *size - offset - old_n);
    next[next_n] = 0;
    free(*text);
    *text = next;
    *size = next_n;
    return 0;
}

/* Returns 0 for unrelated scripts, 1 when patched, and -1 on an anchor miss. */
int cryo_menu_back_patch(const char *relative, char **text, size_t *size)
{
    static const char path[] = "Data/Scripts/menu/menu.s";
    static const char old_pop[] =
        "esc_over:\n"
        "   if (menu_switch=0)\n"
        "      goto no_change\n"
        "  \n"
        "   menu_switch = 0\n"
        "    \n"
        "   //if (MenuMainMode>0)";
    static const char new_pop[] =
        "esc_over:\n"
        "   if (menu_switch=0)\n"
        "      goto no_change\n"
        "   if (Menu_Active = 1)\n"
        "   if (MenuMainMode > 0)\n"
        "   {\n"
        "      MenuMainMode = 0\n"
        "      menu_switch = 0\n"
        "      goto no_change\n"
        "   }\n"
        "  \n"
        "   menu_switch = 0\n"
        "    \n"
        "   //if (MenuMainMode>0)";
    static const char old_open[] =
        "   if (Menu_Active)\n"
        "   {\n"
        "     call Audio_EnterMenu";
    static const char new_open[] =
        "   if (Menu_Active)\n"
        "   {\n"
        "     MenuMainMode = 0\n"
        "     call Audio_EnterMenu";
    if (!relative || !text || !*text || !size) return -1;
    size_t n = strlen(path), r = strlen(relative);
    if (r < n || strcasecmp(relative + r - n, path)) return 0;
    if (strstr(*text, new_pop) && strstr(*text, new_open)) return 1; /* patched already */
    char *work = (char *)malloc(*size + 1);
    if (!work) return -1;
    memcpy(work, *text, *size);
    work[*size] = 0;
    size_t work_size = *size;
    if (replace_unique(&work, &work_size, old_pop, new_pop) ||
        replace_unique(&work, &work_size, old_open, new_open)) {
        free(work);
        return -1;
    }
    free(*text);
    *text = work;
    *size = work_size;
    return 1;
}
