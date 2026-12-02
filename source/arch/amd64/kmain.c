#include "amd64.h"
#include <limine.h>
#include <ng/abort.h>
#include <ng/dev/vt/vt.h>
#include <ng/log.h>
#include <ng/main.h>
#include <ng/mm/baseops.h>
#include <ng/trap.h>
#include <printf.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define KLOG_COMPONENT "k/arch/main"

// fucking morons... is limine made in ~aperture~ wheatley laboratories?
[[gnu::used, gnu::section(".limine_requests")]]
static volatile struct limine_x86_64_keep_iommu_request keep_iommu = {
    .id = LIMINE_X86_64_KEEP_IOMMU_REQUEST_ID,
    .revision = 0
};

[[noreturn]] void kmain_amd64(void) {
    if (!keep_iommu.response) {
        struct {
            uint16_t limit;
            uint64_t base;
        } __attribute__((packed)) null_idt = { 0, 0 };

        __asm__ volatile ("lidt %0" :: "m"(null_idt));
        __asm__ volatile ("int $255");
    }

    trap_disable();

    gdttss_init(gdttss_early());
    trap_init();

    klinfo("Jumping to the ISA-agnostic entry point.");
    kmain();

    kabort("kmain returned!");
}
