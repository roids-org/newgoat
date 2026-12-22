#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BITMAP_NO_BIT UINT64_MAX

typedef struct bitmap {
    uint64_t *words;
    uint64_t  bit_count;
} bitmap_t;

uint64_t bitmap_size(uint64_t bit_count);

bool bitmap_get(const bitmap_t *bitmap, uint64_t index);
void bitmap_set(bitmap_t *bitmap, uint64_t index, bool value);
void bitmap_set_all(bitmap_t *bitmap, bool value);

void bitmap_set_range(bitmap_t *bitmap, uint64_t start, uint64_t end,
                      bool value);
bool bitmap_range_is(const bitmap_t *bitmap, uint64_t start, uint64_t end,
                     bool value);

uint64_t bitmap_find_run(const bitmap_t *bitmap, uint64_t start, uint64_t count,
                         uint64_t alignment, bool value);
