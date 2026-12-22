#include <ng/align.h>
#include <ng/exec/elf.h>
#include <ng/mm/mmu.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>
#include <ng/abort.h>
#include <ng/log.h>
#include <ng/module.h>
#include <ng/status.h>
#include <stdcountof.h>
#include <stddefer.h>

#define KLOG_COMPONENT "k/mm/mmu"

typedef struct {
    uintptr_t vbase;
    uintptr_t pbase;
} mmu_kernel_map_t;

pagemap_t *pm_kernel;

ngstatus_t mmu_pm_new(pagemap_t **out_pm) {
    if (!out_pm) return NGS_INVALID_PARAMETER;

    auto keep = false;

    void *pm_phys;
    auto status = pmm_alloc_pages(1, &pm_phys);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_pages(pm_phys, 1); }

    void *root_phys;
    status = pmm_alloc_pages(1, &root_phys);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_pages(root_phys, 1); }

    pagemap_t *pm = hhdmptr(pm_phys);
    spinlock_init(&pm->spinlock);
    pm->ptr = hhdmptr(root_phys);
    memset(pm->ptr, 0, PMM_PAGE_SIZE);

    status = mmu_pm_postinit(pm);
    if (status != NGS_OK) return status;

    keep    = true;
    *out_pm = pm;
    return NGS_OK;
}

ngstatus_t mmu_pm_activate(pagemap_t *pm) {
    return mmu_pm_arch_activate(pm);
}

static ngstatus_t mmu_map_kernel_segment(size_t offset, size_t size,
                                         mmap_prot_t prot, void *ctx) {
    mmu_kernel_map_t *map = ctx;
    return mmu_map_region(pm_kernel, map->vbase + offset, map->pbase + offset,
                          prot, cache_default, size);
}

ngstatus_t mmu_init() {
    auto status = mmu_pm_new(&pm_kernel);
    if (status != NGS_OK) return status;

    auto kernel = module_get_kernel();
    if (!kernel) return NGS_NOT_INITIALIZED;

    mmu_kernel_map_t map = { .vbase = kernel->vbase, .pbase = kernel->pbase };
    status = elf_image_foreach_segment(&kernel->image, mmu_map_kernel_segment,
                                       &map);
    if (status != NGS_OK) return status;

    status = pmm_map_hhdm(pm_kernel);
    if (status != NGS_OK) return status;

    status = mmu_pm_activate(pm_kernel);
    if (status != NGS_OK) return status;

    klinfo("The MMU is now ready.");
    return NGS_OK;
}

ngstatus_t mmu_map_region(pagemap_t *pm, uintptr_t virtbase, uintptr_t physbase,
                          mmap_prot_t prot, mmap_cache_t cache, size_t size) {
    uintptr_t virt = virtbase;
    uintptr_t phys = physbase;
    size_t remaining = size;

    while (remaining) {
        mmu_size_t mapping_size = size_4k;
        size_t page_bytes = PAGE_SIZE_4K;

        if (remaining >= PAGE_SIZE_1G &&
            virt % PAGE_SIZE_1G == 0 && phys % PAGE_SIZE_1G == 0) {
            mapping_size = size_1g;
            page_bytes = PAGE_SIZE_1G;
        } else if (remaining >= PAGE_SIZE_2M &&
                   virt % PAGE_SIZE_2M == 0 && phys % PAGE_SIZE_2M == 0) {
            mapping_size = size_2m;
            page_bytes = PAGE_SIZE_2M;
        }

        ngstatus_t status =
            mmu_map_single(pm, virt, phys, prot, cache, mapping_size);
        if (status != NGS_OK) return status;

        if (remaining <= page_bytes) break;
        remaining -= page_bytes;
        virt += page_bytes;
        phys += page_bytes;
    }

    return NGS_OK;
}

