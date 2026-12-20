#pragma once

#include <ng/status.h>

typedef struct ng_module {
    const char *name;

    ngstatus_t (*init)();
    void       (*dispose)();
} ng_module_t;

void modm_init_allbuiltin();

#define NG_MODULE_BUILTIN(module) \
    [[gnu::used, gnu::section(".ng_modules")]] \
    static const ng_module_t * const __ng_module_##module = &(module)
