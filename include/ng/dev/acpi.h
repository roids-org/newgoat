#pragma once

#include <acpi.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

ngstatus_t acpi_init();
ngstatus_t acpi_get_table(const char signature[4],
                          const acpi_sdt_header_t **out_table);
