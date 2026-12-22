#include "../../../amd64.h"
#include <acpi.h>
#include <ng/date.h>
#include <ng/dev/acpi.h>
#include <ng/mm/baseops.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>
#include <stdint.h>

#define RTC_PORT_INDEX 0x70
#define RTC_PORT_DATA  0x71

// Bit 7 of the index port disables NMIs. It is write-only, so it is always
// written as its default (disabled).
#define RTC_INDEX_NMI_DISABLE (1u << 7)

#define RTC_REG_SECONDS 0x00
#define RTC_REG_MINUTES 0x02
#define RTC_REG_HOURS   0x04
#define RTC_REG_DAY     0x07
#define RTC_REG_MONTH   0x08
#define RTC_REG_YEAR    0x09
#define RTC_REG_A       0x0A
#define RTC_REG_B       0x0B

#define RTC_A_UIP    (1u << 7)
#define RTC_B_BINARY (1u << 2)
#define RTC_B_24H    (1u << 1)
#define RTC_HOURS_PM (1u << 7)

#define FADT_CENTURY_OFFSET    108
#define FADT_BOOT_ARCH_OFFSET  109
#define FADT_BOOT_ARCH_NO_CMOS (1u << 5)

#define RTC_RATING 100

typedef struct {
    uint8_t second;
    uint8_t minute;
    uint8_t hour;
    uint8_t day;
    uint8_t month;
    uint8_t year;
    uint8_t century;
    uint8_t reg_b;
} rtc_registers_t;

static spinlock_t   rtc_lock = SPINLOCK_INIT;
static uint8_t      rtc_century_reg;
static date_clock_t rtc_clock = { .name = "CMOS RTC", .rating = RTC_RATING };

static uint8_t rtc_read(uint8_t reg) {
    outb(RTC_PORT_INDEX, RTC_INDEX_NMI_DISABLE | reg);
    return inb(RTC_PORT_DATA);
}

static uint8_t rtc_from_bcd(uint8_t value) {
    return (value >> 4) * 10 + (value & 0x0F);
}

static void rtc_read_registers(rtc_registers_t *out) {
    scoped_spinlock_irqsr(&rtc_lock);

    // Once UIP reads 0, no update starts for at least 488 µs, which is plenty
    // for the reads below.
    while (rtc_read(RTC_REG_A) & RTC_A_UIP) __asm__ volatile("pause");

    out->second  = rtc_read(RTC_REG_SECONDS);
    out->minute  = rtc_read(RTC_REG_MINUTES);
    out->hour    = rtc_read(RTC_REG_HOURS);
    out->day     = rtc_read(RTC_REG_DAY);
    out->month   = rtc_read(RTC_REG_MONTH);
    out->year    = rtc_read(RTC_REG_YEAR);
    out->century = rtc_century_reg ? rtc_read(rtc_century_reg) : 0;
    out->reg_b   = rtc_read(RTC_REG_B);
}

static ngstatus_t rtc_read_date(date_fields_t *out_fields) {
    if (!out_fields) return NGS_INVALID_PARAMETER;

    rtc_registers_t now;
    rtc_read_registers(&now);

    auto pm = !(now.reg_b & RTC_B_24H) && (now.hour & RTC_HOURS_PM);
    now.hour &= ~RTC_HOURS_PM;

    if (!(now.reg_b & RTC_B_BINARY)) {
        now.second  = rtc_from_bcd(now.second);
        now.minute  = rtc_from_bcd(now.minute);
        now.hour    = rtc_from_bcd(now.hour);
        now.day     = rtc_from_bcd(now.day);
        now.month   = rtc_from_bcd(now.month);
        now.year    = rtc_from_bcd(now.year);
        now.century = rtc_from_bcd(now.century);
    }

    // Twelve-hour mode counts 12, 1, ..., 11, with 12 standing for midnight or
    // noon.
    if (!(now.reg_b & RTC_B_24H)) now.hour = now.hour % 12 + (pm ? 12 : 0);

    *out_fields = (date_fields_t) {
        .year   = (rtc_century_reg ? now.century : 20) * 100ull + now.year,
        .month  = now.month,
        .day    = now.day,
        .hour   = now.hour,
        .minute = now.minute,
        .second = now.second,
    };
    return NGS_OK;
}

ngstatus_t rtc_init() {
    const acpi_sdt_header_t *fadt;
    auto status = acpi_get_table("FACP", &fadt);
    if (status != NGS_OK) return status;

    if (fadt->length >= FADT_BOOT_ARCH_OFFSET + sizeof(uint16_t)) {
        uint16_t boot_arch;
        memcpy(&boot_arch, (const uint8_t *)fadt + FADT_BOOT_ARCH_OFFSET,
               sizeof(boot_arch));
        if (boot_arch & FADT_BOOT_ARCH_NO_CMOS) return NGS_NOT_FOUND;
    }

    if (fadt->length > FADT_CENTURY_OFFSET) {
        rtc_century_reg = ((const uint8_t *)fadt)[FADT_CENTURY_OFFSET];
    }

    rtc_clock.read = rtc_read_date;
    return date_register_clock(&rtc_clock);
}
