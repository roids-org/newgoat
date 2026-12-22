#include "ansi.h"

bool gfxterm_ansi_handle_erase(gfxterm_t *term, char final) {
    auto mode = gfxterm_csi_param(term, 0, 0);

    switch (final) {
        case 'J': gfxterm_clear_screen(term, mode); return true;
        case 'K': gfxterm_clear_line(term, mode);   return true;
        default:  return false;
    }
}
