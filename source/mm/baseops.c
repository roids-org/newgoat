#include <ng/mm/baseops.h>
#include <stdint.h>
#include <stddef.h>

void *memcpy(void *restrict dest, const void *restrict src, size_t n) {
    uint8_t *restrict pdest = dest;
    const uint8_t *restrict psrc = src;

    for (size_t i = 0; i < n; i++) pdest[i] = psrc[i];

    return dest;
}

void *memset(void *s, int c, size_t n) {
    uint8_t *p = s;

    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)c;

    return s;
}

static void *(*volatile memset_v)(void *, int, size_t) = memset;
void memzero_explicit(void *p, size_t n) {
    memset_v(p, 0, n);
}

void *memmove(void *dest, const void *src, size_t n) {
    uint8_t *pdest = dest;
    const uint8_t *psrc = src;

    if ((uintptr_t)src > (uintptr_t)dest) {
        for (size_t i = 0; i < n; i++) pdest[i] = psrc[i];
    } else if ((uintptr_t)src < (uintptr_t)dest) {
        for (size_t i = n; i > 0; i--) pdest[i-1] = psrc[i-1];
    }

    return dest;
}

int memcmp(const void *s1, const void *s2, size_t n) {
    const uint8_t *p1 = s1;
    const uint8_t *p2 = s2;

    for (size_t i = 0; i < n; i++) {
        if (p1[i] != p2[i]) return p1[i] < p2[i] ? -1 : 1;
    }

    return 0;
}

volatile void *memcpy_volatile(volatile void *dest, const volatile void *src,
                               size_t n) {
    volatile uint8_t *pdest = dest;
    const volatile uint8_t *psrc = src;

    for (size_t i = 0; i < n; i++) pdest[i] = psrc[i];

    return dest;
}

volatile void *memset_volatile(volatile void *s, int c, size_t n) {
    volatile uint8_t *p = s;

    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)c;

    return s;
}

volatile void *memmove_volatile(volatile void *dest, const volatile void *src,
                                size_t n) {
    volatile uint8_t *pdest = dest;
    const volatile uint8_t *psrc = src;

    if ((uintptr_t)src > (uintptr_t)dest) {
        for (size_t i = 0; i < n; i++) pdest[i] = psrc[i];
    } else if ((uintptr_t)src < (uintptr_t)dest) {
        for (size_t i = n; i > 0; i--) pdest[i-1] = psrc[i-1];
    }

    return dest;
}

int memcmp_volatile(const volatile void *s1, const volatile void *s2,
                    size_t n) {
    const volatile uint8_t *p1 = s1;
    const volatile uint8_t *p2 = s2;

    for (size_t i = 0; i < n; i++) {
        if (p1[i] != p2[i]) return p1[i] < p2[i] ? -1 : 1;
    }

    return 0;
}
