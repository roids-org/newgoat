// A voluntary switch only keeps what the psABI says a callee preserves: RBX, RBP, R12-R15 and the MXCSR control bits.
// A preempted thread's other registers, XMM included, are already in the trap frame on its own stack.

.section .text

// void arch_thread_switch(uintptr_t *old_sp, uintptr_t new_sp)
.global arch_thread_switch
arch_thread_switch:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    sub $8, %rsp
    stmxcsr (%rsp)

    mov %rsp, (%rdi)
    mov %rsi, %rsp

    ldmxcsr (%rsp)
    add $8, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret

// A new thread's first switch returns here, with its entry point in R12 and its argument in R13.
.global arch_thread_trampoline
arch_thread_trampoline:
    mov %r12, %rdi
    mov %r13, %rsi
    call sched_thread_start
    ud2
