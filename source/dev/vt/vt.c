#include <ng/abort.h>
#include <ng/dev/vt/vt.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>
#include <stddefer.h>

extern vt_t gfxvt;

static vt_t      *vt_list_root;
static vt_t      *vt_list_tail;
static vt_t      *vt_active;
static int        vt_count;
static bool       vt_manager_initialized;
static spinlock_t vt_spinlock = SPINLOCK_INIT;

static bool vt_is_registered(const vt_t *vt) {
    for (auto entry = vt_list_root; entry; entry = entry->next) {
        if (entry == vt) return true;
    }

    return false;
}

ngstatus_t vt_register(vt_t *vt) {
    if (!vt) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&vt_spinlock);
    if (vt_is_registered(vt)) return NGS_ALREADY_EXISTS;

    vt->idx  = vt_count;
    vt->next = nullptr;

    if (vt->init) {
        auto status = vt->init(vt);
        if (status != NGS_OK) return status;
    }

    if (vt_list_tail) vt_list_tail->next = vt;
    else              vt_list_root = vt;

    vt_list_tail = vt;
    vt_count++;
    return NGS_OK;
}

ngstatus_t vt_init() {
    if (vt_manager_initialized) return NGS_OK;

    auto status = vt_register(&gfxvt);
    if (status != NGS_OK) return status;

    status = vt_activate(&gfxvt);
    if (status != NGS_OK) return status;

    vt_manager_initialized = true;
    return NGS_OK;
}

ngstatus_t vt_activate(vt_t *vt) {
    if (!vt) return NGS_INVALID_PARAMETER;

    scoped_spinlock_irqsr(&vt_spinlock);
    if (!vt_is_registered(vt)) return NGS_NOT_FOUND;
    if (vt_active == vt) return NGS_OK;

    if (vt_active && vt_active->deactivate) {
        auto status = vt_active->deactivate(vt_active);
        if (status != NGS_OK) return status;
    }

    vt_active = vt;
    return vt->activate ? vt->activate(vt) : NGS_OK;
}

vt_t *vt_get_list_root() {
    return vt_list_root;
}

static ngstatus_t vt_putc_unlocked(uint32_t c) {
    if (!vt_active || !vt_active->putc) return NGS_NOT_INITIALIZED;

    return vt_active->putc(vt_active, c);
}

static ngstatus_t vt_puts_unlocked(const char *s) {
    if (!vt_active || !vt_active->puts) return NGS_NOT_INITIALIZED;

    return vt_active->puts(vt_active, s);
}

ngstatus_t vt_putc(uint32_t c) {
    if (__atomic_load_n(&kabort_active, __ATOMIC_ACQUIRE)) {
        return vt_putc_unlocked(c);
    }

    scoped_spinlock_irqsr(&vt_spinlock);
    return vt_putc_unlocked(c);
}

ngstatus_t vt_puts(const char *s) {
    if (!s) return NGS_INVALID_PARAMETER;
    if (__atomic_load_n(&kabort_active, __ATOMIC_ACQUIRE)) {
        return vt_puts_unlocked(s);
    }

    scoped_spinlock_irqsr(&vt_spinlock);
    return vt_puts_unlocked(s);
}
