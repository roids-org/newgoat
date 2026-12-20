#pragma once

#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

typedef struct epool epool_t;

epool_t *epool_global();
bool     epool_ready(const epool_t *p);

ngstatus_t epool_init(epool_t *p);
ngstatus_t epool_add(epool_t *p, 
    uint64_t src_id, 
    const void *buf, 
    size_t n);
ngstatus_t epool_add_trusted(epool_t *p, 
    uint64_t src_id, 
    const void *buf, 
    size_t n);

ngstatus_t epool_extract(epool_t *p, 
    const char *ctx, 
    void *out, 
    size_t n);

// Packs up to 8 characters of a string literal so that the ID's bytes spell it in memory.
#define EPOOL_SOURCE_ID(s) ( \
    (uint64_t) (s)[0]       | (uint64_t) (s)[1] << 8  | \
    (uint64_t) (s)[2] << 16 | (uint64_t) (s)[3] << 24 | \
    (uint64_t) (s)[4] << 32 | (uint64_t) (s)[5] << 40 | \
    (uint64_t) (s)[6] << 48 | (uint64_t) (s)[7] << 56)
