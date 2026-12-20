#pragma once

#include <ng/sync/waitq.h>
#include <stdbool.h>

#define MUTEX_INIT { .waiters = WAITQ_INIT }

struct thread;

typedef struct mutex {
    waitq_t        waiters;
    struct thread *owner;
} mutex_t;

void mutex_init(mutex_t *mutex);
void mutex_lock(mutex_t *mutex);
bool mutex_try_lock(mutex_t *mutex);
void mutex_unlock(mutex_t *mutex);
