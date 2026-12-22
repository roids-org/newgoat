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

#define RTC_A_UIP       (1u << 7)
#define RTC_B_BINARY    (1u << 2)
#define RTC_B_24H       (1u << 1)
#define RTC_HOURS_PM    (1u << 7)

#define FADT_CENTURY_OFFSET     108
#define FADT_BOOT_ARCH_OFFSET   109
#define FADT_BOOT_ARCH_NO_CMOS  (1u << 5)

#define RTC_RATING 100

static spinlock_t   rtc_lock;
static uint8_t      rtc_century_reg;
static date_clock_t rtc_clock = { .name = "CMOS RTC", .rating = RTC_RATING };

static uint8_t rtc_read(uint8_t reg) {
    outb(RTC_PORT_INDEX, RTC_INDEX_NMI_DISABLE | reg);
    return inb(RTC_PORT_DATA);
}

static uint8_t rtc_from_bcd(uint8_t value) {
    return (value >> 4) * 10 + (value & 0x0F);
}

static ngstatus_t rtc_read_date(date_fields_t *out_fields) {
    if (!out_fields) return NGS_INVALID_PARAMETER;

    uint8_t second, minute, hour, day, month, year, century = 0, reg_b;

    {
        scoped_spinlock_irqsr(&rtc_lock);

        // Once UIP reads 0, no update starts for at least 488 µs, which is
        // plenty for the reads below.
        while (rtc_read(RTC_REG_A) & RTC_A_UIP) __asm__ volatile("pause");

        second = rtc_read(RTC_REG_SECONDS);
        minute = rtc_read(RTC_REG_MINUTES);
        hour   = rtc_read(RTC_REG_HOURS);
        day    = rtc_read(RTC_REG_DAY);
        month  = rtc_read(RTC_REG_MONTH);
        year   = rtc_read(RTC_REG_YEAR);
        if (rtc_century_reg) century = rtc_read(rtc_century_reg);
        reg_b  = rtc_read(RTC_REG_B);
    }

    bool pm = !(reg_b & RTC_B_24H) && (hour & RTC_HOURS_PM);
    hour &= ~RTC_HOURS_PM;

    if (!(reg_b & RTC_B_BINARY)) {
        second  = rtc_from_bcd(second);
        minute  = rtc_from_bcd(minute);
        hour    = rtc_from_bcd(hour);
        day     = rtc_from_bcd(day);
        month   = rtc_from_bcd(month);
        year    = rtc_from_bcd(year);
        century = rtc_from_bcd(century);
    }

    // Twelve-hour mode counts 12, 1, ..., 11, with 12 standing for midnight or
    // noon.
    if (!(reg_b & RTC_B_24H)) hour = hour % 12 + (pm ? 12 : 0);

    *out_fields = (date_fields_t) {
        .year   = (rtc_century_reg ? century : 20) * 100ull + year,
        .month  = month,
        .day    = day,
        .hour   = hour,
        .minute = minute,
        .second = second,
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

    spinlock_init(&rtc_lock);
    rtc_clock.read = rtc_read_date;
    return date_register_clock(&rtc_clock);
}
