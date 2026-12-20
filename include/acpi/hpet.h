#pragma once

#include "base.h"

typedef struct [[gnu::packed]] {
    acpi_sdt_header_t header;
    uint32_t   event_timer_block_id;
    acpi_gas_t base_address;
    uint8_t    hpet_number;
    uint16_t   min_clock_tick;
    uint8_t    page_protection;
} acpi_hpet_t;
