#include <limine.h>
#include <ng/align.h>
#include <ng/log.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/module.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/util/bitmap.h>
#include <stdbool.h>
#include <stddef.h>
#include <stddefer.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/mm/pmm"

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0,
};

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0,
};

uint64_t hhdm_offset;

static bitmap_t pmm_bitmap;
static uint64_t next_unit;
static bool pmm_ready;
static uint64_t physical_range_base;
static uint64_t physical_range_end;

static spinlock_t pmm_spinlock;

ngstatus_t pmm_alloc_align(
    uint64_t units,
    uint64_t alignment,
    void **out_addr
) {
    if (!out_addr || !alignment || !units) return NGS_INVALID_PARAMETER;
    *out_addr = nullptr;

    scoped_spinlock_irqsr(&pmm_spinlock);
    if (!pmm_ready) return NGS_NOT_INITIALIZED;
    if (units > pmm_bitmap.bit_count) return NGS_OUT_OF_MEMORY;

    uint64_t first = bitmap_find_run(
        &pmm_bitmap, next_unit, units, alignment, false
    );
    if (first == BITMAP_NO_BIT) return NGS_OUT_OF_MEMORY;

    uint64_t end = first + units;
    bitmap_set_range(&pmm_bitmap, first, end, true);

    next_unit = end;
    if (!next_unit || next_unit >= pmm_bitmap.bit_count) next_unit = 1;

    *out_addr = (void *)(first * PMM_UNIT_SIZE);
    return NGS_OK;
}

ngstatus_t pmm_init() {
    if (pmm_ready) return NGS_OK;
    pmm_ready = false;
    spinlock_init(&pmm_spinlock);

    if (!memmap_request.response || !hhdm_request.response) {
        klerrr("This fucking Limine didn't pass ANY HHDM OFFSET OR "
               "MEMMAP!!!!!!! DO YOUR GODDAMN JOB LIMINE!");
        return NGS_EXPECTATION_FAILED;
    }

    hhdm_offset = hhdm_request.response->offset;

    physical_range_base = UINT64_MAX;
    physical_range_end = 0;

    for (uint64_t i = 0; i < memmap_request.response->entry_count; i++) {
        const struct limine_memmap_entry *entry =
            memmap_request.response->entries[i];

        if (!entry->length || entry->base > UINT64_MAX - entry->length) {
            continue;
        }

        if (entry->base < physical_range_base) {
            physical_range_base = entry->base;
        }

        uint64_t end = entry->base + entry->length;
        if (end > physical_range_end) physical_range_end = end;
    }

    if (physical_range_base == UINT64_MAX || !physical_range_end) {
        klerrr("Invalid physical memory map.");
        return NGS_INVALID_PARAMETER;
    }

    struct limine_memmap_entry *largest = nullptr;
    uint64_t total_usable = 0;
    uint64_t highest_usable_end = 0;

    for (uint64_t i = 0; i < memmap_request.response->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap_request.response->entries[i];

        if (entry->type != LIMINE_MEMMAP_USABLE) continue;
        if (!entry->length || entry->base > UINT64_MAX - entry->length) {
            continue;
        }

        uint64_t entry_end = entry->base + entry->length;

        if (total_usable > UINT64_MAX - entry->length) {
            klerrr("Usable physical memory size overflow.");
            return NGS_INVALID_PARAMETER;
        }

        total_usable += entry->length;
        if (entry_end > highest_usable_end) highest_usable_end = entry_end;
        if (!largest || entry->length > largest->length) largest = entry;
    }

    if (!largest || !highest_usable_end) {
        klerrr("No usable physical memory found.");
        return NGS_NO_USABLE_MEMORY;
    }

    if (highest_usable_end > UINT64_MAX - (PMM_UNIT_SIZE - 1)) {
        klerrr("Usable physical memory is too large for the PMM.");
        return NGS_INVALID_PARAMETER;
    }

    uint64_t total_units = div_round_up(highest_usable_end, PMM_UNIT_SIZE);
    if (!total_units) {
        klerrr("No addressable physical memory units found.");
        return NGS_NO_USABLE_MEMORY;
    }

    uint64_t bitmap_bytes = bitmap_size(total_units);
    uint64_t bitmap_storage = align_up(bitmap_bytes, PMM_UNIT_SIZE);

    uint64_t largest_end = largest->base + largest->length;
    uint64_t metadata_start = align_up(largest->base, PMM_UNIT_SIZE);

    if (metadata_start >= largest_end ||
        bitmap_storage > largest_end - metadata_start) {
        klerrr("Not enough usable memory for the PMM bitmap.");
        return NGS_OUT_OF_MEMORY;
    }

    pmm_bitmap.words = (uint64_t *)hhdm(metadata_start);
    pmm_bitmap.bit_count = total_units;
    bitmap_set_all(&pmm_bitmap, true);

    for (uint64_t i = 0; i < memmap_request.response->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap_request.response->entries[i];

        if (entry->type != LIMINE_MEMMAP_USABLE) continue;
        if (!entry->length || entry->base > UINT64_MAX - entry->length) {
            continue;
        }

        uint64_t entry_end = entry->base + entry->length;
        uint64_t start_phys = align_up(entry->base, PMM_UNIT_SIZE);
        uint64_t end_phys = align_down(entry_end, PMM_UNIT_SIZE);

        if (start_phys >= entry_end || end_phys <= start_phys) continue;

        uint64_t start_unit = start_phys / PMM_UNIT_SIZE;
        uint64_t end_unit = end_phys / PMM_UNIT_SIZE;
        if (end_unit > pmm_bitmap.bit_count) end_unit = pmm_bitmap.bit_count;

        bitmap_set_range(&pmm_bitmap, start_unit, end_unit, false);
    }

    bitmap_set(&pmm_bitmap, 0, true);

    uint64_t metadata_start_unit = metadata_start / PMM_UNIT_SIZE;
    uint64_t metadata_end_unit = (metadata_start + bitmap_storage) /
                                 PMM_UNIT_SIZE;
    bitmap_set_range(&pmm_bitmap, metadata_start_unit, metadata_end_unit, true);

    next_unit = 1;
    pmm_ready = true;

    klinfo("Physical memory: %llu MiB usable, %llu KiB bitmap.",
        (unsigned long long)(total_usable / (1024 * 1024)),
        (unsigned long long)div_round_up(bitmap_storage, 1024));

    return NGS_OK;
}

