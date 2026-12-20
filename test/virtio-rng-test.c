#include <ng/dev/bus.h>
#include <ng/dev/bus/pcie.h>
#include <ng/dev/devm.h>
#include <ng/dev/virtio/pci.h>
#include <ng/log.h>
#include <ng/mm/pmm.h>
#include <ng/modm.h>
#include <ng/status.h>
#include <stdint.h>

#define KLOG_COMPONENT "m/virtio-rng-test"

#define VIRTIO_ID_ENTROPY            4
#define VIRTIO_PCI_TRANSITIONAL_RNG  0x1005
#define RNG_TEST_BYTES               16
#define RNG_TEST_SPINS               10'000'000

typedef struct {
    bus_t             *bus;
    bus_device_info_t *info;
} rng_search_t;

static bool rng_match(bus_device_info_t *info, void *) {
    auto pci = (pcie_device_info_t *)info;
    if (pci->vendor_id != VIRTIO_PCI_VENDOR_ID) return false;

    return pci->device_id == VIRTIO_PCI_MODERN_DEVICE_ID_BASE + VIRTIO_ID_ENTROPY
        || pci->device_id == VIRTIO_PCI_TRANSITIONAL_RNG;
}

static void rng_found(bus_device_info_t *info, void *ctx) {
    rng_search_t *search = ctx;
    if (!search->info) search->info = info;
}

static void rng_search_bus(bus_t *bus, void *ctx) {
    rng_search_t *search = ctx;
    if (search->info) return;

    bus->search_devices(bus, rng_match, nullptr, rng_found, search);
    if (search->info) search->bus = bus;
}

static ngstatus_t rng_test_init() {
    rng_search_t search = {};
    devm_find_buses(BUS_PCIE, rng_search_bus, &search);
    if (!search.info) {
        klwarn("No VirtIO entropy device found");
        return NGS_NOT_FOUND;
    }

    ng_uuid_t token;
    bus_device_t *device;
    auto status = search.bus->claim_device(search.bus, search.info, &token, &device);
    if (status != NGS_OK) return status;

    auto pci = (pcie_device_t *)device;
    klinfo("Claimed %s", pci->info.base.name);

    virtio_pci_t virtio;
    if ((status = virtio_pci_init(pci, &virtio)) != NGS_OK) return status;
    if ((status = virtio_pci_negotiate(&virtio, 0, nullptr)) != NGS_OK) return status;

    virtq_t queue;
    if ((status = virtio_pci_setup_queue(&virtio, 0, 16, &queue)) != NGS_OK) return status;

    virtio_pci_driver_ok(&virtio);

    void *buffer_phys;
    if ((status = pmm_alloc_pages(1, &buffer_phys)) != NGS_OK) return status;

    virtq_buffer_t buffer = {
        .phys     = (uint64_t)(uintptr_t)buffer_phys,
        .len      = RNG_TEST_BYTES,
        .writable = true,
    };
    if ((status = virtq_submit(&queue, &buffer, 1, nullptr)) != NGS_OK) return status;

    uint32_t len = 0;
    auto spins = 0;
    while ((status = virtq_poll(&queue, nullptr, &len)) == NGS_NOT_READY && ++spins < RNG_TEST_SPINS);
    if (status != NGS_OK) return status;

    auto bytes = (volatile uint64_t *)hhdmptr(buffer_phys);
    klinfo("Got %u random bytes: %016lx%016lx", len, bytes[0], bytes[1]);
    return NGS_OK;
}

[[gnu::used, gnu::section(".ng_module")]]
static const ng_module_t ng_module = {
    .name = "virtio-rng-test",
    .init = rng_test_init,
};
