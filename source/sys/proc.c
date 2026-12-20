#include <ng/abort.h>
#include <ng/exec.h>
#include <ng/exec/elf.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/modm.h>
#include <ng/proc.h>
#include <ng/sched.h>
#include <ng/sec/rng.h>
#include <printf.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sys/proc"

#define PROCESS_STACK_SIZE (64 * 1024)

// Load bases are picked at random in [PROCESS_LOAD_MIN, PROCESS_LOAD_MIN + PROCESS_LOAD_WINDOW).
#define PROCESS_LOAD_MIN    0x0000'0001'0000'0000ull
#define PROCESS_LOAD_WINDOW 0x0000'3000'0000'0000ull

typedef struct {
    pagemap_t *pagemap;
    uintptr_t  virt;
    uintptr_t  phys;
} process_mapctx_t;

static uint64_t process_next_id;

static ngstatus_t process_map_segment(size_t offset, size_t size, mmap_prot_t prot, void *ctx) {
    process_mapctx_t *map = ctx;
    return mmu_map_region(map->pagemap, map->virt + offset, map->phys + offset, prot | prot_user, cache_default, size);
}

static ngstatus_t process_pick_base(size_t span, uintptr_t *out_base) {
    if (span >= PROCESS_LOAD_WINDOW) return NGS_OUT_OF_MEMORY;

    uint64_t random;
    auto status = rng_getu64(&random);
    if (status != NGS_OK) return status;

    *out_base = (PROCESS_LOAD_MIN + random % (PROCESS_LOAD_WINDOW - span)) & ~(PAGE_SIZE_4K - 1);
    return NGS_OK;
}

static ngstatus_t process_check_image(const void *file, size_t size, const elf_image_t *img) {
    exec_ftype type;
    auto status = elf_gettype((void *)file, size, &type);
    if (status != NGS_OK) return status;
    if (type != EXEC_EXECUTABLE) return NGS_EXEC_UNSUPPORTED_FMT;

    // Neither a dynamic linker nor thread-local storage exists yet.
    for (size_t i = 0; i < img->ehdr->e_phnum; i++) {
        auto type = img->phdrs[i].p_type;
        if (type == PT_INTERP || type == PT_TLS) return NGS_EXEC_UNSUPPORTED_FMT;
    }

    return NGS_OK;
}

static ngstatus_t process_load_image(process_t *process, const void *file, size_t size) {
    elf_image_t img;
    auto status = elf_image_open(file, size, &img);
    if (status != NGS_OK) return status;

    status = process_check_image(file, size, &img);
    if (status != NGS_OK) return status;

    // The image is built in contiguous pages through the HHDM, then mapped into the process.
    auto pages = PMM_BYTES_TO_PAGES(img.span);
    void *physical;
    status = pmm_alloc_pages(pages, &physical);
    if (status != NGS_OK) return status;

    uintptr_t base;
    auto dest = hhdmptr(physical);
    if ((status = elf_image_load(&img, dest)) != NGS_OK ||
        (status = process_pick_base(img.span, &base)) != NGS_OK ||
        (status = elf_image_relocate(&img, dest, base, nullptr, nullptr)) != NGS_OK) {
        pmm_free_pages(physical, pages);
        return status;
    }

    process_mapctx_t map = { .pagemap = process->pagemap, .virt = base, .phys = (uintptr_t)physical };
    status = elf_image_foreach_segment(&img, process_map_segment, &map);
    if (status != NGS_OK) {
        mmu_unmap_region(process->pagemap, base, pages * PAGE_SIZE_4K);
        pmm_free_pages(physical, pages);
        return status;
    }

    process->entry = base + img.ehdr->e_entry - img.vmin;
    return NGS_OK;
}

// Nothing is mapped below the stack, so an overflow faults.
static ngstatus_t process_map_stack(process_t *process) {
    constexpr auto pages = PROCESS_STACK_SIZE / PAGE_SIZE_4K;

    void *physical;
    auto status = pmm_alloc_pages(pages, &physical);
    if (status != NGS_OK) return status;
    memset(hhdmptr(physical), 0, PROCESS_STACK_SIZE);

    auto bottom = arch_user_end - PROCESS_STACK_SIZE;
    status = mmu_map_region(process->pagemap, bottom, (uintptr_t)physical, prot_read | prot_write | prot_user, cache_default, PROCESS_STACK_SIZE);
    if (status != NGS_OK) {
        mmu_unmap_region(process->pagemap, bottom, PROCESS_STACK_SIZE);
        pmm_free_pages(physical, pages);
        return status;
    }

    process->stack_top = arch_user_end;
    return NGS_OK;
}

static void process_user_start(void *arg) {
    process_t *process = arg;
    arch_user_enter(process->entry, process->stack_top);
}

[[noreturn]] static void process_end() {
    auto process = process_current();

    // Only one process runs for now: its memory is left as is.
    if (!__atomic_sub_fetch(&process->thread_count, 1, __ATOMIC_ACQ_REL)) klverb("The memory of process %s isn't freed.", process->name);

    thread_exit();
}

static const char *process_basename(const char *path) {
    const char *name = path;
    for (const char *c = path; *c; c++) {
        if (*c == '/') name = c + 1;
    }

    return name;
}

ngstatus_t process_spawn(const char *name, const void *file, size_t size, process_t **out_process) {
    if (!name || !file || !size) return NGS_INVALID_PARAMETER;

    void *physical;
    auto status = pmm_alloc_bytes(sizeof(process_t), &physical);
    if (status != NGS_OK) return status;

    process_t *process = hhdmptr(physical);
    memset(process, 0, sizeof(*process));
    process->id = __atomic_fetch_add(&process_next_id, 1, __ATOMIC_RELAXED);
    snprintf(process->name, sizeof(process->name), "%s", name);
    snprintf(process->log_component, sizeof(process->log_component), "u/%s", process->name);

    if ((status = mmu_pm_new(&process->pagemap)) != NGS_OK) {
        pmm_free_bytes(physical, sizeof(process_t));
        return status;
    }

    if ((status = process_load_image(process, file, size)) != NGS_OK ||
        (status = process_map_stack(process)) != NGS_OK) {
        klverb("The memory of the failed process %s isn't freed.", process->name);
        return status;
    }

    process->thread_count = 1;
    status = thread_create_in(process, process->name, process_user_start, process, nullptr);
    if (status != NGS_OK) return status;

    klinfo("Started process %s (%llu) at %p", process->name, process->id, (void *)process->entry);
    if (out_process) *out_process = process;
    return NGS_OK;
}

ngstatus_t process_start_init() {
    for (size_t i = 0; i < modm_boot_file_count(); i++) {
        modm_boot_file_t file;
        if (modm_boot_file(i, &file) != NGS_OK) continue;

        exec_ftype type;
        if (elf_gettype((void *)file.address, file.size, &type) != NGS_OK || type != EXEC_EXECUTABLE) continue;

        return process_spawn(process_basename(file.path), file.address, file.size, nullptr);
    }

    return NGS_NOT_FOUND;
}

process_t *process_current() {
    auto thread = thread_current();
    return thread ? thread->process : nullptr;
}

[[noreturn]] void process_exit(int64_t code) {
    auto process = process_current();
    if (!process) kabort("process_exit() called outside of a process");

    klinfo("Process %s (%llu) exited with code %lld", process->name, process->id, code);
    process_end();
}

[[noreturn]] void process_crash(const char *reason, uintptr_t address) {
    auto process = process_current();
    if (!process) kabort("process_crash() called outside of a process");

    klerrr("Process %s (%llu) crashed: %s at %p", process->name, process->id, reason, (void *)address);
    process_end();
}
