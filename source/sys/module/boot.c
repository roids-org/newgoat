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

    void *physical;
    status = pmm_alloc_bytes(sizeof(ngmodule_t), &physical);
    if (status != NGS_OK) return status;

    ngmodule_t *module = hhdmptr(physical);
    *module = module_kernel;
    module->desc   = desc;
    module->type   = NGMODULE_BUILTIN;
    module->status = NGMODULE_NOT_INITIALIZED;

    {
        scoped_spinlock_irqsr(&module_lock);
        status = module_check_deps_locked(desc);
        if (status == NGS_OK) module_insert_locked(module);
    }

    if (status != NGS_OK) {
        pmm_free_bytes(physical, sizeof(ngmodule_t));
        return status;
    }

    *out = module;
    return NGS_OK;
}

static const char *module_boot_name(size_t index, size_t builtin_count) {
    if (index < builtin_count) return __ng_builtin_modules_start[index]->name;

    limine_boot_file_t file;
    return limine_boot_file(index - builtin_count, &file) == NGS_OK
               ? file.path
               : "(unknown)";
}

static void module_start_or_dispose(ngmodule_t *module) {
    if (module_start(module) == NGS_OK) return;

    auto status = module_dispose(module);
    if (status != NGS_OK) {
        klerrr("Couldn't dispose of module %s: %s", module->desc->name,
               ngstatus_string(status));
    }
}

// Modules come in no particular order, so the pending ones are retried until a
// round makes no progress.
ngstatus_t module_start_boot_modules() {
    size_t builtin_count = __ng_builtin_modules_end -
                           __ng_builtin_modules_start;
    size_t boot_count    = limine_boot_file_count();
    size_t total         = builtin_count + boot_count;
    if (!total) return NGS_OK;

    void *pending_phys;
    auto status = pmm_alloc_bytes(total * sizeof(bool), &pending_phys);
    if (status != NGS_OK) return status;
    defer { pmm_free_bytes(pending_phys, total * sizeof(bool)); }

    bool *pending = hhdmptr(pending_phys);

    // Other files, such as ramdisks, are for whoever asks for them with
    // limine_boot_file().
    for (size_t i = 0; i < total; i++) {
        limine_boot_file_t file;
        pending[i] = i < builtin_count ||
                     (limine_boot_file(i - builtin_count, &file) == NGS_OK &&
                      elf_validate((void *)file.address, file.size) !=
                          NGS_EXEC_NOT_MATCHING);
    }

    for (auto progress = true; progress;) {
        progress = false;

        for (size_t i = 0; i < total; i++) {
            if (!pending[i]) continue;

            ngmodule_t *module;
            if (i < builtin_count) {
                status = module_register_builtin(__ng_builtin_modules_start[i],
                                                 &module);
            } else {
                limine_boot_file_t file;
                status = limine_boot_file(i - builtin_count, &file);
                if (status == NGS_OK) {
                    status = module_load(file.address, file.size, &module);
                }
            }

            if (status == NGS_DEPENDENCIES_UNMET) continue;

            pending[i] = false;
            progress   = true;

            if (status != NGS_OK) {
                klerrr("Couldn't load module %s: %s",
                    module_boot_name(i, builtin_count),
                    ngstatus_string(status));
            } else module_start_or_dispose(module);
        }
    }

    for (size_t i = 0; i < total; i++) {
        if (pending[i]) {
            klerrr("Couldn't load module %s: %s",
                module_boot_name(i, builtin_count),
                ngstatus_string(NGS_DEPENDENCIES_UNMET));
        }
    }

    return NGS_OK;
}
