#pragma once

#include <ng/mm/mmu.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uintptr_t   virtual_base;
    uintptr_t   physical_base;
    size_t      memory_size;
    mmap_prot_t prot;
} kem_load_segment_t;

typedef struct {
    const char *name;
    uintptr_t   address;
    size_t      size;
    uintptr_t   offset;
} kem_symbol_t;

ngstatus_t kem_init();
size_t     kem_load_segment_count();
ngstatus_t kem_get_load_segment(size_t index, kem_load_segment_t *segment);
ngstatus_t kem_get_symbol(uintptr_t ip, kem_symbol_t *symbol);
