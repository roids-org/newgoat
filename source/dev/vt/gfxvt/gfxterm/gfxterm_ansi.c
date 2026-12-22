#include "gfxterm_ansi.h"

#include "ansi/ansi.h"

static uint32_t gfxterm_csi_param(gfxterm_t *term, size_t i, uint32_t def) {
    if (i >= term->csi_param_count) return def;
    if (term->csi_params[i] == 0) return def;
    return term->csi_params[i];
}

static void gfxterm_handle_csi(gfxterm_t *term, char final) {
    uint32_t n = gfxterm_csi_param(term, 0, 1);

    if (final == 'm') {
        gfxterm_ansi_handle_sgr(term);
        return;
    }

    if (gfxterm_ansi_handle_cursor(term, final, n)) return;
    if (gfxterm_ansi_handle_erase(term, final)) return;
}

void gfxterm_ansi_reset_parser(gfxterm_t *term) {
    term->state = GFXTERM_STATE_NORMAL;
    term->csi_param_count = 0;
    term->csi_private = false;
    term->csi_intermediate = false;
    for (size_t i = 0; i < 16; i++) term->csi_params[i] = 0;
}

void gfxterm_ansi_handle_byte(gfxterm_t *term, uint8_t b) {
    if (term->state == GFXTERM_STATE_ESC) {
        if (b == '[') {
            term->state = GFXTERM_STATE_CSI;
            term->csi_param_count = 0;
            term->csi_private = false;
            term->csi_intermediate = false;
            for (size_t i = 0; i < 16; i++) term->csi_params[i] = 0;
            return;
        }
        if (b == ']') {
            term->state = GFXTERM_STATE_OSC;
            return;
        }
        term->state = GFXTERM_STATE_NORMAL;
        return;
    }

    if (term->state == GFXTERM_STATE_OSC) {
        if (b == '\a') term->state = GFXTERM_STATE_NORMAL;
        return;
    }

    if (term->state == GFXTERM_STATE_CSI) {
        if (b >= '0' && b <= '9') {
            if (term->csi_param_count == 0) term->csi_param_count = 1;
            size_t i = term->csi_param_count - 1;
            if (i < 16) {
                term->csi_params[i] = term->csi_params[i] * 10 + (b - '0');
            }
            return;
        }
        if (b == ';') {
            if (term->csi_param_count < 16) term->csi_param_count++;
            return;
        }
        if (b == '?') {
            term->csi_private = true;
            return;
        }
        if (b >= 0x20 && b <= 0x2F) {
            term->csi_intermediate = true;
            return;
        }
        if (b >= 0x40 && b <= 0x7E) {
            if (!term->csi_private && !term->csi_intermediate) {
                gfxterm_handle_csi(term, (char)b);
            }
            gfxterm_ansi_reset_parser(term);
            return;
        }
        gfxterm_ansi_reset_parser(term);
    }
}
