#include <ng/dev/bus.h>
#include <ng/dev/devm.h>
#include <ng/log.h>
#include <ng/modm.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>

#define KLOG_COMPONENT "k/dev/devm"

static bus_t      *devm_buses;
static spinlock_t  devm_buses_lock = SPINLOCK_INIT;

ngstatus_t devm_register_bus(bus_t *bus, bus_device_t *parent) {
    if (!bus || !bus->search_devices || !bus->claim_device || !bus->unclaim_device) return NGS_INVALID_PARAMETER;

    bus->parent = parent;

    {
        scoped_spinlock_irqsr(&devm_buses_lock);

        bus->devm_next = nullptr;
        auto link = &devm_buses;
        while (*link) link = &(*link)->devm_next;
        *link = bus;
    }

    klinfo("Registered bus %s", bus->name);
    return NGS_OK;
}

void devm_find_buses(bus_busclass_t class, devm_bus_cb_t cb, void *ctx) {
    if (!cb) return;

    bus_t *bus;
    {
        scoped_spinlock_irqsr(&devm_buses_lock);
        bus = devm_buses;
    }

    for (; bus; bus = bus->devm_next) 
        if (bus->class == class) 
            cb(bus, ctx);
}

NG_EXPORT(devm_register_bus);
NG_EXPORT(devm_find_buses);
