#pragma once

#include <ng/arch.h>
#include <stdbool.h>

// Set once a HART aborts: logging and VTs then stop taking their locks, which
// the aborting HART may already hold.
extern bool kabort_active;

[[noreturn, gnu::format(printf, 1, 2)]]
void kabort(const char *reason, ...);

[[noreturn, gnu::format(printf, 2, 3)]]
void kabort_with_ctx(arch_context_t *ctx, const char *reason, ...);
