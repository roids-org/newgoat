#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gfxterm_psf.h"

typedef struct {
    void *(*malloc)(size_t size);
    void (*free)(void *ptr);
} gfxterm_alloc_t;

typedef struct {
    uint32_t *address;
    size_t width;
    size_t height;
    size_t pitch;
    uint8_t red_mask_size;
    uint8_t red_mask_shift;
    uint8_t green_mask_size;
    uint8_t green_mask_shift;
    uint8_t blue_mask_size;
    uint8_t blue_mask_shift;
} gfxterm_fb_t;

typedef struct {
    uint32_t fg;
    uint32_t bg;
    uint32_t glyph;
} gfxterm_cell_t;

typedef struct {
    gfxterm_fb_t fb;
    gfxterm_alloc_t alloc;
    const psf_font_t *font;

    size_t cols;
    size_t rows;
    size_t cursor_x;
    size_t cursor_y;

    uint32_t default_fg;
    uint32_t default_bg;
    uint32_t current_fg;
    uint32_t current_bg;
    uint8_t current_fg_ansi_index;
    uint32_t ansi_colors[8];
    uint32_t ansi_bright_colors[8];

    bool current_fg_is_default;
    bool current_fg_is_ansi_normal;
    bool bold;
    bool reverse_video;

    gfxterm_cell_t *cells;

    enum {
        GFXTERM_STATE_NORMAL = 0,
        GFXTERM_STATE_ESC,
        GFXTERM_STATE_CSI,
        GFXTERM_STATE_OSC,
        GFXTERM_STATE_UTF8
    } state;

    uint32_t csi_params[16];
    size_t csi_param_count;
    bool csi_private;
    bool csi_intermediate;

    uint32_t utf8_cp;
    uint8_t utf8_remaining;
    uint32_t utf8_min;

    bool initialized;
} gfxterm_t;

bool gfxterm_init(
    gfxterm_t *term,
    gfxterm_fb_t fb,
    gfxterm_alloc_t alloc,
    const psf_font_t *font,
    const uint32_t ansi_colors[8],
    const uint32_t ansi_bright_colors[8],
    uint32_t default_fg,
    uint32_t default_bg
);

void gfxterm_write(gfxterm_t *term, const char *buf, size_t len);
void gfxterm_clear_screen(gfxterm_t *term, int mode);
void gfxterm_clear_line(gfxterm_t *term, int mode);
void gfxterm_set_cursor(gfxterm_t *term, size_t x, size_t y);
void gfxterm_reset(gfxterm_t *term);
uint32_t gfxterm_ansi_color(const gfxterm_t *term, unsigned idx, bool bright);
uint32_t gfxterm_256_color(const gfxterm_t *term, uint32_t n);
