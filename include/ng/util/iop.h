#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct iovec {
    void  *base;
    size_t length;
} iovec_t;

typedef struct iop {
    iovec_t *vec;
    size_t   veccnt;
    uint64_t off;
    size_t   remaining;
    bool     userland;
    bool     write;
} iop_t;
