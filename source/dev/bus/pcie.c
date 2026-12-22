#include <acpi.h>
#include <ng/dev/acpi.h>
#include <ng/dev/bus.h>
#include <ng/dev/bus/pcie.h>
#include <ng/dev/devm.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/module.h>
#include <ng/sec/rng.h>
#include <ng/status.h>
#include <printf.h>
#include <stdcountof.h>
#include <stddef.h>
#include <stddefer.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/dev/bus/pcie"

#define PCIE_HEADER_LAYOUT_MASK    0x7F
#define PCIE_HEADER_MULTI_FUNCTION 0x80
#define PCIE_HEADER_LAYOUT_TYPE0   0x00
#define PCIE_HEADER_LAYOUT_TYPE1   0x01

#define PCIE_DEVICES_PER_BUS      32
#define PCIE_FUNCTIONS_PER_DEVICE 8

typedef struct {
    bus_t base;

    uint16_t          segment;
    uint8_t           start_bus;
    uint8_t           end_bus;
    volatile uint8_t *ecam;

    pcie_device_t *devices;
    uint64_t       visited[4];
} pcie_bus_t;

static volatile uint8_t *pcie_cfg_ptr(pcie_device_t *dev, uint16_t offset) {
    return dev->config + offset;
}

uint8_t pcie_cfg_read8(pcie_device_t *dev, uint16_t offset) {
    return *(volatile uint8_t *)pcie_cfg_ptr(dev, offset);
}

uint16_t pcie_cfg_read16(pcie_device_t *dev, uint16_t offset) {
    return *(volatile uint16_t *)pcie_cfg_ptr(dev, offset);
}

uint32_t pcie_cfg_read32(pcie_device_t *dev, uint16_t offset) {
    return *(volatile uint32_t *)pcie_cfg_ptr(dev, offset);
}

void pcie_cfg_write16(pcie_device_t *dev, uint16_t offset, uint16_t value) {
    *(volatile uint16_t *)pcie_cfg_ptr(dev, offset) = value;
}

void pcie_cfg_write32(pcie_device_t *dev, uint16_t offset, uint32_t value) {
    *(volatile uint32_t *)pcie_cfg_ptr(dev, offset) = value;
}

ngstatus_t pcie_find_capability(pcie_device_t *dev, uint8_t id, uint8_t start,
                                uint8_t *out) {
    if (!dev || !out) return NGS_INVALID_PARAMETER;
    if (!(pcie_cfg_read16(dev, PCIE_CFG_STATUS) &
          PCIE_STATUS_CAPABILITIES_LIST)) {
        return NGS_NOT_FOUND;
    }

    auto    link   = start ? start + 1 : PCIE_CFG_CAPABILITIES;
    uint8_t offset = pcie_cfg_read8(dev, link) & ~3;

    // Capabilities live after the 64-byte header, 4 bytes at least each:
    // anything longer than this is a looping list.
    for (auto i = 0; offset && i < (256 - 64) / 4; i++) {
        if (pcie_cfg_read8(dev, offset) == id) {
            *out = offset;
            return NGS_OK;
        }

        offset = pcie_cfg_read8(dev, offset + 1) & ~3;
    }

    return NGS_NOT_FOUND;
}

void pcie_enable(pcie_device_t *dev, uint16_t command_bits) {
    pcie_cfg_write16(dev, PCIE_CFG_COMMAND,
                     pcie_cfg_read16(dev, PCIE_CFG_COMMAND) | command_bits);
}

ngstatus_t pcie_map_bar_range(pcie_device_t *dev, uint8_t bar, uint64_t offset,
                              uint64_t length, volatile void **out) {
    if (!dev || !out || !length || bar >= PCIE_BAR_COUNT) {
        return NGS_INVALID_PARAMETER;
    }

    auto info = &dev->info.bars[bar];
    if (info->type != PCIE_BAR_MEM32 && info->type != PCIE_BAR_MEM64) {
        return NGS_UNSUPPORTED;
    }
    if (info->address > UINT64_MAX - offset) return NGS_INVALID_PARAMETER;

    return mmu_map_mmio(info->address + offset, length, out);
}

