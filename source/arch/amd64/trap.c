#include "amd64.h"
#include <ng/arch.h>
#include <ng/abort.h>
#include <ng/log.h>
#include <ng/proc.h>
#include <ng/sched.h>
#include <ng/sync/spinlock.h>
#include <ng/trap.h>
#include <printf.h>
#include <stddefer.h>

#define KLOG_COMPONENT "k/arch/trap"

alignas(0x10) idt_entry_t idt[256];
static void (*trap_handlers[256])(arch_context_t *);
extern uint64_t trap_stubs[256];

static spinlock_t trap_spinlock;

// Names from the SDM, Vol. 3A, Table 7-1.
static const char *const trap_exception_names[0x20] = {
    "Divide error", "Debug exception", "NMI", "Breakpoint",
    "Overflow", "BOUND range exceeded", "Invalid opcode", "Device not available",
    "Double fault", "Coprocessor segment overrun", "Invalid TSS", "Segment not present",
    "Stack-segment fault", "General protection", "Page fault", "Reserved",
    "x87 FPU floating-point error", "Alignment check", "Machine check", "SIMD floating-point exception",
    "Virtualization exception", "Control protection exception", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
};

static void trap_load_idt() {
    dtr_t idtr = (dtr_t) {
        .address = idt,
        .size = 256 * sizeof(idt_entry_t) - 1
    };
    lidt(&idtr);
}

void trap_load_current_cpu() {
    trap_load_idt();
}

ngstatus_t trap_init() {
    spinlock_init(&trap_spinlock);

    for (int i = 0; i < 256; i++) idt[i] = (idt_entry_t)IDT_KINT_ENTRY(trap_stubs[i]);

    trap_load_idt();

    // Interrupt 48 is a self-test to check if interrupts are working. If not, it will triple-fault the system.
    __asm("int $48");
    return NGS_OK;
}

ngstatus_t trap_register(uint8_t vector, void (*handler)(arch_context_t *)) {
    if (vector < 0x20 || vector == 48 ||
        vector == TRAP_VECTOR_SPURIOUS || handler == nullptr ||
        !idt[vector].attributes || !idt[vector].kcode_selector) {
        return NGS_INVALID_PARAMETER;
    }

    scoped_spinlock_irqsr(&trap_spinlock);

    if (trap_handlers[vector]) return NGS_INVALID_PARAMETER;

    trap_handlers[vector] = handler;
    return NGS_OK;
}

bool trap_is_registered(uint8_t vector) {
    scoped_spinlock_irqsr(&trap_spinlock);
    return trap_handlers[vector] != nullptr;
}

void trap(arch_context_t *regs) {
    if (regs->intno == 48) {
        klverb("Traps are working.");
        return;
    }

    if (regs->intno < 256 && trap_handlers[regs->intno]) {
        trap_handlers[regs->intno](regs);
        if (regs->intno >= 0x20) sched_trap_exit();
        return;
    }

    if (regs->intno < 0x20 && (regs->cs & 3)) process_crash(trap_exception_names[regs->intno], regs->rip);
    if (regs->intno < 0x20) kabort_with_ctx(regs, "HART exception in kernel mode");

    // Without an EOI, the LAPIC would block every interrupt at this priority or lower.
    if (regs->intno != TRAP_VECTOR_SPURIOUS) {
        klwarn("Unhandled interrupt 0x%lx", regs->intno);
        lapic_eoi();
    }
}

void trap_disable() { cli(); }
void trap_enable()  { sti(); }

bool trap_is_enabled() {
    uint64_t rflags;

    __asm__ volatile (
        "pushfq\n"
        "pop %0"
        : "=r"(rflags)
        :
        : "memory"
    );

    return (rflags & (1ull << 9)) != 0;
}
