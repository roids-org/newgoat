#pragma once

#include <ng/dev/bus.h>
#include <ng/status.h>

typedef void (*devm_bus_cb_t)(bus_t *bus, void *ctx);

ngstatus_t devm_register_bus(bus_t *bus, bus_device_t *parent);
void       devm_find_buses(bus_busclass_t class, devm_bus_cb_t cb, void *ctx);
