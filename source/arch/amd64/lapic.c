#include "amd64.h"
#include <ng/arch/amd64/apic.h>
#include <ng/log.h>
#include <ng/mm/mmu.h>
#include <ng/status.h>
#include <ng/time.h>
#include <ng/trap.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/arch/apic"

#define LAPIC_REG_ID       0x020u
#define LAPIC_REG_VERSION  0x030u
#define LAPIC_REG_TPR      0x080u
#define LAPIC_REG_EOI      0x0B0u
#define LAPIC_REG_LDR      0x0D0u
#define LAPIC_REG_DFR      0x0E0u
#define LAPIC_REG_SVR      0x0F0u
#define LAPIC_REG_ESR      0x280u
#define LAPIC_REG_LVT_CMCI 0x2F0u
#define LAPIC_REG_ICR_LOW  0x300u
#define LAPIC_REG_ICR_HIGH 0x310u
#define LAPIC_REG_LVT_TMR  0x320u
#define LAPIC_REG_LVT_THRM 0x330u
#define LAPIC_REG_LVT_PERF 0x340u
#define LAPIC_REG_LVT_LNT0 0x350u
#define LAPIC_REG_LVT_LNT1 0x360u
#define LAPIC_REG_LVT_ERR  0x370u
#define LAPIC_REG_TMR_INIT 0x380u
#define LAPIC_REG_TMR_CUR  0x390u
#define LAPIC_REG_TMR_DIV  0x3E0u

#define LAPIC_X2APIC_MSR_BASE 0x800u
#define LAPIC_XAPIC_SIZE      0x400u

#define LAPIC_SVR_ENABLE (1u << 8)

#define LAPIC_ICR_DELIVERY_FIXED          (0u << 8)
#define LAPIC_ICR_DEST_PHYSICAL           (0u << 11)
#define LAPIC_ICR_DELIV_STAT              (1u << 12)
#define LAPIC_ICR_LEVEL_ASSERT            (1u << 14)
#define LAPIC_ICR_DEST_ALL                (1u << 18)
#define LAPIC_ICR_DEST_ALL_EXCLUDING_SELF (2u << 18)

#define LAPIC_LVT_DELIV_NMI  (4u << 8)
#define LAPIC_LVT_POL_LOW    (1u << 13)
#define LAPIC_LVT_TRIG_LEVEL (1u << 15)
#define LAPIC_LVT_MASK       (1u << 16)

#define LAPIC_TMR_DIV_16         0x3u
#define LAPIC_TMR_VECTOR         0xFD
#define LAPIC_TMR_MAX_COUNT      0xFFFF'FFFFu
#define LAPIC_TMR_CALIBRATION_NS 10'000'000ull

static bool               lapic_x2apic;
static volatile uint8_t  *lapic_xapic_mmio;
static bool               lapic_ready;
static uint64_t           lapic_tmr_mult;
static time_event_timer_t lapic_tmr = { .name = "LAPIC timer" };

static uint64_t lapic_read(uint32_t reg) {
    if (lapic_x2apic) return rdmsr(LAPIC_X2APIC_MSR_BASE + reg / 16);

    return *(volatile uint32_t *)(lapic_xapic_mmio + reg);
}

static void lapic_write(uint32_t reg, uint64_t val) {
    if (lapic_x2apic) {
        wrmsr(LAPIC_X2APIC_MSR_BASE + reg / 16, val);
        return;
    }

    *(volatile uint32_t *)(lapic_xapic_mmio + reg) = (uint32_t)val;
}

static bool lapic_x2apic_supported() {
    return (cpuid(1, 0).ecx & (1u << 21)) != 0;
}

static bool lapic_enabled() {
    return (rdmsr(MSR_IA32_APIC_BASE) & MSR_IA32_APIC_BASE_ENABLE) != 0;
}

static bool lapic_usable() {
    return lapic_ready && lapic_enabled();
}

static ngstatus_t lapic_choose_mode() {
    if (lapic_x2apic_supported()) {
        lapic_x2apic = true;
        return NGS_OK;
    }

    auto phys = rdmsr(MSR_IA32_APIC_BASE) & MSR_IA32_APIC_BASE_ADDR_MASK;

    volatile void *mmio;
    auto status = mmu_map_mmio(phys, LAPIC_XAPIC_SIZE, &mmio);
    if (status != NGS_OK) return status;

    lapic_xapic_mmio = mmio;
    return NGS_OK;
}

static void lapic_mask_lvts() {
    auto max_lvt = (lapic_read(LAPIC_REG_VERSION) >> 16) & 0xFFu;

    lapic_write(LAPIC_REG_LVT_TMR, LAPIC_LVT_MASK);
    lapic_write(LAPIC_REG_LVT_LNT0, LAPIC_LVT_MASK);
    lapic_write(LAPIC_REG_LVT_LNT1, LAPIC_LVT_MASK);
    lapic_write(LAPIC_REG_LVT_ERR, LAPIC_LVT_MASK);
    if (max_lvt >= 4) lapic_write(LAPIC_REG_LVT_PERF, LAPIC_LVT_MASK);
    if (max_lvt >= 5) lapic_write(LAPIC_REG_LVT_THRM, LAPIC_LVT_MASK);
    if (max_lvt >= 6) lapic_write(LAPIC_REG_LVT_CMCI, LAPIC_LVT_MASK);
}

