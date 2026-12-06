#include <ng/mm/heap.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <ng/align.h>
#include <ng/sync/spinlock.h>
#include <stddefer.h>

#define HEAP_MAGIC       0x4B4D454D434F4E54ull
#define HEAP_BLOCK_MAGIC 0x4B4D454D424C4F43ull

#define HEAP_ALIGN       16
#define HEAP_HEADER_SIZE 16
#define HEAP_FOOTER_SIZE 8
#define HEAP_OVERHEAD    (HEAP_HEADER_SIZE + HEAP_FOOTER_SIZE)
#define HEAP_MIN_BLOCK   32

#define HEAP_FREE        1ull
#define HEAP_SIZE_MASK   (~0xFull)

typedef struct {
    uint64_t size_flags;
    uint64_t magic;
} heap_block_t;

static size_t block_size(heap_block_t *block) {
    return block->size_flags & HEAP_SIZE_MASK;
}

static bool block_free(heap_block_t *block) {
    return block->size_flags & HEAP_FREE;
}

static uint64_t *block_footer(heap_block_t *block) {
    return (uint64_t *)((uintptr_t)block +
                        block_size(block) - HEAP_FOOTER_SIZE);
}

static void block_write(heap_block_t *block, size_t size, bool free) {
    block->size_flags = size | (free ? HEAP_FREE : 0);
    block->magic = HEAP_BLOCK_MAGIC;

    *(uint64_t *)((uintptr_t)block + size - HEAP_FOOTER_SIZE) =
        block->size_flags;
}

static bool block_valid(heap_context_t *context, heap_block_t *block) {
    uintptr_t addr = (uintptr_t)block;

    if (addr < context->base ||
        addr > context->end - HEAP_HEADER_SIZE)
        return false;

    if (block->magic != HEAP_BLOCK_MAGIC)
        return false;

    size_t size = block_size(block);

    if (size < HEAP_MIN_BLOCK ||
        (size & (HEAP_ALIGN - 1)) ||
        size > context->end - addr)
        return false;

    return *block_footer(block) == block->size_flags;
}

static heap_block_t *block_next(heap_context_t *context,
                                heap_block_t *block) {
    uintptr_t addr = (uintptr_t)block + block_size(block);

    if (addr == context->end)
        return nullptr;

    if (addr > context->end)
        return nullptr;

    heap_block_t *next = (heap_block_t *)addr;

    return block_valid(context, next) ? next : nullptr;
}

static heap_block_t *block_previous(heap_context_t *context,
                                    heap_block_t *block) {
    uintptr_t addr = (uintptr_t)block;

    if (addr == context->base)
        return nullptr;

    uint64_t footer = *(uint64_t *)(addr - HEAP_FOOTER_SIZE);
    size_t size = footer & HEAP_SIZE_MASK;

    if (size < HEAP_MIN_BLOCK ||
        (size & (HEAP_ALIGN - 1)) ||
        size > addr - context->base)
        return nullptr;

    heap_block_t *previous = (heap_block_t *)(addr - size);

    if (!block_valid(context, previous))
        return nullptr;

    return previous->size_flags == footer ? previous : nullptr;
}

static ngstatus_t heap_grow(heap_context_t *context) {
    if (context->end > context->limit - PMM_PAGE_SIZE)
        return NGS_OUT_OF_MEMORY;

    void *phys;
    ngstatus_t status = pmm_alloc_pages(1, &phys);
    if (status != NGS_OK)
        return status;

    uintptr_t virt = context->end;

    status = mmu_map_single(
        context->pagemap,
        virt,
        (uintptr_t)phys,
        prot_read | prot_write,
        cache_default,
        size_4k);
    if (status != NGS_OK) {
        pmm_free_pages(phys, 1);
        return status;
    }

    memset((void *)virt, 0, PMM_PAGE_SIZE);

    context->end += PMM_PAGE_SIZE;

    heap_block_t *block = (heap_block_t *)virt;
    block_write(block, PMM_PAGE_SIZE, true);

    heap_block_t *previous = block_previous(context, block);

    if (previous && block_free(previous)) {
        block_write(
            previous,
            block_size(previous) + PMM_PAGE_SIZE,
            true
        );
    }

    return NGS_OK;
}

