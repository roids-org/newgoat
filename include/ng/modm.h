#pragma once

#include <ng/status.h>
#include <stddef.h>

typedef struct ng_module {
    const char *name;

    ngstatus_t (*init)();
    void       (*dispose)();
} ng_module_t;

typedef struct ng_export {
    const char *name;
    const void *address;
} ng_export_t;

void modm_init_allbuiltin();

// The image is copied: it can be freed once this returns.
ngstatus_t modm_load(const void *image, size_t size);

void modm_load_bootmodules();

#define NG_MODULE_BUILTIN(module) \
    [[gnu::used, gnu::section(".ng_modules")]] \
    static const ng_module_t * const __ng_module_##module = &(module)

#define NG_EXPORT(symbol) \
    [[gnu::used, gnu::section(".ng_exports")]] \
    static const ng_export_t __ng_export_##symbol = { #symbol, &(symbol) }
