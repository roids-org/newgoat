#include <limine.h>
#include <ng/exec.h>
#include <ng/exec/elf.h>
#include <ng/log.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>
#include <ng/modm.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/util/string.h>
#include <stddefer.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sys/modm"

typedef struct modm_dynmodule {
    struct modm_dynmodule *next;
    const ng_module_t     *module;
    uintptr_t              base;
    size_t                 size;
} modm_dynmodule_t;

typedef struct {
    uintptr_t phys;
    uintptr_t virt;
} modm_mapctx_t;

extern const ng_module_t *__ng_modules_start[];
extern const ng_module_t *__ng_modules_end[];

extern const ng_export_t __ng_exports_start[];
extern const ng_export_t __ng_exports_end[];

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 0,
};

static modm_dynmodule_t *modm_dynmodules;
static spinlock_t        modm_dynmodules_lock = SPINLOCK_INIT;

void modm_init_allbuiltin() {
    for (const ng_module_t **module = __ng_modules_start;
         module < __ng_modules_end;
         module++) {
        if (!*module) {
            klerrr("Skipping null module entry");
            continue;
        }

        auto name 
            = (*module)->name ? (*module)->name : "(unnamed)";

        if (!(*module)->init) {
            klerrr("Module %s has no init function", name);
            continue;
        }

        auto status = (*module)->init();
        if (status != NGS_OK) {
            klerrr("Failed to initialize module %s: %s",
                   name, ngstatus_string(status));
            continue;
        }

        klverb("Initialized module %s", name);
    }
}

static ngstatus_t modm_resolve_export(const char *name, void *, uint64_t *out) {
    auto export = __ng_exports_start;
    while (export < __ng_exports_end && strcmp(export->name, name) != 0) export++;

    if (export == __ng_exports_end) {
        klerrr("Module imports unknown kernel symbol '%s'", name);
        return NGS_NOT_FOUND;
    }

    *out = (uint64_t)(uintptr_t)export->address;
    return NGS_OK;
}

static ngstatus_t modm_map_segment(size_t offset, size_t size, mmap_prot_t prot, void *ctx) {
    modm_mapctx_t *map = ctx;
    return mmu_map_region(pm_kernel, 
        map->virt + offset, 
        map->phys + offset, 
        prot, cache_default, 
        size);
}

static ngstatus_t modm_check_segments(const elf_image_t *img) {
    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto type = img->phdrs[i].p_type;
        if (type == PT_INTERP || type == PT_TLS) {
            return NGS_EXEC_UNSUPPORTED_FMT;
        }
    }

    return NGS_OK;
}

ngstatus_t modm_load(const void *image, size_t size) {
    if (!image || !size) return NGS_INVALID_PARAMETER;

    elf_image_t img;
    ngstatus_t status;
    if ((status = elf_image_open(image, size, &img)) != NGS_OK) return status;

    exec_ftype type;
    if ((status = elf_gettype((void *)image, 
        size, 
        &type)) != NGS_OK) 
        return status;
    if (type != EXEC_KERNEL_MODULE) return NGS_EXEC_UNSUPPORTED_FMT;

    if ((status = modm_check_segments(&img)) != NGS_OK) return status;

    auto keep_record = false;
    auto keep_memory = false;

    void *record_phys;
    if ((status = pmm_alloc_bytes(sizeof(modm_dynmodule_t), 
        &record_phys)) != NGS_OK) 
        return status;
    defer { if (!keep_record) pmm_free_bytes(record_phys, sizeof(modm_dynmodule_t)); }

    void *phys;
    if ((status = pmm_alloc_pages(img.span / PAGE_SIZE_4K, 
        &phys)) != NGS_OK) 
        return status;
    defer { if (!keep_memory) pmm_free_pages(phys, img.span / PAGE_SIZE_4K); }

    void *virt;
    if ((status = vaa_alloc(vaa_kernel_ctx, 
        img.span, 
        &virt)) != NGS_OK) 
        return status;
    defer { if (!keep_memory) vaa_free(vaa_kernel_ctx, virt, img.span); }

    // Everything is written through the HHDM, so the final mappings can be
    // created with their final permissions right away.
    auto hhdm = hhdmptr(phys);
    if ((status = elf_image_load(&img, hhdm)) != NGS_OK) return status;
    if ((status = elf_image_relocate(&img, hhdm, (uintptr_t)virt, modm_resolve_export, nullptr)) != NGS_OK) return status;

    uintptr_t desc_addr;
    size_t desc_size;
    status = elf_image_find_section(&img, ".ng_module", &desc_addr, &desc_size);
    if (status == NGS_NOT_FOUND) klerrr("Module has no .ng_module section");
    if (status != NGS_OK) return status;
    if (desc_size != sizeof(ng_module_t)) return NGS_EXEC_INVALID_FMT;

    auto module = (const ng_module_t *)((uintptr_t)virt - img.vmin + desc_addr);

    // Pages can't be unmapped yet, so from here on the memory stays reserved
    // even if loading fails.
    keep_memory = true;

    modm_mapctx_t map = { .phys = (uintptr_t)phys, .virt = (uintptr_t)virt };
    if ((status = elf_image_foreach_segment(&img, modm_map_segment, &map)) != NGS_OK) {
        klerrr("Failed to map module, leaking %lu bytes", (uint64_t)img.span);
        return status;
    }

    auto name = module->name ? module->name : "(unnamed)";

    if (!module->init) {
        klerrr("Module %s has no init function, leaking %lu bytes", name, (uint64_t)img.span);
        return NGS_EXEC_INVALID_FMT;
    }

    if ((status = module->init()) != NGS_OK) {
        klerrr("Failed to initialize module %s: %s, leaking %lu bytes",
               name, ngstatus_string(status), (uint64_t)img.span);
        return status;
    }

    modm_dynmodule_t *record = hhdmptr(record_phys);
    record->module = module;
    record->base   = (uintptr_t)virt;
    record->size   = img.span;
    keep_record    = true;

    {
        scoped_spinlock_irqsr(&modm_dynmodules_lock);
        record->next = modm_dynmodules;
        modm_dynmodules = record;
    }

    klinfo("Loaded module %s at %p", name, virt);
    return NGS_OK;
}

void modm_load_bootmodules() {
    auto response = module_request.response;
    if (!response) return;

    for (uint64_t i = 0; i < response->module_count; i++) {
        auto file = response->modules[i];
        auto path = file->path ? file->path : "(unknown)";

        auto status = modm_load(file->address, file->size);
        if (status != NGS_OK) klerrr("Failed to load module %s: %s", path, ngstatus_string(status));
    }
}
