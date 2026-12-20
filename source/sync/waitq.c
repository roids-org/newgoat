#include <ng/sched.h>
#include <ng/sync/spinlock.h>
#include <ng/sync/waitq.h>
#include <ng/trap.h>

void waitq_init(waitq_t *queue) {
    spinlock_init(&queue->lock);
    queue->head = nullptr;
    queue->tail = nullptr;
}

void waitq_sleep(waitq_t *queue, irq_state_t state) {
    auto thread = thread_current();

    thread->next = nullptr;
    if (queue->tail) queue->tail->next = thread;
    else queue->head = thread;
    queue->tail = thread;

    sched_block(&queue->lock);
    if (state) trap_enable();
}

thread_t *waitq_wake_one_locked(waitq_t *queue) {
    auto thread = queue->head;
    if (!thread) return nullptr;

    queue->head = thread->next;
    if (!queue->head) queue->tail = nullptr;
    thread->next = nullptr;

    sched_wake(thread);
    return thread;
}

void waitq_wake_one(waitq_t *queue) {
    scoped_spinlock_irqsr(&queue->lock);
    waitq_wake_one_locked(queue);
}

void waitq_wake_all(waitq_t *queue) {
    scoped_spinlock_irqsr(&queue->lock);
    while (waitq_wake_one_locked(queue));
}
