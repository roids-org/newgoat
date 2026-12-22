#include "gfxterm.h"
#include "gfxterm_ansi.h"
#include <ng/mm/baseops.h>

#define GFXTERM_REPLACEMENT_CHAR 0xFFFD

static uint32_t gfxterm_pack_channel(uint32_t value, uint8_t size,
                                     uint8_t shift) {
    return ((value & 0xFF) * ((1u << size) - 1) + 127) / 255 << shift;
}

static uint32_t gfxterm_pack_color(const gfxterm_t *term, uint32_t rgb) {
    auto fb = &term->fb;
    return gfxterm_pack_channel(rgb >> 16, fb->red_mask_size,
                                fb->red_mask_shift) |
           gfxterm_pack_channel(rgb >> 8, fb->green_mask_size,
                                fb->green_mask_shift) |
           gfxterm_pack_channel(rgb, fb->blue_mask_size, fb->blue_mask_shift);
}

uint32_t gfxterm_ansi_color(const gfxterm_t *term, unsigned idx, bool bright) {
    if (idx >= 8) return term->default_fg;

    return bright ? term->ansi_bright_colors[idx] : term->ansi_colors[idx];
}

// Colors 16 to 231 are a 6x6x6 cube, and the last 24 are shades of gray.
uint32_t gfxterm_256_color(const gfxterm_t *term, uint32_t n) {
    if (n < 16) return gfxterm_ansi_color(term, n % 8, n >= 8);

    if (n < 232) {
        static const uint8_t levels[] = { 0, 95, 135, 175, 215, 255 };

        n -= 16;
        return (uint32_t)levels[n / 36] << 16 |
               (uint32_t)levels[n / 6 % 6] << 8 | levels[n % 6];
    }

    auto gray = 8 + (n - 232) * 10;
    return gray << 16 | gray << 8 | gray;
}

static void gfxterm_put_pixel(const gfxterm_t *term, size_t x, size_t y,
                              uint32_t packed) {
    if (x >= term->fb.width || y >= term->fb.height) return;

    auto row = (volatile uint32_t *)((uint8_t *)term->fb.address +
                                     y * term->fb.pitch);
    row[x] = packed;
}

static void gfxterm_draw_cell(const gfxterm_t *term, size_t cx, size_t cy) {
    auto font  = term->font;
    auto cell  = &term->cells[cy * term->cols + cx];
    auto glyph = psf_glyph_bitmap(font, cell->glyph);
    if (!glyph) return;

    auto fg = gfxterm_pack_color(term,
                                 term->reverse_video ? cell->bg : cell->fg);
    auto bg = gfxterm_pack_color(term,
                                 term->reverse_video ? cell->fg : cell->bg);

    auto px = cx * font->width;
    auto py = cy * font->height;

    for (size_t y = 0; y < font->height; y++) {
        auto row = glyph + y * font->bytes_per_line;

        for (size_t x = 0; x < font->width; x++) {
            auto on = row[x / 8] & (0x80 >> (x % 8));
            gfxterm_put_pixel(term, px + x, py + y, on ? fg : bg);
        }
    }
}

static void gfxterm_draw_cursor(const gfxterm_t *term) {
    auto cell  = &term->cells[term->cursor_y * term->cols + term->cursor_x];
    auto color = gfxterm_pack_color(term,
                                    term->reverse_video ? cell->bg : cell->fg);

    auto px = term->cursor_x * term->font->width;
    auto py = term->cursor_y * term->font->height;

    for (size_t y = 0; y < term->font->height; y++) {
        gfxterm_put_pixel(term, px, py + y, color);
    }
}

static void gfxterm_erase_cells(gfxterm_t *term, size_t start, size_t count) {
    auto space = psf_glyph_for_codepoint(term->font, ' ');

    for (size_t i = start; i < start + count; i++) {
        term->cells[i] = (gfxterm_cell_t) {
            .fg    = term->current_fg,
            .bg    = term->current_bg,
            .glyph = space,
        };
    }
}

static void gfxterm_redraw_rows(const gfxterm_t *term, size_t start,
                                size_t end) {
    for (size_t y = start; y < end; y++) {
        for (size_t x = 0; x < term->cols; x++) gfxterm_draw_cell(term, x, y);
    }
}

