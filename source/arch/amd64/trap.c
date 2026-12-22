#include "amd64.h"
#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/arch/amd64/apic.h>
#include <ng/log.h>
#include <ng/sync/spinlock.h>
#include <ng/trap.h>
#include <stdcountof.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/trap"

#define TRAP_EXCEPTION_COUNT  0x20
#define TRAP_VECTOR_SELF_TEST 48

// Names from the SDM, Vol. 3A, Table 7-1.
static const char *const trap_exception_names[TRAP_EXCEPTION_COUNT] = {
    "Divide error", "Debug exception",
    "NMI", "Breakpoint",
    "Overflow", "BOUND range exceeded",
    "Invalid opcode", "Device not available",
    "Double fault", "Coprocessor segment overrun",
    "Invalid TSS", "Segment not present",
    "Stack-segment fault", "General protection",
    "Page fault", "Reserved",
    "x87 FPU floating-point error", "Alignment check",
    "Machine check", "SIMD floating-point exception",
    "Virtualization exception", "Control protection exception",
    "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
};

extern uint64_t trap_stubs[256];

alignas(0x10) static idt_entry_t idt[256];
static trap_handler_t            trap_handlers[256];
static spinlock_t                trap_spinlock = SPINLOCK_INIT;

void trap_load_current_cpu() {
    dtr_t idtr = {
        .address = idt,
        .size    = sizeof(idt) - 1,
    };
    lidt(&idtr);
}

void trap_init() {
    for (size_t i = 0; i < countof(idt); i++) {
        idt[i] = (idt_entry_t)IDT_KINT_ENTRY(trap_stubs[i]);
    }

    trap_load_current_cpu();

    // If interrupts aren't working, the self-test triple-faults the system.
    __asm__ volatile("int %0" :: "i"(TRAP_VECTOR_SELF_TEST));
}

ngstatus_t trap_register(uint8_t vector, trap_handler_t handler) {
    if (!handler || vector < TRAP_EXCEPTION_COUNT ||
        vector == TRAP_VECTOR_SELF_TEST || vector == TRAP_VECTOR_SPURIOUS) {
        return NGS_INVALID_PARAMETER;
    }

    scoped_spinlock_irqsr(&trap_spinlock);
    if (trap_handlers[vector]) return NGS_ALREADY_EXISTS;

    trap_handlers[vector] = handler;
    return NGS_OK;
}

bool trap_is_registered(uint8_t vector) {
    scoped_spinlock_irqsr(&trap_spinlock);
    return trap_handlers[vector] != nullptr;
}

void trap(arch_context_t *regs) {
    if (regs->intno == TRAP_VECTOR_SELF_TEST) {
        klverb("Traps are working.");
        return;
    }

    if (regs->intno < countof(trap_handlers) && trap_handlers[regs->intno]) {
        trap_handlers[regs->intno](regs);
        return;
    }

    if (regs->intno < TRAP_EXCEPTION_COUNT) {
        kabort_with_ctx(regs, "HART exception in kernel mode: %s",
                        trap_exception_names[regs->intno]);
    }

    // Without an EOI, the LAPIC would block every interrupt at this priority or
    // lower.
    if (regs->intno != TRAP_VECTOR_SPURIOUS) {
        klwarn("Unhandled interrupt 0x%lx", regs->intno);
        lapic_eoi();
    }
}

void trap_disable() { cli(); }
void trap_enable()  { sti(); }

bool trap_is_enabled() {
    uint64_t rflags;
    __asm__ volatile("pushfq\n\tpop %0" : "=r"(rflags) :: "memory");

    return (rflags & (1ull << 9)) != 0;
}