static pcie_device_t *pcie_device_from_info(bus_device_info_t *info) {
    return (pcie_device_t *)((uint8_t *)info - offsetof(pcie_device_t, info));
}

static ngstatus_t pcie_search_devices(bus_t *bus, bus_match_t match, void *ctx,
                                      bus_found_t found, void *found_ctx) {
    if (!bus || !match || !found) return NGS_INVALID_PARAMETER;

    auto pbus = (pcie_bus_t *)bus;

    // The device list doesn't change after enumeration, so callbacks may claim
    // devices.
    for (auto dev = pbus->devices; dev; dev = dev->next) {
        if (__atomic_load_n(&dev->claimed, __ATOMIC_ACQUIRE)) continue;
        if (match(&dev->info.base, ctx)) found(&dev->info.base, found_ctx);
    }

    return NGS_OK;
}

static ngstatus_t pcie_claim_device(bus_t *bus, bus_device_info_t *info,
                                    ng_uuid_t *token, bus_device_t **device) {
    if (!bus || !info || !token || !device || info->owner != bus) {
        return NGS_INVALID_PARAMETER;
    }

    auto dev = pcie_device_from_info(info);

    ng_uuid_t new_token;
    auto status = rng_get(new_token, sizeof(new_token));
    if (status != NGS_OK) return status;
    defer { memzero_explicit(new_token, sizeof(new_token)); }

    auto expected = false;
    auto won = __atomic_compare_exchange_n(&dev->claimed, &expected, true,
                                           false, __ATOMIC_ACQ_REL,
                                           __ATOMIC_ACQUIRE);
    if (!won) return NGS_ALREADY_EXISTS;

    memcpy(dev->base.owner_token, new_token, sizeof(ng_uuid_t));
    memcpy(*token, new_token, sizeof(ng_uuid_t));
    *device = &dev->base;
    return NGS_OK;
}

static ngstatus_t pcie_unclaim_device(bus_t *bus, bus_device_t *device,
                                      ng_uuid_t token) {
    if (!bus || !device || device->info->owner != bus) {
        return NGS_INVALID_PARAMETER;
    }

    auto dev = pcie_device_from_info(device->info);
    if (!__atomic_load_n(&dev->claimed, __ATOMIC_ACQUIRE)) {
        return NGS_NOT_ALLOCATED;
    }
    if (memcmp(dev->base.owner_token, token, sizeof(ng_uuid_t))) {
        return NGS_INVALID_PARAMETER;
    }

    memzero_explicit(dev->base.owner_token, sizeof(ng_uuid_t));
    __atomic_store_n(&dev->claimed, false, __ATOMIC_RELEASE);
    return NGS_OK;
}

static void pcie_read_mem_bar(pcie_device_t *dev, size_t index, size_t count) {
    auto raw = pcie_cfg_read32(dev, PCIE_CFG_BAR0 + index * 4);
    auto bar = &dev->info.bars[index];

    bar->prefetchable = raw & (1u << 3);

    switch ((raw >> 1) & 3) {
        case 0:
            bar->type    = PCIE_BAR_MEM32;
            bar->address = raw & ~0xFu;
            break;

        case 2: {
            if (index + 1 >= count) break;

            uint64_t high = pcie_cfg_read32(dev,
                                            PCIE_CFG_BAR0 + (index + 1) * 4);
            bar->type    = PCIE_BAR_MEM64;
            bar->address = high << 32 | (raw & ~0xFu);
            break;
        }

        default:
            break;
    }
}

static void pcie_read_bars(pcie_device_t *dev) {
    size_t count = dev->info.header_layout == PCIE_HEADER_LAYOUT_TYPE0 ? 6 : 2;

    for (size_t i = 0; i < count; i++) {
        auto raw = pcie_cfg_read32(dev, PCIE_CFG_BAR0 + i * 4);
        auto bar = &dev->info.bars[i];
        if (!raw) continue;

        if (raw & 1) {
            bar->type    = PCIE_BAR_IO;
            bar->address = raw & ~3u;
            continue;
        }

        pcie_read_mem_bar(dev, i, count);

        // The next BAR holds this one's high half.
        if (bar->type == PCIE_BAR_MEM64) i++;
    }
}

