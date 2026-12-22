#include "internal.h"
#include <limine.h>
#include <ng/exec.h>
#include <ng/exec/elf.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>
#include <ng/module.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/util/string.h>
#include <stddefer.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sys/module"

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_file_request
    executable_file_request = {
        .id = LIMINE_EXECUTABLE_FILE_REQUEST_ID,
        .revision = 0,
    };

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_address_request
    executable_address_request = {
        .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
        .revision = 0,
    };

static const ngmodule_desc_t module_kernel_desc = {
    .magic = NGMODULE_DESC_MAGIC,
    .name  = NGMODULE_KERNEL_NAME,
};

ngmodule_t  module_kernel;
ngmodule_t *module_tail;
spinlock_t  module_lock = SPINLOCK_INIT;

static bool module_kernel_ready;

const ngmodule_t *module_get_kernel() {
    if (module_kernel_ready) return &module_kernel;

    auto file_response    = executable_file_request.response;
    auto address_response = executable_address_request.response;

    if (!file_response || !file_response->executable_file ||
        !address_response) {
        return nullptr;
    }

    auto file = file_response->executable_file;

    exec_ftype type;
    auto status = elf_gettype(file->address, file->size, &type);
    if (status != NGS_OK || type != EXEC_KERNEL) return nullptr;

    auto module = &module_kernel;
    status = elf_image_open(file->address, file->size, &module->image);
    if (status != NGS_OK) return nullptr;

    module->desc   = &module_kernel_desc;
    module->type   = NGMODULE_KERNEL;
    module->status = NGMODULE_ONLINE;
    module->vbase  = module->image.vmin;
    module->pbase  = address_response->physical_base +
                     (module->image.vmin - address_response->virtual_base);
    module->span   = module->image.span;

    module_kernel_ready = true;
    return module;
}

ngmodule_t *module_find_locked(const char *name) {
    for (auto module = &module_kernel; module; module = module->next) {
        if (!strcmp(module->desc->name, name)) return module;
    }

    return nullptr;
}

static bool module_depends_on(const ngmodule_desc_t *desc, const char *name) {
    for (uint32_t i = 0; i < desc->dependency_count; i++) {
        if (!strcmp(desc->dependencies[i], name)) return true;
    }

    return false;
}

ngstatus_t module_check_desc(const ngmodule_desc_t *desc) {
    if (desc->magic != NGMODULE_DESC_MAGIC) return NGS_EXEC_INVALID_FMT;

    if (!desc->name[0] || !strisvalid(desc->name, NGMODULE_NAME_SIZE)) {
        return NGS_EXEC_INVALID_FMT;
    }

    if (!desc->init || !desc->dispose) return NGS_EXEC_INVALID_FMT;

    if (!module_depends_on(desc, NGMODULE_KERNEL_NAME)) {
        return NGS_EXEC_INVALID_FMT;
    }

    return NGS_OK;
}

ngstatus_t module_check_deps_locked(const ngmodule_desc_t *desc) {
    if (module_find_locked(desc->name)) return NGS_ALREADY_EXISTS;

    for (uint32_t i = 0; i < desc->dependency_count; i++) {
        auto dependency = module_find_locked(desc->dependencies[i]);
        if (!dependency || dependency->status != NGMODULE_ONLINE) {
            return NGS_DEPENDENCIES_UNMET;
        }
    }

    return NGS_OK;
}

void module_insert_locked(ngmodule_t *module) {
    module->next = nullptr;
    module_tail->next = module;
    module_tail = module;
}

static bool module_has_dependents_locked(const ngmodule_t *module) {
    for (auto other = &module_kernel; other; other = other->next) {
        if (module_depends_on(other->desc, module->desc->name)) return true;
    }

    return false;
}

static void module_unlink_locked(ngmodule_t *module) {
    auto previous = &module_kernel;
    while (previous->next != module) previous = previous->next;

    previous->next = module->next;
    if (module_tail == module) module_tail = previous;
}

