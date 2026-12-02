#include <ng/dev/dm.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <printf.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/dev/dm"

typedef struct {
    const char *prefix;
    const char *digits;
} dm_name_query_t;

static dm_device_t *dm_roots;
static dm_driver_t *dm_drivers;
static uint64_t dm_next_id;
static spinlock_t dm_lock = SPINLOCK_INIT;
static bool dm_ready;

static size_t dm_strlen(const char *s) {
    size_t len = 0;
    while (s[len]) len++;
    return len;
}

static bool dm_notify_allowed(dm_status_t old_s, dm_status_t new_s) {
    return (old_s == DM_STATUS_INITIALIZING && new_s == DM_STATUS_ACTIVE)
        || (old_s == DM_STATUS_ACTIVE && new_s == DM_STATUS_INACTIVE)
        || (old_s == DM_STATUS_INACTIVE && new_s == DM_STATUS_ACTIVE);
}

static dm_device_t *dm_walk(
    dm_device_t *node,
    bool (*match)(dm_device_t *, void *),
    void *ctx
) {
    for (dm_device_t *cur = node; cur; cur = cur->next_sibling) {
        if (match(cur, ctx)) return cur;
        auto found = dm_walk(cur->first_child, match, ctx);
        if (found) return found;
    }
    return nullptr;
}

static bool dm_match_name_parts(dm_device_t *dev, void *ctx) {
    auto q = (const dm_name_query_t *)ctx;
    const char *s = dev->name;
    if (!s) return false;

    for (const char *p = q->prefix; *p; p++) {
        if (*s++ != *p) return false;
    }
    for (const char *d = q->digits; *d; d++) {
        if (*s++ != *d) return false;
    }
    return *s == '\0';
}

static bool dm_match_unbound(dm_device_t *dev, void *ctx) {
    auto drv = (dm_driver_t *)ctx;
    return dev->status == DM_STATUS_INITIALIZING && !dev->driver && drv->match(dev);
}

static bool dm_match_bound_drv(dm_device_t *dev, void *ctx) {
    return dev->driver == (dm_driver_t *)ctx;
}

static void dm_append_child(dm_device_t **head, dm_device_t *dev) {
    while (*head) head = &(*head)->next_sibling;
    *head = dev;
}

static void dm_detach_device_locked(dm_device_t *dev) {
    dm_device_t **head = dev->parent ? &dev->parent->first_child : &dm_roots;
    while (*head && *head != dev) head = &(*head)->next_sibling;
    if (*head == dev) *head = dev->next_sibling;
    dev->next_sibling = nullptr;
    dev->parent = nullptr;
}

static ngstatus_t dm_assign_name_locked(dm_device_t *dev, const dm_device_desc_t *desc) {
    dm_device_t *parent = desc->parent;
    const char *prefix = (parent && parent->child_prefix)
        ? parent->child_prefix
        : (desc->dev_class ? desc->dev_class : "dev");
    uint32_t num = parent ? parent->child_start_num : 0;

    for (;; num++) {
        char digits[16];
        int dlen = snprintf(digits, sizeof(digits), "%u", num);
        dm_name_query_t query = { .prefix = prefix, .digits = digits };

        if (!dm_walk(dm_roots, dm_match_name_parts, &query)) {
            size_t plen = dm_strlen(prefix);
            size_t size = plen + (size_t)dlen + 1;

            void *name_phys = nullptr;
            auto status = pmm_alloc_bytes(size, &name_phys);
            if (status != NGS_OK) return status;

            dev->name = hhdmptr(name_phys);
            memcpy(dev->name, prefix, plen);
            memcpy(dev->name + plen, digits, (size_t)dlen + 1);
            return NGS_OK;
        }
        if (num == UINT32_MAX) return NGS_OUT_OF_MEMORY;
    }
}

