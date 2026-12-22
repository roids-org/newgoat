#include <limine.h>
#include <acpi.h>
#include <ng/dev/acpi.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/dev/acpi"

static acpi_xsdt_t *acpi_xsdt;
static uint64_t     acpi_xsdt_nentry;
static bool         acpi_ready;

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST_ID,
    .revision = 0
};

static bool acpi_checksum_valid(const void *data, size_t length) {
    const uint8_t *bytes = data;
    uint8_t checksum = 0;

    while (length--) checksum += *bytes++;
    return checksum == 0;
}

ngstatus_t acpi_get_table(const char signature[4],
                          const acpi_sdt_header_t **out_table) {
    if (!out_table || !signature) return NGS_INVALID_PARAMETER;
    *out_table = nullptr;

    if (!acpi_xsdt) return NGS_NOT_INITIALIZED;

    for (size_t i = 0; i < acpi_xsdt_nentry; i++) {
        uint64_t addr = acpi_xsdt->entries[i];
        if (!addr) continue;

        auto tab = (acpi_sdt_header_t *)hhdmptr((void *)(uintptr_t)addr);
        if (memcmp(tab->signature, signature, 4) != 0
         || !acpi_checksum_valid(tab, tab->length)) {
            continue;
        }

        *out_table = tab;
        return NGS_OK;
    }

    return NGS_NOT_FOUND;
}

ngstatus_t acpi_init() {
    if (acpi_ready) return NGS_OK;

    acpi_xsdt = nullptr;
    acpi_xsdt_nentry = 0;

    if (!rsdp_request.response || !rsdp_request.response->address) {
        return NGS_NOT_FOUND;
    }

    acpi_xsdp_t *rsdp = hhdmptr((void *)rsdp_request.response->address);
    if (memcmp(rsdp->signature, "RSD PTR ", sizeof(rsdp->signature)) != 0 ||
        !acpi_checksum_valid(rsdp, 20)) {
        return NGS_INVALID_PARAMETER;
    }

    // Older revisions don't have the length field.
    if (rsdp->revision < 2) return NGS_EXPECTATION_FAILED;

    if (!acpi_checksum_valid(rsdp, rsdp->length)) return NGS_INVALID_PARAMETER;
    if (!rsdp->xsdt_address) return NGS_NOT_FOUND;

    acpi_xsdt = hhdmptr((void *)(uintptr_t)rsdp->xsdt_address);
    if (memcmp(acpi_xsdt->header.signature, "XSDT", 4) != 0 ||
        !acpi_checksum_valid(acpi_xsdt, acpi_xsdt->header.length)) {

        acpi_xsdt = nullptr;
        return NGS_CORRUPT;
    }

    acpi_xsdt_nentry =
        (acpi_xsdt->header.length - sizeof(*acpi_xsdt)) / sizeof(uint64_t);

    for (size_t i = 0; i < acpi_xsdt_nentry; i++) {
        if (!acpi_xsdt->entries[i]) continue;

        auto tab = (acpi_sdt_header_t *)hhdmptr((void*)acpi_xsdt->entries[i]);

        if (!acpi_checksum_valid(tab, tab->length)) {
            klverb("Table (corrupt)");
            acpi_xsdt->entries[i] = 0;
            continue;
        }

        klverb("Table '%.4s' (rev. %d) Manufacturer '%.6s'",
            tab->signature, tab->revision, tab->oem_id);
    }

    const acpi_sdt_header_t *fadt;
    if (acpi_get_table("FACP", &fadt) != NGS_OK) {
        klwarn("The system's ACPI context does not provide a FADT.");

        acpi_xsdt = nullptr;
        acpi_xsdt_nentry = 0;
        return NGS_EXPECTATION_FAILED;
    }

    return NGS_OK;
}
