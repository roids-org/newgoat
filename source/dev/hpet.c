#include <acpi.h>
#include <ng/dev/acpi.h>
#include <ng/dev/hpet.h>
#include <ng/log.h>
#include <ng/mm/mmu.h>
#include <ng/mm/vaa.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include <stdbool.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/dev/hpet"

#define HPET_REG_CAP_LOW      0x000u
#define HPET_REG_CAP_HIGH     0x004u
#define HPET_REG_CONFIG       0x010u
#define HPET_REG_COUNTER_LOW  0x0F0u
#define HPET_REG_COUNTER_HIGH 0x0F4u

#define HPET_BLOCK_SIZE       0x400u

#define HPET_CAP_COUNT_SIZE   (1u << 13)
#define HPET_CONFIG_ENABLE    (1u << 0)

#define HPET_FS_PER_SEC       1'000'000'000'000'000ull
#define HPET_MAX_PERIOD_FS    0x05F5'E100u

#define HPET_RATING           100

static volatile uint8_t *hpet_mmio;
static uint64_t          hpet_extended;
static spinlock_t        hpet_extend_lock;
static time_event_t      hpet_keepalive;
static uint64_t          hpet_keepalive_period;

static time_counter_t hpet_counter = {
    .name   = "HPET",
    .rating = HPET_RATING,
};

static inline uint32_t hpet_read32(uint32_t reg) {
    return *(volatile uint32_t *)(hpet_mmio + reg);
}

static inline void hpet_write32(uint32_t reg, uint32_t value) {
    *(volatile uint32_t *)(hpet_mmio + reg) = value;
}

// Some platforms split 64-bit reads in two, so the high half is re-read to
// catch a rollover (HPET 1.0a, 2.4.7).
static uint64_t hpet_read_counter64() {
    uint32_t high, low;

    do {
        high = hpet_read32(HPET_REG_COUNTER_HIGH);
        low  = hpet_read32(HPET_REG_COUNTER_LOW);
    } while (high != hpet_read32(HPET_REG_COUNTER_HIGH));

    return ((uint64_t)high << 32) | low;
}

static uint64_t hpet_read_counter32() {
    scoped_spinlock_irqsr(&hpet_extend_lock);

    uint32_t now = hpet_read32(HPET_REG_COUNTER_LOW);
    if (now < (uint32_t)hpet_extended) hpet_extended += 1ull << 32;
    hpet_extended = (hpet_extended & ~0xFFFF'FFFFull) | now;

    return hpet_extended;
}

static void hpet_keepalive_fired(time_event_t *event, void *ctx) {
    (void)ctx;

    // Reading the clock is what extends the counter.
    uint64_t now = time_since_boot();

    auto status = time_event_schedule(event, now + hpet_keepalive_period);
    if (status != NGS_OK) {
        klerrr("Couldn't reschedule the counter extension: %s",
               ngstatus_string(status));
    }
}

// The 32-bit counter must be read at least once per wrap, so it is read every
// half wrap.
static void hpet_events_ready() {
    hpet_keepalive_period = time_scale(
        1ull << 31, time_mult(hpet_counter.frequency, TIME_NS_PER_SEC));
    hpet_keepalive.callback = hpet_keepalive_fired;

    auto status = time_event_schedule(
        &hpet_keepalive, time_since_boot() + hpet_keepalive_period);
    if (status != NGS_OK) {
        klerrr("Couldn't schedule the counter extension: %s",
               ngstatus_string(status));
    }
}

static ngstatus_t hpet_map(uintptr_t phys) {
    uintptr_t phys_page = phys & ~(PAGE_SIZE_4K - 1);
    uintptr_t offset = phys & (PAGE_SIZE_4K - 1);
    size_t size = (offset + HPET_BLOCK_SIZE + PAGE_SIZE_4K - 1) &
                  ~(PAGE_SIZE_4K - 1);

    void *virt = nullptr;
    auto status = vaa_alloc(vaa_kernel_ctx, size, &virt);
    if (status != NGS_OK) return status;

    for (size_t done = 0; done < size; done += PAGE_SIZE_4K) {
        status = mmu_map_single(
            pm_kernel,
            (uintptr_t)virt + done,
            phys_page + done,
            prot_read | prot_write,
            cache_uncached,
            size_4k
        );
        if (status != NGS_OK) {
            for (size_t undone = 0; undone < done; undone += PAGE_SIZE_4K) {
                mmu_unmap_single(pm_kernel, (uintptr_t)virt + undone, size_4k);
            }
            vaa_free(vaa_kernel_ctx, virt, size);
            return status;
        }
    }

    hpet_mmio = (volatile uint8_t *)virt + offset;
    return NGS_OK;
}

ngstatus_t hpet_init() {
    if (hpet_mmio) return NGS_OK;

    const acpi_sdt_header_t *header;
    auto status = acpi_get_table("HPET", &header);
    if (status != NGS_OK) return status;
    if (header->length < sizeof(acpi_hpet_t)) return NGS_CORRUPT;

    auto table = (const acpi_hpet_t *)header;
    if (table->base_address.address_space_id != ACPI_GAS_SYSTEM_MEMORY ||
        !table->base_address.address) {
        return NGS_UNSUPPORTED;
    }

    status = hpet_map(table->base_address.address);
    if (status != NGS_OK) return status;

    uint32_t cap = hpet_read32(HPET_REG_CAP_LOW);
    uint32_t period = hpet_read32(HPET_REG_CAP_HIGH);
    if (!period || period > HPET_MAX_PERIOD_FS) return NGS_CORRUPT;

    bool wide = cap & HPET_CAP_COUNT_SIZE;
    hpet_counter.frequency = HPET_FS_PER_SEC / period;

    if (wide) hpet_counter.read = hpet_read_counter64;
    else {
        spinlock_init(&hpet_extend_lock);
        hpet_counter.read = hpet_read_counter32;
        hpet_counter.events_ready = hpet_events_ready;
    }

    hpet_write32(HPET_REG_CONFIG,
                 hpet_read32(HPET_REG_CONFIG) | HPET_CONFIG_ENABLE);

    klinfo("%u-bit counter at %llu Hz", wide ? 64 : 32, hpet_counter.frequency);
    return time_register_counter(&hpet_counter);
}
