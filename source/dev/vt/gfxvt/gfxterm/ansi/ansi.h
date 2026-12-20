#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../gfxterm.h"

void gfxterm_ansi_handle_sgr(gfxterm_t *term);
bool gfxterm_ansi_handle_cursor(gfxterm_t *term, char final, uint32_t n);
bool gfxterm_ansi_handle_erase(gfxterm_t *term, char final);
