#include <stdbool.h>
#include <stdint.h>

static const char hello[] = "Hello from the Userland!";

[[noreturn]] void _start(void) {
    uint64_t syscall_result;

    __asm__ volatile("syscall"
        : "=a"(syscall_result)
        : "0"(0ull), "D"(hello)
        : "rcx", "r11", "memory");

    (void)syscall_result;
    while (true) {}
}
