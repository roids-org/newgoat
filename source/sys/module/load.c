#include "internal.h"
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

typedef struct {
    uintptr_t phys;
    uintptr_t virt;
} module_mapctx_t;

// What a module's file says about it. Addresses are link-time ones.
typedef struct {
    elf_image_t image;
    uintptr_t   desc_address;
    uintptr_t   exports_address;
    size_t      export_count;
} module_file_t;

extern const ng_export_t __ng_exports_start[];
extern const ng_export_t __ng_exports_end[];

static ngstatus_t module_resolve_nothing(const char *, void *, uint64_t *out) {
    *out = 0;
    return NGS_OK;
}

static bool module_find_export(const ng_export_t *exports, size_t count,
                               const char *name, uint64_t *out) {
    for (size_t i = 0; i < count; i++) {
        if (strcmp(exports[i].name, name)) continue;

        *out = (uint64_t)(uintptr_t)exports[i].address;
        return true;
    }

    return false;
}

// Only segments are mapped, not the gaps between them. Returns how many bytes
// are left from a link-time address to its segment's end.
static size_t module_segment_room(const elf_image_t *img, uintptr_t address) {
    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto phdr = &img->phdrs[i];
        if (phdr->p_type != PT_LOAD || address < phdr->p_vaddr) continue;

        auto offset = address - phdr->p_vaddr;
        if (offset < phdr->p_memsz) return phdr->p_memsz - offset;
    }

    return 0;
}

static size_t module_pointer_room(const ngmodule_t *module,
                                  const void *pointer) {
    auto address = (uintptr_t)pointer - module->vbase + module->image.vmin;
    return module_segment_room(&module->image, address);
}

static bool module_string_is_mapped(const ngmodule_t *module,
                                    const char *string) {
    return strisvalid(string, module_pointer_room(module, string));
}

// Makes sure that reading what the descriptor points to can't fault.
static ngstatus_t module_check_pointers(const ngmodule_t *module) {
    auto desc = module->desc;

    if (desc->description &&
        !module_string_is_mapped(module, desc->description)) {
        return NGS_EXEC_INVALID_FMT;
    }

    if (!desc->dependency_count) return NGS_OK;

    auto size = (size_t)desc->dependency_count * sizeof(const char *);
    if ((uintptr_t)desc->dependencies % alignof(const char *) ||
        size > module_pointer_room(module, desc->dependencies)) {
        return NGS_EXEC_INVALID_FMT;
    }

    for (uint32_t i = 0; i < desc->dependency_count; i++) {
        if (!module_string_is_mapped(module, desc->dependencies[i])) {
            return NGS_EXEC_INVALID_FMT;
        }
    }

    return NGS_OK;
}

// Runs with module_lock held. Only the module's dependencies are searched, in
// the order it lists them.
static ngstatus_t module_resolve(const char *name, void *ctx, uint64_t *out) {
    const ngmodule_t *module = ctx;

    // A broken module's imports may overwrite its own descriptor.
    auto status = module_check_pointers(module);
    if (status != NGS_OK) return status;

    auto desc = module->desc;
    for (uint32_t i = 0; i < desc->dependency_count; i++) {
        auto dependency = module_find_locked(desc->dependencies[i]);
        if (!dependency) return NGS_EXEC_INVALID_FMT;

        const ng_export_t *exports = __ng_exports_start;
        size_t count = __ng_exports_end - __ng_exports_start;
        if (dependency->type == NGMODULE_DYNAMIC) {
            exports = dependency->exports;
            count   = dependency->export_count;
        }

        if (module_find_export(exports, count, name, out)) return NGS_OK;
    }

    klerrr("Module %s imports unknown symbol '%s'", desc->name, name);
    return NGS_NOT_FOUND;
}

static ngstatus_t module_map_segment(size_t offset, size_t size,
                                     mmap_prot_t prot, void *ctx) {
    module_mapctx_t *map = ctx;
    return mmu_map_region(pm_kernel, map->virt + offset, map->phys + offset,
                          prot, cache_default, size);
}

static ngstatus_t module_check_segments(const elf_image_t *img) {
    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto type = img->phdrs[i].p_type;
        if (type == PT_INTERP || type == PT_TLS) {
            return NGS_EXEC_UNSUPPORTED_FMT;
        }
    }

    return NGS_OK;
}

static ngstatus_t module_find_table(const elf_image_t *img, const char *section,
                                    size_t entry_size, uintptr_t *out_address,
                                    size_t *out_size) {
    uintptr_t address;
    size_t    size;
    auto status = elf_image_find_section(img, section, &address, &size);
    if (status != NGS_OK) return status;

    if (address % 8 || size % entry_size) return NGS_EXEC_INVALID_FMT;
    if (size > module_segment_room(img, address)) return NGS_EXEC_INVALID_FMT;

    *out_address = address;
    *out_size    = size;
    return NGS_OK;
}

