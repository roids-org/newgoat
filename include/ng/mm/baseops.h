#pragma once

#include <stdint.h>
#include <stddef.h>

void *memcpy(void *restrict dest, const void *restrict src, size_t n);
void *memset(void *s, int c, size_t n);
void memzero_explicit(void *p, size_t n);
void *memmove(void *dest, const void *src, size_t n);
int memcmp(const void *s1, const void *s2, size_t n);

volatile void *memcpy_volatile(volatile void *dest, const volatile void *src,
                               size_t n);
volatile void *memset_volatile(volatile void *s, int c, size_t n);
volatile void *memmove_volatile(volatile void *dest, const volatile void *src,
                                size_t n);
int memcmp_volatile(const volatile void *s1, const volatile void *s2, size_t n);
