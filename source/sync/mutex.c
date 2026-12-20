#include <ng/abort.h>
#include <ng/sched.h>
#include <ng/sync/mutex.h>
#include <ng/sync/spinlock.h>

void mutex_init(mutex_t *mutex) {
    waitq_init(&mutex->waiters);
    mutex->owner = nullptr;
}

void mutex_lock(mutex_t *mutex) {
    auto self = thread_current();
    if (!self) kabort("A mutex was locked outside of a thread");

    irq_state_t state;
    spinlock_acquire_irqsave(&mutex->waiters.lock, &state);

    if (!mutex->owner) {
        mutex->owner = self;
        spinlock_release_irqrestore(&mutex->waiters.lock, state);
        return;
    }

    if (mutex->owner == self) kabort("Thread %s locked a mutex it already holds", self->name);

    // mutex_unlock() hands the mutex over before waking us.
    waitq_sleep(&mutex->waiters, state);
}

bool mutex_try_lock(mutex_t *mutex) {
    auto self = thread_current();
    if (!self) kabort("A mutex was locked outside of a thread");

    scoped_spinlock_irqsr(&mutex->waiters.lock);
    if (mutex->owner) return false;

    mutex->owner = self;
    return true;
}

void mutex_unlock(mutex_t *mutex) {
    scoped_spinlock_irqsr(&mutex->waiters.lock);

    if (mutex->owner != thread_current()) kabort("A mutex was unlocked by a thread that doesn't hold it");
    mutex->owner = waitq_wake_one_locked(&mutex->waiters);
}