ngstatus_t module_start(ngmodule_t *module) {
    if (!module) return NGS_INVALID_PARAMETER;

    {
        scoped_spinlock_irqsr(&module_lock);
        if (module->type == NGMODULE_KERNEL ||
            module->status != NGMODULE_NOT_INITIALIZED) {
            return NGS_ALREADY_LOADED;
        }
        module->status = NGMODULE_INITIALIZING;
    }

    auto status = module->desc->init();

    {
        scoped_spinlock_irqsr(&module_lock);
        module->status = status == NGS_OK ? NGMODULE_ONLINE : NGMODULE_FAILURE;
    }

    if (status != NGS_OK) {
        klerrr("Module %s failed to initialize: %s", module->desc->name,
               ngstatus_string(status));
        return status;
    }

    klverb("Module %s is online", module->desc->name);
    return NGS_OK;
}

static void module_free(ngmodule_t *module) {
    // Built-in modules live in the kernel's memory, which can't be unmapped.
    if (module->type == NGMODULE_DYNAMIC) {
        mmu_unmap_region(pm_kernel, module->vbase, module->span);
        pmm_free_pages((void *)module->pbase, PMM_BYTES_TO_PAGES(module->span));
        vaa_free(vaa_kernel_ctx, (void *)module->vbase, module->span);
        pmm_free_pages(module->file_phys, module->file_pages);
    }

    pmm_free_bytes(physptr(module), sizeof(ngmodule_t));
}

ngstatus_t module_dispose(ngmodule_t *module) {
    if (!module) return NGS_INVALID_PARAMETER;

    bool ran;

    {
        scoped_spinlock_irqsr(&module_lock);
        if (module->type == NGMODULE_KERNEL) return NGS_UNSUPPORTED;
        if (module->status == NGMODULE_INITIALIZING ||
            module->status == NGMODULE_DISPOSING) {
            return NGS_NOT_READY;
        }

        // Whatever its status, a dependent has already been relocated against
        // this module's addresses.
        if (module_has_dependents_locked(module)) return NGS_UNSUPPORTED;

        ran = module->status != NGMODULE_NOT_INITIALIZED;
        if (ran) module->status = NGMODULE_DISPOSING;
        else module_unlink_locked(module);
    }

    if (ran) {
        module->desc->dispose();

        scoped_spinlock_irqsr(&module_lock);
        module_unlink_locked(module);
    }

    klverb("Disposed of module %s", module->desc->name);
    module_free(module);
    return NGS_OK;
}

ngstatus_t module_query_symbol(uintptr_t address, const ngmodule_t **out_module,
                               const char **out_symname, uintptr_t *out_symbase,
                               uintptr_t *out_offset) {
    if (!out_module || !out_symname || !out_symbase || !out_offset) {
        return NGS_INVALID_PARAMETER;
    }
    if (!module_kernel_ready) return NGS_UNKNOWN;

    irq_state_t irq;
    if (!spinlock_try_acquire_irqsave(&module_lock, &irq)) return NGS_NOT_READY;
    defer { spinlock_release_irqrestore(&module_lock, irq); }

    for (auto module = &module_kernel; module; module = module->next) {
        if (module->type == NGMODULE_BUILTIN) continue;
        if (address < module->vbase ||
            address - module->vbase >= module->span) {
            continue;
        }

        *out_module  = module;
        *out_symname = nullptr;
        *out_symbase = 0;
        *out_offset  = 0;

        const char *name;
        uintptr_t offset;
        if (elf_image_find_symbol(&module->image,
                                  address - module->vbase + module->image.vmin,
                                  &name, &offset) == NGS_OK) {
            *out_symname = name;
            *out_symbase = address - offset;
            *out_offset  = offset;
        }

        return NGS_OK;
    }

    return NGS_UNKNOWN;
}

size_t module_count() {
    if (!module_kernel_ready) return 0;

    scoped_spinlock_irqsr(&module_lock);

    size_t count = 0;
    for (auto module = &module_kernel; module; module = module->next) count++;

    return count;
}

ngstatus_t module_get(size_t index, const ngmodule_t **out) {
    if (!out) return NGS_INVALID_PARAMETER;
    if (!module_kernel_ready) return NGS_NOT_INITIALIZED;

    scoped_spinlock_irqsr(&module_lock);

    auto module = &module_kernel;
    for (size_t i = 0; module && i < index; i++) module = module->next;
    if (!module) return NGS_INVALID_PARAMETER;

    *out = module;
    return NGS_OK;
}

ngstatus_t module_init() {
    if (!module_get_kernel()) return NGS_NOT_INITIALIZED;

    {
        scoped_spinlock_irqsr(&module_lock);
        if (module_tail) return NGS_OK;
        module_tail = &module_kernel;
    }

    return module_start_boot_modules();
}
