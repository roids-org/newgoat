#include "internal.h"
#include <ng/exec/elf.h>
#include <ng/limine.h>
#include <ng/log.h>
#include <ng/mm/pmm.h>
#include <ng/module.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stddefer.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sys/module"

extern const ngmodule_desc_t *const __ng_builtin_modules_start[];
extern const ngmodule_desc_t *const __ng_builtin_modules_end[];

static ngstatus_t module_register_builtin(const ngmodule_desc_t *desc,
                                          ngmodule_t **out) {
    auto status = module_check_desc(desc);
    if (status != NGS_OK) return status;

    auto keep = false;

    void *physical;
    status = pmm_alloc_bytes(sizeof(ngmodule_t), &physical);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(physical, sizeof(ngmodule_t)); }

    ngmodule_t *module = hhdmptr(physical);
    *module = module_kernel;
    module->desc   = desc;
    module->type   = NGMODULE_BUILTIN;
    module->status = NGMODULE_NOT_INITIALIZED;

    {
        scoped_spinlock_irqsr(&module_lock);
        status = module_check_deps_locked(desc);
        if (status != NGS_OK) return status;

        module_insert_locked(module);
    }

    keep = true;
    *out = module;
    return NGS_OK;
}

// Boot modules are numbered with the built-in ones first, then Limine's files.
static size_t module_builtin_count() {
    return __ng_builtin_modules_end - __ng_builtin_modules_start;
}

static const char *module_boot_name(size_t index) {
    auto builtin_count = module_builtin_count();
    if (index < builtin_count) return __ng_builtin_modules_start[index]->name;

    limine_boot_file_t file;
    auto status = limine_boot_file(index - builtin_count, &file);
    return status == NGS_OK ? file.path : "(unknown)";
}

// Other files, such as ramdisks, are for whoever asks for them with
// limine_boot_file().
static bool module_boot_is_module(size_t index) {
    auto builtin_count = module_builtin_count();
    if (index < builtin_count) return true;

    limine_boot_file_t file;
    auto status = limine_boot_file(index - builtin_count, &file);
    if (status != NGS_OK) return false;

    status = elf_validate((void *)file.address, file.size);
    return status != NGS_EXEC_NOT_MATCHING;
}

static ngstatus_t module_boot_load(size_t index, ngmodule_t **out) {
    auto builtin_count = module_builtin_count();
    if (index < builtin_count) {
        return module_register_builtin(__ng_builtin_modules_start[index], out);
    }

    limine_boot_file_t file;
    auto status = limine_boot_file(index - builtin_count, &file);
    if (status != NGS_OK) return status;

    return module_load(file.address, file.size, out);
}

static void module_start_or_dispose(ngmodule_t *module) {
    if (module_start(module) == NGS_OK) return;

    auto status = module_dispose(module);
    if (status != NGS_OK) {
        klerrr("Couldn't dispose of module %s: %s", module->desc->name,
               ngstatus_string(status));
    }
}

// Returns whether any pending module was loaded or given up on.
static bool module_boot_round(bool *pending, size_t total) {
    auto progress = false;

    for (size_t i = 0; i < total; i++) {
        if (!pending[i]) continue;

        ngmodule_t *module;
        auto status = module_boot_load(i, &module);
        if (status == NGS_DEPENDENCIES_UNMET) continue;

        pending[i] = false;
        progress   = true;

        if (status == NGS_OK) module_start_or_dispose(module);
        else {
            klerrr("Couldn't load module %s: %s", module_boot_name(i),
                   ngstatus_string(status));
        }
    }

    return progress;
}

// Modules come in no particular order, so the pending ones are retried until a
// round makes no progress.
ngstatus_t module_start_boot_modules() {
    auto total = module_builtin_count() + limine_boot_file_count();
    if (!total) return NGS_OK;

    void *pending_phys;
    auto status = pmm_alloc_bytes(total * sizeof(bool), &pending_phys);
    if (status != NGS_OK) return status;
    defer { pmm_free_bytes(pending_phys, total * sizeof(bool)); }

    bool *pending = hhdmptr(pending_phys);
    for (size_t i = 0; i < total; i++) pending[i] = module_boot_is_module(i);

    while (module_boot_round(pending, total));

    for (size_t i = 0; i < total; i++) {
        if (!pending[i]) continue;

        klerrr("Couldn't load module %s: %s", module_boot_name(i),
               ngstatus_string(NGS_DEPENDENCIES_UNMET));
    }

    return NGS_OK;
}
