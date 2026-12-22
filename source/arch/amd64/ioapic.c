#include "amd64.h"
#include <acpi.h>
#include <ng/align.h>
#include <ng/arch/amd64/apic.h>
#include <ng/dev/acpi.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/trap.h>
#include <stdbool.h>
#include <stddef.h>
#include <stddefer.h>
#include <stdint.h>

#define IOAPIC_REGSEL    0u
#define IOAPIC_IOWIN     4u
#define IOAPIC_REG_VER   0x01u
#define IOAPIC_REG_REDIR 0x10u
#define IOAPIC_MMIO_SIZE 0x20u
#define IOAPIC_MAX_PINS  120u

#define REDIR_POL_LOW    (1ull << 13)
#define REDIR_TRIG_LEVEL (1ull << 15)
#define REDIR_MASK       (1ull << 16)

typedef struct {
    uint8_t            id;
    uintptr_t          phys_base;
    volatile uint32_t *mmio;
    uint32_t           gsi_base;
    uint32_t           redir_count;
    spinlock_t         lock;
} ioapic_t;

static ioapic_t        *ioapics;
static size_t           ioapic_count;
static uint64_t         ioapics_pages;
static acpi_madt_iso_t *isos;
static size_t           iso_count;
static uint64_t         isos_pages;
static bool             ioapic_ready;

static uint32_t ioapic_read(ioapic_t *dev, uint8_t reg) {
    dev->mmio[IOAPIC_REGSEL] = reg;
    return dev->mmio[IOAPIC_IOWIN];
}

static void ioapic_write(ioapic_t *dev, uint8_t reg, uint32_t val) {
    dev->mmio[IOAPIC_REGSEL] = reg;
    dev->mmio[IOAPIC_IOWIN]  = val;
}

static void ioapic_write_redir(ioapic_t *dev, uint32_t pin, uint64_t val) {
    uint8_t reg = IOAPIC_REG_REDIR + pin * 2;

    ioapic_write(dev, reg, (uint32_t)(val | REDIR_MASK));
    ioapic_write(dev, reg + 1, (uint32_t)(val >> 32));
    ioapic_write(dev, reg, (uint32_t)val);
}

static ioapic_t *ioapic_for_gsi(uint32_t gsi) {
    for (size_t i = 0; i < ioapic_count; i++) {
        auto dev = &ioapics[i];
        if (gsi >= dev->gsi_base && gsi - dev->gsi_base < dev->redir_count) {
            return dev;
        }
    }

    return nullptr;
}

static void ioapic_free_tables() {
    for (size_t i = 0; i < ioapic_count; i++) {
        if (ioapics[i].mmio) mmu_unmap_mmio(ioapics[i].mmio, IOAPIC_MMIO_SIZE);
    }

    if (isos)    pmm_free_pages(physptr(isos), isos_pages);
    if (ioapics) pmm_free_pages(physptr(ioapics), ioapics_pages);

    ioapics      = nullptr;
    ioapic_count = 0;
    isos         = nullptr;
    iso_count    = 0;
}

// Checks the entries used here, and counts them.
static ngstatus_t ioapic_count_entries(const acpi_madt_t *madt,
                                       size_t *out_ioapics, size_t *out_isos) {
    if (madt->header.length < sizeof(*madt)) return NGS_CORRUPT;

    auto   entries   = (const uint8_t *)(madt + 1);
    auto   size      = madt->header.length - sizeof(*madt);
    size_t n_ioapics = 0;
    size_t n_isos    = 0;

    for (size_t offset = 0; offset < size;) {
        if (size - offset < sizeof(acpi_madt_entry_header_t)) {
            return NGS_CORRUPT;
        }

        auto entry = (const acpi_madt_entry_header_t *)(entries + offset);
        if (entry->length < sizeof(*entry) || entry->length > size - offset) {
            return NGS_CORRUPT;
        }

        if (entry->type == ACPI_MADT_TYPE_IO_APIC) {
            if (entry->length < sizeof(acpi_madt_io_apic_t)) return NGS_CORRUPT;
            n_ioapics++;
        } else if (entry->type == ACPI_MADT_TYPE_INTERRUPT_SOURCE_OVERRIDE) {
            if (entry->length < sizeof(acpi_madt_iso_t)) return NGS_CORRUPT;
            n_isos++;
        }

        offset += entry->length;
    }

    *out_ioapics = n_ioapics;
    *out_isos    = n_isos;
    return NGS_OK;
}

