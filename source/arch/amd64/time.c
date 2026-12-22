#include "amd64.h"
#include <ng/arch/amd64/apic.h>
#include <ng/date.h>
#include <ng/dev/hpet.h>
#include <ng/log.h>
#include <ng/status.h>
#include <ng/time.h>

#define KLOG_COMPONENT "k/arch/time"

ngstatus_t arch_time_init_event_timer() { return lapic_tmr_init(); }
ngstatus_t arch_date_init_clocks()      { return rtc_init(); }

// A missing counter isn't fatal as long as another one works.
void arch_time_init_counters() {
    auto status = hpet_init();
    if (status != NGS_OK) klwarn("No HPET: %s", ngstatus_string(status));

    status = tsc_init();
    if (status == NGS_UNSUPPORTED) {
        klverb("The TSC isn't invariant.");
    } else if (status != NGS_OK) {
        klwarn("No TSC: %s", ngstatus_string(status));
    }
}
