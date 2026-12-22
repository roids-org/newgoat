#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *(*malloc)(size_t size);
    void (*free)(void *ptr);
} psf_alloc_t;

typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t glyph_count;
    uint32_t glyph_size;
    uint32_t width;
    uint32_t height;
    uint32_t bytes_per_line;
    bool has_unicode_table;
    uint16_t *unicode_map;
    uint32_t unicode_map_size;
} psf_font_t;

bool psf_load(psf_font_t *font, const uint8_t *data, size_t size,
              psf_alloc_t alloc);
uint32_t psf_glyph_for_codepoint(const psf_font_t *font, uint32_t codepoint);
const uint8_t *psf_glyph_bitmap(const psf_font_t *font, uint32_t glyph);
