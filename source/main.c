#include <limine.h>
#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/date.h>
#include <ng/dev/acpi.h>
#include <ng/dev/vt/vt.h>
#include <ng/kimage.h>
#include <ng/log.h>
#include <ng/mm/pmm.h>
#include <ng/mm.h>
#include <ng/modm.h>
#include <ng/mp.h>
#include <ng/status.h>
#include <ng/sec/rng.h>
#include <ng/sec/rng_epool.h>
#include <ng/proc.h>
#include <ng/sched.h>
#include <ng/syscall.h>
#include <ng/time.h>
#include <ng/trap.h>
#include <printf.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/main"

#define KINIT(name, call) do { \
    ngstatus_t status = (call); \
    if (status != NGS_OK) \
        kabort("Couldn't initialize " name ": %s", ngstatus_string(status)); \
} while (0)

[[gnu::used, gnu::section(".limine_requests")]]
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

[[gnu::used, gnu::section(".limine_requests_start")]]
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

[[gnu::used, gnu::section(".limine_requests_end")]]
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

void th_entry(void *) {
    klinfo("Heyy!!");
    while (true) {
        auto rng = 0x0lu;
        rng_getu64(&rng);

        klinfo("%lx", rng);
        thread_sleep(1'000'000'000);
    }
}

void kmain() {
    if (LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) == false) while (1);

    vt_init();
    
    klinfo("Newgoat 0.0-milestone4. Copyright (C) Roids contributors :)");

    KINIT("kernel image", kimage_init());
    KINIT("memory management", mm_init());
    KINIT("ACPI", acpi_init());
    KINIT("interrupt controller", arch_irq_init());
    KINIT("MP manager", mp_init());
    KINIT("time", time_init());

    auto date_status = date_init();
    if (date_status != NGS_OK) klwarn("Couldn't initialize the date: %s", ngstatus_string(date_status));

    KINIT("scheduler", sched_init());
    KINIT("syscalls", arch_syscall_init_current_hart());
    KINIT("secondary HARTs", mp_bringup_harts());

    rng_init();

    modm_init_allbuiltin();
    modm_load_bootmodules();

    auto init_status = process_start_init();
    if (init_status != NGS_OK) klwarn("Couldn't start the first process: %s", ngstatus_string(init_status));

    klinfo("We have nothing to do.");

    thread_t *out;
    thread_create(
        "random thread", 
        th_entry,
        nullptr,
        &out
    );

    trap_enable();
    thread_exit();
}
