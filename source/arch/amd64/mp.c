#include "amd64.h"
#include <limine.h>
#include <ng/arch.h>
#include <ng/arch/amd64/apic.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mp.h>
#include <ng/sched.h>
#include <ng/status.h>
#include <ng/syscall.h>
#include <ng/time.h>
#include <ng/trap.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/mp"

[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_mp_request mp_request = {
    .id = LIMINE_MP_REQUEST_ID,
    .revision = 0,
};

static bool mp_started;
atomic_uint_fast64_t counter = 0;

[[noreturn]] void mp_ap_entry(struct limine_mp_info *info) {
    (void)info;
    trap_disable();

    mp_hart_t *hart = mp_register_current();
    if (!hart || !hart->prv_data) {
        klerrr("Couldn't register the current HART.");
        atomic_fetch_add(&counter, 1);
        for (;;) hlt();
    }

    auto hart_amd64 = (mp_hart_amd64_t *)hart->prv_data;

    // Reloading the segment registers cleared the GS base.
    gdttss_init(&hart_amd64->gdttss);
    mp_arch_set_current(hart);
    trap_load_current_cpu();

    mmu_pm_activate(pm_kernel);
    if (lapic_init_current_cpu() != NGS_OK) {
        klwarn("Couldn't initialize LAPIC for HART %u.", hart->id);
        goto after_lapic_dependent_stuff;
    }
    
    tlb_init_current_hart();

    auto status = time_init_current_hart();
    if (status != NGS_OK) klwarn("Couldn't initialize time for HART %u: %s", 
        hart->id, ngstatus_string(status));
    
after_lapic_dependent_stuff:
    klinfo("HART %u is now online.", hart->id);
    
    status = arch_syscall_init_current_hart();
    if (status != NGS_OK) 
        klwarn("Couldn't initialize syscalls for HART %u: %s", 
            hart->id, 
            ngstatus_string(status));

    atomic_fetch_add(&counter, 1);

    sched_run_idle();
}

ngstatus_t mp_arch_finish_register(mp_hart_t *hart) {
    if (!hart) return NGS_INVALID_PARAMETER;

    auto result = pmm_alloc_bytes(sizeof(mp_hart_amd64_t), &hart->prv_data);
    if (result != NGS_OK) return result;

    hart->prv_data = hhdmptr(hart->prv_data);
    memset(hart->prv_data, 0, sizeof(mp_hart_amd64_t));

    auto hart_amd64 = (mp_hart_amd64_t *)hart->prv_data;
    hart_amd64->tss = 
        hart->id 
        ? &hart_amd64->gdttss.tss 
        : &gdttss_early()->tss;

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

    struct limine_mp_response *response = mp_request.response;
    if (!response || !response->cpus || !response->cpu_count) 
        return NGS_EXPECTATION_FAILED;

    if (mp_current_hwid() != response->bsp_lapic_id)
        return NGS_EXPECTATION_FAILED;

    auto status = tlb_init();
    if (status != NGS_OK) return status;
    tlb_init_current_hart();

    for (uint64_t i = 0; i < response->cpu_count; i++) {
        uint64_t oldctr = atomic_load(&counter);

        auto hart = response->cpus[i];
        if (hart->lapic_id == response->bsp_lapic_id) continue;

        __atomic_store_n(
            &hart->goto_address, mp_ap_entry_amd64, 
            __ATOMIC_RELEASE
        );

        while (atomic_load(&counter) == oldctr) __asm__ volatile("pause");
    }

    mp_started = true;
    return NGS_OK;
}
