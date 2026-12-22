#include "gfxterm.h"

#include <ng/mm/baseops.h>

#include "gfxterm_ansi.h"

static uint32_t gfxterm_pack_color(const gfxterm_t *term, uint32_t rgb) {
    uint32_t r = (rgb >> 16) & 0xFF;
    uint32_t g = (rgb >> 8) & 0xFF;
    uint32_t b = rgb & 0xFF;

    uint32_t rr = (r * ((1u << term->fb.red_mask_size) - 1) + 127) / 255;
    uint32_t gg = (g * ((1u << term->fb.green_mask_size) - 1) + 127) / 255;
    uint32_t bb = (b * ((1u << term->fb.blue_mask_size) - 1) + 127) / 255;

    return (rr << term->fb.red_mask_shift) |
           (gg << term->fb.green_mask_shift) |
           (bb << term->fb.blue_mask_shift);
}

uint32_t gfxterm_ansi_color(const gfxterm_t *term, unsigned idx, bool bright) {
    if (idx < 8) {
        return bright ? term->ansi_bright_colors[idx] : term->ansi_colors[idx];
    }
    return term->default_fg;
}

uint32_t gfxterm_256_color(const gfxterm_t *term, uint32_t n) {
    if (n < 8) return term->ansi_colors[n];
    if (n < 16) return term->ansi_bright_colors[n - 8];
    if (n < 232) {
        n -= 16;
        uint32_t r = n / 36;
        uint32_t g = (n / 6) % 6;
        uint32_t b = n % 6;
        uint32_t rc = r ? r * 40 + 55 : 0;
        uint32_t gc = g ? g * 40 + 55 : 0;
        uint32_t bc = b ? b * 40 + 55 : 0;
        return (rc << 16) | (gc << 8) | bc;
    }
    uint32_t gray = 8 + (n - 232) * 10;
    return (gray << 16) | (gray << 8) | gray;
}

static void gfxterm_put_pixel(const gfxterm_t *term, size_t x, size_t y,
                              uint32_t packed) {
    if (x >= term->fb.width || y >= term->fb.height) return;
    volatile uint32_t *row =
        (volatile uint32_t *)((uint8_t *)term->fb.address + y * term->fb.pitch);
    row[x] = packed;
}

static void gfxterm_draw_cell(gfxterm_t *term, size_t cx, size_t cy,
                              const gfxterm_cell_t *cell) {
    if (!term || !term->font || cx >= term->cols || cy >= term->rows) return;

    uint32_t fg = cell->fg;
    uint32_t bg = cell->bg;
    if (term->reverse_video) {
        uint32_t tmp = fg;
        fg = bg;
        bg = tmp;
    }

    uint32_t fg_packed = gfxterm_pack_color(term, fg);
    uint32_t bg_packed = gfxterm_pack_color(term, bg);
    const uint8_t *glyph = psf_glyph_bitmap(term->font, cell->glyph);
    if (!glyph) return;

    size_t px = cx * term->font->width;
    size_t py = cy * term->font->height;

    for (size_t y = 0; y < term->font->height; y++) {
        const uint8_t *row_bits = glyph + y * term->font->bytes_per_line;
        for (size_t x = 0; x < term->font->width; x++) {
            size_t byte_idx = x / 8;
            uint8_t mask = (uint8_t)(1u << (7 - (x % 8)));
            bool on = (row_bits[byte_idx] & mask) != 0;
            gfxterm_put_pixel(term, px + x, py + y, on ? fg_packed : bg_packed);
        }
    }
}

static void gfxterm_draw_cursor(gfxterm_t *term, bool visible) {
    if (!term || !term->font || term->cursor_x >= term->cols ||
        term->cursor_y >= term->rows) {
        return;
    }
    gfxterm_cell_t cell =
        term->cells[term->cursor_y * term->cols + term->cursor_x];
    gfxterm_draw_cell(term, term->cursor_x, term->cursor_y, &cell);
    if (!visible) return;

    uint32_t fg = cell.fg;
    if (term->reverse_video) fg = cell.bg;

    uint32_t fg_packed = gfxterm_pack_color(term, fg);
    size_t px = term->cursor_x * term->font->width;
    size_t py = term->cursor_y * term->font->height;

    for (size_t y = 0; y < term->font->height; y++) {
        gfxterm_put_pixel(term, px, py + y, fg_packed);
    }
}

static void gfxterm_fill_cells(gfxterm_t *term, size_t start, size_t count,
                               uint32_t glyph) {
    for (size_t i = 0; i < count; i++) {
        term->cells[start + i].glyph = glyph;
        term->cells[start + i].fg = term->current_fg;
        term->cells[start + i].bg = term->current_bg;
    }
}

