#pragma once

#include <ng/align.h>
#include <ng/mm/mmu.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PMM_PAGE_SIZE 4096
#define PMM_UNIT_SIZE 256
#define PMM_UNITS_PER_PAGE (PMM_PAGE_SIZE / PMM_UNIT_SIZE)

#define PMM_BYTES_TO_UNITS(bytes) div_round_up((uint64_t)(bytes), PMM_UNIT_SIZE)
#define PMM_PAGES_TO_UNITS(pages)  ((uint64_t)(pages) * PMM_UNITS_PER_PAGE)
#define PMM_BYTES_TO_PAGES(bytes) div_round_up((uint64_t)(bytes), PMM_PAGE_SIZE)
#define PMM_UNITS_TO_BYTES(units)  ((uint64_t)(units) * PMM_UNIT_SIZE)

extern uint64_t hhdm_offset;

ngstatus_t pmm_init();
ngstatus_t pmm_map_hhdm(pagemap_t *pm);

/*
 * Allocate units of PMM_UNIT_SIZE bytes. The returned physical address is
 * written to *out_addr and is aligned to alignment units relative to unit 0.
 *
 * pmm_alloc() is the PMM_UNIT_SIZE-aligned form of pmm_alloc_align().
 *
 * pmm_free() must be called with the same unit count used for allocation.
 * The bitmap cannot infer the original allocation size; it validates
 * alignment, bounds, and that every unit in the range is allocated.
 */
ngstatus_t pmm_alloc_align(
    uint64_t units,
    uint64_t alignment,
    void **out_addr
);
ngstatus_t pmm_alloc(uint64_t units, void **out_addr);
ngstatus_t pmm_free(void *addr, uint64_t units);

ngstatus_t pmm_get_range(uint64_t *base, uint64_t *end);

#define pmm_alloc_bytes(bytes, out_addr)                                       \
    pmm_alloc(PMM_BYTES_TO_UNITS(bytes), (out_addr))
#define pmm_free_bytes(addr, bytes) pmm_free((addr), PMM_BYTES_TO_UNITS(bytes))

#define pmm_alloc_pages(pages, out_addr)                                       \
    ({                                                                         \
        uint64_t pmm_pages_ = (pages);                                         \
        void **pmm_out_addr_ = (out_addr);                                     \
        ngstatus_t pmm_status_;                                                \
                                                                               \
        if (!pmm_out_addr_)                                                    \
            pmm_status_ = NGS_INVALID_PARAMETER;                               \
        else if (!pmm_pages_ ||                                                \
                 pmm_pages_ > UINT64_MAX / PMM_UNITS_PER_PAGE) {               \
            *pmm_out_addr_ = nullptr;                                          \
            pmm_status_ = NGS_INVALID_PARAMETER;                               \
        } else                                                                 \
            pmm_status_ = pmm_alloc_align(                                     \
                PMM_PAGES_TO_UNITS(pmm_pages_),                                \
                PMM_UNITS_PER_PAGE,                                            \
                pmm_out_addr_                                                  \
            );                                                                 \
                                                                               \
        pmm_status_;                                                           \
    })

#define pmm_free_pages(addr, pages)                                            \
    ({                                                                         \
        void *pmm_addr_ = (addr);                                              \
        uint64_t pmm_pages_ = (pages);                                         \
        ngstatus_t pmm_status_;                                                \
                                                                               \
        if (!pmm_pages_ || pmm_pages_ > UINT64_MAX / PMM_UNITS_PER_PAGE)       \
            pmm_status_ = NGS_INVALID_PARAMETER;                               \
        else if (!pmm_addr_)                                                   \
            pmm_status_ = NGS_INVALID_PARAMETER;                               \
        else if ((uintptr_t)pmm_addr_ % PMM_PAGE_SIZE)                         \
            pmm_status_ = NGS_INVALID_PARAMETER;                               \
        else                                                                   \
            pmm_status_ = pmm_free(                                            \
                pmm_addr_, PMM_PAGES_TO_UNITS(pmm_pages_)                      \
            );                                                                 \
                                                                               \
        pmm_status_;                                                           \
    })

#define hhdm(addr) ((addr) < hhdm_offset  ? (addr) + hhdm_offset : (addr))
#define phys(addr) ((addr) >= hhdm_offset ? (addr) - hhdm_offset : (addr))
#define hhdmptr(ptr)                                                           \
    ((uintptr_t)(ptr) < hhdm_offset ? (void *)((uintptr_t)(ptr) + hhdm_offset) \
                                    : (ptr))
#define physptr(ptr)                                                           \
    ((uintptr_t)(ptr) >= hhdm_offset                                           \
         ? (void *)((uintptr_t)(ptr) - hhdm_offset)                            \
         : (ptr))
