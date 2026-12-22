#pragma once

#include <ng/dev/bus.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PCIE_BAR_COUNT 6

#define PCIE_CFG_VENDOR_ID     0x00
#define PCIE_CFG_DEVICE_ID     0x02
#define PCIE_CFG_COMMAND       0x04
#define PCIE_CFG_STATUS        0x06
#define PCIE_CFG_REVISION_ID   0x08
#define PCIE_CFG_CLASS_CODE    0x09
#define PCIE_CFG_HEADER_TYPE   0x0E
#define PCIE_CFG_BAR0          0x10
#define PCIE_CFG_SECONDARY_BUS 0x19
#define PCIE_CFG_CAPABILITIES  0x34

#define PCIE_CMD_MEMORY_SPACE (1u << 1)
#define PCIE_CMD_BUS_MASTER   (1u << 2)

#define PCIE_STATUS_CAPABILITIES_LIST (1u << 4)

#define PCIE_CAP_ID_VENDOR_SPECIFIC 0x09

typedef enum {
    PCIE_BAR_NONE,
    PCIE_BAR_MEM32,
    PCIE_BAR_MEM64,
    PCIE_BAR_IO,
} pcie_bar_type_t;

typedef struct {
    pcie_bar_type_t type;
    uint64_t        address;
    bool            prefetchable;
} pcie_bar_t;

typedef struct pcie_device_info {
    bus_device_info_t base;

    uint16_t segment;
    uint8_t  bus;
    uint8_t  device;
    uint8_t  function;

    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t  revision_id;
    uint8_t  base_class;
    uint8_t  sub_class;
    uint8_t  prog_if;
    uint8_t  header_layout;

    pcie_bar_t bars[PCIE_BAR_COUNT];
} pcie_device_info_t;

typedef struct pcie_device {
    bus_device_t       base;
    pcie_device_info_t info;

    volatile uint8_t   *config;
    bool                claimed;
    struct pcie_device *next;
} pcie_device_t;

uint8_t  pcie_cfg_read8(pcie_device_t *dev, uint16_t offset);
uint16_t pcie_cfg_read16(pcie_device_t *dev, uint16_t offset);
uint32_t pcie_cfg_read32(pcie_device_t *dev, uint16_t offset);
void     pcie_cfg_write16(pcie_device_t *dev, uint16_t offset, uint16_t value);
void     pcie_cfg_write32(pcie_device_t *dev, uint16_t offset, uint32_t value);

// Iterates the capability list: pass 0 as start to get the first match.
ngstatus_t pcie_find_capability(pcie_device_t *dev, uint8_t id, uint8_t start,
                                uint8_t *out);

void       pcie_enable(pcie_device_t *dev, uint16_t command_bits);
ngstatus_t pcie_map_bar_range(pcie_device_t *dev, uint8_t bar, uint64_t offset,
                              uint64_t length, volatile void **out);
