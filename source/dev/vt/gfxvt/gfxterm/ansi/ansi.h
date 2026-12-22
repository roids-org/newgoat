#pragma once

#include "../gfxterm.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Missing parameters and zeroes both mean the default value.
static inline uint32_t gfxterm_csi_param(const gfxterm_t *term, size_t i,
                                         uint32_t def) {
    if (i >= term->csi_param_count || !term->csi_params[i]) return def;

    return term->csi_params[i];
}

void gfxterm_ansi_handle_sgr(gfxterm_t *term);
bool gfxterm_ansi_handle_cursor(gfxterm_t *term, char final);
bool gfxterm_ansi_handle_erase(gfxterm_t *term, char final);
