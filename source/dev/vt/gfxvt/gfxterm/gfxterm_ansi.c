#include "gfxterm_ansi.h"
#include "ansi/ansi.h"
#include <ng/mm/baseops.h>
#include <stdcountof.h>

static void gfxterm_handle_csi(gfxterm_t *term, char final) {
    if (term->csi_private || term->csi_intermediate) return;

    if (final == 'm') {
        gfxterm_ansi_handle_sgr(term);
        return;
    }

    if (!gfxterm_ansi_handle_cursor(term, final)) {
        gfxterm_ansi_handle_erase(term, final);
    }
}

void gfxterm_ansi_reset_parser(gfxterm_t *term) {
    term->state            = GFXTERM_STATE_NORMAL;
    term->csi_param_count  = 0;
    term->csi_private      = false;
    term->csi_intermediate = false;
    memset(term->csi_params, 0, sizeof(term->csi_params));
}

static void gfxterm_handle_esc_byte(gfxterm_t *term, uint8_t b) {
    gfxterm_ansi_reset_parser(term);

    if (b == '[') term->state = GFXTERM_STATE_CSI;
    if (b == ']') term->state = GFXTERM_STATE_OSC;
}

static void gfxterm_handle_csi_byte(gfxterm_t *term, uint8_t b) {
    if (b >= '0' && b <= '9') {
        if (!term->csi_param_count) term->csi_param_count = 1;

        auto param = &term->csi_params[term->csi_param_count - 1];
        *param = *param * 10 + (b - '0');
        return;
    }

    if (b == ';') {
        if (term->csi_param_count < countof(term->csi_params)) {
            term->csi_param_count++;
        }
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

    if (b >= 0x40 && b <= 0x7E) gfxterm_handle_csi(term, (char)b);

    gfxterm_ansi_reset_parser(term);
}

void gfxterm_ansi_handle_byte(gfxterm_t *term, uint8_t b) {
    switch (term->state) {
        case GFXTERM_STATE_ESC: gfxterm_handle_esc_byte(term, b); break;
        case GFXTERM_STATE_CSI: gfxterm_handle_csi_byte(term, b); break;

        case GFXTERM_STATE_OSC:
            if (b == '\a') term->state = GFXTERM_STATE_NORMAL;
            break;

        default: break;
    }
}
