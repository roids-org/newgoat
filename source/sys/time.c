#include <ng/log.h>
#include <ng/mp.h>
#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include <stdbool.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/time"

#define TIME_MULT_SHIFT 32

static const time_counter_t     *time_counter;
static const time_event_timer_t *time_timer;
static uint64_t                  time_counter_mult;
static uint64_t                  time_boot_ticks;
static bool                      time_ready;

uint64_t time_scale(uint64_t value, uint64_t mult) {
    return (uint64_t)(((unsigned _BitInt(128))value * mult) >> TIME_MULT_SHIFT);
}

// Returns 0 when to_hz doesn't fit the fixed-point format.
uint64_t time_mult(uint64_t from_hz, uint64_t to_hz) {
    if (!from_hz || to_hz >> (64 - TIME_MULT_SHIFT)) return 0;
    return (to_hz << TIME_MULT_SHIFT) / from_hz;
}

ngstatus_t time_register_counter(const time_counter_t *counter) {
    if (!counter || !counter->read || !counter->frequency) return NGS_INVALID_PARAMETER;

    // Switching counters would break the continuity of time_since_boot.
    if (time_ready) return NGS_UNSUPPORTED;

    if (!time_counter || counter->rating > time_counter->rating) time_counter = counter;
    return NGS_OK;
}

ngstatus_t time_register_event_timer(const time_event_timer_t *timer) {
    if (!timer || !timer->init_current_hart || !timer->arm) return NGS_INVALID_PARAMETER;
    if (time_timer) return NGS_ALREADY_EXISTS;

    time_timer = timer;
    return NGS_OK;
}

uint64_t time_since_boot() {
    if (!time_counter_mult) return 0;
    return time_scale(time_counter->read() - time_boot_ticks, time_counter_mult);
}

ngstatus_t time_delay(uint64_t ns) {
    if (!time_counter_mult) return NGS_NOT_READY;

    uint64_t end = time_since_boot() + ns;
    while (time_since_boot() < end) __asm__ volatile("pause");

    return NGS_OK;
}

static void time_arm_next(time_hart_t *hart) {
    if (!hart->events) return;

    uint64_t now = time_since_boot();
    time_timer->arm(hart->events->deadline > now ? hart->events->deadline - now : 0);
}

ngstatus_t time_event_schedule(time_event_t *event, uint64_t deadline) {
    if (!event || !event->callback) return NGS_INVALID_PARAMETER;

    auto mp_hart = mp_current();
    if (!mp_hart || !mp_hart->time.ready) return NGS_NOT_READY;

    time_hart_t *hart = &mp_hart->time;
    scoped_spinlock_irqsr(&hart->lock);

    if (event->hart) return NGS_ALREADY_EXISTS;

    event->deadline = deadline;
    event->hart = hart;

    time_event_t **link = &hart->events;
    while (*link && (*link)->deadline <= deadline) link = &(*link)->next;
    event->next = *link;
    *link = event;

    if (hart->events == event) time_arm_next(hart);
    return NGS_OK;
}

ngstatus_t time_event_cancel(time_event_t *event) {
    if (!event) return NGS_INVALID_PARAMETER;

    time_hart_t *hart = event->hart;
    if (!hart) return NGS_NOT_FOUND;

    scoped_spinlock_irqsr(&hart->lock);

    for (time_event_t **link = &hart->events; *link; link = &(*link)->next) {
        if (*link != event) continue;

        *link = event->next;
        event->next = nullptr;
        event->hart = nullptr;
        return NGS_OK;
    }

    return NGS_NOT_FOUND;
}

void time_event_timer_fired() {
    auto mp_hart = mp_current();
    if (!mp_hart || !mp_hart->time.ready) return;

    time_hart_t *hart = &mp_hart->time;

    // Callbacks run without the lock held, so they can schedule events themselves.
    for (;;) {
        irq_state_t irq_state;
        spinlock_acquire_irqsave(&hart->lock, &irq_state);

        time_event_t *event = hart->events;
        if (!event || event->deadline > time_since_boot()) {
            time_arm_next(hart);
            spinlock_release_irqrestore(&hart->lock, irq_state);
            return;
        }

        hart->events = event->next;
        event->next = nullptr;
        event->hart = nullptr;
        spinlock_release_irqrestore(&hart->lock, irq_state);

        event->callback(event, event->ctx);
    }
}

ngstatus_t time_init_current_hart() {
    if (!time_ready) return NGS_NOT_INITIALIZED;

    auto mp_hart = mp_current();
    if (!mp_hart) return NGS_NOT_INITIALIZED;

    auto status = time_timer->init_current_hart();
    if (status != NGS_OK) return status;

    mp_hart->time.ready = true;
    return NGS_OK;
}

ngstatus_t time_init() {
    if (time_ready) return NGS_OK;

    auto status = arch_time_init_counters();
    if (status != NGS_OK) return status;
    if (!time_counter) return NGS_UNSUPPORTED;

    time_counter_mult = time_mult(time_counter->frequency, TIME_NS_PER_SEC);
    if (!time_counter_mult) return NGS_UNSUPPORTED;

    time_boot_ticks = time_counter->read();
    klinfo("Clock source: %s (%llu Hz)", time_counter->name, time_counter->frequency);

    status = arch_time_init_event_timer();
    if (status != NGS_OK) return status;
    if (!time_timer) return NGS_UNSUPPORTED;

    time_ready = true;

    status = time_init_current_hart();
    if (status != NGS_OK) {
        time_ready = false;
        return status;
    }

    if (time_counter->events_ready) time_counter->events_ready();
    return NGS_OK;
}
