#pragma once

#include "base.h"

#define ACPI_MADT_FLAG_PCAT_COMPAT (1u << 0)

#define ACPI_MADT_TYPE_LOCAL_APIC                0
#define ACPI_MADT_TYPE_IO_APIC                   1
#define ACPI_MADT_TYPE_INTERRUPT_SOURCE_OVERRIDE 2
#define ACPI_MADT_TYPE_NMI_SOURCE                3
#define ACPI_MADT_TYPE_LOCAL_APIC_NMI            4
#define ACPI_MADT_TYPE_LOCAL_APIC_ADDR_OVERRIDE  5
#define ACPI_MADT_TYPE_LOCAL_X2APIC              9
#define ACPI_MADT_TYPE_LOCAL_X2APIC_NMI          10

#define ACPI_MADT_LAPIC_ENABLED        (1u << 0)
#define ACPI_MADT_LAPIC_ONLINE_CAPABLE (1u << 1)

#define ACPI_MADT_INTI_POLARITY_MASK    0x03u
#define ACPI_MADT_INTI_POLARITY_CONFORM 0x00u
#define ACPI_MADT_INTI_POLARITY_HIGH    0x01u
#define ACPI_MADT_INTI_POLARITY_LOW     0x03u

#define ACPI_MADT_INTI_TRIGGER_MASK    0x0Cu
#define ACPI_MADT_INTI_TRIGGER_CONFORM 0x00u
#define ACPI_MADT_INTI_TRIGGER_EDGE    0x04u
#define ACPI_MADT_INTI_TRIGGER_LEVEL   0x0Cu

typedef struct [[gnu::packed]] {
    acpi_sdt_header_t header;
    uint32_t local_apic_address;
    uint32_t flags;
} acpi_madt_t;

typedef struct [[gnu::packed]] {
    uint8_t type;
    uint8_t length;
} acpi_madt_entry_header_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint8_t  acpi_processor_uid;
    uint8_t  apic_id;
    uint32_t flags;
} acpi_madt_local_apic_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint8_t  ioapic_id;
    uint8_t  reserved;
    uint32_t ioapic_address;
    uint32_t gsi_base;
} acpi_madt_io_apic_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint8_t  bus;
    uint8_t  source;
    uint32_t gsi;
    uint16_t flags;
} acpi_madt_iso_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint16_t flags;
    uint32_t gsi;
} acpi_madt_nmi_source_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint8_t  acpi_processor_uid;
    uint16_t flags;
    uint8_t  lint;
} acpi_madt_local_apic_nmi_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint16_t reserved;
    uint64_t local_apic_address;
} acpi_madt_local_apic_addr_override_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint16_t reserved;
    uint32_t x2apic_id;
    uint32_t flags;
    uint32_t acpi_processor_uid;
} acpi_madt_local_x2apic_t;

typedef struct [[gnu::packed]] {
    acpi_madt_entry_header_t header;
    uint16_t flags;
    uint32_t acpi_processor_uid;
    uint8_t  lint;
    uint8_t  reserved[3];
} acpi_madt_local_x2apic_nmi_t;
