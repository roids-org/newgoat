#include "amd64.h"
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/abort.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <stdint.h>

typedef struct {
    uint64_t *entry;
    int       level;
    bool      write;
    bool      user;
    bool      no_exec;
} mmu_walk_t;

static bool mmu_is_canonical(uintptr_t virt) {
    auto high = (int64_t)virt >> 47;
    return high == 0 || high == -1;
}

static bool mmu_is_kernel_half(uintptr_t virt) {
    return virt >> 63;
}

// The kernel half's tables are shared by every pagemap, so they all use
// pm_kernel's lock.
static spinlock_t *mmu_lock_for(pagemap_t *pm, uintptr_t virt) {
    return mmu_is_kernel_half(virt) && pm_kernel ? &pm_kernel->spinlock
                                                 : &pm->spinlock;
}

static uint64_t mmu_index(uintptr_t virt, int level) {
    return (virt >> (12 + 9 * (level - 1))) & 0x1FF;
}

static uint64_t mmu_level_bytes(int level) {
    return 1ull << (12 + 9 * (level - 1));
}

static int mmu_size_level(mmu_size_t size) {
    return size == size_1g ? 3 : size == size_2m ? 2 : 1;
}

static uint64_t *mmu_table_of(uint64_t entry) {
    return hhdmptr((void *)(uintptr_t)PTE_GETADDR(entry));
}

static ngstatus_t mmu_new_table(uint64_t *entry, bool user) {
    void *physical;
    auto status = pmm_alloc_pages(1, &physical);
    if (status != NGS_OK) return status;

    memset(hhdmptr(physical), 0, PMM_PAGE_SIZE);
    *entry = (uintptr_t)physical | PTE_PRESENT | PTE_WRITE |
             (user ? PTE_USER : 0);
    return NGS_OK;
}

static ngstatus_t mmu_walk(pagemap_t *pm, uintptr_t virt, int target,
                           bool allocate, mmu_walk_t *out) {
    if (!mmu_is_canonical(virt)) return NGS_INVALID_PARAMETER;

    *out = (mmu_walk_t){ .write = true, .user = true };
    uint64_t *table = pm->ptr;

    for (auto level = 4; ; level--) {
        auto entry = &table[mmu_index(virt, level)];
        out->entry = entry;
        out->level = level;

        if (*entry & PTE_PRESENT) {
            out->write &= (*entry & PTE_WRITE) != 0;
            out->user &= (*entry & PTE_USER) != 0;
            out->no_exec |= (*entry & PTE_XD) != 0;
        }

        if (level == target) return NGS_OK;

        if (!(*entry & PTE_PRESENT)) {
            if (!allocate) return NGS_NOT_FOUND;

            auto status = mmu_new_table(entry, !mmu_is_kernel_half(virt));
            if (status != NGS_OK) return status;
        } else if (*entry & PTE_PS) return NGS_OK;

        table = mmu_table_of(*entry);
    }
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
        case cache_write_combining:
            flags |= (large ? PTE_PAT_LARGE : PTE_PAT);
            break;
    }

    return flags;
}

ngstatus_t mmu_arch_map_single(pagemap_t *pm,
    uintptr_t virt,
    uintptr_t phys,
    mmap_prot_t prot,
    mmap_cache_t cache,
    mmu_size_t size,
    bool *out_replaced) {

    if (!pm || !pm->ptr || !out_replaced || phys & ~PTE_ADDRMASK)
        return NGS_INVALID_PARAMETER;

    auto lock = mmu_lock_for(pm, virt);
    scoped_spinlock_irqsr(lock);

    *out_replaced = false;
    auto target = mmu_size_level(size);

    mmu_walk_t walk;
    auto status = mmu_walk(pm, virt, target, true, &walk);

    if (status != NGS_OK)
        return status;

    if (walk.level != target)
        return NGS_ALREADY_EXISTS;

    if (target > 1 && (*walk.entry & PTE_PRESENT) && !(*walk.entry & PTE_PS))
        return NGS_ALREADY_EXISTS;

    *out_replaced = *walk.entry & PTE_PRESENT;
    *walk.entry =
        phys
        | mmu_prot_to_pte_flags(prot)
        | mmu_cache_to_pte_flags(cache, size)
        | (target > 1 ? PTE_PS : 0);

    invlpg(virt);
    return NGS_OK;
}

