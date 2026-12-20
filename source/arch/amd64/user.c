#include "amd64.h"
#include <ng/mp.h>
#include <ng/proc.h>
#include <ng/syscall.h>
#include <stddef.h>
#include <stdint.h>

#define RFLAGS_TF (1ull << 8)
#define RFLAGS_IF (1ull << 9)
#define RFLAGS_DF (1ull << 10)
#define RFLAGS_AC (1ull << 18)

// SYSCALL loads CS from bits 47:32 and SS 8 above it. SYSRET loads SS from bits 63:48 + 8 and CS from + 16.
#define STAR_VALUE  ((uint64_t)GDT_DATA64_OFF << 48 | (uint64_t)GDT_CODE64_OFF << 32)
#define FMASK_VALUE (RFLAGS_TF | RFLAGS_IF | RFLAGS_DF | RFLAGS_AC)

typedef struct [[gnu::packed]] {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t rip, rflags, rsp;
} syscall_frame_t;

static_assert(offsetof(mp_hart_t, kernel_stack) == 8,  "syscall.S expects the kernel stack at offset 8");
static_assert(offsetof(mp_hart_t, user_stack)   == 16, "syscall.S expects the user stack at offset 16");

const uintptr_t arch_user_end = 0x7FFF'FFFF'F000;

void arch_syscall_entry();

ngstatus_t arch_syscall_init_current_hart() {
    wrmsr(MSR_IA32_STAR, STAR_VALUE);
    wrmsr(MSR_IA32_LSTAR, (uintptr_t)arch_syscall_entry);
    wrmsr(MSR_IA32_SFMASK, FMASK_VALUE);

    // The user's GS base while the kernel runs.
    wrmsr(MSR_IA32_KERNEL_GS_BASE, 0);
    wrmsr(MSR_IA32_EFER, rdmsr(MSR_IA32_EFER) | MSR_IA32_EFER_SCE);
    return NGS_OK;
}

void syscall_amd64(syscall_frame_t *frame) {
    const uint64_t args[SYSCALL_ARG_COUNT] = { frame->rdi, frame->rsi, frame->rdx, frame->r10, frame->r8, frame->r9 };
    frame->rax = syscall_dispatch(frame->rax, args);

    if (frame->rcx >= arch_user_end) process_crash("Returning to a non-user address", frame->rcx);
}
