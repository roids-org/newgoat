#include <ng/arch.h>
#include <ng/log.h>
#include <ng/trap.h>
#include <printf.h>
#include <stdarg.h>

#define KLOG_COMPONENT "k/arch/trap"

[[noreturn]] void kabort(const char *reason, ...) {
    klog_newline = false;
    klcrit("The kernel encountered an unrecoverable error and can't continue: ");
    klog_newline = true;
    va_list args;
    va_start(args, reason);
    vprintf(reason, args);
    va_end(args);

    printf("\n");

    klcrit("Backtrace:");
    arch_backtrace(LL_CRITICAL, KLOG_COMPONENT);

    trap_disable();
    while (1) arch_halt();
}

[[noreturn]] void kabort_with_ctx(arch_context_t *ctx, const char *reason, ...) {
    klog_newline = false;
    klcrit("The kernel encountered an unrecoverable error and can't continue: ");
    klog_newline = true;
    va_list args;
    va_start(args, reason);
    vprintf(reason, args);
    va_end(args);

    printf("\n");

    arch_context_print(LL_CRITICAL, 
        KLOG_COMPONENT, 
        ctx);

    trap_disable();
    while (1) arch_halt();
}