void gfxterm_clear_screen(gfxterm_t *term, uint32_t mode) {
    auto total  = term->cols * term->rows;
    auto cursor = term->cursor_y * term->cols + term->cursor_x;

    switch (mode) {
        case 0:
            gfxterm_erase_cells(term, cursor, total - cursor);
            gfxterm_redraw_rows(term, term->cursor_y, term->rows);
            break;

        case 1:
            gfxterm_erase_cells(term, 0, cursor + 1);
            gfxterm_redraw_rows(term, 0, term->cursor_y + 1);
            break;

        case 2:
            gfxterm_erase_cells(term, 0, total);
            gfxterm_redraw_rows(term, 0, term->rows);
            break;

        default:
            break;
    }
}

void gfxterm_clear_line(gfxterm_t *term, uint32_t mode) {
    size_t start = 0;
    size_t end   = term->cols;

    switch (mode) {
        case 0:  start = term->cursor_x;   break;
        case 1:  end = term->cursor_x + 1; break;
        case 2:  break;
        default: return;
    }

    gfxterm_erase_cells(term, term->cursor_y * term->cols + start, end - start);
    for (size_t x = start; x < end; x++) {
        gfxterm_draw_cell(term, x, term->cursor_y);
    }
}

static void gfxterm_scroll_up(gfxterm_t *term) {
    auto last  = term->rows - 1;
    auto moved = last * term->cols;
    memmove(term->cells, term->cells + term->cols,
            moved * sizeof(gfxterm_cell_t));
    gfxterm_erase_cells(term, moved, term->cols);

    auto row_bytes = term->font->height * term->fb.pitch;
    auto pixels    = (uint8_t *)term->fb.address;
    memmove(pixels, pixels + row_bytes, last * row_bytes);
    gfxterm_redraw_rows(term, last, term->rows);
}

static void gfxterm_newline(gfxterm_t *term) {
    term->cursor_x = 0;

    if (term->cursor_y + 1 < term->rows) term->cursor_y++;
    else                                 gfxterm_scroll_up(term);
}

static void gfxterm_put_glyph(gfxterm_t *term, uint32_t cp) {
    auto cell = &term->cells[term->cursor_y * term->cols + term->cursor_x];
    *cell = (gfxterm_cell_t) {
        .fg    = term->current_fg,
        .bg    = term->current_bg,
        .glyph = psf_glyph_for_codepoint(term->font, cp),
    };
    gfxterm_draw_cell(term, term->cursor_x, term->cursor_y);

    term->cursor_x++;
    if (term->cursor_x >= term->cols) gfxterm_newline(term);
}

static void gfxterm_put_tab(gfxterm_t *term) {
    auto count = 8 - term->cursor_x % 8;

    // A tab stops at the end of the line.
    for (size_t i = 0; i < count; i++) {
        gfxterm_put_glyph(term, ' ');
        if (!term->cursor_x) break;
    }
}

static void gfxterm_put_codepoint(gfxterm_t *term, uint32_t cp) {
    switch (cp) {
        case '\n':
        case '\v':
        case '\f':
            gfxterm_newline(term);
            break;

        case '\r':
            term->cursor_x = 0;
            break;

        case '\b':
            if (term->cursor_x > 0) term->cursor_x--;
            break;

        case '\t':
            gfxterm_put_tab(term);
            break;

        default:
            if (cp >= 0x20 && cp != 0x7F) gfxterm_put_glyph(term, cp);
            break;
    }
}

void gfxterm_reset(gfxterm_t *term) {
    term->current_fg                = term->default_fg;
    term->current_bg                = term->default_bg;
    term->current_fg_is_default     = true;
    term->current_fg_is_ansi_normal = false;
    term->bold                      = false;
    term->reverse_video             = false;
}

void gfxterm_set_cursor(gfxterm_t *term, size_t x, size_t y) {
    term->cursor_x = x < term->cols ? x : term->cols - 1;
    term->cursor_y = y < term->rows ? y : term->rows - 1;
}

