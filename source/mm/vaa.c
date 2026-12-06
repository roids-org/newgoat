#include "ng/sync/spinlock.h"
#include <ng/align.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>

vaa_context_t *vaa_kernel_ctx;

static vaa_region_t *vaa_region_create(uintptr_t base, size_t size, bool free) {
    void *paddr;
    if (pmm_alloc_bytes(sizeof(vaa_region_t), &paddr) != NGS_OK)
        return nullptr;

    vaa_region_t *region = hhdmptr(paddr);

    region->base = base;
    region->size = size;
    region->prev = nullptr;
    region->next = nullptr;
    region->free = free;

    return region;
}

static void vaa_region_destroy(vaa_region_t *region) {
    pmm_free_bytes(physptr(region), sizeof(vaa_region_t));
}

ngstatus_t vaa_init(vaa_context_t *ctx, uintptr_t base, uintptr_t end) {
    if (!ctx || base >= end)
        return NGS_INVALID_PARAMETER;

    spinlock_init(&ctx->spinlock);

    ctx->base = base;
    ctx->end = end;
    ctx->regions = vaa_region_create(base, end - base, true);

    return ctx->regions ? NGS_OK : NGS_OUT_OF_MEMORY;
}

ngstatus_t vaa_alloc(vaa_context_t *ctx, size_t size, void **out_addr) {
    if (!out_addr || !ctx || !size || size > SIZE_MAX - (PAGE_SIZE_4K - 1)) 
        return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&ctx->spinlock);

    *out_addr = nullptr;
    size = align_up(size, PAGE_SIZE_4K);

    for (vaa_region_t *region = ctx->regions; region; region = region->next) {
        if (!region->free || region->size < size)
            continue;

        if (region->size == size) {
            region->free = false;
            *out_addr = (void *)region->base;
            return NGS_OK;
        }

        vaa_region_t *allocated = vaa_region_create(
            region->base, size, false
        );

        if (!allocated)
            return NGS_OUT_OF_MEMORY;

        allocated->prev = region->prev;
        allocated->next = region;

        if (region->prev)
            region->prev->next = allocated;
        else
            ctx->regions = allocated;

        region->prev = allocated;
        region->base += size;
        region->size -= size;

        *out_addr = (void *)allocated->base;
        return NGS_OK;
    }

    return NGS_OUT_OF_MEMORY;
}

ngstatus_t vaa_free(vaa_context_t *ctx, void *addr, size_t size) {
    if (!ctx || !addr || !size || size > SIZE_MAX - (PAGE_SIZE_4K - 1))
        return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&ctx->spinlock);

    uintptr_t base = (uintptr_t)addr;
    size = align_up(size, PAGE_SIZE_4K);

    if (base < ctx->base || base >= ctx->end || size > ctx->end - base)
        return NGS_INVALID_PARAMETER;

    for (vaa_region_t *region = ctx->regions; region; region = region->next) {
        if (region->base != base || region->size != size || region->free)
            continue;

        region->free = true;

        if (region->prev && region->prev->free) {
            vaa_region_t *prev = region->prev;

            prev->size += region->size;
            prev->next = region->next;

            if (region->next)
                region->next->prev = prev;

            vaa_region_destroy(region);
            region = prev;
        }

        if (region->next && region->next->free) {
            vaa_region_t *next = region->next;

            region->size += next->size;
            region->next = next->next;

            if (next->next)
                next->next->prev = region;

            vaa_region_destroy(next);
        }

        return NGS_OK;
    }

    return NGS_NOT_ALLOCATED;
}

ngstatus_t vaa_destroy(vaa_context_t *ctx) {
    if (!ctx)
        return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&ctx->spinlock);

    vaa_region_t *region = ctx->regions;

    while (region) {
        vaa_region_t *next = region->next;
        vaa_region_destroy(region);
        region = next;
    }

    ctx->base = 0;
    ctx->end = 0;
    ctx->regions = nullptr;

    return NGS_OK;
}