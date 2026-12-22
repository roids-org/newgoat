#include <ng/abort.h>
#include <ng/log.h>
#include <ng/module.h>
#include <ng/sync/spinlock.h>
#include <printf.h>
#include <stdarg.h>
#include <stdbool.h>

const char *loglevel_str[LL_MAX] = {
    "\x1b[31mC\x1b[39m",
    "\x1b[31mE\x1b[39m",
    "\x1b[33mW\x1b[39m",
    "\x1b[34mI\x1b[39m",
    "\x1b[35mV\x1b[39m"
};

bool klog_newline = true;
static spinlock_t klog_spinlock = SPINLOCK_INIT;

static void klog_print(loglevel_t level, const char *component, const char *msg,
                       va_list v) {
    printf("\x1b[1m%s: [%s] ",
        component,
        loglevel_str[level]);

    vprintf(msg, v);

    printf("\x1b[0m");

    if (klog_newline) printf("\n");
}

void vklog(loglevel_t level, const char *component, const char *msg,
           va_list v) {
    if (__atomic_load_n(&kabort_active, __ATOMIC_ACQUIRE)) {
        klog_print(level, component, msg, v);
        return;
    }

    scoped_spinlock_irqsr(&klog_spinlock);
    klog_print(level, component, msg, v);
}

void klog(loglevel_t level, const char *component, const char *msg, ...) {
    va_list v;
    va_start(v, msg);
    vklog(level, component, msg, v);
    va_end(v);
}

NG_EXPORT(klog);
