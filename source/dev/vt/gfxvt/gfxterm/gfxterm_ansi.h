#pragma once

#include <stdint.h>

#include "gfxterm.h"

void gfxterm_ansi_reset_parser(gfxterm_t *term);
void gfxterm_ansi_handle_byte(gfxterm_t *term, uint8_t b);
