#include "amd64.h"
#include <limine.h>
#include <ng/abort.h>
#include <ng/arch/amd64/apic.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mp.h>
#include <ng/status.h>
#include <ng/time.h>
#include <ng/trap.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/mp"

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_mp_request mp_request = {
    .id       = LIMINE_MP_REQUEST_ID,
    .revision = 0,
};

static bool                 mp_started;
static atomic_uint_fast64_t mp_answered_harts;

static ngstatus_t mp_ap_init_interrupts() {
    auto status = lapic_init_current_cpu();
    if (status != NGS_OK) return status;

    tlb_init_current_hart();
    return time_init_current_hart();
}

[[noreturn]] void mp_ap_entry(struct limine_mp_info *) {
    trap_disable();

    mp_hart_t *hart;
    auto status = mp_register_current(&hart);
    if (status != NGS_OK) {
        klerrr("Couldn't register the current HART: %s",
               ngstatus_string(status));
        atomic_fetch_add(&mp_answered_harts, 1);
        for (;;) hlt();
    }

    mp_hart_amd64_t *hart_amd64 = hart->prv_data;

    // Reloading the segment registers cleared the GS base.
    gdttss_init(&hart_amd64->gdttss);
    mp_arch_set_current(hart);
    trap_load_current_cpu();

    status = mmu_pm_activate(pm_kernel);
    if (status != NGS_OK) {
        kabort("Couldn't load the kernel's pagemap on HART %u: %s", hart->id,
               ngstatus_string(status));
    }

    // The HART can still run code without them.
    status = mp_ap_init_interrupts();
    if (status != NGS_OK) {
        klwarn("Couldn't initialize the LAPIC or the time for HART %u: %s",
               hart->id, ngstatus_string(status));
    }

    klinfo("HART %u is now online.", hart->id);
    atomic_fetch_add(&mp_answered_harts, 1);

    trap_enable();
    for (;;) hlt();
}

ngstatus_t mp_arch_finish_register(mp_hart_t *hart) {
    if (!hart) return NGS_INVALID_PARAMETER;

    void *physical;
    auto status = pmm_alloc_bytes(sizeof(mp_hart_amd64_t), &physical);
    if (status != NGS_OK) return status;

    mp_hart_amd64_t *hart_amd64 = hhdmptr(physical);
    memset(hart_amd64, 0, sizeof(*hart_amd64));

    // The first HART already runs on the early GDT and TSS.
    hart_amd64->tss = hart->id ? &hart_amd64->gdttss.tss : &gdttss_early()->tss;

    hart->prv_data = hart_amd64;
    return NGS_OK;
}

void mp_arch_set_current(mp_hart_t *hart) {
    wrmsr(MSR_IA32_GS_BASE, (uintptr_t)hart);
}

mp_hart_t *mp_arch_current() {
    mp_hart_t *hart;
    __asm__ volatile("mov %%gs:0, %0" : "=r"(hart));
    return hart;
}

uint32_t mp_current_hwid() { return lapic_id(); }

ngstatus_t mp_bringup_harts() {
    if (mp_started) return NGS_OK;
    if (!mp_current() || !mp_hart_count()) return NGS_NOT_INITIALIZED;

    auto response = mp_request.response;
    if (!response || !response->cpus || !response->cpu_count) {
        return NGS_EXPECTATION_FAILED;
    }

    if (mp_current_hwid() != response->bsp_lapic_id) {
        return NGS_EXPECTATION_FAILED;
    }

    auto status = tlb_init();
    if (status != NGS_OK) return status;

    tlb_init_current_hart();

    for (uint64_t i = 0; i < response->cpu_count; i++) {
        auto hart = response->cpus[i];
        if (hart->lapic_id == response->bsp_lapic_id) continue;

        auto answered = atomic_load(&mp_answered_harts);
        __atomic_store_n(&hart->goto_address, mp_ap_entry_amd64,
                         __ATOMIC_RELEASE);

        while (atomic_load(&mp_answered_harts) == answered) {
            __asm__ volatile("pause");
        }
    }

    mp_started = true;
    return NGS_OK;
}
