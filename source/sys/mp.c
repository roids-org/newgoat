#include <ng/mm/pmm.h>
#include <ng/mp.h>
#include <ng/sync/spinlock.h>
#include <stddef.h>
#include <stddefer.h>
#include <stdint.h>

static mp_hart_t *mp_harts;
static mp_hart_t *mp_harts_tail;
static size_t     mp_registered_count;
static spinlock_t mp_spinlock = SPINLOCK_INIT;
static bool       mp_ready;

ngstatus_t mp_init() {
    if (mp_ready) return NGS_OK;

    mp_ready = true;

    mp_hart_t *hart;
    auto status = mp_register_current(&hart);
    if (status != NGS_OK) mp_ready = false;

    return status;
}

size_t mp_hart_count() {
    if (!mp_ready) return 0;

    scoped_spinlock_irqsr(&mp_spinlock);
    return mp_registered_count;
}

ngstatus_t mp_register_current(mp_hart_t **out_hart) {
    if (!out_hart) return NGS_INVALID_PARAMETER;
    if (!mp_ready) return NGS_NOT_INITIALIZED;

    auto hwid = mp_current_hwid();
    scoped_spinlock_irqsr(&mp_spinlock);

    for (auto hart = mp_harts; hart; hart = hart->next) {
        if (hart->hwid != hwid) continue;

        mp_arch_set_current(hart);
        *out_hart = hart;
        return NGS_OK;
    }

    auto  keep = false;
    void *physical;
    auto status = pmm_alloc_bytes(sizeof(mp_hart_t), &physical);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(physical, sizeof(mp_hart_t)); }

    mp_hart_t *hart = hhdmptr(physical);
    *hart = (mp_hart_t) {
        .self = hart,
        .id   = (uint32_t)mp_registered_count,
        .hwid = hwid,
    };

    status = mp_arch_finish_register(hart);
    if (status != NGS_OK) return status;

    if (mp_harts_tail) mp_harts_tail->next = hart;
    else               mp_harts = hart;

    mp_harts_tail = hart;
    mp_registered_count++;
    mp_arch_set_current(hart);

    keep      = true;
    *out_hart = hart;
    return NGS_OK;
}

// Only valid once the current HART is registered.
mp_hart_t *mp_current() {
    return mp_ready ? mp_arch_current() : nullptr;
}

mp_hart_t *mp_first_hart() {
    if (!mp_ready) return nullptr;

    scoped_spinlock_irqsr(&mp_spinlock);
    return mp_harts;
}
