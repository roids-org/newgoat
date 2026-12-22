#pragma once

#include <ng/exec/elf.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t  type;
    uint8_t  *place;
    size_t    room;
    int64_t   addend;
    uintptr_t bias;

    // Resolves S, the value of the relocation's symbol.
    ngstatus_t (*symbol)(void *ctx, uint64_t *out);
    void      *ctx;
} elf_reloc_t;

ngstatus_t elf_reloc_amd64(const elf_reloc_t *reloc);

static inline bool elf_in_bounds(uint64_t offset, uint64_t size,
                                 uint64_t buf_size) {
    return offset <= buf_size && size <= buf_size - offset;
}

static inline void *elf_image_ptr(const elf_image_t *img, void *dest,
                                  uint64_t vaddr, uint64_t size) {
    if (vaddr < img->vmin) return nullptr;
    if (!elf_in_bounds(vaddr - img->vmin, size, img->span)) return nullptr;

    return (uint8_t *)dest + (vaddr - img->vmin);
}
