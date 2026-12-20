#include "amd64.h"
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/abort.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <stdint.h>

static ngstatus_t mmu_get_nextlvl(uint64_t *level, uint64_t entry, bool allocate, uint64_t **out) {
    if (!level || entry >= 512 || !out) return NGS_INVALID_PARAMETER;

    ngstatus_t status;

    *out = nullptr;
    if ((level[entry] & PTE_PRESENT) && (level[entry] & PTE_PS)) return NGS_ALREADY_EXISTS;
    if (level[entry] & PTE_PRESENT) {
        *out = hhdmptr((void *)(uintptr_t)(level[entry] & PTE_ADDRMASK));
        return NGS_OK;
    }

    if (!allocate) return NGS_NOT_FOUND;

    void *physical;
    if ((status = pmm_alloc_pages(1, &physical)) != NGS_OK) return status;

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

static uint64_t mmu_page_bytes(mmu_size_t size) {
    return size == size_1g ? PAGE_SIZE_1G : size == size_2m ? PAGE_SIZE_2M : PAGE_SIZE_4K;
}

ngstatus_t mmu_arch_unmap_single(pagemap_t *pm, uintptr_t virt, mmu_size_t size) {
    if (!pm || !pm->ptr) return NGS_INVALID_PARAMETER;

    if (virt % mmu_page_bytes(size)) return NGS_INVALID_PARAMETER;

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

ngstatus_t mmu_lookup(pagemap_t *pm, uintptr_t virt, uintptr_t *out_phys, mmap_prot_t *out_prot) {
    if (!pm || !pm->ptr || !out_phys || !out_prot) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&pm->spinlock);

    static const uint64_t level_bytes[] = { 0, PAGE_SIZE_1G, PAGE_SIZE_2M, PAGE_SIZE_4K };
    uint64_t indices[] = { PML4_ENTRY(virt), PML3_ENTRY(virt), PML2_ENTRY(virt), PML1_ENTRY(virt) };

    uint64_t *table = pm->ptr;
    uint64_t flags = PTE_WRITE | PTE_USER;
    bool no_exec = false;

    for (size_t level = 0; level < _Countof(indices); level++) {
        auto entry = table[indices[level]];
        if (!(entry & PTE_PRESENT)) return NGS_NOT_FOUND;

        flags &= entry;
        no_exec |= (entry & PTE_XD) != 0;

        auto leaf = level == _Countof(indices) - 1 || (level && (entry & PTE_PS));
        if (!leaf) {
            table = mmu_table_of(entry);
            continue;
        }

        auto page_bytes = level_bytes[level];
        *out_phys = (PTE_GETADDR(entry) & ~(page_bytes - 1)) | (virt & (page_bytes - 1));
        *out_prot = prot_read |
            (flags & PTE_WRITE ? prot_write : 0) |
            (flags & PTE_USER ? prot_user : 0) |
            (no_exec ? 0 : prot_exec);
        return NGS_OK;
    }

    return NGS_NOT_FOUND;
}

static ngstatus_t mmu_map_single_locked(pagemap_t *pm, uintptr_t virt, uintptr_t phys, mmap_prot_t prot, mmap_cache_t cache, mmu_size_t size, bool *replaced) {
    scoped_spinlock_irqsr(&pm->spinlock);

    ngstatus_t status;

    uint64_t *pte;
    if ((status = mmu_get_nextlvl(pm->ptr, PML4_ENTRY(virt), true, &pte)) != NGS_OK) return status;

    if (size != size_1g) {
        if ((status = mmu_get_nextlvl(pte, PML3_ENTRY(virt), true, &pte)) != NGS_OK) return status;
        if (size == size_4k && (status = mmu_get_nextlvl(pte, PML2_ENTRY(virt), true, &pte)) != NGS_OK) return status;
    }

    pte = &pte[size == size_1g ? PML3_ENTRY(virt) : size == size_2m ? PML2_ENTRY(virt) : PML1_ENTRY(virt)];

    // Replacing a page table with a large page would drop every mapping under it.
    if (size != size_4k && (*pte & PTE_PRESENT) && !(*pte & PTE_PS)) return NGS_ALREADY_EXISTS;

    *replaced = *pte & PTE_PRESENT;
    *pte = phys | mmu_prot_to_pte_flags(prot) | mmu_cache_to_pte_flags(cache, size) | (size != size_4k ? PTE_PS : 0);

    if (pm == pm_current) invlpg(virt);
    return NGS_OK;
}

ngstatus_t mmu_map_single(pagemap_t *pm, uintptr_t virt, uintptr_t phys, mmap_prot_t prot, mmap_cache_t cache, mmu_size_t size) {
    if (!pm || !pm->ptr || !virt || !(prot & prot_read)) return NGS_INVALID_PARAMETER;

    auto page_bytes = mmu_page_bytes(size);
    if (virt % page_bytes || phys % page_bytes || phys & ~PTE_ADDRMASK) return NGS_INVALID_PARAMETER;

    auto replaced = false;
    auto status = mmu_map_single_locked(pm, virt, phys, prot, cache, size, &replaced);
    if (status == NGS_OK && replaced) mmu_arch_invalidate_remote(virt, page_bytes);
    return status;
}

ngstatus_t mmu_pm_arch_activate(pagemap_t *pm) {
    if (!pm || !pm->ptr) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&pm->spinlock);

    load_cr3((uintptr_t)physptr(pm->ptr));
    return NGS_OK;
}

ngstatus_t mmu_pm_postinit(pagemap_t *pm) {
    if (!pm || !pm->ptr) return NGS_INVALID_PARAMETER;

    // Every kernel-half table exists up front, so that pagemaps copying them never miss one.
    if (pm_kernel == nullptr || pm_kernel->ptr == nullptr) {
        for (int i = 256; i < 512; i++) {
            uint64_t *table;
            auto status = mmu_get_nextlvl(pm->ptr, i, true, &table);
            if (status != NGS_OK) return status;
        }

        return NGS_OK;
    }

    scoped_spinlock_irqsr(&pm_kernel->spinlock);

    // kernel page table isolation can jump off a bridge
    // instead of killing the CPU.
    uint64_t *src = pm_kernel->ptr;
    uint64_t *dst = pm->ptr;
    for (int i = 256; i < 512; i++) dst[i] = src[i];

    return NGS_OK;
}
