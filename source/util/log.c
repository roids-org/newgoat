#include <ng/log.h>
#include <ng/sync/spinlock.h>
#include <printf.h>
#include <stdarg.h>
#include <stdbool.h>

const char *loglevel_str[LL_MAX] = {
    "\e[31m crit\e[0m",
    "\e[1;31merror\e[0m",
    "\e[33m warn\e[0m",
    "\e[34m info\e[0m",
    "\e[35mvbose\e[0m"
};

bool klog_newline = true;
static spinlock_t klog_spinlock = SPINLOCK_INIT;

void vklog(loglevel_t level, const char *component, const char *msg, va_list v) {
    scoped_spinlock_irqsr(&klog_spinlock);

    printf("[   0.000000; %s] %s: ",
        loglevel_str[level],
        component);

    vprintf(msg, v);

    if (klog_newline) printf("\n");
}

void klog(loglevel_t level, const char *component, const char *msg, ...) {
    va_list v;
    va_start(v, msg);
    vklog(level, component, msg, v);
    va_end(v);
}