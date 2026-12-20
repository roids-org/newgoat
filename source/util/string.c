#include <ng/util/string.h>
#include <stdbool.h>
#include <stddef.h>

size_t strlen(const char *s) {
    size_t ret = 0;
    while (*s) { ret++; s++; }
    return ret;
}

int strcmp(const char *s1, const char *s2) {
    while (*s1 && *s1 == *s2) {
        s1++;
        s2++;
    }

    return (unsigned char)*s1 - (unsigned char)*s2;
}

bool strisvalid(const char *s, size_t max) {
    for (size_t i = 0; i < max; i++) if (s[i] == '\0') return true;
    return false;
}
