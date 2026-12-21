#pragma once

#include <ng/exec/elf.h>
#include <ng/status.h>
#include <stdint.h>

// A temporary record of the kernel's own image, until Newgoat gets its own loader.
typedef struct kimage {
    elf_image_t elf;
    uintptr_t   vbase;
    uintptr_t   pbase;
} kimage_t;

ngstatus_t      kimage_init();
const kimage_t *kimage_get();

// Safe to call from anywhere, including while the kernel is aborting.
ngstatus_t kimage_find_symbol(uintptr_t address, const char **out_name, uintptr_t *out_offset);
