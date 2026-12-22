#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/log.h>
#include <ng/trap.h>
#include <printf.h>
#include <stdarg.h>
#include <stdbool.h>

#define KLOG_COMPONENT "k/sys/abort"

bool kabort_active;
static bool kabort_started;

// Only the first HART to abort prints anything.
static bool kabort_begin() {
    trap_disable();
    if (__atomic_exchange_n(&kabort_started, true, __ATOMIC_ACQ_REL)) {
        return false;
    }

    __atomic_store_n(&kabort_active, true, __ATOMIC_RELEASE);
    return true;
}

[[noreturn]] static void kabort_halt() {
    trap_disable();
    for (;;) arch_halt();
}

static void kabort_print_reason(const char *reason, va_list args) {
    klog_newline = false;
    klcrit(
        "The kernel encountered an unrecoverable error and can't continue: ");
    klog_newline = true;

    vprintf(reason, args);
    printf("\n");
}

[[noreturn]] void kabort(const char *reason, ...) {
    if (!kabort_begin()) kabort_halt();

    va_list args;
    va_start(args, reason);
    kabort_print_reason(reason, args);
    va_end(args);

    klcrit("Backtrace:");
    arch_backtrace(LL_CRITICAL, KLOG_COMPONENT);

    kabort_halt();
}

[[noreturn]] void kabort_with_ctx(arch_context_t *ctx, const char *reason,
                                  ...) {
    if (!kabort_begin()) kabort_halt();

    va_list args;
    va_start(args, reason);
    kabort_print_reason(reason, args);
    va_end(args);

    arch_context_print(LL_CRITICAL, KLOG_COMPONENT, ctx);

    klcrit("Backtrace:");
    arch_backtrace(LL_CRITICAL, KLOG_COMPONENT);

    kabort_halt();
}