static ngstatus_t module_inspect(const uint8_t *base, size_t size,
                                 module_file_t *out_file) {
    exec_ftype type;
    auto status = elf_gettype(base, size, &type);
    if (status != NGS_OK) return status;
    if (type != EXEC_KERNEL_MODULE) return NGS_EXEC_UNSUPPORTED_FMT;

    module_file_t file = {};
    status = elf_image_open(base, size, &file.image);
    if (status != NGS_OK) return status;

    status = module_check_segments(&file.image);
    if (status != NGS_OK) return status;

    size_t desc_size;
    status = module_find_table(&file.image, ".ngmodule_desc",
                               sizeof(ngmodule_desc_t), &file.desc_address,
                               &desc_size);
    if (status == NGS_NOT_FOUND) klerrr("Module has no .ngmodule_desc section");
    if (status != NGS_OK) return status;
    if (desc_size != sizeof(ngmodule_desc_t)) return NGS_EXEC_INVALID_FMT;

    // Modules that don't export anything have no such section.
    size_t exports_size = 0;
    status = module_find_table(&file.image, ".ng_exports", sizeof(ng_export_t),
                               &file.exports_address, &exports_size);
    if (status != NGS_OK && status != NGS_NOT_FOUND) return status;
    file.export_count = exports_size / sizeof(ng_export_t);

    *out_file = file;
    return NGS_OK;
}

// Can run again on an already relocated image: relocations don't depend on the
// value they replace.
static ngstatus_t module_relocate(const ngmodule_t *module,
                                  elf_resolver_t resolve, void *ctx) {
    return elf_image_relocate(&module->image, hhdmptr((void *)module->pbase),
                              module->vbase, resolve, ctx);
}

// Everything is written through the HHDM, so that the mappings get their final
// permissions right away. Only the module's own pointers are filled in, so that
// its descriptor can be read before its imports are known.
static ngstatus_t module_map(const ngmodule_t *module) {
    auto status = elf_image_load(&module->image,
                                 hhdmptr((void *)module->pbase));
    if (status != NGS_OK) return status;

    status = module_relocate(module, module_resolve_nothing, nullptr);
    if (status != NGS_OK) return status;

    module_mapctx_t map = { .phys = module->pbase, .virt = module->vbase };
    return elf_image_foreach_segment(&module->image, module_map_segment, &map);
}

static ngstatus_t module_check(const ngmodule_t *module) {
    auto status = module_check_pointers(module);
    if (status != NGS_OK) return status;

    return module_check_desc(module->desc);
}

static ngstatus_t module_link(ngmodule_t *module) {
    scoped_spinlock_irqsr(&module_lock);

    auto status = module_check_deps_locked(module->desc);
    if (status != NGS_OK) return status;

    status = module_relocate(module, module_resolve, module);
    if (status != NGS_OK) return status;

    // The imports may have changed the descriptor.
    status = module_check(module);
    if (status != NGS_OK) return status;

    status = module_check_deps_locked(module->desc);
    if (status != NGS_OK) return status;

    for (size_t i = 0; i < module->export_count; i++) {
        if (!module_string_is_mapped(module, module->exports[i].name)) {
            return NGS_EXEC_INVALID_FMT;
        }
    }

    module_insert_locked(module);
    return NGS_OK;
}

ngstatus_t module_load(const uint8_t *base, size_t size, ngmodule_t **out) {
    if (!base || !size || !out) return NGS_INVALID_PARAMETER;
    if (!module_tail) return NGS_NOT_INITIALIZED;

    module_file_t file;
    auto status = module_inspect(base, size, &file);
    if (status != NGS_OK) return status;

    auto keep = false;
    auto span = file.image.span;

    void *module_phys;
    status = pmm_alloc_bytes(sizeof(ngmodule_t), &module_phys);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(module_phys, sizeof(ngmodule_t)); }

    auto file_pages = PMM_BYTES_TO_PAGES(size);
    void *file_phys;
    status = pmm_alloc_pages(file_pages, &file_phys);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_pages(file_phys, file_pages); }

    auto pages = PMM_BYTES_TO_PAGES(span);
    void *phys;
    status = pmm_alloc_pages(pages, &phys);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_pages(phys, pages); }

    void *virt;
    status = vaa_alloc(vaa_kernel_ctx, span, &virt);
    if (status != NGS_OK) return status;
    defer { if (!keep) vaa_free(vaa_kernel_ctx, virt, span); }

    ngmodule_t *module = hhdmptr(module_phys);
    *module = (ngmodule_t) {
        .type       = NGMODULE_DYNAMIC,
        .status     = NGMODULE_NOT_INITIALIZED,
        .pbase      = (uintptr_t)phys,
        .vbase      = (uintptr_t)virt,
        .span       = span,
        .file_phys  = file_phys,
        .file_pages = file_pages,
    };

    auto file_copy = hhdmptr(file_phys);
    memcpy(file_copy, base, size);
    status = elf_image_open(file_copy, size, &module->image);
    if (status != NGS_OK) return status;

    defer { if (!keep) mmu_unmap_region(pm_kernel, module->vbase, span); }
    status = module_map(module);
    if (status != NGS_OK) return status;

    auto bias = module->vbase - module->image.vmin;
    module->desc = (const ngmodule_desc_t *)(bias + file.desc_address);
    if (file.export_count) {
        module->exports = (const ng_export_t *)(bias + file.exports_address);
        module->export_count = file.export_count;
    }

    status = module_check(module);
    if (status != NGS_OK) return status;

    status = module_link(module);
    if (status != NGS_OK) return status;

    keep = true;
    klinfo("Loaded module %s at %p", module->desc->name, virt);

    *out = module;
    return NGS_OK;
}
