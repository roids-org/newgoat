#pragma once

#include <ng/status.h>
#include <stdint.h>

typedef struct date_fields {
    uint64_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
    uint32_t nanosecond;
} date_fields_t;

typedef struct date_ns {
    uint64_t seconds;
    uint32_t nanoseconds;
} date_ns_t;

typedef struct date_clock {
    const char *name;
    uint32_t    rating;

    ngstatus_t (*read)(date_fields_t *out_fields);
} date_clock_t;

ngstatus_t date_init();
ngstatus_t date_register_clock(const date_clock_t *clock);

ngstatus_t date_now(date_ns_t *out_date);

ngstatus_t date_join(const date_fields_t *fields, date_ns_t *out_date);
void       date_split(const date_ns_t *date, date_fields_t *out_fields);

ngstatus_t arch_date_init_clocks();
