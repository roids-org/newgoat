#include "ansi.h"

static uint32_t gfxterm_csi_param(const gfxterm_t *term, size_t i,
                                  uint32_t def) {
    if (i >= term->csi_param_count) return def;
    if (term->csi_params[i] == 0) return def;
    return term->csi_params[i];
}

bool gfxterm_ansi_handle_cursor(gfxterm_t *term, char final, uint32_t n) {
    switch (final) {
        case 'A': {
            size_t dec = n;
            if (dec > term->cursor_y) term->cursor_y = 0;
            else term->cursor_y -= dec;
            return true;
        }
        case 'B': {
            size_t inc = n;
            term->cursor_y += inc;
            if (term->cursor_y >= term->rows) term->cursor_y = term->rows - 1;
            return true;
        }
        case 'C': {
            size_t inc = n;
            term->cursor_x += inc;
            if (term->cursor_x >= term->cols) term->cursor_x = term->cols - 1;
            return true;
        }
        case 'D': {
            size_t dec = n;
            if (dec > term->cursor_x) term->cursor_x = 0;
            else term->cursor_x -= dec;
            return true;
        }
        case 'E':
            term->cursor_x = 0;
            term->cursor_y += n;
            if (term->cursor_y >= term->rows) term->cursor_y = term->rows - 1;
            return true;
        case 'F':
            term->cursor_x = 0;
            if (n > term->cursor_y) term->cursor_y = 0;
            else term->cursor_y -= n;
            return true;
        case 'G':
            gfxterm_set_cursor(term, (n == 0 ? 0 : n - 1), term->cursor_y);
            return true;
        case 'd':
            gfxterm_set_cursor(term, term->cursor_x, (n == 0 ? 0 : n - 1));
            return true;
        case 'H':
        case 'f': {
            uint32_t row = gfxterm_csi_param(term, 0, 1);
            uint32_t col = gfxterm_csi_param(term, 1, 1);
            gfxterm_set_cursor(term, col ? col - 1 : 0, row ? row - 1 : 0);
            return true;
        }
        default:
            return false;
    }
}
