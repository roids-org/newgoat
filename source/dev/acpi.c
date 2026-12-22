#include <acpi.h>
#include <limine.h>
#include <ng/dev/acpi.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/dev/acpi"

// The part of the RSDP covered by its first checksum.
#define ACPI_RSDP_V1_SIZE 20

static acpi_xsdt_t *acpi_xsdt;
static uint64_t     acpi_xsdt_nentry;

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_rsdp_request rsdp_request = {
    .id       = LIMINE_RSDP_REQUEST_ID,
    .revision = 0,
};

static bool acpi_checksum_valid(const void *data, size_t length) {
    const uint8_t *bytes    = data;
    uint8_t        checksum = 0;

    for (size_t i = 0; i < length; i++) checksum += bytes[i];

    return checksum == 0;
}

ngstatus_t acpi_get_table(const char signature[4],
                          const acpi_sdt_header_t **out_table) {
    if (!out_table || !signature) return NGS_INVALID_PARAMETER;
    if (!acpi_xsdt)               return NGS_NOT_INITIALIZED;

    for (size_t i = 0; i < acpi_xsdt_nentry; i++) {
        auto address = acpi_xsdt->entries[i];
        if (!address) continue;

        const acpi_sdt_header_t *table = hhdmptr((void *)address);
        if (memcmp(table->signature, signature, 4)) continue;
        if (!acpi_checksum_valid(table, table->length)) continue;

        *out_table = table;
        return NGS_OK;
    }

    return NGS_NOT_FOUND;
}

static ngstatus_t acpi_find_xsdt(acpi_xsdt_t **out_xsdt) {
    auto response = rsdp_request.response;
    if (!response || !response->address) return NGS_NOT_FOUND;

    const acpi_xsdp_t *rsdp = hhdmptr(response->address);
    if (memcmp(rsdp->signature, "RSD PTR ", sizeof(rsdp->signature)) ||
        !acpi_checksum_valid(rsdp, ACPI_RSDP_V1_SIZE)) {
        return NGS_CORRUPT;
    }

    // Older revisions have neither an XSDT nor the fields checked below.
    if (rsdp->revision < 2) return NGS_UNSUPPORTED;
    if (!acpi_checksum_valid(rsdp, rsdp->length)) return NGS_CORRUPT;
    if (!rsdp->xsdt_address) return NGS_NOT_FOUND;

    acpi_xsdt_t *xsdt = hhdmptr((void *)rsdp->xsdt_address);
    if (memcmp(xsdt->header.signature, "XSDT", 4) ||
        xsdt->header.length < sizeof(*xsdt) ||
        !acpi_checksum_valid(xsdt, xsdt->header.length)) {
        return NGS_CORRUPT;
    }

    *out_xsdt = xsdt;
    return NGS_OK;
}

static void acpi_check_tables() {
    for (size_t i = 0; i < acpi_xsdt_nentry; i++) {
        auto address = acpi_xsdt->entries[i];
        if (!address) continue;

        const acpi_sdt_header_t *table = hhdmptr((void *)address);
        if (!acpi_checksum_valid(table, table->length)) {
            klverb("Table (corrupt)");
            acpi_xsdt->entries[i] = 0;
            continue;
        }

        klverb("Table '%.4s' (rev. %d) Manufacturer '%.6s'", table->signature,
               table->revision, table->oem_id);
    }
}

ngstatus_t acpi_init() {
    if (acpi_xsdt) return NGS_OK;

    acpi_xsdt_t *xsdt;
    auto status = acpi_find_xsdt(&xsdt);
    if (status != NGS_OK) return status;

    acpi_xsdt        = xsdt;
    acpi_xsdt_nentry = (xsdt->header.length - sizeof(*xsdt)) / sizeof(uint64_t);
    acpi_check_tables();

    const acpi_sdt_header_t *fadt;
    status = acpi_get_table("FACP", &fadt);
    if (status != NGS_OK) {
        klwarn("The system's ACPI context does not provide a FADT.");
        acpi_xsdt        = nullptr;
        acpi_xsdt_nentry = 0;
    }

    return status;
}