static volatile uint8_t *pcie_config_of(const pcie_bus_t *pbus, uint8_t bus,
                                        uint8_t device, uint8_t function) {
    return pbus->ecam + ((uint64_t)(bus - pbus->start_bus) << 20 |
                         (uint64_t)device << 15 | (uint64_t)function << 12);
}

static void pcie_read_info(pcie_bus_t *pbus, pcie_device_t *dev, uint8_t bus,
                           uint8_t device, uint8_t function) {
    auto info   = &dev->info;
    auto layout = pcie_cfg_read8(dev, PCIE_CFG_HEADER_TYPE) &
                  PCIE_HEADER_LAYOUT_MASK;

    info->segment       = pbus->segment;
    info->bus           = bus;
    info->device        = device;
    info->function      = function;
    info->vendor_id     = pcie_cfg_read16(dev, PCIE_CFG_VENDOR_ID);
    info->device_id     = pcie_cfg_read16(dev, PCIE_CFG_DEVICE_ID);
    info->revision_id   = pcie_cfg_read8(dev, PCIE_CFG_REVISION_ID);
    info->prog_if       = pcie_cfg_read8(dev, PCIE_CFG_CLASS_CODE);
    info->sub_class     = pcie_cfg_read8(dev, PCIE_CFG_CLASS_CODE + 1);
    info->base_class    = pcie_cfg_read8(dev, PCIE_CFG_CLASS_CODE + 2);
    info->header_layout = layout;

    info->base.owner = &pbus->base;
    info->base.id    = (uint64_t)pbus->segment << 16 | (uint64_t)bus << 8 |
                       device << 3 | function;
    info->base.class = layout == PCIE_HEADER_LAYOUT_TYPE1
                           ? DEVICE_BUS_CONTROLLER
                           : DEVICE_OTHER;
    snprintf(info->base.name, sizeof(info->base.name), "%04x:%02x:%02x.%x",
             pbus->segment, bus, device, function);

    pcie_read_bars(dev);
}

static void pcie_scan_bus(pcie_bus_t *pbus, uint8_t bus);

// Returns whether the function exists.
static bool pcie_scan_function(pcie_bus_t *pbus, uint8_t bus, uint8_t device,
                               uint8_t function) {
    auto config = pcie_config_of(pbus, bus, device, function);
    auto vendor = *(volatile uint16_t *)(config + PCIE_CFG_VENDOR_ID);
    if (vendor == 0xFFFF) return false;

    void *phys;
    auto status = pmm_alloc_bytes(sizeof(pcie_device_t), &phys);
    if (status != NGS_OK) {
        klerrr("Couldn't add device %02x:%02x.%x: %s", bus, device, function,
               ngstatus_string(status));
        return true;
    }

    pcie_device_t *dev = hhdmptr(phys);
    memset(dev, 0, sizeof(*dev));
    dev->config    = config;
    dev->base.info = &dev->info.base;
    pcie_read_info(pbus, dev, bus, device, function);

    dev->next     = pbus->devices;
    pbus->devices = dev;

    auto info = &dev->info;
    klverb("%s: %04x:%04x, class %02x:%02x:%02x", info->base.name,
           info->vendor_id, info->device_id, info->base_class, info->sub_class,
           info->prog_if);

    if (info->header_layout == PCIE_HEADER_LAYOUT_TYPE1) {
        auto secondary = pcie_cfg_read8(dev, PCIE_CFG_SECONDARY_BUS);
        if (secondary > bus && secondary <= pbus->end_bus) {
            pcie_scan_bus(pbus, secondary);
        }
    }

    return true;
}