ngstatus_t heap_init(heap_context_t *context, pagemap_t *pm,
                     uintptr_t base, uintptr_t limit) {
    if (!context || !pm)
        return NGS_INVALID_PARAMETER;

    if ((base & (PMM_PAGE_SIZE - 1)) ||
        (limit & (PMM_PAGE_SIZE - 1)) ||
        base >= limit ||
        limit - base < PMM_PAGE_SIZE)
        return NGS_INVALID_PARAMETER;

    memset(context, 0, sizeof(*context));

    context->pagemap = pm;
    context->base = base;
    context->limit = limit;
    context->end = base;
    context->magic = HEAP_MAGIC;
    spinlock_init(&context->spinlock);

    return NGS_OK;
}

ngstatus_t kmalloc(heap_context_t *context, size_t size, void **out_ptr) {
    if (!out_ptr) return NGS_INVALID_PARAMETER;
    *out_ptr = nullptr;
    if (!context || context->magic != HEAP_MAGIC || !size)
        return NGS_INVALID_PARAMETER;

    if (size > SIZE_MAX - HEAP_OVERHEAD - HEAP_ALIGN)
        return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&context->spinlock);

    size_t needed = align_up(size + HEAP_OVERHEAD, HEAP_ALIGN);

    if (needed < HEAP_MIN_BLOCK)
        needed = HEAP_MIN_BLOCK;

    for (;;) {
        heap_block_t *best = nullptr;
        size_t best_size = SIZE_MAX;

        // Find the smallest suitable free block.
        for (uintptr_t addr = context->base;
             addr < context->end;) {
            heap_block_t *block = (heap_block_t *)addr;

            if (!block_valid(context, block))
                return NGS_INVALID_PARAMETER;

            size_t current_size = block_size(block);

            if (block_free(block) &&
                current_size >= needed &&
                current_size < best_size) {
                best = block;
                best_size = current_size;
            }

            addr += current_size;
        }

        if (best) {
            size_t remaining = best_size - needed;

            if (remaining >= HEAP_MIN_BLOCK) {
                block_write(best, needed, false);

                heap_block_t *split = (heap_block_t *)
                    ((uintptr_t)best + needed);

                block_write(split, remaining, true);
            } else {
                block_write(best, best_size, false);
            }

            *out_ptr = (void *)((uintptr_t)best + HEAP_HEADER_SIZE);
            return NGS_OK;
        }

        ngstatus_t grow_status = heap_grow(context);
        if (grow_status != NGS_OK)
            return grow_status;
    }
}

ngstatus_t kfree(heap_context_t *context, void *ptr) {
    if (!context || context->magic != HEAP_MAGIC || !ptr)
        return NGS_INVALID_PARAMETER;

    uintptr_t addr = (uintptr_t)ptr;

    if ((addr & (HEAP_ALIGN - 1)) ||
        addr < context->base + HEAP_HEADER_SIZE ||
        addr >= context->end)
        return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&context->spinlock);

    heap_block_t *block = nullptr;

    // Find the exact block instead of trusting the supplied pointer.
    for (uintptr_t current = context->base;
         current < context->end;) {
        heap_block_t *candidate = (heap_block_t *)current;

        if (!block_valid(context, candidate))
            return NGS_INVALID_PARAMETER;

        if (current + HEAP_HEADER_SIZE == addr) {
            block = candidate;
            break;
        }

        current += block_size(candidate);
    }

    if (!block || block_free(block))
        return NGS_NOT_ALLOCATED;

    block_write(block, block_size(block), true);

    // Merge with the next block.
    heap_block_t *next = block_next(context, block);

    if (next && block_free(next)) {
        block_write(
            block,
            block_size(block) + block_size(next),
            true
        );
    }

    // Merge with the previous block.
    heap_block_t *previous = block_previous(context, block);

    if (previous && block_free(previous)) {
        block_write(
            previous,
            block_size(previous) + block_size(block),
            true
        );
    }

    return NGS_OK;
}
