#pragma once

#include <ng/mm/mmu.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct kmem_context {
    pagemap_t *pagemap;

    uintptr_t base;
    uintptr_t limit;
    uintptr_t end;

    uint64_t magic;
    spinlock_t spinlock;
} heap_context_t;

ngstatus_t heap_init(heap_context_t *context, pagemap_t *pm,
                     uintptr_t base, uintptr_t limit);

ngstatus_t kmalloc(heap_context_t *context, size_t size, void **out_ptr);
ngstatus_t kfree(heap_context_t *context, void *ptr);
