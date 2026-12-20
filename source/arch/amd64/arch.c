#include "amd64.h"
#include <ng/arch.h>
#include <ng/arch/amd64/apic.h>
#include <ng/kem.h>
#include <ng/mm/baseops.h>
#include <ng/log.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/main"
#define MAX_BACKTRACE_FRAMES 32
#define MAX_BACKTRACE_DISTANCE 0x100000

size_t arch_context_size() { return sizeof(arch_context_t); }

void arch_context_print(loglevel_t level, const char *component, const arch_context_t *context) {
    if (!context) {
        klog(level, component, "Cannot print a null architecture context.");
        return;
    }

    klog(level, component, "rax=0x%016llx rbx=0x%016llx rcx=0x%016llx rdx=0x%016llx",
        context->rax,
        context->rbx,
        context->rcx,
        context->rdx);
    klog(level, component, "rsi=0x%016llx rdi=0x%016llx rbp=0x%016llx rsp=0x%016llx",
        context->rsi,
        context->rdi,
        context->rbp,
        context->rsp);
    klog(level, component, " r8=0x%016llx  r9=0x%016llx r10=0x%016llx r11=0x%016llx",
        context->r8,
        context->r9,
        context->r10,
        context->r11);
    klog(level, component, "r12=0x%016llx r13=0x%016llx r14=0x%016llx r15=0x%016llx",
        context->r12,
        context->r13,
        context->r14,
        context->r15);
    klog(level, component, "rip=0x%016llx interrupt=0x%llx err=0x%llx cs/ss=0x%llx/0x%llx rflags=0x%llx",
        context->rip,
        context->intno,
        context->error_code,
        context->cs,
        context->ss,
        context->rflags);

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

void arch_backtrace(loglevel_t lvl, const char *cmp) {
    uintptr_t *frame;
    __asm__ volatile("mov %%rbp, %0" : "=r"(frame));

    for (uint32_t index = 0; frame && index < MAX_BACKTRACE_FRAMES; index++) {
        uintptr_t address = (uintptr_t)frame;
        if (address % _Alignof(uintptr_t)) break;

        uintptr_t previous = frame[0];
        uintptr_t ra = frame[1];

        kem_symbol_t symbol;
        if (kem_get_symbol(ra, &symbol) == NGS_OK) klog(lvl, cmp, "#%u %s+0x%llx(%p)", index, symbol.name, symbol.offset, (void *)ra);
        else klog(lvl, cmp, "#%u %p", index, (void *)ra);

        if (previous <= address || previous - address > MAX_BACKTRACE_DISTANCE ||
            previous % _Alignof(uintptr_t)) {
            break;
        }
        frame = (uintptr_t *)previous;
    }
}

#define ARCH_RAND_RETRIES 10
#define RDSEED_RETRIES    128

static bool rand_init, has_rdrand, has_rdseed;

static void arch_rand_init() {
    if (rand_init) return;

    auto result = cpuid(0, 0);
    
    uint32_t maxleaf = result.eax;
    if (maxleaf >= 1) { 
        result = cpuid(1, 0); 
        has_rdrand = result.ecx & (1u << 30); 
    }

    if (maxleaf >= 7) { 
        result = cpuid(7, 0); 
        has_rdseed = result.ebx & (1u << 18);
    }

    rand_init = true;
}

static bool sane(uint64_t v) { return v != 0 && v != ~0ULL; }

static bool rdrand64(uint64_t *out) {
    for (int i = 0; i < ARCH_RAND_RETRIES; i++) {
        uint64_t v; _Defer { memzero_explicit(&v, sizeof v); }
        uint8_t ok;

        __asm__ volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok) :: "cc");
        if (ok && sane(v)) { *out = v; return true; }
    }
    return false;
}

static bool rdseed64(uint64_t *out) {
    for (int i = 0; i < RDSEED_RETRIES; i++) {
        uint64_t v; _Defer { memzero_explicit(&v, sizeof v); }
        uint8_t ok;

        __asm__ volatile("rdseed %0; setc %1" : "=r"(v), "=qm"(ok) :: "cc");
        if (ok && sane(v)) { *out = v; return true; }
        __asm__ volatile("pause");
    }
    return false;
}

ngstatus_t arch_random(void *buf, size_t n) {
    if (!buf || !n) return NGS_INVALID_PARAMETER;

    if (!rand_init) arch_rand_init();
    if (!has_rdrand && !has_rdseed) return NGS_UNSUPPORTED;

    const size_t total = n;
    uint8_t *p = buf;

    while (n) {
        uint64_t v; _Defer { memzero_explicit(&v, sizeof v); }

        bool ok = (has_rdseed && rdseed64(&v)) || (has_rdrand && rdrand64(&v));
        if (!ok) { 
            memzero_explicit(buf, total); 
            memzero_explicit(&v, sizeof v); 
            return NGS_NOT_READY; 
        }

        size_t k = n < 8 ? n : 8;
        memcpy(p, &v, k);
        p += k; n -= k;
    }

    return NGS_OK;
}

void arch_io_wait() { io_wait(); }
