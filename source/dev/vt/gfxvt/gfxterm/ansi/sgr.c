#include "ansi.h"

static void gfxterm_ansi_update_bold_foreground(gfxterm_t *term) {
    if (term->current_fg_is_ansi_normal) {
        term->current_fg =
            gfxterm_ansi_color(term, term->current_fg_ansi_index, term->bold);
    } else if (term->current_fg_is_default) {
        term->current_fg = term->bold ? gfxterm_ansi_color(term, 7, true)
                                      : term->default_fg;
    }
}

static void gfxterm_ansi_set_foreground(gfxterm_t *term, uint32_t color) {
    term->current_fg                = color;
    term->current_fg_is_default     = false;
    term->current_fg_is_ansi_normal = false;
}

// Reads the "5;n" (palette) or "2;r;g;b" that follows a 38 or a 48. Returns how
// many parameters were read, or 0 if they are invalid.
static size_t gfxterm_ansi_extended_color(const gfxterm_t *term, size_t start,
                                          uint32_t *out_color) {
    auto params = &term->csi_params[start];
    auto count  = term->csi_param_count - start;

    if (count >= 2 && params[0] == 5) {
        *out_color = gfxterm_256_color(term, params[1]);
        return 2;
    }

    if (count >= 4 && params[0] == 2) {
        *out_color = (params[1] & 0xFF) << 16 | (params[2] & 0xFF) << 8 |
                     (params[3] & 0xFF);
        return 4;
    }

    return 0;
}

static void gfxterm_ansi_handle_simple_sgr(gfxterm_t *term, uint32_t p) {
    switch (p) {
        case 0:
            gfxterm_reset(term);
            break;

        case 1:
        case 22:
            term->bold = p == 1;
            gfxterm_ansi_update_bold_foreground(term);
            break;

        case 7:
        case 27:
            term->reverse_video = p == 7;
            break;

        case 30 ... 37:
            term->current_fg_ansi_index     = p - 30;
            term->current_fg_is_default     = false;
            term->current_fg_is_ansi_normal = true;
            gfxterm_ansi_update_bold_foreground(term);
            break;

        case 39:
            term->current_fg_is_default     = true;
            term->current_fg_is_ansi_normal = false;
            gfxterm_ansi_update_bold_foreground(term);
            break;

        case 40 ... 47:
            term->current_bg = gfxterm_ansi_color(term, p - 40, false);
            break;

        case 49:
            term->current_bg = term->default_bg;
            break;

        case 90 ... 97:
            gfxterm_ansi_set_foreground(
                term, gfxterm_ansi_color(term, p - 90, true));
            break;

        case 100 ... 107:
            term->current_bg = gfxterm_ansi_color(term, p - 100, true);
            break;

        default:
            break;
    }
}

void gfxterm_ansi_handle_sgr(gfxterm_t *term) {
    if (!term->csi_param_count) {
        gfxterm_reset(term);
        return;
    }

    for (size_t i = 0; i < term->csi_param_count; i++) {
        auto p = term->csi_params[i];
        if (p != 38 && p != 48) {
            gfxterm_ansi_handle_simple_sgr(term, p);
            continue;
        }

        uint32_t color;
        auto read = gfxterm_ansi_extended_color(term, i + 1, &color);
        if (!read) continue;

        if (p == 38) gfxterm_ansi_set_foreground(term, color);
        else         term->current_bg = color;

        i += read;
    }
}
