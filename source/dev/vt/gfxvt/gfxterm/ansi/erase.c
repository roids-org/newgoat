#include "ansi.h"

bool gfxterm_ansi_handle_erase(gfxterm_t *term, char final) {
    uint32_t mode = term->csi_param_count ? term->csi_params[0] : 0;

    if (final == 'J') {
        gfxterm_clear_screen(term, (int)mode);
        return true;
    }
    if (final == 'K') {
        gfxterm_clear_line(term, (int)mode);
        return true;
    }

    return false;
}
