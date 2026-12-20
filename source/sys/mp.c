#include <ng/mm/pmm.h>
#include <ng/mp.h>
#include <ng/sync/spinlock.h>
#include <stddef.h>
#include <stdint.h>

static mp_hart_t *mp_harts;
static mp_hart_t *mp_harts_tail;
static size_t mp_registered_count;
static spinlock_t mp_spinlock;
static bool mp_ready;

ngstatus_t mp_init() {
    if (mp_ready) return NGS_OK;

    spinlock_init(&mp_spinlock);
    mp_harts = nullptr;
    mp_harts_tail = nullptr;
    mp_registered_count = 0;

    mp_ready = true;

    if (!mp_register_current()) {
        mp_ready = false;
        return NGS_FAILURE;
    }

    return NGS_OK;
}

size_t mp_hart_count() {
    if (!mp_ready) return 0;

    scoped_spinlock_irqsr(&mp_spinlock);
    return mp_registered_count;
}

mp_hart_t *mp_register_current() {
    if (!mp_ready) return nullptr;

    uint32_t hwid = mp_current_hwid();
    scoped_spinlock_irqsr(&mp_spinlock);

    for (mp_hart_t *hart = mp_harts; hart; hart = hart->next) {
        if (hart->hwid != hwid) continue;

        mp_arch_set_current(hart);
        return hart;
    }

    if (mp_registered_count > UINT32_MAX) return nullptr;

    void *physical;
    if (pmm_alloc_bytes(sizeof(*mp_harts), &physical) != NGS_OK) return nullptr;

    mp_hart_t *hart = hhdmptr(physical);
    *hart = (mp_hart_t) {
        .self = hart,
        .id = (uint32_t)mp_registered_count,
        .hwid = hwid,
        .next = nullptr,
    };

    if (mp_arch_finish_register(hart) != NGS_OK) {
        pmm_free_bytes(physical, sizeof(*mp_harts));
        return nullptr;
    }

    if (mp_harts_tail) mp_harts_tail->next = hart;
    else mp_harts = hart;
    mp_harts_tail = hart;
    mp_registered_count++;

    mp_arch_set_current(hart);
    return hart;
}

// Only valid once the current HART is registered.
mp_hart_t *mp_current() {
    if (!mp_ready) return nullptr;
    return mp_arch_current();
}

mp_hart_t *mp_first_hart() {
    if (!mp_ready) return nullptr;

    scoped_spinlock_irqsr(&mp_spinlock);
    return mp_harts;
}
