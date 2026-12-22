#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/util/string.h>
#include <stdbool.h>
#include <stddef.h>

size_t strlen(const char *s) {
    size_t length = 0;
    while (s[length]) length++;

    return length;
}

int strcmp(const char *s1, const char *s2) {
    while (*s1 && *s1 == *s2) {
        s1++;
        s2++;
    }

    return (unsigned char)*s1 - (unsigned char)*s2;
}

bool strisvalid(const char *s, size_t max) {
    for (size_t i = 0; i < max; i++) {
        if (!s[i]) return true;
    }

    return false;
}

static bool strtok_isdelim(char c, const char *delim) {
    for (; *delim; delim++) {
        if (c == *delim) return true;
    }

    return false;
}

char *strtok_r(char *s, const char *delim, char **save) {
    if (!s) s = *save;

    while (*s && strtok_isdelim(*s, delim)) s++;
    if (!*s) {
        *save = s;
        return nullptr;
    }

    auto token = s;
    while (*s && !strtok_isdelim(*s, delim)) s++;

    if (*s) *s++ = '\0';

    *save = s;
    return token;
}

char *strdup(const char *s) {
    if (!s) return nullptr;

    auto  size = strlen(s) + 1;
    void *phys;
    if (pmm_alloc_bytes(size, &phys) != NGS_OK) return nullptr;

    char *copy = hhdmptr(phys);
    memcpy(copy, s, size);
    return copy;
}
