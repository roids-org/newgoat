#include "amd64.h"
#include <acpi.h>
#include <ng/arch/amd64/apic.h>
#include <ng/dev/acpi.h>
#include <ng/log.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/trap.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/ioapic"

#define IOAPIC_REGSEL    0u
#define IOAPIC_IOWIN     4u
#define IOAPIC_REG_VER   0x01u
#define IOAPIC_REG_REDIR 0x10u
#define IOAPIC_MAX_PINS  120u

#define REDIR_POL_LOW    (1ull << 13)
#define REDIR_TRIG_LEVEL (1ull << 15)
#define REDIR_MASK       (1ull << 16)

typedef struct {
    uint8_t id;
    uintptr_t phys_base;
    volatile uint32_t *mmio;
    uint32_t gsi_base;
    uint32_t redir_count;
    spinlock_t lock;
} ioapic_t;

static ioapic_t *ioapics;
static acpi_madt_iso_t *isos;
static size_t ioapic_count;
static size_t iso_count;
static void *ioapics_phys;
static void *isos_phys;
static uint64_t ioapics_pages;
static uint64_t isos_pages;
static bool ioapic_ready;

static uint32_t ioapic_read(ioapic_t *dev, uint8_t reg) {
    dev->mmio[IOAPIC_REGSEL] = reg;
    return dev->mmio[IOAPIC_IOWIN];
}

static void ioapic_write(ioapic_t *dev, uint8_t reg, uint32_t val) {
    dev->mmio[IOAPIC_REGSEL] = reg;
    dev->mmio[IOAPIC_IOWIN] = val;
}

static void ioapic_write_redir(ioapic_t *dev, uint32_t pin, uint64_t val) {
    uint8_t reg = (uint8_t)(IOAPIC_REG_REDIR + pin * 2);
    ioapic_write(dev, reg, (uint32_t)(val | REDIR_MASK));
    ioapic_write(dev, reg + 1, (uint32_t)(val >> 32));
    ioapic_write(dev, reg, (uint32_t)val);
}

static ioapic_t *ioapic_for_gsi(uint32_t gsi) {
    for (size_t i = 0; i < ioapic_count; i++) {
        ioapic_t *dev = &ioapics[i];
        if (gsi >= dev->gsi_base &&
            (uint64_t)gsi < (uint64_t)dev->gsi_base + dev->redir_count) {
            return dev;
        }
    }
    return nullptr;
}

static void ioapic_free_tables() {
    for (size_t i = 0; i < ioapic_count; i++) {
        if (!ioapics[i].mmio) continue;

        auto page = align_down((uintptr_t)ioapics[i].mmio, PAGE_SIZE_4K);
        mmu_unmap_single(pm_kernel, page, size_4k);
        vaa_free(vaa_kernel_ctx, (void *)page, PAGE_SIZE_4K);
    }

    if (isos_phys) pmm_free_pages(isos_phys, isos_pages);
    if (ioapics_phys) pmm_free_pages(ioapics_phys, ioapics_pages);
    ioapics = nullptr;
    isos = nullptr;
    ioapics_phys = nullptr;
    isos_phys = nullptr;
    ioapic_count = 0;
    iso_count = 0;
}

