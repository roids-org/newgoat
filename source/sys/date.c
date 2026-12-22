#include <ng/date.h>
#include <ng/log.h>
#include <ng/status.h>
#include <ng/time.h>
#include <stdbool.h>
#include <stdckdint.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/date"

#define DATE_EPOCH_YEAR   1970
#define DATE_DAYS_PER_ERA 146'097ull
#define DATE_SEC_PER_DAY  86'400ull

// Days from 0000-03-01 to 1970-01-01 in the proleptic Gregorian calendar.
#define DATE_EPOCH_SHIFT 719'468ull

static const date_clock_t *date_clock;
static date_ns_t           date_boot;
static uint64_t            date_boot_since_boot;
static bool                date_ready;

static bool date_is_leap(uint64_t year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

static uint8_t date_days_in_month(uint64_t year, uint8_t month) {
    static const uint8_t days[] = { 31, 28, 31, 30, 31, 30,
                                    31, 31, 30, 31, 30, 31 };

    if (month == 2 && date_is_leap(year)) return 29;

    return days[month - 1];
}

static bool date_is_valid(const date_fields_t *fields) {
    if (fields->year < DATE_EPOCH_YEAR) return false;
    if (fields->month < 1 || fields->month > 12) return false;
    if (fields->day < 1) return false;
    if (fields->day > date_days_in_month(fields->year, fields->month)) {
        return false;
    }

    return fields->hour < 24 && fields->minute < 60 && fields->second < 60 &&
           fields->nanosecond < TIME_NS_PER_SEC;
}

// Day counting follows Howard Hinnant's days_from_civil and civil_from_days,
// with years starting in March.
ngstatus_t date_join(const date_fields_t *fields, date_ns_t *out_date) {
    if (!fields || !out_date)   return NGS_INVALID_PARAMETER;
    if (!date_is_valid(fields)) return NGS_INVALID_PARAMETER;

    // March is month 0, and January and February belong to the previous year.
    auto     early = fields->month <= 2;
    uint64_t month = early ? fields->month + 9 : fields->month - 3;
    uint64_t year  = fields->year - early;

    auto era         = year / 400;
    auto year_of_era = year % 400;
    auto day_of_year = (153 * month + 2) / 5 + fields->day - 1;
    auto day_of_era  = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 +
                       day_of_year;
    auto day_seconds = fields->hour * 3'600ull + fields->minute * 60ull +
                       fields->second;

    uint64_t days, seconds;
    if (ckd_mul(&days, era, DATE_DAYS_PER_ERA) ||
        ckd_add(&days, days, day_of_era) ||
        ckd_mul(&seconds, days - DATE_EPOCH_SHIFT, DATE_SEC_PER_DAY) ||
        ckd_add(&seconds, seconds, day_seconds)) {
        return NGS_INVALID_PARAMETER;
    }

    *out_date = (date_ns_t) {
        .seconds     = seconds,
        .nanoseconds = fields->nanosecond,
    };
    return NGS_OK;
}

void date_split(const date_ns_t *date, date_fields_t *out_fields) {
    if (!date || !out_fields) return;

    auto days          = date->seconds / DATE_SEC_PER_DAY + DATE_EPOCH_SHIFT;
    auto second_of_day = date->seconds % DATE_SEC_PER_DAY;

    auto era         = days / DATE_DAYS_PER_ERA;
    auto day_of_era  = days % DATE_DAYS_PER_ERA;
    auto year_of_era = (day_of_era - day_of_era / 1'460 + day_of_era / 36'524 -
                        day_of_era / 146'096) / 365;
    auto day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 -
                                     year_of_era / 100);

    auto    month_index = (5 * day_of_year + 2) / 153;
    uint8_t month       = month_index < 10 ? month_index + 3 : month_index - 9;

    *out_fields = (date_fields_t) {
        .year       = year_of_era + era * 400 + (month <= 2),
        .month      = month,
        .day        = day_of_year - (153 * month_index + 2) / 5 + 1,
        .hour       = second_of_day / 3'600,
        .minute     = second_of_day / 60 % 60,
        .second     = second_of_day % 60,
        .nanosecond = date->nanoseconds,
    };
}

ngstatus_t date_register_clock(const date_clock_t *clock) {
    if (!clock || !clock->read) return NGS_INVALID_PARAMETER;
    if (date_ready) return NGS_UNSUPPORTED;

    if (!date_clock || clock->rating > date_clock->rating) date_clock = clock;
    return NGS_OK;
}

ngstatus_t date_now(date_ns_t *out_date) {
    if (!out_date) return NGS_INVALID_PARAMETER;
    if (!date_ready) return NGS_NOT_READY;

    uint64_t elapsed = date_boot.nanoseconds +
                       (time_since_boot() - date_boot_since_boot);

    *out_date = (date_ns_t) {
        .seconds     = date_boot.seconds + elapsed / TIME_NS_PER_SEC,
        .nanoseconds = elapsed % TIME_NS_PER_SEC,
    };
    return NGS_OK;
}

ngstatus_t date_init() {
    if (date_ready) return NGS_OK;

    auto status = arch_date_init_clocks();
    if (status != NGS_OK) return status;
    if (!date_clock) return NGS_NOT_FOUND;

    date_fields_t fields;
    status = date_clock->read(&fields);
    if (status != NGS_OK) return status;

    date_boot_since_boot = time_since_boot();

    // The clock gave a date that doesn't exist.
    status = date_join(&fields, &date_boot);
    if (status != NGS_OK) return NGS_CORRUPT;

    date_ready = true;
    klinfo("%llu-%02u-%02u %02u:%02u:%02u UTC from %s", fields.year,
           fields.month, fields.day, fields.hour, fields.minute, fields.second,
           date_clock->name);

    if (fields.month == 12 && fields.day == 24) {
        klinfo("Newgoat wishes you a merry Christmas!");
    } else if (fields.month == 12 && fields.day == 25) {
        klinfo("Did you get your Christmas presents?");
    }

    return NGS_OK;
}
