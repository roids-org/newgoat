#pragma once

#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define PAGE_SIZE_4K 0x1000ull
#define PAGE_SIZE_2M 0x20'0000ull
#define PAGE_SIZE_1G 0x4000'0000ull

typedef struct {
    void *ptr;
    spinlock_t spinlock;
} pagemap_t;

typedef enum {
    prot_read  = 1 << 0,
    prot_write = 1 << 1,
    prot_exec  = 1 << 2,
    prot_user  = 1 << 3
} mmap_prot_t;

typedef enum {
    cache_default,
    cache_uncached,
    cache_write_combining,
    cache_write_through
} mmap_cache_t;

typedef enum {
    size_4k,
    size_2m,
    size_1g
} mmu_size_t;

extern pagemap_t *pm_kernel;

ngstatus_t mmu_init();

ngstatus_t mmu_pm_new(pagemap_t **out_pm);
ngstatus_t mmu_pm_destroy(pagemap_t *pm);
ngstatus_t mmu_pm_activate(pagemap_t *pm);

// Do not call the 2 functions below directly. Use instead pm_new & pm_activate,
// respectively.
ngstatus_t mmu_pm_postinit(pagemap_t *pm);
ngstatus_t mmu_pm_arch_activate(pagemap_t *pm);

ngstatus_t mmu_map_single(pagemap_t *pm, uintptr_t virt, uintptr_t phys,
                          mmap_prot_t prot, mmap_cache_t cache,
                          mmu_size_t size);
ngstatus_t mmu_map_region(pagemap_t *pm, uintptr_t virtbase, uintptr_t physbase,
                          mmap_prot_t prot, mmap_cache_t cache, size_t size);

ngstatus_t mmu_arch_map_single(pagemap_t *pm, uintptr_t virt, uintptr_t phys,
                               mmap_prot_t prot, mmap_cache_t cache,
                               mmu_size_t size, bool *out_replaced);

ngstatus_t mmu_unmap_single(pagemap_t *pm, uintptr_t virt, mmu_size_t size);
ngstatus_t mmu_unmap_region(pagemap_t *pm, uintptr_t virtbase, size_t size);
ngstatus_t mmu_arch_unmap_single(pagemap_t *pm, uintptr_t virt,
                                 mmu_size_t size);

// Maps a device's registers, uncached. phys and size don't have to be aligned.
ngstatus_t mmu_map_mmio(uintptr_t phys, size_t size, volatile void **out_virt);
void       mmu_unmap_mmio(volatile void *virt, size_t size);

// Translates virt, and gives the permissions every paging level grants it.
ngstatus_t mmu_lookup(pagemap_t *pm, uintptr_t virt, uintptr_t *out_phys,
                      mmap_prot_t *out_prot);

void mmu_arch_invalidate_remote(uintptr_t virt, size_t size);

static inline size_t mmu_page_bytes(mmu_size_t size) {
    return size == size_1g   ? PAGE_SIZE_1G
           : size == size_2m ? PAGE_SIZE_2M
                             : PAGE_SIZE_4K;
}
