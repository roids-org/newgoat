#pragma once

#include <ng/trap.h>
#include <stdbool.h>
#include <stddefer.h>
#include <stdint.h>

typedef struct {
    volatile uint32_t locked;
} spinlock_t;

typedef bool irq_state_t;

#define SPINLOCK_INIT { .locked = 0 }

static inline void spinlock_init(spinlock_t *lock) {
    __atomic_store_n(&lock->locked, 0, __ATOMIC_RELAXED);
}

static inline void spinlock_acquire(spinlock_t *lock) {
    while (__atomic_test_and_set(&lock->locked, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&lock->locked, __ATOMIC_RELAXED))
            __asm__ volatile("pause");
    }
}

static inline void spinlock_release(spinlock_t *lock) {
    __atomic_clear(&lock->locked, __ATOMIC_RELEASE);
}

static inline bool spinlock_try_acquire(spinlock_t *lock) {
    return !__atomic_test_and_set(&lock->locked, __ATOMIC_ACQUIRE);
}

static inline void spinlock_acquire_irqsave(
    spinlock_t *lock,
    irq_state_t *state
) {
    *state = trap_is_enabled();
    trap_disable();
    spinlock_acquire(lock);
}

static inline void spinlock_release_irqrestore(
    spinlock_t *lock,
    irq_state_t state
) {
    spinlock_release(lock);

    if (state)
        trap_enable();
}

static inline bool spinlock_try_acquire_irqsave(
    spinlock_t *lock,
    irq_state_t *state
) {
    *state = trap_is_enabled();
    trap_disable();

    auto result = spinlock_try_acquire(lock);

    if (!result && *state)
        trap_enable();

    return result;
}

#define scoped_spinlock(lock) \
    spinlock_acquire(lock); \
    defer { spinlock_release(lock); }

#define scoped_spinlock_irqsr(lock) \
    irq_state_t _irq_state; \
    spinlock_acquire_irqsave(lock, &_irq_state); \
    defer { spinlock_release_irqrestore(lock, _irq_state); }