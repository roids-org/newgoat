#pragma once

#include <ng/exec/elf.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

typedef struct ng_module {
    const char *name;

    ngstatus_t (*init)();
    void       (*dispose)();
} ng_module_t;

typedef struct ng_export {
    const char *name;
    const void *address;
} ng_export_t;

// name is nullptr when the module's symbols aren't known: offset is then from the module's base.
typedef struct modm_symbol {
    const char *module;
    const char *name;
    uintptr_t   offset;
} modm_symbol_t;

typedef struct modm_boot_file {
    const void *address;
    size_t      size;
    const char *path;
} modm_boot_file_t;

ngstatus_t         modm_init_kernel();
const elf_image_t *modm_kernel_image();

// Safe to call from anywhere, including while the kernel is aborting.
ngstatus_t modm_find_symbol(uintptr_t address, modm_symbol_t *out_symbol);

void modm_init_allbuiltin();

// The image is copied: it can be freed once this returns.
ngstatus_t modm_load(const void *image, size_t size);

void modm_load_bootmodules();

size_t     modm_boot_file_count();
ngstatus_t modm_boot_file(size_t index, modm_boot_file_t *out_file);

#define NG_MODULE_BUILTIN(module) \
    [[gnu::used, gnu::section(".ng_modules")]] \
    static const ng_module_t * const __ng_module_##module = &(module)

#define NG_EXPORT(symbol) \
    [[gnu::used, gnu::section(".ng_exports")]] \
    static const ng_export_t __ng_export_##symbol = { #symbol, &(symbol) }