static void gfxterm_redraw_range(gfxterm_t *term, size_t start_row,
                                 size_t end_row) {
    if (end_row > term->rows) end_row = term->rows;
    for (size_t y = start_row; y < end_row; y++) {
        for (size_t x = 0; x < term->cols; x++) {
            gfxterm_draw_cell(term, x, y, &term->cells[y * term->cols + x]);
        }
    }
}

void gfxterm_clear_screen(gfxterm_t *term, int mode) {
    size_t total = term->cols * term->rows;
    size_t pos = term->cursor_y * term->cols + term->cursor_x;
    uint32_t space = psf_glyph_for_codepoint(term->font, ' ');

    size_t start = 0;
    size_t count = 0;
    if (mode == 2) {
        start = 0;
        count = total;
    } else if (mode == 0) {
        start = pos;
        count = total - pos;
    } else if (mode == 1) {
        start = 0;
        count = pos + 1;
    } else return;

    gfxterm_fill_cells(term, start, count, space);
    if (mode == 2) gfxterm_redraw_range(term, 0, term->rows);
    else if (mode == 0) gfxterm_redraw_range(term, term->cursor_y, term->rows);
    else gfxterm_redraw_range(term, 0, term->cursor_y + 1);
}

void gfxterm_clear_line(gfxterm_t *term, int mode) {
    size_t row = term->cursor_y;
    size_t start = row * term->cols;
    size_t from = term->cursor_x;
    size_t begin = 0;
    size_t count = 0;
    uint32_t space = psf_glyph_for_codepoint(term->font, ' ');

    if (mode == 2) {
        begin = start;
        count = term->cols;
    } else if (mode == 0) {
        begin = start + from;
        count = term->cols - from;
    } else if (mode == 1) {
        begin = start;
        count = from + 1;
    } else return;

    gfxterm_fill_cells(term, begin, count, space);
    for (size_t x = 0; x < term->cols; x++) {
        size_t idx = start + x;
        if (idx >= begin && idx < begin + count) {
            gfxterm_draw_cell(term, x, row, &term->cells[idx]);
        }
    }
}

static void gfxterm_scroll_up(gfxterm_t *term, size_t n) {
    if (n == 0 || term->rows == 0) return;
    if (n >= term->rows) {
        gfxterm_clear_screen(term, 2);
        return;
    }

    size_t cell_move = (term->rows - n) * term->cols;
    memmove(term->cells, term->cells + n * term->cols,
            cell_move * sizeof(gfxterm_cell_t));
    gfxterm_fill_cells(term, cell_move, n * term->cols,
                       psf_glyph_for_codepoint(term->font, ' '));

    size_t pixel_n = n * term->font->height;
    size_t pixel_h = term->rows * term->font->height;
    if (pixel_n < term->fb.height) {
        size_t bytes_per_row = term->fb.pitch;
        uint8_t *base = (uint8_t *)term->fb.address;
        memmove(base, base + pixel_n * bytes_per_row,
                (pixel_h - pixel_n) * bytes_per_row);
    }
    gfxterm_redraw_range(term, term->rows - n, term->rows);
}

static void gfxterm_newline(gfxterm_t *term) {
    term->cursor_x = 0;
    if (term->cursor_y + 1 < term->rows) term->cursor_y++;
    else gfxterm_scroll_up(term, 1);
}

static void gfxterm_put_codepoint(gfxterm_t *term, uint32_t cp) {
    if (cp == '\n' || cp == '\v' || cp == '\f') {
        gfxterm_newline(term);
        return;
    }
    if (cp == '\r') {
        term->cursor_x = 0;
        return;
    }
    if (cp == '\b') {
        if (term->cursor_x > 0) term->cursor_x--;
        return;
    }
    if (cp == '\t') {
        size_t next = (term->cursor_x / 8 + 1) * 8;
        while (term->cursor_x < next) {
            gfxterm_put_codepoint(term, ' ');
            if (term->cursor_x == 0 && next >= term->cols) break;
        }
        return;
    }
    if (cp < 0x20 || cp == 0x7F) return;

    uint32_t glyph = psf_glyph_for_codepoint(term->font, cp);
    size_t idx = term->cursor_y * term->cols + term->cursor_x;
    term->cells[idx].glyph = glyph;
    term->cells[idx].fg = term->current_fg;
    term->cells[idx].bg = term->current_bg;
    gfxterm_draw_cell(term, term->cursor_x, term->cursor_y, &term->cells[idx]);

    term->cursor_x++;
    if (term->cursor_x >= term->cols) gfxterm_newline(term);
}

void gfxterm_reset(gfxterm_t *term) {
    term->current_fg = term->default_fg;
    term->current_bg = term->default_bg;
    term->current_fg_is_default = true;
    term->current_fg_is_ansi_normal = false;
    term->bold = false;
    term->reverse_video = false;
}

void gfxterm_set_cursor(gfxterm_t *term, size_t x, size_t y) {
    if (term->cols == 0 || term->rows == 0) return;
    if (x >= term->cols) x = term->cols - 1;
    if (y >= term->rows) y = term->rows - 1;
    term->cursor_x = x;
    term->cursor_y = y;
}