ngstatus_t mmu_map_single(pagemap_t *pm, uintptr_t virt, uintptr_t phys,
                          mmap_prot_t prot, mmap_cache_t cache,
                          mmu_size_t size) {
    if (!pm || !pm->ptr || !virt || !(prot & prot_read)) {
        return NGS_INVALID_PARAMETER;
    }

    auto page_bytes = mmu_page_bytes(size);
    if (virt % page_bytes || phys % page_bytes) return NGS_INVALID_PARAMETER;

    auto replaced = false;
    auto status =
        mmu_arch_map_single(pm, virt, phys, prot, cache, size, &replaced);
    if (status == NGS_OK && replaced) {
        mmu_arch_invalidate_remote(virt, page_bytes);
    }
    return status;
}

ngstatus_t mmu_unmap_single(pagemap_t *pm, uintptr_t virt, mmu_size_t size) {
    auto status = mmu_arch_unmap_single(pm, virt, size);
    if (status == NGS_OK) {
        mmu_arch_invalidate_remote(virt, mmu_page_bytes(size));
    }
    return status;
}

ngstatus_t mmu_unmap_region(pagemap_t *pm, uintptr_t virtbase, size_t size) {
    if (!pm || virtbase % PAGE_SIZE_4K || size % PAGE_SIZE_4K) {
        return NGS_INVALID_PARAMETER;
    }
    if (virtbase > UINTPTR_MAX - size) return NGS_INVALID_PARAMETER;

    static const mmu_size_t sizes[] = { size_1g, size_2m, size_4k };
    static const size_t bytes[] = { PAGE_SIZE_1G, PAGE_SIZE_2M, PAGE_SIZE_4K };

    auto virt = virtbase;
    auto end  = virtbase + size;

    // A single invalidation covers the whole region, including what was
    // unmapped before a failure.
    defer mmu_arch_invalidate_remote(virtbase, virt - virtbase);

    while (virt < end) {
        auto status = NGS_NOT_FOUND;
        auto step   = PAGE_SIZE_4K;

        // The page sizes used when mapping aren't known.
        for (size_t i = 0; i < countof(sizes) && status == NGS_NOT_FOUND;
             i++) {
            if (end - virt < bytes[i] || virt % bytes[i]) continue;

            status = mmu_arch_unmap_single(pm, virt, sizes[i]);
            if (status != NGS_NOT_FOUND) step = bytes[i];
        }

        if (status != NGS_OK && status != NGS_NOT_FOUND) return status;
        virt += step;
    }

    return NGS_OK;
}

ngstatus_t mmu_map_mmio(uintptr_t phys, size_t size, volatile void **out_virt) {
    if (!size || !out_virt) return NGS_INVALID_PARAMETER;
    if (!vaa_kernel_ctx || !pm_kernel) return NGS_NOT_INITIALIZED;

    auto page   = align_down(phys, PAGE_SIZE_4K);
    auto offset = phys - page;
    auto length = align_up(offset + size, PAGE_SIZE_4K);

    void *virt;
    auto status = vaa_alloc(vaa_kernel_ctx, length, &virt);
    if (status != NGS_OK) return status;

    status = mmu_map_region(pm_kernel, (uintptr_t)virt, page,
                            prot_read | prot_write, cache_uncached, length);
    if (status != NGS_OK) {
        mmu_unmap_mmio(virt, length);
        return status;
    }

    *out_virt = (volatile uint8_t *)virt + offset;
    return NGS_OK;
}

void mmu_unmap_mmio(volatile void *virt, size_t size) {
    auto page   = align_down((uintptr_t)virt, PAGE_SIZE_4K);
    auto length = align_up((uintptr_t)virt + size, PAGE_SIZE_4K) - page;

    auto status = mmu_unmap_region(pm_kernel, page, length);
    if (status != NGS_OK) {
        klerrr("Couldn't unmap MMIO at %p: %s", (void *)page,
               ngstatus_string(status));
        return;
    }

    status = vaa_free(vaa_kernel_ctx, (void *)page, length);
    if (status != NGS_OK) {
        klerrr("Couldn't free the MMIO range at %p: %s", (void *)page,
               ngstatus_string(status));
    }
}
