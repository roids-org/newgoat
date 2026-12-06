
#pragma once

#include <ng/status.h>
#include <ng/types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct dm_device dm_device_t;
typedef struct dm_driver dm_driver_t;

typedef enum {
    // Supreme leader
    DM_CLASS_SYSTEM,

    // Bus devices.
    DM_CLASS_PCIE,
    DM_CLASS_NVME,

    // Devices
    DM_CLASS_GPU,
    DM_CLASS_UART,
    DM_CLASS_HID,
    DM_CLASS_NIC,
    DM_CLASS_BLOCKDEV
} dm_class_t;

typedef enum {
    DM_STATUS_INITIALIZING,
    DM_STATUS_ACTIVE,
    DM_STATUS_FAILURE,
    DM_STATUS_INACTIVE,
    DM_STATUS_DISPOSING,
} dm_status_t;

typedef struct dm_services {
    ng_uuid_t interface_id;
    uint32_t  version;

    struct dm_services *next;
} dm_services_t;

struct dm_driver {
    const char *name;

    bool       (*match)(dm_device_t *device);
    ngstatus_t (*probe)(dm_device_t *device);
    void       (*remove)(dm_device_t *device);
    void (*status_changed)(
        dm_device_t *device,
        dm_status_t old_status,
        dm_status_t new_status
    );

    struct dm_driver *next;
};

struct dm_device {
    char       *name;
    const char *description;
    dm_class_t  class;

    const char *child_prefix;
    uint32_t    child_start_num;

    dm_device_t *parent;
    dm_device_t *first_child;
    dm_device_t *next_sibling;

    dm_driver_t   *driver;
    dm_services_t *services;
    void          *prv_data;

    dm_status_t status;
    ngstatus_t  error_code;
};

typedef struct {
    char       *description;
    dm_class_t  class;

    const char *child_prefix;
    uint32_t    child_start_num;

    dm_device_t *parent;
} dm_device_desc_t;

ngstatus_t dm_init();

ngstatus_t dm_device_register(const dm_device_desc_t *desc, dm_device_t **out_device);
ngstatus_t dm_device_unregister(dm_device_t *device);
ngstatus_t dm_device_set_status(dm_device_t *device, dm_status_t status);
dm_device_t *dm_device_find(
    dm_device_t *root,
    bool (*match)(dm_device_t *device, void *context),
    void *context
);

ngstatus_t dm_driver_register(dm_driver_t *driver);
ngstatus_t dm_driver_unregister(dm_driver_t *driver);
