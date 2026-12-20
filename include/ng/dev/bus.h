#pragma once

#include <ng/status.h>
#include <ng/types.h>
#include <stdbool.h>
#include <stdint.h>

struct bus;
struct bus_device_info;
struct bus_device;

typedef enum {
    DEVICE_BUS_CONTROLLER,

    DEVICE_HID,
    DEVICE_GPU,
    DEVICE_DRIVE,
    DEVICE_AUDIO,

    DEVICE_NIC,
    DEVICE_WLAN,

    DEVICE_OTHER,
} bus_devclass_t;

typedef enum {
    /* Device interconnection buses */

    // PCI Express. Legacy PCI won't be supported.
    BUS_PCIE,
    BUS_USB,
    BUS_THUNDERBOLT,

    /* Storage buses */
    BUS_SATA,
    BUS_NVME,
    BUS_SCSI,
    BUS_IDE
} bus_busclass_t;

typedef bool (*bus_match_t)(struct bus_device_info *info, void *ctx);
typedef void (*bus_found_t)(struct bus_device_info *info, void *ctx);

typedef struct bus {
    char           name[256];
    bus_busclass_t class;

    struct bus_device *parent;

    ngstatus_t (*search_devices)(
        struct bus *bus,
        bus_match_t match, void *ctx,
        bus_found_t found, void *found_ctx);

    ngstatus_t (*claim_device)(
        struct bus *bus,
        struct bus_device_info *info,
        ng_uuid_t *token /* out */,
        struct bus_device **device /* out */);

    ngstatus_t (*unclaim_device)(
        struct bus *bus,
        struct bus_device *device,
        ng_uuid_t token);

    // Owned by the device manager.
    struct bus *devm_next;
} bus_t;

typedef struct bus_device_info {
    char           name[256];
    bus_devclass_t class;

    /* The device ID depends on the bus. */
    uint64_t       id;

    bus_t *owner;
} bus_device_info_t;

typedef struct bus_device {
    bus_device_info_t *info;

    ng_uuid_t owner_token;
} bus_device_t;
