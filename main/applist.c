// applist.c - parser for the menu's name list (see applist.h).
#include "applist.h"

#include <string.h>

static bool is_end(char c)
{
    return c == '\0' || c == (char)0xFF;
}

bool applist_lookup(const char *buf, size_t len, const char *label, char *name, size_t name_len)
{
    size_t llen = strlen(label);
    size_t i = 0;
    while (i < len && !is_end(buf[i])) {
        size_t start = i;
        while (i < len && !is_end(buf[i]) && buf[i] != '\n') i++;
        size_t end = i;                                  // line is buf[start, end)
        if (i < len && buf[i] == '\n') i++;
        if (end > start && buf[end - 1] == '\r') end--;
        if (end == start || buf[start] == '#') continue;

        // field 1: slot label
        if (end - start <= llen || memcmp(buf + start, label, llen) != 0 || buf[start + llen] != ' ') continue;
        size_t p = start + llen;
        while (p < end && buf[p] == ' ') p++;
        // field 2: app id (not shown)
        while (p < end && buf[p] != ' ') p++;
        while (p < end && buf[p] == ' ') p++;
        // field 3: display name, the rest of the line
        size_t q = end;
        while (q > p && buf[q - 1] == ' ') q--;
        if (q == p || name_len == 0) return false;
        size_t n = q - p < name_len - 1 ? q - p : name_len - 1;
        memcpy(name, buf + p, n);
        name[n] = '\0';
        return true;
    }
    return false;
}

bool applist_pretty_project(const char *project, char *name, size_t name_len)
{
    if (!project[0] || strcmp(project, "FoloToy-AI-Passport") == 0 || name_len == 0) return false;
    size_t n = 0;
    for (const char *s = project; *s && n < name_len - 1; s++) {
        char c = *s;
        if (c == '-' || c == '_') c = ' ';
        else if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        name[n++] = c;
    }
    name[n] = '\0';
    return true;
}
