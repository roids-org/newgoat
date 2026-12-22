#pragma once

#include <stdint.h>

#define div_round_up(x, y)                                                     \
    (((uint64_t)(x) + ((uint64_t)(y) - 1)) / (uint64_t)(y))
#define align_up(x, y)     (div_round_up(x, y) * (uint64_t)(y))
#define align_down(x, y)   (((uint64_t)(x) / (uint64_t)(y)) * (uint64_t)(y))
