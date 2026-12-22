#include <ng/align.h>
#include <ng/dev/bus/pcie.h>
#include <ng/dev/virtio/pci.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/pmm.h>
#include <ng/module.h>
#include <ng/status.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/dev/virtio/pci"

#define VIRTIO_RESET_SPINS 1'000'000

static_assert(offsetof(virtio_pci_common_cfg_t, queue_desc) == 32);
static_assert(offsetof(virtio_pci_common_cfg_t, queue_reset) == 58);

static void virtio_barrier() {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

// 64-bit fields are written as two 32-bit halves, low half first.
static void virtio_write64(volatile uint64_t *field, uint64_t value) {
    auto halves = (volatile uint32_t *)field;
    halves[0] = (uint32_t)value;
    halves[1] = (uint32_t)(value >> 32);
}

static void virtio_set_status(virtio_pci_t *dev, uint8_t bits) {
    dev->common->device_status = dev->common->device_status | bits;
}

static ngstatus_t virtio_map_cap(virtio_pci_t *dev, uint8_t cap_offset,
                                 volatile void **out) {
    auto bar =
        pcie_cfg_read8(dev->pci, cap_offset + offsetof(virtio_pci_cap_t, bar));
    auto offset = pcie_cfg_read32(
        dev->pci, cap_offset + offsetof(virtio_pci_cap_t, offset));
    auto length = pcie_cfg_read32(
        dev->pci, cap_offset + offsetof(virtio_pci_cap_t, length));

    if (bar >= PCIE_BAR_COUNT || !length) return NGS_UNSUPPORTED;
    return pcie_map_bar_range(dev->pci, bar, offset, length, out);
}

static ngstatus_t virtio_find_structures(virtio_pci_t *dev) {
    uint8_t cap = 0;

    while (pcie_find_capability(dev->pci, PCIE_CAP_ID_VENDOR_SPECIFIC, cap,
                                &cap) == NGS_OK) {
        auto type = pcie_cfg_read8(dev->pci,
                                   cap + offsetof(virtio_pci_cap_t, cfg_type));
        volatile void *ptr;

        switch (type) {
            case VIRTIO_PCI_CAP_COMMON_CFG:
                if (!dev->common && virtio_map_cap(dev, cap, &ptr) == NGS_OK) {
                    dev->common = ptr;
                }
                break;

            case VIRTIO_PCI_CAP_NOTIFY_CFG:
                if (dev->notify || virtio_map_cap(dev, cap, &ptr) != NGS_OK) {
                    break;
                }
                dev->notify            = ptr;
                dev->notify_multiplier =
                    pcie_cfg_read32(dev->pci, cap + sizeof(virtio_pci_cap_t));
                break;

            case VIRTIO_PCI_CAP_ISR_CFG:
                if (!dev->isr && virtio_map_cap(dev, cap, &ptr) == NGS_OK) {
                    dev->isr = ptr;
                }
                break;

            case VIRTIO_PCI_CAP_DEVICE_CFG:
                if (!dev->device_cfg &&
                    virtio_map_cap(dev, cap, &ptr) == NGS_OK) {
                    dev->device_cfg = ptr;
                }
                break;

            default:
                break;
        }
    }

    if (!dev->common || !dev->notify || !dev->isr) {
        return NGS_EXEC_UNSUPPORTED_FMT;
    }
    return NGS_OK;
}

ngstatus_t virtio_pci_init(pcie_device_t *pci, virtio_pci_t *out) {
    if (!pci || !out) return NGS_INVALID_PARAMETER;
    if (pci->info.vendor_id != VIRTIO_PCI_VENDOR_ID) return NGS_UNSUPPORTED;

    memset(out, 0, sizeof(*out));
    out->pci = pci;

    pcie_enable(pci, PCIE_CMD_MEMORY_SPACE | PCIE_CMD_BUS_MASTER);

    auto status = virtio_find_structures(out);
    if (status != NGS_OK) return status;

    out->common->device_status = 0;

    auto spins = 0;
    while (out->common->device_status != 0) {
        if (++spins == VIRTIO_RESET_SPINS) return NGS_NOT_READY;
    }

    virtio_set_status(out, VIRTIO_STATUS_ACKNOWLEDGE);
    virtio_set_status(out, VIRTIO_STATUS_DRIVER);
    return NGS_OK;
}

ngstatus_t virtio_pci_negotiate(virtio_pci_t *dev, uint64_t wanted,
                                uint64_t *accepted) {
    if (!dev) return NGS_INVALID_PARAMETER;

    auto common = dev->common;

    common->device_feature_select = 0;
    uint64_t offered = common->device_feature;
    common->device_feature_select = 1;
    offered |= (uint64_t)common->device_feature << 32;

    if (!(offered & (1ull << VIRTIO_F_VERSION_1))) {
        klerrr("%s doesn't offer VIRTIO_F_VERSION_1", dev->pci->info.base.name);
        virtio_pci_fail(dev);
        return NGS_UNSUPPORTED;
    }

    auto features = (wanted | (1ull << VIRTIO_F_VERSION_1)) & offered;

    common->driver_feature_select = 0;
    common->driver_feature        = (uint32_t)features;
    common->driver_feature_select = 1;
    common->driver_feature        = (uint32_t)(features >> 32);

    virtio_set_status(dev, VIRTIO_STATUS_FEATURES_OK);
    if (!(common->device_status & VIRTIO_STATUS_FEATURES_OK)) {
        virtio_pci_fail(dev);
        return NGS_UNSUPPORTED;
    }

    if (accepted) *accepted = features;
    return NGS_OK;
}

ngstatus_t virtio_pci_setup_queue(virtio_pci_t *dev, uint16_t index,
                                  uint16_t max_size, virtq_t *out) {
    if (!dev || !out) return NGS_INVALID_PARAMETER;

    auto common = dev->common;
    common->queue_select = index;

    uint16_t size = common->queue_size;
    if (!size) return NGS_NOT_FOUND;

    while (max_size && size > max_size) size /= 2;
    common->queue_size = size;

    auto avail_offset = 16 * (size_t)size;
    auto used_offset  = align_up(avail_offset + 6 + 2 * (size_t)size, 4);
    auto total        = used_offset + 6 + 8 * (size_t)size;

    memset(out, 0, sizeof(*out));
    out->dev   = dev;
    out->index = index;
    out->size  = size;
    out->pages = PMM_BYTES_TO_PAGES(total);

    auto status = pmm_alloc_pages(out->pages, &out->phys);
    if (status != NGS_OK) return status;

    auto base = (uint8_t *)hhdmptr(out->phys);
    memset(base, 0, out->pages * PMM_PAGE_SIZE);

    out->desc  = (volatile virtq_desc_t *)base;
    out->avail = (volatile virtq_avail_t *)(base + avail_offset);
    out->used  = (volatile virtq_used_t *)(base + used_offset);

    out->avail->flags = VIRTQ_AVAIL_F_NO_INTERRUPT;

    for (uint16_t i = 0; i < size - 1; i++) out->desc[i].next = i + 1;
    out->free_head = 0;
    out->num_free  = size;

    auto phys = (uint64_t)(uintptr_t)out->phys;
    virtio_write64(&common->queue_desc, phys);
    virtio_write64(&common->queue_driver, phys + avail_offset);
    virtio_write64(&common->queue_device, phys + used_offset);

    out->notify =
        (volatile uint16_t *)(dev->notify + (uint64_t)common->queue_notify_off *
                                                dev->notify_multiplier);

    common->queue_enable = 1;
    return NGS_OK;
}

void virtio_pci_driver_ok(virtio_pci_t *dev) {
    virtio_set_status(dev, VIRTIO_STATUS_DRIVER_OK);
}

void virtio_pci_fail(virtio_pci_t *dev) {
    virtio_set_status(dev, VIRTIO_STATUS_FAILED);
}

ngstatus_t virtq_submit(virtq_t *queue, const virtq_buffer_t *buffers,
                        size_t count, uint16_t *head) {
    if (!queue || !buffers || !count) return NGS_INVALID_PARAMETER;
    if (count > queue->num_free) return NGS_OUT_OF_MEMORY;

    for (size_t i = 1; i < count; i++) {
        if (buffers[i - 1].writable && !buffers[i].writable) {
            return NGS_INVALID_PARAMETER;
        }
    }

    auto first = queue->free_head;
    auto desc  = first;

    for (size_t i = 0; i < count; i++) {
        auto d = &queue->desc[desc];
        d->addr  = buffers[i].phys;
        d->len   = buffers[i].len;
        d->flags = (buffers[i].writable ? VIRTQ_DESC_F_WRITE : 0) |
                   (i + 1 < count ? VIRTQ_DESC_F_NEXT : 0);

        if (i + 1 < count) desc = d->next;
    }

    queue->free_head = queue->desc[desc].next;
    queue->num_free -= count;

    auto avail_idx = queue->avail->idx;
    queue->avail->ring[avail_idx % queue->size] = first;

    virtio_barrier();
    queue->avail->idx = avail_idx + 1;
    virtio_barrier();

    // VIRTIO_F_NOTIFICATION_DATA isn't negotiated: the notification is the
    // queue index.
    *queue->notify = queue->index;

    if (head) *head = first;
    return NGS_OK;
}

ngstatus_t virtq_poll(virtq_t *queue, uint16_t *head, uint32_t *len) {
    if (!queue) return NGS_INVALID_PARAMETER;

    virtio_barrier();
    if (queue->last_used == queue->used->idx) return NGS_NOT_READY;

    auto elem = queue->used->ring[queue->last_used % queue->size];
    if (elem.id >= queue->size) return NGS_CORRUPT;

    auto first = (uint16_t)elem.id;
    queue->last_used++;

    auto desc  = first;
    auto freed = (uint16_t)1;
    while (queue->desc[desc].flags & VIRTQ_DESC_F_NEXT) {
        desc = queue->desc[desc].next;
        freed++;
    }

    queue->desc[desc].next = queue->free_head;
    queue->free_head       = first;
    queue->num_free       += freed;

    if (head) *head = first;
    if (len)  *len  = elem.len;
    return NGS_OK;
}

NG_EXPORT(virtio_pci_init);
NG_EXPORT(virtio_pci_negotiate);
NG_EXPORT(virtio_pci_setup_queue);
NG_EXPORT(virtio_pci_driver_ok);
NG_EXPORT(virtio_pci_fail);
NG_EXPORT(virtq_submit);
NG_EXPORT(virtq_poll);
