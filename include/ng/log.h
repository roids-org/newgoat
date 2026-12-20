#pragma once

#include <stdarg.h>
#include <stdbool.h>

typedef enum {
    LL_CRITICAL,
    LL_ERROR,
    LL_WARNING,
    LL_INFO,
    LL_VERBOSE,
    LL_MAX
} loglevel_t;

extern const char *loglevel_str[LL_MAX];
extern bool klog_newline;

void vklog(loglevel_t level, const char *component, const char *msg, va_list v);
void klog(loglevel_t level, const char *component, const char *msg, ...);

#define klcrit(...) klog(LL_CRITICAL, KLOG_COMPONENT, __VA_ARGS__)
#define klverb(...) klog(LL_VERBOSE,  KLOG_COMPONENT, __VA_ARGS__)
#define klerrr(...) klog(LL_ERROR,    KLOG_COMPONENT, __VA_ARGS__)
#define klwarn(...) klog(LL_WARNING,  KLOG_COMPONENT, __VA_ARGS__)
#define klinfo(...) klog(LL_INFO,     KLOG_COMPONENT, __VA_ARGS__)
