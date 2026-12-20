#include "amd64.h"
#include <ng/arch/amd64/apic.h>
#include <ng/date.h>
#include <ng/dev/hpet.h>
#include <ng/status.h>
#include <ng/time.h>

ngstatus_t arch_time_init_counters()    { return hpet_init(); }
ngstatus_t arch_time_init_event_timer() { return lapic_tmr_init(); }
ngstatus_t arch_date_init_clocks()      { return rtc_init(); }
