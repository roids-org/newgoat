#include <acpi.h>
#include <ng/dev/acpi.h>
#include <ng/dev/hpet.h>
#include <ng/log.h>
#include <ng/mm/mmu.h>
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

#define HPET_BLOCK_SIZE 0x400u

#define HPET_CAP_COUNT_SIZE (1u << 13)
#define HPET_CONFIG_ENABLE  (1u << 0)

#define HPET_FS_PER_SEC    1'000'000'000'000'000ull
#define HPET_MAX_PERIOD_FS 0x05F5'E100u

#define HPET_RATING 100

static volatile uint8_t *hpet_mmio;
static uint64_t          hpet_extended;
static spinlock_t        hpet_extend_lock = SPINLOCK_INIT;
static time_event_t      hpet_keepalive;
static uint64_t          hpet_keepalive_period;

static time_counter_t hpet_counter = {
    .name   = "HPET",
    .rating = HPET_RATING,
};

static uint32_t hpet_read32(uint32_t reg) {
    return *(volatile uint32_t *)(hpet_mmio + reg);
}

static void hpet_write32(uint32_t reg, uint32_t value) {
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

static void hpet_schedule_keepalive() {
    // Reading the clock is what extends the counter.
    auto now    = time_since_boot();
    auto status = time_event_schedule(&hpet_keepalive,
                                      now + hpet_keepalive_period);
    if (status != NGS_OK) {
        klerrr("Couldn't schedule the counter extension: %s",
               ngstatus_string(status));
    }
}

static void hpet_keepalive_fired(time_event_t *, void *) {
    hpet_schedule_keepalive();
}

// The 32-bit counter must be read at least once per wrap, so it is read every
// half wrap.
static void hpet_events_ready() {
    auto mult = time_mult(hpet_counter.frequency, TIME_NS_PER_SEC);

    hpet_keepalive_period   = time_scale(1ull << 31, mult);
    hpet_keepalive.callback = hpet_keepalive_fired;

    hpet_schedule_keepalive();
}

static ngstatus_t hpet_start() {
    auto cap    = hpet_read32(HPET_REG_CAP_LOW);
    auto period = hpet_read32(HPET_REG_CAP_HIGH);
    if (!period || period > HPET_MAX_PERIOD_FS) return NGS_CORRUPT;

    bool wide = cap & HPET_CAP_COUNT_SIZE;

    hpet_counter.frequency = HPET_FS_PER_SEC / period;
    hpet_counter.read      = wide ? hpet_read_counter64 : hpet_read_counter32;
    if (!wide) hpet_counter.events_ready = hpet_events_ready;

    hpet_write32(HPET_REG_CONFIG,
                 hpet_read32(HPET_REG_CONFIG) | HPET_CONFIG_ENABLE);

    klinfo("%u-bit counter at %llu Hz", wide ? 64 : 32, hpet_counter.frequency);
    return time_register_counter(&hpet_counter);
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

    volatile void *mmio;
    status = mmu_map_mmio(table->base_address.address, HPET_BLOCK_SIZE, &mmio);
    if (status != NGS_OK) return status;

    hpet_mmio = mmio;
    status = hpet_start();
    if (status != NGS_OK) {
        hpet_mmio = nullptr;
        mmu_unmap_mmio(mmio, HPET_BLOCK_SIZE);
    }

    return status;
}
