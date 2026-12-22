#pragma once

#include <ng/status.h>
#include <stddef.h>

typedef struct limine_boot_file {
    const void *address;
    size_t      size;
    const char *path;
} limine_boot_file_t;

size_t     limine_boot_file_count();
ngstatus_t limine_boot_file(size_t index, limine_boot_file_t *out);
