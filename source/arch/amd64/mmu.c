#include "amd64.h"
#include "ng/status.h"
#include "ng/sync/spinlock.h"
#include <ng/abort.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <stdint.h>

static ngstatus_t mmu_get_nextlvl(uint64_t *level, uint64_t entry, bool allocate, uint64_t **out) {
    if (!level || entry >= 512 || !out) return NGS_INVALID_PARAMETER;

    ngstatus_t status;

    *out = nullptr;
    if (level[entry] & PTE_PRESENT) {
        *out = hhdmptr((void *)(uintptr_t)(level[entry] & PTE_ADDRMASK));
        return NGS_OK;
    }

    if (!allocate) return NGS_NOT_FOUND;

    void *physical;
    if ((status = pmm_alloc_pages(1, &physical)) != NGS_OK) 
        return status;

    uint64_t *next = hhdmptr(physical);
    memset(next, 0, PMM_PAGE_SIZE);
    level[entry] = (uintptr_t)physical | PTE_PRESENT | PTE_WRITE | PTE_USER;
    *out = next;

    return NGS_OK;
}

static uint64_t mmu_prot_to_pte_flags(mmap_prot_t prot) {
    uint64_t flags = PTE_PRESENT;
    if (prot & prot_write)   flags |= PTE_WRITE;
    if (prot & prot_user)    flags |= PTE_USER;
    if (!(prot & prot_exec)) flags |= PTE_XD;
    return flags;
}

static uint64_t mmu_cache_to_pte_flags(mmap_cache_t cache, mmu_size_t size) {
    uint64_t flags = 0;
    bool large = size != size_4k;

    switch (cache) {
        case cache_default: break;
        case cache_write_through:   flags |= PTE_PWT; break;
        case cache_uncached:        flags |= PTE_PWT | PTE_PCD; break;
        case cache_write_combining: flags |= (large ? PTE_PAT_LARGE : PTE_PAT); break;
    }

    return flags;
}

static uint64_t *mmu_table_of(uint64_t entry) {
    return hhdmptr((void *)(uintptr_t)PTE_GETADDR(entry));
}

ngstatus_t mmu_arch_unmap_single(pagemap_t *pm, uintptr_t virt, mmu_size_t size) {
    if (!pm || !pm->ptr) return NGS_INVALID_PARAMETER;

    auto page_bytes = size == size_1g ? PAGE_SIZE_1G : size == size_2m ? PAGE_SIZE_2M : PAGE_SIZE_4K;
    if (virt % page_bytes) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&pm->spinlock);

    uint64_t *pl4 = pm->ptr;
    auto pl4e = pl4[PML4_ENTRY(virt)];
    if (!(pl4e & PTE_PRESENT)) return NGS_NOT_FOUND;

    auto pte = &mmu_table_of(pl4e)[PML3_ENTRY(virt)];
    if (!(*pte & PTE_PRESENT)) return NGS_NOT_FOUND;
    if (size == size_1g && !(*pte & PTE_PS)) return NGS_NOT_FOUND;
    if (size != size_1g && (*pte & PTE_PS)) return NGS_UNSUPPORTED;

    if (size != size_1g) {
        pte = &mmu_table_of(*pte)[PML2_ENTRY(virt)];
        if (!(*pte & PTE_PRESENT)) return NGS_NOT_FOUND;
        if (size == size_2m && !(*pte & PTE_PS)) return NGS_NOT_FOUND;
        if (size == size_4k && (*pte & PTE_PS)) return NGS_UNSUPPORTED;
    }

    if (size == size_4k) {
        pte = &mmu_table_of(*pte)[PML1_ENTRY(virt)];
        if (!(*pte & PTE_PRESENT)) return NGS_NOT_FOUND;
    }

    *pte = 0;

    if (pm == pm_current) invlpg(virt);
    return NGS_OK;
}

ngstatus_t mmu_map_single(pagemap_t *pm, uintptr_t virt, uintptr_t phys, mmap_prot_t prot, mmap_cache_t cache, mmu_size_t size) {
    if (!pm || !pm->ptr || !virt || !(prot & prot_read))
        return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&pm->spinlock);

    ngstatus_t status;

    auto pte = (uint64_t*)nullptr;
    auto pteflags = mmu_prot_to_pte_flags(prot) | mmu_cache_to_pte_flags(cache, size);
    auto pl4_entry = PML4_ENTRY(virt);
    auto pl3_entry = PML3_ENTRY(virt);
    auto pl2_entry = PML2_ENTRY(virt);
    auto pl1_entry = PML1_ENTRY(virt);

    uint64_t *pl3;
    if ((status = mmu_get_nextlvl(pm->ptr, pl4_entry, true, &pl3)) != NGS_OK) 
        return status;

    if (size == size_1g) {
        pte = &pl3[pl3_entry];
        goto end;
    }

    uint64_t *pl2;
    if ((status = mmu_get_nextlvl(pl3, pl3_entry, true, &pl2)) != NGS_OK) 
        return status;

    if (size == size_2m) {
        pte = &pl2[pl2_entry];
        goto end;
    }

    uint64_t *pl1;
    if ((status = mmu_get_nextlvl(pl2, pl2_entry, true, &pl1)) != NGS_OK)
        return status;

    pte = &pl1[pl1_entry];
    
end:
    *pte = 
        phys 
        | pteflags
        | (size != size_4k ? PTE_PS : 0); // the CPU must recognize that this is a large page.

    if (pm == pm_current) invlpg(virt);
    return NGS_OK;
}

ngstatus_t mmu_pm_arch_activate(pagemap_t *pm) {
    if (!pm || !pm->ptr) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&pm->spinlock);

    load_cr3((uintptr_t)physptr(pm->ptr));
    return NGS_OK;
}

ngstatus_t mmu_pm_postinit(pagemap_t *pm) {
    if (!pm || !pm->ptr) return NGS_INVALID_PARAMETER;

    if (pm_kernel == nullptr || pm_kernel->ptr == nullptr) 
        return NGS_OK; // we shouldn't fuck the kernel pagemap creation.

    scoped_spinlock_irqsr(&pm_kernel->spinlock);

    // copy the kernel PM's higher half into the new one.
    // kernel page table isolation can jump off a bridge
    // instead of killing the CPU.
    uint64_t *src = pm_kernel->ptr;
    uint64_t *dst = pm->ptr;
    for (int i = 256; i < 512; i++) dst[i] = src[i];

    return NGS_OK;
}