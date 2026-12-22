#include "amd64.h"
#include <ng/abort.h>
#include <ng/align.h>
#include <ng/arch/amd64/apic.h>
#include <ng/mm/mmu.h>
#include <ng/mp.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/trap.h>
#include <stddef.h>
#include <stddefer.h>
#include <stdint.h>

#define TLB_SHOOTDOWN_VECTOR 0xFE
#define TLB_MAX_INVLPG_PAGES 32

static spinlock_t tlb_lock = SPINLOCK_INIT;
static uint32_t   tlb_ready_harts;

// A new request is only published once every ready hart acknowledged the
// previous one.
static struct {
    uintptr_t virt;
    size_t    size;
    uint64_t  generation;
    uint32_t  remaining;
} tlb_request;

static void tlb_invalidate_local(uintptr_t virt, size_t size) {
    auto start = align_down(virt, PAGE_SIZE_4K);
    auto pages = (align_up(virt + size, PAGE_SIZE_4K) - start) / PAGE_SIZE_4K;

    // Kernel pages aren't global, so reloading CR3 flushes them too.
    if (pages > TLB_MAX_INVLPG_PAGES) {
        load_cr3(read_cr3());
        return;
    }

    for (size_t i = 0; i < pages; i++) invlpg(start + i * PAGE_SIZE_4K);
}

static mp_hart_amd64_t *tlb_current_hart() {
    auto hart = mp_current();
    return hart ? hart->prv_data : nullptr;
}

static void tlb_service(mp_hart_amd64_t *hart) {
    if (!hart || !hart->tlb_ready) return;

    auto generation =
        __atomic_load_n(&tlb_request.generation, __ATOMIC_ACQUIRE);
    if (generation == hart->tlb_generation) return;

    tlb_invalidate_local(tlb_request.virt, tlb_request.size);
    hart->tlb_generation = generation;
    __atomic_fetch_sub(&tlb_request.remaining, 1, __ATOMIC_RELEASE);
}

static void tlb_shootdown_handler(arch_context_t *) {
    tlb_service(tlb_current_hart());
    lapic_eoi();
}

// Pending requests are serviced while spinning, so two harts shooting down at
// the same time with interrupts off don't wait on each other forever.
static irq_state_t tlb_acquire(mp_hart_amd64_t *hart) {
    auto state = trap_is_enabled();
    trap_disable();

    while (!spinlock_try_acquire(&tlb_lock)) {
        tlb_service(hart);
        __asm__ volatile("pause");
    }

    return state;
}

void mmu_arch_invalidate_remote(uintptr_t virt, size_t size) {
    if (!size) return;

    auto hart  = tlb_current_hart();
    auto self  = hart && hart->tlb_ready;
    auto state = tlb_acquire(hart);
    defer { spinlock_release_irqrestore(&tlb_lock, state); }

    auto others = __atomic_load_n(&tlb_ready_harts, __ATOMIC_RELAXED) -
                  (self ? 1 : 0);
    if (!others) return;

    auto generation = tlb_request.generation + 1;
    if (self) hart->tlb_generation = generation;

    tlb_request.virt = virt;
    tlb_request.size = size;
    __atomic_store_n(&tlb_request.remaining, others, __ATOMIC_RELAXED);
    __atomic_store_n(&tlb_request.generation, generation, __ATOMIC_RELEASE);

    auto status = lapic_ipi(LAPIC_ALL_HARTS_BUT_ME, TLB_SHOOTDOWN_VECTOR);
    if (status != NGS_OK) {
        kabort("Couldn't send the TLB shootdown IPI: %s",
               ngstatus_string(status));
    }

    while (__atomic_load_n(&tlb_request.remaining, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("pause");
    }
}

ngstatus_t tlb_init() {
    return trap_register(TLB_SHOOTDOWN_VECTOR, tlb_shootdown_handler);
}

// The hart joins under the lock so that it is counted by either all or none of
// a request.
void tlb_init_current_hart() {
    auto hart = tlb_current_hart();
    if (!hart || hart->tlb_ready) return;

    auto state = tlb_acquire(hart);
    defer { spinlock_release_irqrestore(&tlb_lock, state); }

    hart->tlb_generation = tlb_request.generation;
    hart->tlb_ready      = true;
    __atomic_fetch_add(&tlb_ready_harts, 1, __ATOMIC_RELAXED);

    // Unmaps done before the hart joined weren't shot down on it.
    load_cr3(read_cr3());
}
