#pragma once

#include <ng/arch.h>

[[noreturn, gnu::format(printf, 1, 2)]]
void kabort(const char *reason, ...);

[[noreturn, gnu::format(printf, 2, 3)]]
void kabort_with_ctx(arch_context_t *ctx, const char *reason, ...);