#pragma once

#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

typedef struct epool epool_t;

epool_t *epool_global(void);
bool     epool_ready(const epool_t *p);

ngstatus_t epool_init(epool_t *p);
ngstatus_t epool_add(epool_t *p, 
    uint8_t src_id, 
    const void *buf, 
    size_t n);
ngstatus_t epool_add_trusted(epool_t *p, 
    uint8_t src_id, 
    const void *buf, 
    size_t n);

ngstatus_t epool_extract(epool_t *p, 
    const char *ctx, 
    void *out, 
    size_t n);