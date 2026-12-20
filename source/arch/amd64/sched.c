#include "amd64.h"
#include <ng/arch/amd64/apic.h>
#include <ng/mp.h>
#include <ng/sched.h>
#include <ng/trap.h>
#include <stdint.h>

#define SCHED_KICK_VECTOR   0xFC
#define SCHED_MXCSR_DEFAULT 0x1F80

void arch_thread_trampoline();

static void sched_kick_handler(arch_context_t *) {
    sched_kicked();
    lapic_eoi();
}

ngstatus_t arch_sched_init() {
    return trap_register(SCHED_KICK_VECTOR, sched_kick_handler);
}

// Interrupts and syscalls from ring 3 land on the top of the incoming thread's stack.
void arch_thread_prepare(thread_t *thread) {
    if (!thread->stack_top) return;

    auto hart = mp_current();
    hart->kernel_stack = thread->stack_top;
    ((mp_hart_amd64_t *)hart->prv_data)->tss->rsp0 = thread->stack_top;
}

void arch_sched_kick(mp_hart_t *hart) {
    lapic_ipi(hart->hwid, SCHED_KICK_VECTOR);
}

// Lays out the frame arch_thread_switch pops, so the first switch returns into the trampoline.
uintptr_t arch_thread_stack_init(uintptr_t top, void (*entry)(void *arg), void *arg) {
    auto frame = (uint64_t *)(top & ~0xFull) - 8;

    frame[0] = SCHED_MXCSR_DEFAULT;
    frame[1] = 0;                  // R15
    frame[2] = 0;                  // R14
    frame[3] = (uintptr_t)arg;     // R13
    frame[4] = (uintptr_t)entry;   // R12
    frame[5] = 0;                  // RBX
    frame[6] = 0;                  // RBP, which ends backtraces
    frame[7] = (uintptr_t)arch_thread_trampoline;

    return (uintptr_t)frame;
}