static void gfxterm_start_utf8(gfxterm_t *term, uint32_t bits,
                               uint8_t remaining, uint32_t min) {
    term->state          = GFXTERM_STATE_UTF8;
    term->utf8_cp        = bits;
    term->utf8_remaining = remaining;
    term->utf8_min       = min;
}

static void gfxterm_continue_utf8(gfxterm_t *term, uint8_t b) {
    term->utf8_cp = term->utf8_cp << 6 | (b & 0x3F);
    term->utf8_remaining--;
    if (term->utf8_remaining) return;

    auto cp = term->utf8_cp;
    if (cp < term->utf8_min || cp > 0x10'FFFF ||
        (cp >= 0xD800 && cp <= 0xDFFF)) {
        cp = GFXTERM_REPLACEMENT_CHAR;
    }

    term->state = GFXTERM_STATE_NORMAL;
    gfxterm_put_codepoint(term, cp);
}

static void gfxterm_handle_normal_byte(gfxterm_t *term, uint8_t b) {
    if (b == 0x1B) {
        term->state = GFXTERM_STATE_ESC;
    } else if (b < 0x80) {
        gfxterm_put_codepoint(term, b);
    } else if ((b & 0xE0) == 0xC0) {
        gfxterm_start_utf8(term, b & 0x1F, 1, 0x80);
    } else if ((b & 0xF0) == 0xE0) {
        gfxterm_start_utf8(term, b & 0x0F, 2, 0x800);
    } else if ((b & 0xF8) == 0xF0) {
        gfxterm_start_utf8(term, b & 0x07, 3, 0x1'0000);
    } else {
        gfxterm_put_codepoint(term, GFXTERM_REPLACEMENT_CHAR);
    }
}

static void gfxterm_handle_byte(gfxterm_t *term, uint8_t b) {
    if (term->state == GFXTERM_STATE_UTF8) {
        if ((b & 0xC0) == 0x80) {
            gfxterm_continue_utf8(term, b);
            return;
        }

        // The sequence was cut short: this byte starts something new.
        term->state = GFXTERM_STATE_NORMAL;
        gfxterm_put_codepoint(term, GFXTERM_REPLACEMENT_CHAR);
    }

    if (term->state == GFXTERM_STATE_NORMAL) {
        gfxterm_handle_normal_byte(term, b);
    } else {
        gfxterm_ansi_handle_byte(term, b);
    }
}

bool gfxterm_init(gfxterm_t *term, gfxterm_fb_t fb, gfxterm_malloc_t malloc,
                  const psf_font_t *font, const uint32_t ansi_colors[8],
                  const uint32_t ansi_bright_colors[8], uint32_t default_fg,
                  uint32_t default_bg) {
    if (!term || !font || !malloc || !fb.address || !ansi_colors ||
        !ansi_bright_colors) {
        return false;
    }

    *term = (gfxterm_t) {
        .fb         = fb,
        .font       = font,
        .cols       = fb.width / font->width,
        .rows       = fb.height / font->height,
        .default_fg = default_fg,
        .default_bg = default_bg,
    };
    if (!term->cols || !term->rows) return false;

    memcpy(term->ansi_colors, ansi_colors, sizeof(term->ansi_colors));
    memcpy(term->ansi_bright_colors, ansi_bright_colors,
           sizeof(term->ansi_bright_colors));

    term->cells = malloc(term->cols * term->rows * sizeof(gfxterm_cell_t));
    if (!term->cells) return false;

    gfxterm_reset(term);
    gfxterm_clear_screen(term, 2);
    gfxterm_draw_cursor(term);

    term->initialized = true;
    return true;
}

void gfxterm_write(gfxterm_t *term, const char *buf, size_t len) {
    if (!term || !term->initialized || !buf) return;

    // Drawing the cell again hides the cursor.
    gfxterm_draw_cell(term, term->cursor_x, term->cursor_y);
    for (size_t i = 0; i < len; i++) gfxterm_handle_byte(term, (uint8_t)buf[i]);

    gfxterm_draw_cell(term, term->cursor_x, term->cursor_y);
    gfxterm_draw_cursor(term);
}
