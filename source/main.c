#include <limine.h>
#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/dev/acpi.h>
#include <ng/dev/vt/vt.h>
#include <ng/kem.h>
#include <ng/log.h>
#include <ng/mm/pmm.h>
#include <ng/mm.h>
#include <ng/modm.h>
#include <ng/mp.h>
#include <ng/status.h>
#include <ng/sec/rng.h>
#include <ng/sec/rng_epool.h>
#include <ng/trap.h>
#include <printf.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/main"

#define KINIT(name, call) do { \
    ngstatus_t status = (call); \
    if (status != NGS_OK) \
        kabort("Couldn't initialize " name ": %s", ngstatus_string(status)); \
} while (0)

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

void kmain(void) {
    if (LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) == false)
        while (1);

    vt_init();
    
    klinfo("Newgoat 0.0-milestone2. Copyright (C) Roids contributors :)");

    KINIT("KEM", kem_init());
    KINIT("memory management", mm_init());
    KINIT("ACPI", acpi_init());
    KINIT("interrupt controller", arch_irq_init());
    KINIT("MP manager", mp_init());
    KINIT("secondary HARTs", mp_bringup_harts());

    modm_init_allbuiltin();
    modm_load_bootmodules();

    rng_init();

    auto out = 0lu;
    if (rng_getu64(&out) == NGS_OK) {
        klinfo("Random 64-bit integer: 0x%lx", out);
    }

    klinfo("We have nothing to do.");

    trap_enable();
    for (;;) arch_halt();
}
