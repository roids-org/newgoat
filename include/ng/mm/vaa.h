#pragma once

#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct vaa_region {
    uintptr_t base;
    size_t size;
    struct vaa_region *prev;
    struct vaa_region *next;
    bool free;
} vaa_region_t;

typedef struct {
    uintptr_t base;
    uintptr_t end;
    vaa_region_t *regions;
    spinlock_t spinlock;
} vaa_context_t;

extern vaa_context_t *vaa_kernel_ctx;

ngstatus_t vaa_init(vaa_context_t *ctx, uintptr_t base, uintptr_t end);
ngstatus_t vaa_alloc(vaa_context_t *ctx, size_t size, void **out_addr);
ngstatus_t vaa_free(vaa_context_t *ctx, void *addr, size_t size);
ngstatus_t vaa_destroy(vaa_context_t *ctx);