static void dm_bind(dm_device_t *dev, dm_driver_t *drv) {
    ngstatus_t res = drv->probe ? drv->probe(dev) : NGS_OK;

    irq_state_t irq;
    spinlock_acquire_irqsave(&dm_lock, &irq);

    if (dev->status != DM_STATUS_INITIALIZING) {
        spinlock_release_irqrestore(&dm_lock, irq);
        return;
    }

    if (res == NGS_OK) {
        dev->status = DM_STATUS_ACTIVE;
        spinlock_release_irqrestore(&dm_lock, irq);
        if (drv->status_changed)
            drv->status_changed(dev, DM_STATUS_INITIALIZING, DM_STATUS_ACTIVE);
    } else {
        dev->error_code = res;
        dev->status = DM_STATUS_FAILURE;
        dev->driver = nullptr;
        spinlock_release_irqrestore(&dm_lock, irq);
        klwarn("Driver '%s' failed to probe '%s': %s",
            drv->name ? drv->name : "<unnamed>", dev->name, ngstatus_string(res));
    }
}

static void dm_dispose_subtree(dm_device_t *dev) {
    dm_device_t *child = dev->first_child;
    dev->first_child = nullptr;

    while (child) {
        dm_device_t *next = child->next_sibling;
        child->next_sibling = nullptr;
        child->parent = nullptr;
        child->status = DM_STATUS_DISPOSING;
        dm_dispose_subtree(child);
        child = next;
    }

    if (dev->driver && dev->driver->remove) dev->driver->remove(dev);
    dev->driver = nullptr;
    if (dev->name) pmm_free_bytes(physptr(dev->name), dm_strlen(dev->name) + 1);
    pmm_free_bytes(physptr(dev), sizeof(*dev));
}

ngstatus_t dm_init() {
    if (dm_ready) return NGS_OK;

    spinlock_init(&dm_lock);
    dm_roots = nullptr;
    dm_drivers = nullptr;
    dm_next_id = 1;
    dm_ready = true;
    return NGS_OK;
}

ngstatus_t dm_device_register(const dm_device_desc_t *desc, dm_device_t **out_device) {
    if (!dm_ready) return NGS_NOT_INITIALIZED;
    if (!desc) return NGS_INVALID_PARAMETER;
    if (out_device) *out_device = nullptr;

    void *phys = nullptr;
    auto status = pmm_alloc_bytes(sizeof(dm_device_t), &phys);
    if (status != NGS_OK) return status;

    auto dev = (dm_device_t *)hhdmptr(phys);
    memset(dev, 0, sizeof(*dev));
    dev->dev_class = desc->dev_class;
    dev->real_name = desc->real_name;
    dev->child_prefix = desc->child_prefix;
    dev->child_start_num = desc->child_start_num;
    dev->parent = desc->parent;
    dev->services = desc->services;
    dev->prv_data = desc->prv_data;
    dev->status = DM_STATUS_INITIALIZING;

    dm_driver_t *matched = nullptr;
    irq_state_t irq;
    spinlock_acquire_irqsave(&dm_lock, &irq);

    if (desc->parent && desc->parent->status == DM_STATUS_DISPOSING) {
        spinlock_release_irqrestore(&dm_lock, irq);
        pmm_free_bytes(phys, sizeof(*dev));
        return NGS_INVALID_PARAMETER;
    }

    status = dm_assign_name_locked(dev, desc);
    if (status != NGS_OK) {
        spinlock_release_irqrestore(&dm_lock, irq);
        pmm_free_bytes(phys, sizeof(*dev));
        return status;
    }

    dev->id = dm_next_id++;
    dm_append_child(dev->parent ? &dev->parent->first_child : &dm_roots, dev);

    for (dm_driver_t *drv = dm_drivers; drv; drv = drv->next) {
        if (drv->match(dev)) {
            dev->driver = drv;
            matched = drv;
            break;
        }
    }

    spinlock_release_irqrestore(&dm_lock, irq);

    if (out_device) *out_device = dev;
    klverb("Registered device '%s' (id=%llu, real='%s')",
        dev->name, (unsigned long long)dev->id, dev->real_name ? dev->real_name : "");

    if (matched) dm_bind(dev, matched);
    return NGS_OK;
}

