#pragma once

#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <stdbool.h>
#include <stdint.h>

#define TIME_NS_PER_SEC 1'000'000'000ull

typedef struct time_event time_event_t;

struct time_event {
    uint64_t deadline;
    void   (*callback)(time_event_t *event, void *ctx);
    void    *ctx;

    struct time_hart *hart;
    time_event_t     *next;
};

typedef struct time_hart {
    spinlock_t    lock;
    time_event_t *events;
    bool          ready;
} time_hart_t;

typedef struct time_counter {
    const char *name;
    // 0 lets the time layer calibrate it against another counter.
    uint64_t    frequency;
    uint32_t    rating;

    uint64_t  (*read)();
    // Optional: lets counters that need periodic maintenance schedule their
    // events.
    void      (*events_ready)();
} time_counter_t;

typedef struct time_event_timer {
    const char *name;

    ngstatus_t (*init_current_hart)();
    void       (*arm)(uint64_t delta_ns);
} time_event_timer_t;

ngstatus_t time_init();
ngstatus_t time_init_current_hart();

ngstatus_t time_register_counter(time_counter_t *counter);
ngstatus_t time_register_event_timer(const time_event_timer_t *timer);
void       time_event_timer_fired();

uint64_t   time_since_boot();
uint64_t   time_ticks();
ngstatus_t time_delay(uint64_t ns);

ngstatus_t time_event_schedule(time_event_t *event, uint64_t deadline);
ngstatus_t time_event_cancel(time_event_t *event);

uint64_t time_scale(uint64_t value, uint64_t mult);
uint64_t time_mult(uint64_t from_hz, uint64_t to_hz);

void       arch_time_init_counters();
ngstatus_t arch_time_init_event_timer();
