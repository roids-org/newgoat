#include <ng/kem.h>
#include <ng/mm/mmu.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/abort.h>
#include <ng/log.h>
#include <ng/status.h>

#define KLOG_COMPONENT "k/mm/mmu"

pagemap_t *pm_kernel;
pagemap_t *pm_current;

ngstatus_t mmu_pm_new(pagemap_t **out_pm) {
    if (!out_pm) return NGS_INVALID_PARAMETER;
    *out_pm = nullptr;

    ngstatus_t status;

    void *pm_phys;
    if ((status = pmm_alloc_pages(1, &pm_phys)) != NGS_OK) 
        return status;

    void *root_phys;
    if ((status = pmm_alloc_pages(1, &root_phys)) != NGS_OK) {
        pmm_free_pages(pm_phys, 1);
        return status;
    }

    pagemap_t *pm = hhdmptr(pm_phys);
    spinlock_init(&pm->spinlock);
    pm->ptr = hhdmptr(root_phys);
    memset(pm->ptr, 0, PMM_PAGE_SIZE);

    if ((status = mmu_pm_postinit(pm)) != NGS_OK) {
        pmm_free_pages(root_phys, 1);
        pmm_free_pages(pm_phys, 1);
        return status;
    }

    *out_pm = pm;
    return NGS_OK;
}

ngstatus_t mmu_pm_destroy(pagemap_t *pm) {
    if (!pm) return NGS_INVALID_PARAMETER;
    // TO-DO
    return NGS_OK;
}

ngstatus_t mmu_pm_activate(pagemap_t *pm) {
    ngstatus_t status = mmu_pm_arch_activate(pm);
    if (status != NGS_OK) return status;

    pm_current = pm;
    return NGS_OK;
}

ngstatus_t mmu_init(void) {
    ngstatus_t status;
    if ((status = mmu_pm_new(&pm_kernel)) != NGS_OK)
        return status;

    size_t segment_count = kem_load_segment_count();
    if (!segment_count) return NGS_NOT_FOUND;

    for (size_t i = 0; i < segment_count; i++) {
        kem_load_segment_t segment;
        status = kem_get_load_segment(i, &segment);
        if (status != NGS_OK) return status;

        status = mmu_map_region(pm_kernel, 
            segment.virtual_base, 
            segment.physical_base,
            segment.prot, 
            cache_default, 
            segment.memory_size);

        if (status != NGS_OK) return status;
    }

    if ((status = pmm_map_hhdm(pm_kernel)) != NGS_OK) 
        return status;

    if ((status = mmu_pm_activate(pm_kernel)) != NGS_OK) 
        return status;

    klinfo("The MMU is now ready.");
    return NGS_OK;
}

ngstatus_t mmu_map_region(pagemap_t *pm, uintptr_t virtbase, uintptr_t physbase, mmap_prot_t prot, mmap_cache_t cache, size_t size) {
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

        ngstatus_t status = mmu_map_single(pm, virt, phys, prot, cache, mapping_size);
        if (status != NGS_OK) return status;

        if (remaining <= page_bytes) break;
        remaining -= page_bytes;
        virt += page_bytes;
        phys += page_bytes;
    }

    return NGS_OK;
}

