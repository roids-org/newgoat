#include "amd64.h"
#include <ng/arch.h>
#include <ng/arch/amd64/apic.h>
#include <ng/mm/baseops.h>
#include <ng/log.h>
#include <ng/module.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/main"
#define MAX_BACKTRACE_FRAMES 32
#define MAX_BACKTRACE_DISTANCE 0x10'0000

size_t arch_context_size() { return sizeof(arch_context_t); }

void arch_context_print(loglevel_t level, const char *component,
                        const arch_context_t *context) {
    if (!context) {
        klog(level, component, "Cannot print a null architecture context.");
        return;
    }

    klog(level, component,
         "rax=0x%016llx rbx=0x%016llx rcx=0x%016llx rdx=0x%016llx",
         context->rax, context->rbx, context->rcx, context->rdx);
    klog(level, component,
         "rsi=0x%016llx rdi=0x%016llx rbp=0x%016llx rsp=0x%016llx",
         context->rsi, context->rdi, context->rbp, context->rsp);
    klog(level, component,
         " r8=0x%016llx  r9=0x%016llx r10=0x%016llx r11=0x%016llx", context->r8,
         context->r9, context->r10, context->r11);
    klog(level, component,
         "r12=0x%016llx r13=0x%016llx r14=0x%016llx r15=0x%016llx",
         context->r12, context->r13, context->r14, context->r15);
    klog(level, component,
         "rip=0x%016llx interrupt=0x%llx err=0x%llx cs/ss=0x%llx/0x%llx "
         "rflags=0x%llx",
         context->rip, context->intno, context->error_code, context->cs,
         context->ss, context->rflags);

    uint64_t cr2;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    klog(level, component, "cr2=%016llx", cr2);
}

ngstatus_t arch_irq_init() {
    auto status = lapic_init_current_cpu();
    if (status != NGS_OK) return status;
    return ioapic_init();
}

void arch_halt() { hlt(); }

void arch_backtrace_from_ctx(arch_context_t *ctx, loglevel_t lvl,
                             const char *cmp) {
    uintptr_t *frame = (uintptr_t*)ctx->rbp;

    for (uint32_t index = 0; frame && index < MAX_BACKTRACE_FRAMES; index++) {
        uintptr_t address = (uintptr_t)frame;
        if (address % _Alignof(uintptr_t)) break;

        uintptr_t previous = frame[0];
        uintptr_t ra = frame[1];

        // A call that never returns leaves ra just past its function, so the
        // call instruction itself is looked up.
        const ngmodule_t *module;
        const char *name;
        uintptr_t base, offset;
        if (module_query_symbol(ra - 1, &module, &name, &base, &offset) !=
            NGS_OK) {
            klog(lvl, cmp, "#%u %p", index, (void *)ra);
        } else if (name) {
            klog(lvl, cmp, "#%u %s!%s+0x%llx (%p)", index, module->desc->name,
                 name, offset + 1, (void *)ra);
        } else {
            klog(lvl, cmp, "#%u %s+0x%llx (%p)", index, module->desc->name,
                 ra - module->vbase, (void *)ra);
        }

        if (previous <= address ||
            previous - address > MAX_BACKTRACE_DISTANCE ||
            previous % _Alignof(uintptr_t)) {
            break;
        }
        frame = (uintptr_t *)previous;
    }
}

void arch_backtrace(loglevel_t lvl, const char *cmp) {
    arch_context_t c;
    __asm__ volatile("mov %%rbp, %0" : "=r"(c.rbp));

    arch_backtrace_from_ctx(&c, lvl, cmp);
}

void arch_io_wait() { io_wait(); }