static ngstatus_t ioapic_parse_madt(const acpi_madt_t *madt) {
    if (!madt || madt->header.length < sizeof(*madt)) return NGS_CORRUPT;

    const auto start = (const uint8_t *)madt + sizeof(*madt);
    const auto end = (const uint8_t *)madt + madt->header.length;
    size_t n_ioapics = 0, n_isos = 0;

    for (const uint8_t *p = start; p < end;) {
        auto entry = (const acpi_madt_entry_header_t *)p;
        if (entry->length < sizeof(*entry) || p + entry->length > end) {
            return NGS_CORRUPT;
        }

        switch (entry->type) {
            case ACPI_MADT_TYPE_IO_APIC:
                if (entry->length < sizeof(acpi_madt_io_apic_t)) {
                    return NGS_CORRUPT;
                }
                n_ioapics++;
                break;
            case ACPI_MADT_TYPE_INTERRUPT_SOURCE_OVERRIDE:
                if (entry->length < sizeof(acpi_madt_iso_t)) return NGS_CORRUPT;
                n_isos++;
                break;
            default:
                break;
        }
        p += entry->length;
    }

    if (!n_ioapics) return NGS_NOT_FOUND;

    ioapics_pages = PMM_BYTES_TO_PAGES(n_ioapics * sizeof(*ioapics));
    auto status = pmm_alloc_pages(ioapics_pages, &ioapics_phys);
    if (status != NGS_OK) return status;
    ioapics = hhdmptr(ioapics_phys);

    if (n_isos) {
        isos_pages = PMM_BYTES_TO_PAGES(n_isos * sizeof(*isos));
        status = pmm_alloc_pages(isos_pages, &isos_phys);
        if (status != NGS_OK) {
            ioapic_free_tables();
            return status;
        }
        isos = hhdmptr(isos_phys);
    }

    for (const uint8_t *p = start; p < end;) {
        auto entry = (const acpi_madt_entry_header_t *)p;
        if (entry->type == ACPI_MADT_TYPE_IO_APIC) {
            auto src = (const acpi_madt_io_apic_t *)entry;
            ioapics[ioapic_count++] = (ioapic_t) {
                .id = src->ioapic_id,
                .phys_base = src->ioapic_address,
                .gsi_base = src->gsi_base,
                .lock = SPINLOCK_INIT,
            };
        } else if (entry->type == ACPI_MADT_TYPE_INTERRUPT_SOURCE_OVERRIDE) {
            isos[iso_count++] = *(const acpi_madt_iso_t *)entry;
        }
        p += entry->length;
    }

    return NGS_OK;
}

static ngstatus_t ioapic_map(ioapic_t *dev) {
    if (!vaa_kernel_ctx || !pm_kernel) return NGS_NOT_INITIALIZED;

    uintptr_t phys_page = dev->phys_base & ~(PAGE_SIZE_4K - 1);
    void *virt_page = nullptr;

    auto status = vaa_alloc(vaa_kernel_ctx, PAGE_SIZE_4K, &virt_page);
    if (status != NGS_OK) return status;

    status = mmu_map_single(pm_kernel, (uintptr_t)virt_page, phys_page,
        prot_read | prot_write, cache_uncached, size_4k);
    if (status != NGS_OK) {
        vaa_free(vaa_kernel_ctx, virt_page, PAGE_SIZE_4K);
        return status;
    }

    dev->mmio = (volatile uint32_t *)((uintptr_t)virt_page +
                                      (dev->phys_base - phys_page));
    return NGS_OK;
}

static ngstatus_t ioapic_set_gsi_mask(uint32_t gsi, bool masked) {
    if (!ioapic_ready) return NGS_NOT_INITIALIZED;

    ioapic_t *dev = ioapic_for_gsi(gsi);
    if (!dev) return NGS_NOT_FOUND;

    uint8_t reg = (uint8_t)(IOAPIC_REG_REDIR + (gsi - dev->gsi_base) * 2);
    scoped_spinlock_irqsr(&dev->lock);

    uint32_t low = ioapic_read(dev, reg);
    ioapic_write(dev, reg,
                 masked ? (low | (uint32_t)REDIR_MASK)
                        : (low & ~(uint32_t)REDIR_MASK));
    return NGS_OK;
}

static ngstatus_t ioapic_set_irq_mask(uint8_t irq, bool masked) {
    uint32_t gsi;
    uint16_t flags;
    auto status = ioapic_irq_to_gsi(irq, &gsi, &flags);
    return status == NGS_OK ? ioapic_set_gsi_mask(gsi, masked) : status;
}

