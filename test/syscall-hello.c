#include <stdint.h>

// The stack is 16-byte aligned at process entry, so C code must be reached through a call (psABI, Process
// Initialization). RBP is cleared to mark the deepest frame.
__asm__(
    ".global _start\n"
    "_start:\n"
    "    xor %ebp, %ebp\n"
    "    call start\n"
    "    ud2\n"
);

#define SYSCALL_LOG  0
#define SYSCALL_EXIT 1

static const char hello[] = "Hello from the Userland!";

static uint64_t syscall2(uint64_t number, uint64_t arg0, uint64_t arg1) {
    uint64_t result;
    __asm__ volatile("syscall"
        : "=a"(result)
        : "a"(number), "D"(arg0), "S"(arg1)
        : "rcx", "r11", "memory");
    return result;
}

[[noreturn]] void start() {
    syscall2(SYSCALL_LOG, (uintptr_t)hello, sizeof(hello) - 1);
    syscall2(SYSCALL_EXIT, 0, 0);
    __builtin_unreachable();
}
