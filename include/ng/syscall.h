#pragma once

#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define SYSCALL_LOG  0
#define SYSCALL_EXIT 1

#define SYSCALL_ARG_COUNT 6

uint64_t   syscall_dispatch(uint64_t number, const uint64_t args[SYSCALL_ARG_COUNT]);
ngstatus_t syscall_copy_from_user(void *dest, uintptr_t src, size_t size);

ngstatus_t arch_syscall_init_current_hart();