static void pcie_scan_bus(pcie_bus_t *pbus, uint8_t bus) {
    auto word = bus / 64;
    auto bit  = 1ull << (bus % 64);
    if (pbus->visited[word] & bit) return;

    pbus->visited[word] |= bit;

    for (uint8_t device = 0; device < PCIE_DEVICES_PER_BUS; device++) {
        if (!pcie_scan_function(pbus, bus, device, 0)) continue;

        auto type = pcie_config_of(pbus, bus, device, 0)[PCIE_CFG_HEADER_TYPE];
        if (!(type & PCIE_HEADER_MULTI_FUNCTION)) continue;

        for (uint8_t function = 1; function < PCIE_FUNCTIONS_PER_DEVICE;
             function++) {
            pcie_scan_function(pbus, bus, device, function);
        }
    }
}

static ngstatus_t pcie_add_segment(const acpi_mcfg_entry_t *entry) {
    if (entry->end_bus < entry->start_bus) return NGS_CORRUPT;

    auto  keep = false;
    void *phys;
    auto status = pmm_alloc_bytes(sizeof(pcie_bus_t), &phys);
    if (status != NGS_OK) return status;
    defer { if (!keep) pmm_free_bytes(phys, sizeof(pcie_bus_t)); }

    pcie_bus_t *pbus = hhdmptr(phys);
    memset(pbus, 0, sizeof(*pbus));
    pbus->segment   = entry->segment_group;
    pbus->start_bus = entry->start_bus;
    pbus->end_bus   = entry->end_bus;

    // The ECAM base address is relative to bus 0, not to the start bus.
    auto ecam_base = entry->base_address + ((uint64_t)entry->start_bus << 20);
    auto ecam_size = (uint64_t)(entry->end_bus - entry->start_bus + 1) << 20;

    volatile void *ecam;
    status = mmu_map_mmio(ecam_base, ecam_size, &ecam);
    if (status != NGS_OK) return status;

    keep       = true;
    pbus->ecam = ecam;

    pbus->base.class          = BUS_PCIE;
    pbus->base.search_devices = pcie_search_devices;
    pbus->base.claim_device   = pcie_claim_device;
    pbus->base.unclaim_device = pcie_unclaim_device;
    snprintf(pbus->base.name, sizeof(pbus->base.name), "pcie%04x",
             pbus->segment);

    pcie_scan_bus(pbus, pbus->start_bus);

    return devm_register_bus(&pbus->base, nullptr);
}

static ngstatus_t pcie_init() {
    const acpi_sdt_header_t *header;
    auto status = acpi_get_table("MCFG", &header);
    if (status != NGS_OK) return status;
    if (header->length < sizeof(acpi_mcfg_t)) return NGS_CORRUPT;

    auto mcfg  = (const acpi_mcfg_t *)header;
    auto count = (header->length - sizeof(acpi_mcfg_t)) /
                 sizeof(acpi_mcfg_entry_t);

    for (size_t i = 0; i < count; i++) {
        status = pcie_add_segment(&mcfg->entries[i]);
        if (status != NGS_OK) {
            klerrr("Failed to add segment %zu: %s", i, ngstatus_string(status));
        }
    }

    return NGS_OK;
}

static void pcie_dispose() {}

static const char *const pcie_dependencies[] = { NGMODULE_KERNEL_NAME };

static const ngmodule_desc_t pcie_module = {
    .magic            = NGMODULE_DESC_MAGIC,
    .name             = "pcie",
    .description      = "PCI Express bus driver",
    .dependencies     = pcie_dependencies,
    .dependency_count = countof(pcie_dependencies),
    .init             = pcie_init,
    .dispose          = pcie_dispose,
};

NG_MODULE_BUILTIN(pcie_module);

NG_EXPORT(pcie_cfg_read8);
NG_EXPORT(pcie_cfg_read16);
NG_EXPORT(pcie_cfg_read32);
NG_EXPORT(pcie_cfg_write16);
NG_EXPORT(pcie_cfg_write32);
NG_EXPORT(pcie_find_capability);
NG_EXPORT(pcie_enable);
NG_EXPORT(pcie_map_bar_range);
