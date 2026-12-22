#include <ng/date.h>
#include <ng/log.h>
#include <ng/status.h>
#include <ng/time.h>
#include <stdbool.h>
#include <stdckdint.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/date"

#define DATE_EPOCH_YEAR   1970
#define DATE_SEC_PER_DAY  86'400ull
// Days from 0000-03-01 to 1970-01-01 in the proleptic Gregorian calendar.
#define DATE_EPOCH_SHIFT  719'468ull
#define DATE_DAYS_PER_ERA 146'097ull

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

// Day counting follows Howard Hinnant's days_from_civil and civil_from_days,
// with years starting in March.
ngstatus_t date_join(const date_fields_t *fields, date_ns_t *out_date) {
    if (!fields || !out_date) return NGS_INVALID_PARAMETER;

    if (fields->year < DATE_EPOCH_YEAR || fields->month < 1 ||
        fields->month > 12 || fields->day < 1 ||
        fields->day > date_days_in_month(fields->year, fields->month) ||
        fields->hour > 23 || fields->minute > 59 || fields->second > 59 ||
        fields->nanosecond >= TIME_NS_PER_SEC) {
        return NGS_INVALID_PARAMETER;
    }

    uint64_t year = fields->year - (fields->month <= 2);
    uint64_t era = year / 400;
    uint64_t year_of_era = year - era * 400;
    uint64_t day_of_year =
        (153 * (fields->month > 2 ? fields->month - 3 : fields->month + 9) + 2)
        / 5 + fields->day - 1;
    uint64_t day_of_era = year_of_era * 365 + year_of_era / 4 -
                          year_of_era / 100 + day_of_year;

    uint64_t days, seconds;
    if (ckd_mul(&days, era, DATE_DAYS_PER_ERA) ||
        ckd_add(&days, days, day_of_era) ||
        ckd_mul(&seconds, days - DATE_EPOCH_SHIFT, DATE_SEC_PER_DAY) ||
        ckd_add(&seconds, seconds,
                fields->hour * 3600ull + fields->minute * 60ull +
                    fields->second)) {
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

    uint64_t days = date->seconds / DATE_SEC_PER_DAY + DATE_EPOCH_SHIFT;
    uint64_t second_of_day = date->seconds % DATE_SEC_PER_DAY;

    uint64_t era = days / DATE_DAYS_PER_ERA;
    uint64_t day_of_era = days - era * DATE_DAYS_PER_ERA;
    uint64_t year_of_era = (day_of_era - day_of_era / 1460 +
                            day_of_era / 36'524 - day_of_era / 146'096) /
                           365;
    uint64_t day_of_year =
        day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    uint64_t month_index = (5 * day_of_year + 2) / 153;
    uint8_t  month = month_index < 10 ? month_index + 3 : month_index - 9;

    *out_fields = (date_fields_t) {
        .year       = year_of_era + era * 400 + (month <= 2),
        .month      = month,
        .day        = day_of_year - (153 * month_index + 2) / 5 + 1,
        .hour       = second_of_day / 3600,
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

    status = date_join(&fields, &date_boot);
    if (status != NGS_OK) return NGS_CORRUPT;

    date_ready = true;
    klinfo("%llu-%02u-%02u %02u:%02u:%02u UTC from %s",
        fields.year, fields.month, fields.day,
        fields.hour, fields.minute, fields.second,
        date_clock->name);

    if (fields.month == 12 && fields.day == 24) {
        klinfo("Newgoat wishes you a merry Christmas!");
    } else if (fields.month == 12 && fields.day == 25) {
        klinfo("Did you get your Christmas presents?");
    }

    return NGS_OK;
}