ngstatus_t ioapic_init() {
    if (ioapic_ready) return NGS_OK;

    const acpi_sdt_header_t *hdr = nullptr;
    auto status = acpi_get_table("APIC", &hdr);
    if (status != NGS_OK) return status;

    auto madt = (const acpi_madt_t *)hdr;
    if (madt->flags & ACPI_MADT_FLAG_PCAT_COMPAT) pic_disable();

    status = ioapic_parse_madt(madt);
    if (status != NGS_OK) return status;

    for (size_t i = 0; i < ioapic_count; i++) {
        ioapic_t *dev = &ioapics[i];
        status = ioapic_map(dev);
        if (status != NGS_OK) {
            ioapic_free_tables();
            return status;
        }

        dev->redir_count = ((ioapic_read(dev, IOAPIC_REG_VER) >> 16) & 0xFFu) +
                           1u;
        if (dev->redir_count > IOAPIC_MAX_PINS) {
            ioapic_free_tables();
            return NGS_CORRUPT;
        }

        uint64_t end = (uint64_t)dev->gsi_base + dev->redir_count;
        for (size_t j = 0; j < i; j++) {
            uint64_t o_end = (uint64_t)ioapics[j].gsi_base +
                             ioapics[j].redir_count;
            if (dev->gsi_base < o_end && ioapics[j].gsi_base < end) {
                ioapic_free_tables();
                return NGS_CORRUPT;
            }
        }

        for (uint32_t pin = 0; pin < dev->redir_count; pin++) {
            ioapic_write_redir(dev, pin, REDIR_MASK);
        }
    }

    ioapic_ready = true;
    return NGS_OK;
}

ngstatus_t ioapic_irq_to_gsi(uint8_t irq, uint32_t *out_gsi,
                             uint16_t *out_flags) {
    if (!out_gsi || !out_flags) return NGS_INVALID_PARAMETER;
    if (!ioapic_ready) return NGS_NOT_INITIALIZED;

    *out_gsi = irq;
    *out_flags = ACPI_MADT_INTI_POLARITY_HIGH | ACPI_MADT_INTI_TRIGGER_EDGE;

    for (size_t i = 0; i < iso_count; i++) {
        if (isos[i].bus == 0 && isos[i].source == irq) {
            *out_gsi = isos[i].gsi;
            *out_flags = isos[i].flags;
            break;
        }
    }

    return ioapic_for_gsi(*out_gsi) ? NGS_OK : NGS_NOT_FOUND;
}

ngstatus_t ioapic_route_gsi(uint32_t gsi, uint8_t vector, uint32_t dest_apic_id,
                            uint16_t flags, bool masked) {
    if (!ioapic_ready) return NGS_NOT_INITIALIZED;
    if (vector < 0x20 || vector == TRAP_VECTOR_SPURIOUS ||
        dest_apic_id > 0xFFu) {
        return NGS_INVALID_PARAMETER;
    }

    uint16_t pol = flags & ACPI_MADT_INTI_POLARITY_MASK;
    uint16_t trig = flags & ACPI_MADT_INTI_TRIGGER_MASK;
    if (pol == 0x02u || trig == 0x08u) return NGS_INVALID_PARAMETER;

    ioapic_t *dev = ioapic_for_gsi(gsi);
    if (!dev) return NGS_NOT_FOUND;

    uint64_t entry = vector | ((uint64_t)dest_apic_id << 56);
    if (pol == ACPI_MADT_INTI_POLARITY_LOW) entry |= REDIR_POL_LOW;
    if (trig == ACPI_MADT_INTI_TRIGGER_LEVEL) entry |= REDIR_TRIG_LEVEL;
    if (masked) entry |= REDIR_MASK;

    scoped_spinlock_irqsr(&dev->lock);
    ioapic_write_redir(dev, gsi - dev->gsi_base, entry);
    return NGS_OK;
}

ngstatus_t ioapic_route_irq(uint8_t irq, uint8_t vector, uint32_t dest_apic_id,
                            bool masked) {
    uint32_t gsi;
    uint16_t flags;
    auto status = ioapic_irq_to_gsi(irq, &gsi, &flags);
    return status == NGS_OK
               ? ioapic_route_gsi(gsi, vector, dest_apic_id, flags, masked)
               : status;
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
