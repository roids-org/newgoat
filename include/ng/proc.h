#pragma once

#include <ng/mm/mmu.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define PROCESS_NAME_SIZE      32
#define PROCESS_COMPONENT_SIZE (PROCESS_NAME_SIZE + 2)

typedef struct process {
    uint64_t   id;
    char       name[PROCESS_NAME_SIZE];
    char       log_component[PROCESS_COMPONENT_SIZE];
    pagemap_t *pagemap;

    uintptr_t entry;
    uintptr_t stack_top;
    size_t    thread_count;
} process_t;

ngstatus_t process_spawn(const char *name, const void *file, size_t size, process_t **out_process);
ngstatus_t process_start_init();
process_t *process_current();

[[noreturn]] void process_exit(int64_t code);
[[noreturn]] void process_crash(const char *reason, uintptr_t address);

// The first address past the user half. It stops a page early, so SYSCALL can never leave a non-canonical
// return address (SDM Vol. 2B, SYSRET).
extern const uintptr_t arch_user_end;

[[noreturn]] void arch_user_enter(uintptr_t entry, uintptr_t stack);