ngstatus_t mmu_arch_unmap_single(pagemap_t *pm, uintptr_t virt,
                                 mmu_size_t size) {
    if (!pm || !pm->ptr || virt % mmu_page_bytes(size)) {
        return NGS_INVALID_PARAMETER;
    }

    auto target = mmu_size_level(size);
    auto lock = mmu_lock_for(pm, virt);
    scoped_spinlock_irqsr(lock);

    mmu_walk_t walk;
    auto status = mmu_walk(pm, virt, target, false, &walk);
    if (status != NGS_OK) return status;
    if (walk.level != target) return NGS_UNSUPPORTED;

    if (!(*walk.entry & PTE_PRESENT)) return NGS_NOT_FOUND;
    if (target > 1 && !(*walk.entry & PTE_PS)) return NGS_NOT_FOUND;

    *walk.entry = 0;

    invlpg(virt);
    return NGS_OK;
}

ngstatus_t mmu_lookup(pagemap_t *pm, uintptr_t virt, uintptr_t *out_phys,
                      mmap_prot_t *out_prot) {
    if (!pm || !pm->ptr || !out_phys || !out_prot) return NGS_INVALID_PARAMETER;

    auto lock = mmu_lock_for(pm, virt);
    scoped_spinlock_irqsr(lock);

    mmu_walk_t walk;
    auto status = mmu_walk(pm, virt, 1, false, &walk);

    if (status != NGS_OK)
        return status;

    if (!(*walk.entry & PTE_PRESENT))
        return NGS_NOT_FOUND;

    auto page_bytes = mmu_level_bytes(walk.level);
    *out_phys = (PTE_GETADDR(*walk.entry) & ~(page_bytes - 1)) |
                (virt & (page_bytes - 1));
    *out_prot = prot_read |
        (walk.write ? prot_write : 0) |
        (walk.user ? prot_user : 0) |
        (walk.no_exec ? 0 : prot_exec);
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

    uint64_t *dst = pm->ptr;

    // Every kernel-half table exists up front, so that pagemaps copying them
    // never miss one.
    if (pm_kernel == nullptr || pm_kernel->ptr == nullptr) {
        for (int i = 256; i < 512; i++) {
            auto status = mmu_new_table(&dst[i], false);
            if (status != NGS_OK) return status;
        }

        return NGS_OK;
    }

    scoped_spinlock_irqsr(&pm_kernel->spinlock);

    // kernel page table isolation can jump off a bridge
    // instead of killing the CPU.
    uint64_t *src = pm_kernel->ptr;
    for (int i = 256; i < 512; i++) dst[i] = src[i];

    return NGS_OK;
}

static void mmu_pm_destroy_lvl(uint64_t *table, int level) {
    int count = level == 4 ? 256 : 512;

    for (int i = 0; i < count; i++) {
        uint64_t entry = table[i];
        if (!(entry & PTE_PRESENT) || (entry & PTE_PS)) continue;

        if (level > 2)
            mmu_pm_destroy_lvl((void*)hhdm(PTE_GETADDR(entry)),
                level - 1);

        pmm_free_pages((void *)PTE_GETADDR(entry), 1);
    }
}

// The pagemap must not be loaded on any HART: freed tables could otherwise
// still be walked.
ngstatus_t mmu_pm_destroy(pagemap_t *pm) {
    if (!pm || !pm->ptr || pm == pm_kernel) return NGS_INVALID_PARAMETER;

    // The lock lives in the pagemap itself, so it must be dropped before the
    // pagemap is freed.
    {
        scoped_spinlock_irqsr(&pm->spinlock);
        mmu_pm_destroy_lvl(pm->ptr, 4);
    }

    pmm_free_pages(physptr(pm->ptr), 1);
    pmm_free_pages(physptr(pm), 1);
    return NGS_OK;
}
