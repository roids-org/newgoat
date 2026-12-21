#include <limine.h>
#include <ng/exec/elf.h>
#include <ng/mm/mmu.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/abort.h>
#include <ng/log.h>
#include <ng/modm.h>
#include <ng/status.h>

#define KLOG_COMPONENT "k/mm/mmu"

typedef struct {
    uintptr_t vbase;
    uintptr_t pbase;
} mmu_kernel_map_t;

pagemap_t *pm_kernel;

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_address_request executable_address_request = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
    .revision = 0,
};

static uintptr_t kernel_vbase;
static uintptr_t kernel_pbase;

ngstatus_t mmu_pm_new(pagemap_t **out_pm) {
    if (!out_pm) return NGS_INVALID_PARAMETER;
    *out_pm = nullptr;

    ngstatus_t status;

    void *pm_phys;
    if ((status = pmm_alloc_pages(1, &pm_phys)) != NGS_OK) return status;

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

ngstatus_t mmu_pm_activate(pagemap_t *pm) {
    return mmu_pm_arch_activate(pm);
}

static ngstatus_t mmu_map_kernel_segment(size_t offset, size_t size, mmap_prot_t prot, void *ctx) {
    mmu_kernel_map_t *map = ctx;
    return mmu_map_region(pm_kernel, map->vbase + offset, map->pbase + offset, prot, cache_default, size);
}

ngstatus_t mmu_init() {
    ngstatus_t status;
    if ((status = mmu_pm_new(&pm_kernel)) != NGS_OK) return status;

    auto kernel = modm_kernel_image();
    auto address = executable_address_request.response;
    if (!kernel || !address) return NGS_NOT_INITIALIZED;

    kernel_vbase = address->virtual_base;
    kernel_pbase = address->physical_base;

    mmu_kernel_map_t map = {
        .vbase = kernel->vmin,
        .pbase = kernel_pbase + (kernel->vmin - kernel_vbase),
    };
    if ((status = elf_image_foreach_segment(kernel, mmu_map_kernel_segment, &map)) != NGS_OK) return status;

    if ((status = pmm_map_hhdm(pm_kernel)) != NGS_OK) return status;

    if ((status = mmu_pm_activate(pm_kernel)) != NGS_OK) return status;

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

ngstatus_t mmu_map_single(pagemap_t *pm, uintptr_t virt, uintptr_t phys, mmap_prot_t prot, mmap_cache_t cache, mmu_size_t size) {
    if (!pm || !pm->ptr || !virt || !(prot & prot_read)) return NGS_INVALID_PARAMETER;

    auto page_bytes = mmu_page_bytes(size);
    if (virt % page_bytes || phys % page_bytes) return NGS_INVALID_PARAMETER;

    auto replaced = false;
    auto status = mmu_arch_map_single(pm, virt, phys, prot, cache, size, &replaced);
    if (status == NGS_OK && replaced) mmu_arch_invalidate_remote(virt, page_bytes);
    return status;
}

ngstatus_t mmu_unmap_single(pagemap_t *pm, uintptr_t virt, mmu_size_t size) {
    auto status = mmu_arch_unmap_single(pm, virt, size);
    if (status == NGS_OK) mmu_arch_invalidate_remote(virt, mmu_page_bytes(size));
    return status;
}

ngstatus_t mmu_unmap_region(pagemap_t *pm, uintptr_t virtbase, size_t size) {
    if (!pm || virtbase % PAGE_SIZE_4K || size % PAGE_SIZE_4K) return NGS_INVALID_PARAMETER;
    if (virtbase > UINTPTR_MAX - size) return NGS_INVALID_PARAMETER;

    static const mmu_size_t sizes[] = { size_1g, size_2m, size_4k };
    static const size_t     bytes[] = { PAGE_SIZE_1G, PAGE_SIZE_2M, PAGE_SIZE_4K };

    auto virt = virtbase;
    auto end  = virtbase + size;

    // A single invalidation covers the whole region, including what was unmapped before a failure.
    _Defer mmu_arch_invalidate_remote(virtbase, virt - virtbase);

    while (virt < end) {
        auto status = NGS_NOT_FOUND;
        auto step   = PAGE_SIZE_4K;

        // The page sizes used when mapping aren't known.
        for (size_t i = 0; i < _Countof(sizes) && status == NGS_NOT_FOUND; i++) {
            if (end - virt < bytes[i] || virt % bytes[i]) continue;

            status = mmu_arch_unmap_single(pm, virt, sizes[i]);
            if (status != NGS_NOT_FOUND) step = bytes[i];
        }

        if (status != NGS_OK && status != NGS_NOT_FOUND) return status;
        virt += step;
    }

    return NGS_OK;
}