ngstatus_t dm_device_unregister(dm_device_t *device) {
    if (!dm_ready) return NGS_NOT_INITIALIZED;
    if (!device) return NGS_INVALID_PARAMETER;

    irq_state_t irq;
    spinlock_acquire_irqsave(&dm_lock, &irq);

    if (device->status == DM_STATUS_DISPOSING) {
        spinlock_release_irqrestore(&dm_lock, irq);
        return NGS_INVALID_PARAMETER;
    }

    device->status = DM_STATUS_DISPOSING;
    dm_detach_device_locked(device);
    spinlock_release_irqrestore(&dm_lock, irq);

    dm_dispose_subtree(device);
    return NGS_OK;
}

ngstatus_t dm_device_set_status(dm_device_t *device, dm_status_t status) {
    if (!dm_ready) return NGS_NOT_INITIALIZED;
    if (!device || status >= DM_STATUS_DISPOSING) return NGS_INVALID_PARAMETER;

    irq_state_t irq;
    spinlock_acquire_irqsave(&dm_lock, &irq);

    dm_status_t old_status = device->status;
    if (old_status == DM_STATUS_DISPOSING || old_status == status) {
        spinlock_release_irqrestore(&dm_lock, irq);
        return old_status == status ? NGS_OK : NGS_INVALID_PARAMETER;
    }

    dm_driver_t *drv = device->driver;
    device->status = status;
    spinlock_release_irqrestore(&dm_lock, irq);

    if (drv && drv->status_changed && dm_notify_allowed(old_status, status))
        drv->status_changed(device, old_status, status);

    return NGS_OK;
}

dm_device_t *dm_device_find(
    dm_device_t *root,
    bool (*match)(dm_device_t *device, void *context),
    void *context
) {
    if (!dm_ready || !match) return nullptr;

    scoped_spinlock_irqsr(&dm_lock);
    return dm_walk(root ? root : dm_roots, match, context);
}

ngstatus_t dm_driver_register(dm_driver_t *driver) {
    if (!dm_ready) return NGS_NOT_INITIALIZED;
    if (!driver || !driver->match || !driver->probe) return NGS_INVALID_PARAMETER;

    irq_state_t irq;
    spinlock_acquire_irqsave(&dm_lock, &irq);

    for (dm_driver_t *cur = dm_drivers; cur; cur = cur->next) {
        if (cur == driver) {
            spinlock_release_irqrestore(&dm_lock, irq);
            return NGS_ALREADY_EXISTS;
        }
    }

    driver->next = dm_drivers;
    dm_drivers = driver;

    for (;;) {
        dm_device_t *dev = dm_walk(dm_roots, dm_match_unbound, driver);
        if (!dev) break;

        dev->driver = driver;
        spinlock_release_irqrestore(&dm_lock, irq);

        dm_bind(dev, driver);

        spinlock_acquire_irqsave(&dm_lock, &irq);
    }

    spinlock_release_irqrestore(&dm_lock, irq);
    return NGS_OK;
}

ngstatus_t dm_driver_unregister(dm_driver_t *driver) {
    if (!dm_ready) return NGS_NOT_INITIALIZED;
    if (!driver) return NGS_INVALID_PARAMETER;

    irq_state_t irq;
    spinlock_acquire_irqsave(&dm_lock, &irq);

    dm_driver_t **head = &dm_drivers;
    while (*head && *head != driver) head = &(*head)->next;
    if (*head != driver) {
        spinlock_release_irqrestore(&dm_lock, irq);
        return NGS_NOT_FOUND;
    }
    *head = driver->next;
    driver->next = nullptr;

    for (;;) {
        dm_device_t *dev = dm_walk(dm_roots, dm_match_bound_drv, driver);
        if (!dev) break;

        dev->driver = nullptr;
        if (dev->status == DM_STATUS_ACTIVE || dev->status == DM_STATUS_INACTIVE)
            dev->status = DM_STATUS_INITIALIZING;

        spinlock_release_irqrestore(&dm_lock, irq);
        if (driver->remove) driver->remove(dev);
        spinlock_acquire_irqsave(&dm_lock, &irq);
    }

    spinlock_release_irqrestore(&dm_lock, irq);
    return NGS_OK;
}