ngstatus_t lapic_init_current_cpu() {
    // Secondary HARTs reuse the mode and mapping chosen by the BSP.
    if (!lapic_ready) {
        auto status = lapic_choose_mode();
        if (status != NGS_OK) return status;
    }

    auto base = rdmsr(MSR_IA32_APIC_BASE) | MSR_IA32_APIC_BASE_ENABLE;
    if (lapic_x2apic) base |= MSR_IA32_APIC_BASE_X2APIC;
    wrmsr(MSR_IA32_APIC_BASE, base);

    lapic_write(LAPIC_REG_TPR, 0);
    lapic_mask_lvts();
    lapic_write(LAPIC_REG_ESR, 0);
    lapic_write(LAPIC_REG_SVR, LAPIC_SVR_ENABLE | TRAP_VECTOR_SPURIOUS);

    lapic_ready = true;
    return NGS_OK;
}

uint32_t lapic_id() {
    auto max_basic_leaf = cpuid(0, 0).eax;

    if (max_basic_leaf >= 0x1F) {
        auto topology = cpuid(0x1F, 0);
        if (topology.ebx) return topology.edx;
    }

    if (max_basic_leaf >= 0x0B) {
        auto topology = cpuid(0x0B, 0);
        if (topology.ebx) return topology.edx;
    }

    auto max_extended_leaf = cpuid(0x8000'0000, 0).eax;
    if (max_extended_leaf >= 0x8000'001E) return cpuid(0x8000'001E, 0).eax;

    return cpuid(1, 0).ebx >> 24;
}

void lapic_eoi() {
    if (!lapic_usable()) return;

    lapic_write(LAPIC_REG_EOI, 0);
}

static void lapic_wait_for_ipi() {
    while (lapic_read(LAPIC_REG_ICR_LOW) & LAPIC_ICR_DELIV_STAT) {
        __asm__ volatile("pause");
    }
}

ngstatus_t lapic_ipi(uint32_t dest_apic_id, uint8_t vector) {
    if (!lapic_usable()) return NGS_NOT_INITIALIZED;

    uint64_t icr = vector | LAPIC_ICR_DELIVERY_FIXED | LAPIC_ICR_DEST_PHYSICAL;
    uint32_t id  = 0;

    if (dest_apic_id == LAPIC_ALL_HARTS) {
        icr |= LAPIC_ICR_DEST_ALL;
    } else if (dest_apic_id == LAPIC_ALL_HARTS_BUT_ME) {
        icr |= LAPIC_ICR_DEST_ALL_EXCLUDING_SELF;
    } else {
        id = dest_apic_id;
    }

    if (lapic_x2apic) {
        lapic_write(LAPIC_REG_ICR_LOW, (uint64_t)id << 32 | icr);
        return NGS_OK;
    }

    lapic_wait_for_ipi();
    lapic_write(LAPIC_REG_ICR_HIGH, (id & 0xFFu) << 24);
    lapic_write(LAPIC_REG_ICR_LOW, icr);
    lapic_wait_for_ipi();
    return NGS_OK;
}

static void lapic_tmr_fired(arch_context_t *) {
    lapic_eoi();
    time_event_timer_fired();
}

static ngstatus_t lapic_tmr_init_current_hart() {
    if (!lapic_usable()) return NGS_NOT_INITIALIZED;

    lapic_write(LAPIC_REG_TMR_DIV, LAPIC_TMR_DIV_16);
    lapic_write(LAPIC_REG_LVT_TMR, LAPIC_TMR_VECTOR);
    return NGS_OK;
}

static void lapic_tmr_arm(uint64_t delta_ns) {
    auto ticks = time_scale(delta_ns, lapic_tmr_mult);
    if (!ticks)                      ticks = 1;
    if (ticks > LAPIC_TMR_MAX_COUNT) ticks = LAPIC_TMR_MAX_COUNT;

    lapic_write(LAPIC_REG_TMR_INIT, ticks);
}

ngstatus_t lapic_tmr_init() {
    if (!lapic_usable()) return NGS_NOT_INITIALIZED;

    lapic_write(LAPIC_REG_TMR_DIV, LAPIC_TMR_DIV_16);
    lapic_write(LAPIC_REG_LVT_TMR, LAPIC_LVT_MASK | LAPIC_TMR_VECTOR);

    // time_delay overshoots, so the window that was actually measured is used.
    auto start = time_since_boot();
    lapic_write(LAPIC_REG_TMR_INIT, LAPIC_TMR_MAX_COUNT);

    auto status = time_delay(LAPIC_TMR_CALIBRATION_NS);
    if (status != NGS_OK) return status;

    auto ticks     = LAPIC_TMR_MAX_COUNT - lapic_read(LAPIC_REG_TMR_CUR);
    auto elapsed   = time_since_boot() - start;
    auto frequency = ticks * TIME_NS_PER_SEC / elapsed;

    lapic_tmr_mult = time_mult(TIME_NS_PER_SEC, frequency);
    if (!lapic_tmr_mult) return NGS_UNSUPPORTED;

    klinfo("Timer runs at %llu Hz", frequency);

    status = trap_register(LAPIC_TMR_VECTOR, lapic_tmr_fired);
    if (status != NGS_OK) return status;

    lapic_tmr.init_current_hart = lapic_tmr_init_current_hart;
    lapic_tmr.arm               = lapic_tmr_arm;
    return time_register_event_timer(&lapic_tmr);
}