static ngstatus_t ioapic_alloc_table(size_t size, void **out_table,
                                     uint64_t *out_pages) {
    auto pages = PMM_BYTES_TO_PAGES(size);

    void *physical;
    auto status = pmm_alloc_pages(pages, &physical);
    if (status != NGS_OK) return status;

    *out_table = hhdmptr(physical);
    *out_pages = pages;
    return NGS_OK;
}

static ngstatus_t ioapic_parse_madt(const acpi_madt_t *madt) {
    size_t n_ioapics, n_isos;
    auto status = ioapic_count_entries(madt, &n_ioapics, &n_isos);
    if (status != NGS_OK) return status;
    if (!n_ioapics) return NGS_NOT_FOUND;

    status = ioapic_alloc_table(n_ioapics * sizeof(*ioapics), (void **)&ioapics,
                                &ioapics_pages);
    if (status != NGS_OK) return status;

    if (n_isos) {
        status = ioapic_alloc_table(n_isos * sizeof(*isos), (void **)&isos,
                                    &isos_pages);
        if (status != NGS_OK) return status;
    }

    auto end = (const uint8_t *)madt + madt->header.length;
    for (auto p = (const uint8_t *)(madt + 1); p < end;) {
        auto entry = (const acpi_madt_entry_header_t *)p;

        if (entry->type == ACPI_MADT_TYPE_IO_APIC) {
            auto src = (const acpi_madt_io_apic_t *)entry;
            ioapics[ioapic_count++] = (ioapic_t) {
                .id        = src->ioapic_id,
                .phys_base = src->ioapic_address,
                .gsi_base  = src->gsi_base,
                .lock      = SPINLOCK_INIT,
            };
        } else if (entry->type == ACPI_MADT_TYPE_INTERRUPT_SOURCE_OVERRIDE) {
            isos[iso_count++] = *(const acpi_madt_iso_t *)entry;
        }

        p += entry->length;
    }

    return NGS_OK;
}

static bool ioapic_overlaps(const ioapic_t *a, const ioapic_t *b) {
    return a->gsi_base < (uint64_t)b->gsi_base + b->redir_count &&
           b->gsi_base < (uint64_t)a->gsi_base + a->redir_count;
}

static ngstatus_t ioapic_start(size_t index) {
    auto dev = &ioapics[index];

    volatile void *mmio;
    auto status = mmu_map_mmio(dev->phys_base, IOAPIC_MMIO_SIZE, &mmio);
    if (status != NGS_OK) return status;

    dev->mmio        = mmio;
    dev->redir_count = ((ioapic_read(dev, IOAPIC_REG_VER) >> 16) & 0xFFu) + 1;
    if (dev->redir_count > IOAPIC_MAX_PINS) return NGS_CORRUPT;

    for (size_t i = 0; i < index; i++) {
        if (ioapic_overlaps(dev, &ioapics[i])) return NGS_CORRUPT;
    }

    for (uint32_t pin = 0; pin < dev->redir_count; pin++) {
        ioapic_write_redir(dev, pin, REDIR_MASK);
    }

    return NGS_OK;
}

static ngstatus_t ioapic_set_gsi_mask(uint32_t gsi, bool masked) {
    if (!ioapic_ready) return NGS_NOT_INITIALIZED;

    auto dev = ioapic_for_gsi(gsi);
    if (!dev) return NGS_NOT_FOUND;

    uint8_t reg = IOAPIC_REG_REDIR + (gsi - dev->gsi_base) * 2;
    scoped_spinlock_irqsr(&dev->lock);

    auto low = ioapic_read(dev, reg) & ~(uint32_t)REDIR_MASK;
    ioapic_write(dev, reg, masked ? low | (uint32_t)REDIR_MASK : low);
    return NGS_OK;
}

