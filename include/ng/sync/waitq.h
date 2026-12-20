#pragma once

#include <ng/sync/spinlock.h>

#define WAITQ_INIT { .lock = SPINLOCK_INIT }

struct thread;

typedef struct waitq {
    spinlock_t     lock;
    struct thread *head;
    struct thread *tail;
} waitq_t;

void waitq_init(waitq_t *queue);

// Must be called with queue->lock taken through spinlock_acquire_irqsave(), which gave state.
// Returns once woken, with the lock released and interrupts restored to state.
void waitq_sleep(waitq_t *queue, irq_state_t state);

// Must be called with queue->lock held. Returns the woken thread, or nullptr if none was waiting.
struct thread *waitq_wake_one_locked(waitq_t *queue);

void waitq_wake_one(waitq_t *queue);
void waitq_wake_all(waitq_t *queue);
