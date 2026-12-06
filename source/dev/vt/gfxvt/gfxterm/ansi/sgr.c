#include "ansi.h"

void gfxterm_ansi_handle_sgr(gfxterm_t *term) {
    if (term->csi_param_count == 0) {
        gfxterm_reset(term);
        return;
    }

    for (size_t i = 0; i < term->csi_param_count; i++) {
        uint32_t p = term->csi_params[i];
        if (p == 0) {
            gfxterm_reset(term);
        } else if (p == 1) {
            term->bold = true;
        } else if (p == 22) {
            term->bold = false;
        } else if (p == 7) {
            term->reverse_video = true;
        } else if (p == 27) {
            term->reverse_video = false;
        } else if (p >= 30 && p <= 37) {
            term->current_fg = gfxterm_ansi_color(term, p - 30, term->bold);
        } else if (p == 39) {
            term->current_fg = term->default_fg;
        } else if (p >= 40 && p <= 47) {
            term->current_bg = gfxterm_ansi_color(term, p - 40, false);
        } else if (p == 49) {
            term->current_bg = term->default_bg;
        } else if (p >= 90 && p <= 97) {
            term->current_fg = gfxterm_ansi_color(term, p - 90, true);
        } else if (p >= 100 && p <= 107) {
            term->current_bg = gfxterm_ansi_color(term, p - 100, true);
        } else if ((p == 38 || p == 48) && i + 1 < term->csi_param_count) {
            uint32_t mode = term->csi_params[i + 1];
            if (mode == 5 && i + 2 < term->csi_param_count) {
                uint32_t c = gfxterm_256_color(term, term->csi_params[i + 2]);
                if (p == 38) term->current_fg = c;
                else term->current_bg = c;
                i += 2;
            } else if (mode == 2 && i + 4 < term->csi_param_count) {
                uint32_t r = term->csi_params[i + 2] & 0xFF;
                uint32_t g = term->csi_params[i + 3] & 0xFF;
                uint32_t b = term->csi_params[i + 4] & 0xFF;
                uint32_t c = (r << 16) | (g << 8) | b;
                if (p == 38) term->current_fg = c;
                else term->current_bg = c;
                i += 4;
            }
        }
    }
}