static ngstatus_t ioapic_set_irq_mask(uint8_t irq, bool masked) {
    uint32_t gsi;
    uint16_t flags;
    auto status = ioapic_irq_to_gsi(irq, &gsi, &flags);
    if (status != NGS_OK) return status;

    return ioapic_set_gsi_mask(gsi, masked);
}

ngstatus_t ioapic_init() {
    if (ioapic_ready) return NGS_OK;

    const acpi_sdt_header_t *header;
    auto status = acpi_get_table("APIC", &header);
    if (status != NGS_OK) return status;

    auto madt = (const acpi_madt_t *)header;
    if (madt->flags & ACPI_MADT_FLAG_PCAT_COMPAT) pic_disable();

    defer { if (!ioapic_ready) ioapic_free_tables(); }

    status = ioapic_parse_madt(madt);
    if (status != NGS_OK) return status;

    for (size_t i = 0; i < ioapic_count; i++) {
        status = ioapic_start(i);
        if (status != NGS_OK) return status;
    }

    ioapic_ready = true;
    return NGS_OK;
}

ngstatus_t ioapic_irq_to_gsi(uint8_t irq, uint32_t *out_gsi,
                             uint16_t *out_flags) {
    if (!out_gsi || !out_flags) return NGS_INVALID_PARAMETER;
    if (!ioapic_ready) return NGS_NOT_INITIALIZED;

    uint32_t gsi   = irq;
    uint16_t flags = ACPI_MADT_INTI_POLARITY_HIGH | ACPI_MADT_INTI_TRIGGER_EDGE;

    for (size_t i = 0; i < iso_count; i++) {
        if (isos[i].bus != 0 || isos[i].source != irq) continue;

        gsi   = isos[i].gsi;
        flags = isos[i].flags;
        break;
    }

    if (!ioapic_for_gsi(gsi)) return NGS_NOT_FOUND;

    *out_gsi   = gsi;
    *out_flags = flags;
    return NGS_OK;
}

ngstatus_t ioapic_route_gsi(uint32_t gsi, uint8_t vector, uint32_t dest_apic_id,
                            uint16_t flags, bool masked) {
    if (!ioapic_ready) return NGS_NOT_INITIALIZED;
    if (vector < 0x20 || vector == TRAP_VECTOR_SPURIOUS ||
        dest_apic_id > 0xFFu) {
        return NGS_INVALID_PARAMETER;
    }

    auto pol  = flags & ACPI_MADT_INTI_POLARITY_MASK;
    auto trig = flags & ACPI_MADT_INTI_TRIGGER_MASK;
    if (pol == 0x02u || trig == 0x08u) return NGS_INVALID_PARAMETER;

    auto dev = ioapic_for_gsi(gsi);
    if (!dev) return NGS_NOT_FOUND;

    uint64_t entry = vector | ((uint64_t)dest_apic_id << 56);
    if (pol == ACPI_MADT_INTI_POLARITY_LOW)   entry |= REDIR_POL_LOW;
    if (trig == ACPI_MADT_INTI_TRIGGER_LEVEL) entry |= REDIR_TRIG_LEVEL;
    if (masked)                               entry |= REDIR_MASK;

    scoped_spinlock_irqsr(&dev->lock);
    ioapic_write_redir(dev, gsi - dev->gsi_base, entry);
    return NGS_OK;
}

ngstatus_t ioapic_route_irq(uint8_t irq, uint8_t vector, uint32_t dest_apic_id,
                            bool masked) {
    uint32_t gsi;
    uint16_t flags;
    auto status = ioapic_irq_to_gsi(irq, &gsi, &flags);
    if (status != NGS_OK) return status;

    return ioapic_route_gsi(gsi, vector, dest_apic_id, flags, masked);
}

ngstatus_t ioapic_mask_gsi(uint32_t gsi) {
    return ioapic_set_gsi_mask(gsi, true);
}

ngstatus_t ioapic_unmask_gsi(uint32_t gsi) {
    return ioapic_set_gsi_mask(gsi, false);
}

ngstatus_t ioapic_mask_irq(uint8_t irq) {
    return ioapic_set_irq_mask(irq, true);
}

ngstatus_t ioapic_unmask_irq(uint8_t irq) {
    return ioapic_set_irq_mask(irq, false);
}
