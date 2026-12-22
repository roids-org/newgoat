#pragma once

#include <ng/log.h>
#include <ng/status.h>
#include <stddef.h>

typedef struct arch_context arch_context_t;
size_t arch_context_size();
void arch_context_print(loglevel_t level, const char *component,
                        const arch_context_t *context);

void arch_init_for_current_hart();
ngstatus_t arch_irq_init();

void arch_halt();
void arch_io_wait();

void arch_backtrace_from_ctx(arch_context_t *ctx, loglevel_t lvl,
                             const char *cmp);
void arch_backtrace(loglevel_t lvl, const char *cmp);

ngstatus_t arch_random(void *buf, size_t n);
