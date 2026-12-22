#include "ansi.h"

static size_t gfxterm_sub(size_t value, size_t n) {
    return value > n ? value - n : 0;
}

bool gfxterm_ansi_handle_cursor(gfxterm_t *term, char final) {
    auto x = term->cursor_x;
    auto y = term->cursor_y;
    auto n = gfxterm_csi_param(term, 0, 1);

    // gfxterm_set_cursor clamps positions to the screen.
    switch (final) {
        case 'A': y = gfxterm_sub(y, n); break;
        case 'B': y += n;                break;
        case 'C': x += n;                break;
        case 'D': x = gfxterm_sub(x, n); break;

        case 'E':
            x  = 0;
            y += n;
            break;

        case 'F':
            x = 0;
            y = gfxterm_sub(y, n);
            break;

        case 'G': x = n - 1; break;
        case 'd': y = n - 1; break;

        case 'H':
        case 'f':
            x = gfxterm_csi_param(term, 1, 1) - 1;
            y = n - 1;
            break;

        default: return false;
    }

    gfxterm_set_cursor(term, x, y);
    return true;
}