static void gfxterm_handle_utf8(gfxterm_t *term, uint8_t b) {
    if ((b & 0xC0) != 0x80) {
        term->state = GFXTERM_STATE_NORMAL;
        gfxterm_put_codepoint(term, 0xFFFD);
        gfxterm_ansi_handle_byte(term, b);
        if (term->state == GFXTERM_STATE_NORMAL && b < 0x80) return;
        if (term->state != GFXTERM_STATE_NORMAL) return;
        return;
    }

    term->utf8_cp = (term->utf8_cp << 6) | (b & 0x3F);
    term->utf8_remaining--;
    if (term->utf8_remaining == 0) {
        uint32_t cp = term->utf8_cp;
        term->state = GFXTERM_STATE_NORMAL;
        if (cp < term->utf8_min || cp > 0x10'FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)) {
            cp = 0xFFFD;
        }
        gfxterm_put_codepoint(term, cp);
    }
}

static void gfxterm_handle_byte(gfxterm_t *term, uint8_t b) {
    if (term->state == GFXTERM_STATE_UTF8) {
        gfxterm_handle_utf8(term, b);
        return;
    }

    if (term->state != GFXTERM_STATE_NORMAL) {
        gfxterm_ansi_handle_byte(term, b);
        return;
    }

    if (b == 0x1B) {
        term->state = GFXTERM_STATE_ESC;
        return;
    }

    if (b < 0x80) {
        if (b >= 0x20 || b == '\n' || b == '\r' || b == '\t' || b == '\b' ||
            b == '\v' || b == '\f') {
            gfxterm_put_codepoint(term, b);
        }
        return;
    }

    if ((b & 0xE0) == 0xC0) {
        term->state = GFXTERM_STATE_UTF8;
        term->utf8_cp = b & 0x1F;
        term->utf8_remaining = 1;
        term->utf8_min = 0x80;
        return;
    }
    if ((b & 0xF0) == 0xE0) {
        term->state = GFXTERM_STATE_UTF8;
        term->utf8_cp = b & 0x0F;
        term->utf8_remaining = 2;
        term->utf8_min = 0x800;
        return;
    }
    if ((b & 0xF8) == 0xF0) {
        term->state = GFXTERM_STATE_UTF8;
        term->utf8_cp = b & 0x07;
        term->utf8_remaining = 3;
        term->utf8_min = 0x1'0000;
        return;
    }

    gfxterm_put_codepoint(term, 0xFFFD);
}

bool gfxterm_init(
    gfxterm_t *term,
    gfxterm_fb_t fb,
    gfxterm_alloc_t alloc,
    const psf_font_t *font,
    const uint32_t ansi_colors[8],
    const uint32_t ansi_bright_colors[8],
    uint32_t default_fg,
    uint32_t default_bg
) {
    if (!term || !font || !alloc.malloc || !fb.address || !font->width ||
        !font->height) {
        return false;
    }
    memset(term, 0, sizeof(*term));

    term->fb = fb;
    term->alloc = alloc;
    term->font = font;
    term->default_fg = default_fg;
    term->default_bg = default_bg;
    term->current_fg = default_fg;
    term->current_bg = default_bg;
    term->current_fg_is_default = true;
    term->current_fg_is_ansi_normal = false;
    term->bold = false;
    term->reverse_video = false;
    term->cursor_x = 0;
    term->cursor_y = 0;
    gfxterm_ansi_reset_parser(term);

    for (size_t i = 0; i < 8; i++) {
        term->ansi_colors[i] = ansi_colors ? ansi_colors[i] : 0;
        term->ansi_bright_colors[i] = ansi_bright_colors ? ansi_bright_colors[i]
                                                         : term->ansi_colors[i];
    }

    term->cols = fb.width / font->width;
    term->rows = fb.height / font->height;
    if (term->cols == 0 || term->rows == 0) return false;

    size_t count = term->cols * term->rows;
    term->cells = alloc.malloc(count * sizeof(gfxterm_cell_t));
    if (!term->cells) return false;

    uint32_t space = psf_glyph_for_codepoint(font, ' ');
    for (size_t i = 0; i < count; i++) {
        term->cells[i].glyph = space;
        term->cells[i].fg = default_fg;
        term->cells[i].bg = default_bg;
    }

    term->initialized = true;
    gfxterm_redraw_range(term, 0, term->rows);
    gfxterm_draw_cursor(term, true);
    return true;
}

void gfxterm_write(gfxterm_t *term, const char *buf, size_t len) {
    if (!term || !term->initialized || !buf) return;
    gfxterm_draw_cursor(term, false);
    for (size_t i = 0; i < len; i++) gfxterm_handle_byte(term, (uint8_t)buf[i]);
    gfxterm_draw_cursor(term, true);
}
