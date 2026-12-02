#pragma once

#define NG_MODULE_BUILTIN(module) \
    static const ng_module_t * const __ng_module_##module \
    __attribute__((used, section(".ng_modules"))) = &(module)
    
typedef struct ng_module {
    const char *name;

    bool (*init)(void);
    void (*dispose)(void);
} ng_module_t;

void modm_init_allbuiltin();