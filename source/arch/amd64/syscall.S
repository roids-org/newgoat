// Offsets in mp_hart_t, checked by static assertions in user.c.
#define HART_KERNEL_STACK 8
#define HART_USER_STACK   16

#define MXCSR_DEFAULT 0x1F80
#define USER_CS       0x23
#define USER_SS       0x1B
#define USER_RFLAGS   0x202

.section .rodata
.balign 4
syscall_mxcsr_default:
    .long MXCSR_DEFAULT

.section .text

// SYSCALL leaves the user RIP in RCX and RFLAGS in R11, and FMASK has cleared IF, so nothing can interrupt this
// before the kernel stack is loaded.
.global arch_syscall_entry
arch_syscall_entry:
    swapgs
    mov %rsp, %gs:HART_USER_STACK
    mov %gs:HART_KERNEL_STACK, %rsp

    pushq %gs:HART_USER_STACK
    pushq %r11
    pushq %rcx

    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    // The user may have unmasked floating-point exceptions, which kernel code must not see.
    sub $512, %rsp
    fxsave64 (%rsp)
    ldmxcsr syscall_mxcsr_default(%rip)

    sti
    lea 512(%rsp), %rdi
    call syscall_amd64
    cli

    fxrstor64 (%rsp)
    add $512, %rsp

    // Popping RCX and R11 gives back the user RIP and RFLAGS that SYSRET needs.
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax

    // IF stays clear until SYSRET, so no interrupt runs on the user stack (SDM Vol. 2B, SYSRET).
    mov 16(%rsp), %rsp
    swapgs
    sysretq

// [[noreturn]] void arch_user_enter(uintptr_t entry, uintptr_t stack)
.global arch_user_enter
arch_user_enter:
    cli

    pushq $USER_SS
    pushq %rsi
    pushq $USER_RFLAGS
    pushq $USER_CS
    pushq %rdi

    fninit
    ldmxcsr syscall_mxcsr_default(%rip)
    pxor %xmm0, %xmm0
    pxor %xmm1, %xmm1
    pxor %xmm2, %xmm2
    pxor %xmm3, %xmm3
    pxor %xmm4, %xmm4
    pxor %xmm5, %xmm5
    pxor %xmm6, %xmm6
    pxor %xmm7, %xmm7
    pxor %xmm8, %xmm8
    pxor %xmm9, %xmm9
    pxor %xmm10, %xmm10
    pxor %xmm11, %xmm11
    pxor %xmm12, %xmm12
    pxor %xmm13, %xmm13
    pxor %xmm14, %xmm14
    pxor %xmm15, %xmm15

    xor %eax, %eax
    xor %ebx, %ebx
    xor %ecx, %ecx
    xor %edx, %edx
    xor %esi, %esi
    xor %edi, %edi
    xor %ebp, %ebp
    xor %r8d, %r8d
    xor %r9d, %r9d
    xor %r10d, %r10d
    xor %r11d, %r11d
    xor %r12d, %r12d
    xor %r13d, %r13d
    xor %r14d, %r14d
    xor %r15d, %r15d

    swapgs
    iretq
