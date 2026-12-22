#include "amd64.h"
#include <ng/status.h>
#include <ng/time.h>
#include <stdint.h>

#define CPUID_EXT_MAX_LEAF            0x8000'0000u
#define CPUID_EXT_POWER_LEAF          0x8000'0007u
#define CPUID_EXT_POWER_TSC_INVARIANT (1u << 8)

#define TSC_RATING 300

static time_counter_t tsc_counter = { .name = "TSC", .rating = TSC_RATING };

// RDTSC isn't ordered with the instructions around it, and LFENCE makes it wait
// for the previous ones (SDM Vol. 2B, RDTSC).
static uint64_t tsc_read() {
    uint32_t low, high;
    __asm__ volatile("lfence\n\trdtsc" : "=a"(low), "=d"(high) :: "memory");
    return ((uint64_t)high << 32) | low;
}

// The frequency is left at 0 so the time layer calibrates it.
ngstatus_t tsc_init() {
    if (cpuid(CPUID_EXT_MAX_LEAF, 0).eax < CPUID_EXT_POWER_LEAF) {
        return NGS_UNSUPPORTED;
    }
    if (!(cpuid(CPUID_EXT_POWER_LEAF, 0).edx & CPUID_EXT_POWER_TSC_INVARIANT)) {
        return NGS_UNSUPPORTED;
    }

    tsc_counter.read = tsc_read;
    return time_register_counter(&tsc_counter);
}
