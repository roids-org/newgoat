#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void *(*gfxterm_malloc_t)(size_t size);

typedef struct {
    const uint8_t *data;
    size_t         size;
    size_t         glyphs_offset;
    uint32_t       glyph_count;
    uint32_t       glyph_size;
    uint32_t       width;
    uint32_t       height;
    uint32_t       bytes_per_line;
    uint16_t      *unicode_map;
} psf_font_t;

bool psf_load(psf_font_t *font, const uint8_t *data, size_t size,
              gfxterm_malloc_t malloc);

uint32_t psf_glyph_for_codepoint(const psf_font_t *font, uint32_t codepoint);
const uint8_t *psf_glyph_bitmap(const psf_font_t *font, uint32_t glyph);
