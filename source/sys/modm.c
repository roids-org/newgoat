#include <limine.h>
#include <ng/exec.h>
#include <ng/exec/elf.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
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
    // Copied: a module that fails to initialize is freed, but its record stays.
    char                   name[32];
    const ng_module_t     *module;
    uintptr_t              base;
    size_t                 size;

    // Opened on a copy of the module's file, kept for its symbols.
    elf_image_t            image;
    bool                   has_image;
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

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_executable_file_request executable_file_request = {
    .id = LIMINE_EXECUTABLE_FILE_REQUEST_ID,
    .revision = 0,
};

static modm_dynmodule_t  modm_kernel = { .name = "newgoat" };
static modm_dynmodule_t *modm_dynmodules;
static spinlock_t        modm_dynmodules_lock = SPINLOCK_INIT;

ngstatus_t modm_init_kernel() {
    if (modm_kernel.has_image) return NGS_OK;

    auto response = executable_file_request.response;
    if (!response || !response->executable_file) return NGS_EXPECTATION_FAILED;

    auto file = response->executable_file;

    exec_ftype type;
    auto status = elf_gettype(file->address, file->size, &type);
    if (status != NGS_OK) return status;
    if (type != EXEC_KERNEL) return NGS_EXEC_UNSUPPORTED_FMT;

    if ((status = elf_image_open(file->address, file->size, &modm_kernel.image)) != NGS_OK) return status;

    modm_kernel.base      = modm_kernel.image.vmin;
    modm_kernel.size      = modm_kernel.image.span;
    modm_kernel.has_image = true;

    __atomic_store_n(&modm_dynmodules, &modm_kernel, __ATOMIC_RELEASE);
    return NGS_OK;
}

const elf_image_t *modm_kernel_image() {
    return modm_kernel.has_image ? &modm_kernel.image : nullptr;
}

ngstatus_t modm_find_symbol(uintptr_t address, modm_symbol_t *out_symbol) {
    if (!out_symbol) return NGS_INVALID_PARAMETER;

    // Records are only ever added, and each one is complete before it's published, so no lock is needed.
    auto record = __atomic_load_n(&modm_dynmodules, __ATOMIC_ACQUIRE);
    while (record && (address < record->base ||
        address - record->base >= __atomic_load_n(&record->size, __ATOMIC_RELAXED))) {
        record = record->next;
    }
    if (!record) return NGS_NOT_FOUND;

    *out_symbol = (modm_symbol_t){ .module = record->name, .offset = address - record->base };

    const char *name;
    uintptr_t offset;
    auto link_address = address - record->base + record->image.vmin;
    if (record->has_image && elf_image_find_symbol(&record->image, link_address, &name, &offset) == NGS_OK) {
        out_symbol->name   = name;
        out_symbol->offset = offset;
    }

    return NGS_OK;
}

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
        &type)) != NGS_OK) {
        return status;
    }
    if (type != EXEC_KERNEL_MODULE) return NGS_EXEC_UNSUPPORTED_FMT;

    if ((status = modm_check_segments(&img)) != NGS_OK) return status;

    auto keep_record = false;
    auto keep_memory = false;

    void *record_phys;
    if ((status = pmm_alloc_bytes(sizeof(modm_dynmodule_t), 
        &record_phys)) != NGS_OK) {
        return status;
    }
    defer { if (!keep_record) pmm_free_bytes(record_phys, sizeof(modm_dynmodule_t)); }

    // The caller may free its file, so symbols are looked up in a copy.
    auto file_pages = PMM_BYTES_TO_PAGES(size);
    void *file_phys;
    if ((status = pmm_alloc_pages(file_pages, &file_phys)) != NGS_OK) return status;
    defer { if (!keep_record) pmm_free_pages(file_phys, file_pages); }

    auto file_copy = hhdmptr(file_phys);
    memcpy(file_copy, image, size);

    elf_image_t kept_img;
    if ((status = elf_image_open(file_copy, size, &kept_img)) != NGS_OK) return status;

    void *phys;
    if ((status = pmm_alloc_pages(img.span / PAGE_SIZE_4K, 
        &phys)) != NGS_OK) {
        return status;
    }
    defer { if (!keep_memory) pmm_free_pages(phys, img.span / PAGE_SIZE_4K); }

    void *virt;
    if ((status = vaa_alloc(vaa_kernel_ctx, 
        img.span, 
        &virt)) != NGS_OK) {
        return status;
    }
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

    defer { if (!keep_memory) mmu_unmap_region(pm_kernel, (uintptr_t)virt, img.span); }

    modm_mapctx_t map = { .phys = (uintptr_t)phys, .virt = (uintptr_t)virt };
    if ((status = elf_image_foreach_segment(&img, modm_map_segment, &map)) != NGS_OK) {
        klerrr("Failed to map module");
        return status;
    }

    auto name = module->name ? module->name : "(unnamed)";

    if (!module->init) {
        klerrr("Module %s has no init function", name);
        return NGS_EXEC_INVALID_FMT;
    }

    modm_dynmodule_t *record = hhdmptr(record_phys);
    *record = (modm_dynmodule_t){
        .module    = module,
        .base      = (uintptr_t)virt,
        .size      = img.span,
        .has_image = true,
        .image     = kept_img
    };

    auto name_length = strlen(name);
    if (name_length >= sizeof(record->name)) name_length = sizeof(record->name) - 1;
    memcpy(record->name, name, name_length);

    // Published before init, so that a backtrace from inside init can name the module.
    keep_record = true;
    {
        scoped_spinlock_irqsr(&modm_dynmodules_lock);
        record->next = modm_dynmodules;
        __atomic_store_n(&modm_dynmodules, record, __ATOMIC_RELEASE);
    }

    if ((status = module->init()) != NGS_OK) {
        klerrr("Failed to initialize module %s: %s", name, ngstatus_string(status));
        if (module->dispose) module->dispose();

        // A backtrace may still be reading the record and its file copy, so only the module's memory is freed.
        __atomic_store_n(&record->size, 0, __ATOMIC_RELEASE);
        return status;
    }

    keep_memory = true;

    klinfo("Loaded module %s at %p", name, virt);
    return NGS_OK;
}

void modm_load_bootmodules() {
    auto response = module_request.response;
    if (!response) return;

    for (uint64_t i = 0; i < response->module_count; i++) {
        auto file = response->modules[i];
        auto path = file->path ? file->path : "(unknown)";

        // Executables are user programs, started by process_start_init().
        exec_ftype type;
        if (elf_gettype(file->address, file->size, &type) == NGS_OK && type == EXEC_EXECUTABLE) continue;

        auto status = modm_load(file->address, file->size);
        if (status != NGS_OK) klerrr("Failed to load module %s: %s", path, ngstatus_string(status));
    }
}

size_t modm_boot_file_count() {
    auto response = module_request.response;
    return response ? response->module_count : 0;
}

ngstatus_t modm_boot_file(size_t index, modm_boot_file_t *out_file) {
    if (!out_file) return NGS_INVALID_PARAMETER;
    if (index >= modm_boot_file_count()) return NGS_NOT_FOUND;

    auto file = module_request.response->modules[index];
    *out_file = (modm_boot_file_t) {
        .address = file->address,
        .size    = file->size,
        .path    = file->path ? file->path : "(unknown)",
    };
    return NGS_OK;
}
