#pragma once

#include <ng/exec/elf.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define NGMODULE_NAME_SIZE   128
#define NGMODULE_DESC_MAGIC  0x00474E45'564F4C49ull
#define NGMODULE_KERNEL_NAME "ng"

// Exported by every module in its .ngmodule_desc section. Its layout is part of the module ABI.
typedef struct ngmodule_desc {
    uint64_t           magic;
    char               name[NGMODULE_NAME_SIZE];
    const char        *description;
    const char *const *dependencies;
    uint32_t           dependency_count;
    uint32_t           min_kernel_version;
    ngstatus_t       (*init)();

    // Also called when init fails, to release whatever it acquired.
    void             (*dispose)();
} ngmodule_desc_t;

typedef struct ng_export {
    const char *name;
    const void *address;
} ng_export_t;

typedef enum {
    NGMODULE_KERNEL,
    NGMODULE_BUILTIN,
    NGMODULE_DYNAMIC,
} ngmodule_type_t;

typedef enum {
    NGMODULE_NOT_INITIALIZED,
    NGMODULE_INITIALIZING,
    NGMODULE_ONLINE,
    NGMODULE_DISPOSING,
    NGMODULE_FAILURE,
} ngmodule_status_t;

typedef struct ngmodule {
    const ngmodule_desc_t *desc;
    ngmodule_type_t        type;
    ngmodule_status_t      status;

    // Built-in modules and the kernel share the kernel's image and memory region.
    elf_image_t image;
    uintptr_t   pbase;
    uintptr_t   vbase;
    size_t      span;

    struct ngmodule *next;

    // Dynamic modules only. Symbols are looked up in a copy of the file, as the caller may free its own.
    const ng_export_t *exports;
    size_t             export_count;
    void              *file_phys;
    size_t             file_pages;
} ngmodule_t;

typedef struct module_boot_file {
    const void *address;
    size_t      size;
    const char *path;
} module_boot_file_t;

static_assert(alignof(ngmodule_desc_t) == 8);
static_assert(offsetof(ngmodule_desc_t, name) == 8);
static_assert(offsetof(ngmodule_desc_t, description) == 136);
static_assert(offsetof(ngmodule_desc_t, dependencies) == 144);
static_assert(offsetof(ngmodule_desc_t, dependency_count) == 152);
static_assert(offsetof(ngmodule_desc_t, min_kernel_version) == 156);
static_assert(offsetof(ngmodule_desc_t, init) == 160);
static_assert(offsetof(ngmodule_desc_t, dispose) == 168);
static_assert(sizeof(ngmodule_desc_t) == 176);

// Usable before the memory manager is up: the kernel's record needs no allocation.
const ngmodule_t *module_get_kernel();

ngstatus_t module_init();

// The image is copied: it can be freed once this returns.
ngstatus_t module_load(const uint8_t *base, size_t size, ngmodule_t **out);
ngstatus_t module_start(ngmodule_t *module);
ngstatus_t module_dispose(ngmodule_t *module);

// Safe to call while the kernel is aborting: it gives up with NGS_NOT_READY rather than wait for the module list.
ngstatus_t module_query_symbol(uintptr_t address, const ngmodule_t **out_module, const char **out_symname,
                               uintptr_t *out_symbase, uintptr_t *out_offset);

size_t     module_count();
ngstatus_t module_get(size_t index, const ngmodule_t **out);

// Every file the bootloader passed, modules or not.
size_t     module_boot_file_count();
ngstatus_t module_boot_file(size_t index, module_boot_file_t *out);

#define NG_MODULE_DESC(desc) \
    [[gnu::used, gnu::section(".ngmodule_desc")]] \
    static const ngmodule_desc_t desc

#define NG_MODULE_BUILTIN(desc) \
    [[gnu::used, gnu::section(".ng_builtin_modules")]] \
    static const ngmodule_desc_t * const __ng_builtin_##desc = &(desc)

#define NG_EXPORT(symbol) \
    [[gnu::used, gnu::section(".ng_exports")]] \
    static const ng_export_t __ng_export_##symbol = { #symbol, &(symbol) }
