#pragma once

#include "base.h"

#include <stdint.h>

typedef struct [[gnu::packed]] {
    uint64_t base_address;
    uint16_t segment_group;
    uint8_t  start_bus;
    uint8_t  end_bus;
    uint32_t reserved;
} acpi_mcfg_entry_t;

typedef struct [[gnu::packed]] {
    acpi_sdt_header_t header;
    uint64_t          reserved;
    acpi_mcfg_entry_t entries[];
} acpi_mcfg_t;
