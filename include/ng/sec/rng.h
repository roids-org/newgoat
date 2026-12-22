#pragma once

#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

void rng_init();

ngstatus_t rng_reseed();
ngstatus_t rng_get(void *out, size_t n);
ngstatus_t rng_getu64(uint64_t *out);
ngstatus_t rng_getu32(uint32_t *out);
