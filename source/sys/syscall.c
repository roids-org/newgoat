#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/proc.h>
#include <ng/syscall.h>
#include <stdint.h>

#define SYSCALL_LOG_MAX 1024

// User memory is read through the HHDM after checking the process's own page tables, so a bad pointer can't fault
// in the kernel.
ngstatus_t syscall_copy_from_user(void *dest, uintptr_t src, size_t size) {
    auto process = process_current();
    if (!process || !dest) return NGS_INVALID_PARAMETER;
    if (src >= arch_user_end || size > arch_user_end - src) return NGS_INVALID_PARAMETER;

    uint8_t *out = dest;
    while (size) {
        uintptr_t phys;
        mmap_prot_t prot;
        if (mmu_lookup(process->pagemap, src, &phys, &prot) != NGS_OK || !(prot & prot_user)) return NGS_INVALID_PARAMETER;

        size_t chunk = PAGE_SIZE_4K - src % PAGE_SIZE_4K;
        if (chunk > size) chunk = size;

        memcpy(out, hhdmptr((void *)phys), chunk);
        out  += chunk;
        src  += chunk;
        size -= chunk;
    }

    return NGS_OK;
}

static ngstatus_t syscall_log(const uint64_t args[SYSCALL_ARG_COUNT]) {
    auto size = args[1];
    if (size > SYSCALL_LOG_MAX) return NGS_INVALID_PARAMETER;

    char text[SYSCALL_LOG_MAX];
    auto status = syscall_copy_from_user(text, args[0], size);
    if (status != NGS_OK) return status;

    klog(LL_INFO, process_current()->log_component, "%.*s", (int)size, text);
    return NGS_OK;
}

uint64_t syscall_dispatch(uint64_t number, const uint64_t args[SYSCALL_ARG_COUNT]) {
    switch (number) {
        case SYSCALL_LOG:  return syscall_log(args);
        case SYSCALL_EXIT: process_exit((int64_t)args[0]);
        default:           return NGS_UNSUPPORTED;
    }
}
