#pragma once

#include <ng/dev/bus/pcie.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VIRTIO_PCI_VENDOR_ID             0x1AF4
#define VIRTIO_PCI_MODERN_DEVICE_ID_BASE 0x1040

#define VIRTIO_F_VERSION_1 32

#define VIRTIO_STATUS_ACKNOWLEDGE 1
#define VIRTIO_STATUS_DRIVER      2
#define VIRTIO_STATUS_DRIVER_OK   4
#define VIRTIO_STATUS_FEATURES_OK 8
#define VIRTIO_STATUS_FAILED      128

#define VIRTIO_PCI_CAP_COMMON_CFG 1
#define VIRTIO_PCI_CAP_NOTIFY_CFG 2
#define VIRTIO_PCI_CAP_ISR_CFG    3
#define VIRTIO_PCI_CAP_DEVICE_CFG 4

#define VIRTQ_DESC_F_NEXT  1
#define VIRTQ_DESC_F_WRITE 2

#define VIRTQ_AVAIL_F_NO_INTERRUPT 1

typedef struct {
    uint8_t  cap_vndr;
    uint8_t  cap_next;
    uint8_t  cap_len;
    uint8_t  cfg_type;
    uint8_t  bar;
    uint8_t  id;
    uint8_t  padding[2];
    uint32_t offset;
    uint32_t length;
} virtio_pci_cap_t;

typedef struct {
    uint32_t device_feature_select;
    uint32_t device_feature;
    uint32_t driver_feature_select;
    uint32_t driver_feature;
    uint16_t config_msix_vector;
    uint16_t num_queues;
    uint8_t  device_status;
    uint8_t  config_generation;

    uint16_t queue_select;
    uint16_t queue_size;
    uint16_t queue_msix_vector;
    uint16_t queue_enable;
    uint16_t queue_notify_off;
    uint64_t queue_desc;
    uint64_t queue_driver;
    uint64_t queue_device;
    uint16_t queue_notif_config_data;
    uint16_t queue_reset;
} virtio_pci_common_cfg_t;

typedef struct {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} virtq_desc_t;

typedef struct {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[];
} virtq_avail_t;

typedef struct {
    uint32_t id;
    uint32_t len;
} virtq_used_elem_t;

typedef struct {
    uint16_t          flags;
    uint16_t          idx;
    virtq_used_elem_t ring[];
} virtq_used_t;

typedef struct {
    pcie_device_t *pci;

    volatile virtio_pci_common_cfg_t *common;
    volatile uint8_t                 *notify;
    uint32_t                          notify_multiplier;
    volatile uint8_t                 *isr;
    volatile uint8_t                 *device_cfg;
} virtio_pci_t;

typedef struct {
    virtio_pci_t *dev;
    uint16_t      index;
    uint16_t      size;

    void  *phys;
    size_t pages;

    volatile virtq_desc_t  *desc;
    volatile virtq_avail_t *avail;
    volatile virtq_used_t  *used;
    volatile uint16_t      *notify;

    uint16_t free_head;
    uint16_t num_free;
    uint16_t last_used;
} virtq_t;

typedef struct {
    uint64_t phys;
    uint32_t len;
    bool     writable;
} virtq_buffer_t;

ngstatus_t virtio_pci_init(pcie_device_t *pci, virtio_pci_t *out);

// VIRTIO_F_VERSION_1 is always requested: legacy devices aren't supported.
ngstatus_t virtio_pci_negotiate(virtio_pci_t *dev, uint64_t wanted,
                                uint64_t *accepted);

ngstatus_t virtio_pci_setup_queue(virtio_pci_t *dev, uint16_t index,
                                  uint16_t max_size, virtq_t *out);

void virtio_pci_driver_ok(virtio_pci_t *dev);
void virtio_pci_fail(virtio_pci_t *dev);

ngstatus_t virtq_submit(virtq_t *queue, const virtq_buffer_t *buffers,
                        size_t count, uint16_t *head);

ngstatus_t virtq_poll(virtq_t *queue, uint16_t *head, uint32_t *len);