ngstatus_t pmm_alloc(uint64_t units, void **out_addr) {
    return pmm_alloc_align(units, 1, out_addr);
}

ngstatus_t pmm_free(void *addr, uint64_t units) {
    if (!addr || !units) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&pmm_spinlock);
    if (!pmm_ready) return NGS_NOT_INITIALIZED;
    if (units > pmm_bitmap.bit_count) return NGS_INVALID_PARAMETER;

    uint64_t phys = (uint64_t)(uintptr_t)addr;
    if (phys % PMM_UNIT_SIZE) return NGS_INVALID_PARAMETER;

    uint64_t start = phys / PMM_UNIT_SIZE;
    if (start > pmm_bitmap.bit_count - units) return NGS_INVALID_PARAMETER;

    uint64_t end = start + units;
    if (!bitmap_range_is(&pmm_bitmap, start, end, true)) {
        return NGS_NOT_ALLOCATED;
    }

    bitmap_set_range(&pmm_bitmap, start, end, false);

    if (start < next_unit) next_unit = start;
    return NGS_OK;
}

ngstatus_t pmm_map_hhdm(pagemap_t *pm) {
    if (!pm) return NGS_INVALID_PARAMETER;
    if (!pmm_ready) return NGS_NOT_INITIALIZED;
    if (!memmap_request.response) return NGS_EXPECTATION_FAILED;

    for (uint64_t i = 0; i < memmap_request.response->entry_count; i++) {
        const struct limine_memmap_entry *entry =
            memmap_request.response->entries[i];
        if (!entry->length || entry->type == LIMINE_MEMMAP_BAD_MEMORY) continue;
        if (entry->base > UINT64_MAX - entry->length) {
            return NGS_INVALID_PARAMETER;
        }

        uint64_t start = align_down(entry->base, PMM_PAGE_SIZE);
        uint64_t end = entry->base + entry->length;
        if (end > UINT64_MAX - (PMM_PAGE_SIZE - 1)) {
            return NGS_INVALID_PARAMETER;
        }

        end = align_up(end, PMM_PAGE_SIZE);
        if (end <= start) continue;

        if (hhdm_offset > UINT64_MAX - start || end - start > SIZE_MAX) {
            return NGS_INVALID_PARAMETER;
        }

        uintptr_t virt = hhdm_offset + start;
        ngstatus_t map_status = mmu_map_region(
            pm, virt, start, prot_read | prot_write, cache_default,
            end - start);
        if (map_status != NGS_OK) return map_status;
    }

    return NGS_OK;
}

ngstatus_t pmm_get_range(uint64_t *base, uint64_t *end) {
    if (!pmm_ready) return NGS_NOT_INITIALIZED;

    if (base) *base = physical_range_base;

    if (end) *end = physical_range_end;

    return NGS_OK;
}

NG_EXPORT(hhdm_offset);
NG_EXPORT(pmm_alloc_align);
NG_EXPORT(pmm_free);
