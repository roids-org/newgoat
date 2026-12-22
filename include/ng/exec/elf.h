#pragma once

#include <elf.h>
#include <ng/exec.h>
#include <ng/mm/mmu.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t    *file;
    size_t            file_size;
    const Elf64_Ehdr *ehdr;
    const Elf64_Phdr *phdrs;

    // Lowest PT_LOAD address (page-truncated), and bytes needed to hold every
    // PT_LOAD.
    uintptr_t vmin;
    size_t    span;
} elf_image_t;

typedef ngstatus_t (*elf_resolver_t)(const char *name, void *ctx,
                                     uint64_t *out);
typedef ngstatus_t (*elf_segment_cb_t)(size_t offset, size_t size,
                                       mmap_prot_t prot, void *ctx);

ngstatus_t elf_validate(const void *base, size_t size);
ngstatus_t elf_gettype(const void *base, size_t size, exec_ftype *out);

ngstatus_t elf_image_open(const void *file, size_t size, elf_image_t *out);
ngstatus_t elf_image_load(const elf_image_t *img, void *dest);

// base is the final address of img->vmin. Undefined symbols go through resolve.
ngstatus_t elf_image_relocate(const elf_image_t *img, void *dest,
                              uintptr_t base, elf_resolver_t resolve,
                              void *ctx);

// addr is the link-time address: add the load bias to get the final address.
ngstatus_t elf_image_find_section(const elf_image_t *img, const char *name,
                                  uintptr_t *addr, size_t *size);

// addr is a link-time address. Gives the closest function or untyped symbol at
// or below it.
ngstatus_t elf_image_find_symbol(const elf_image_t *img, uintptr_t addr,
                                 const char **out_name, uintptr_t *out_offset);

// offset is relative to the start of the span.
ngstatus_t elf_image_foreach_segment(const elf_image_t *img,
                                     elf_segment_cb_t cb, void *ctx);
