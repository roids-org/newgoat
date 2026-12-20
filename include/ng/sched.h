#pragma once

#include <ng/status.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define THREAD_STACK_SIZE (16 * 1024)
#define THREAD_NAME_SIZE  32

struct mp_hart;
struct process;
struct sched_hart;

typedef enum {
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_BLOCKED,
    THREAD_DEAD,
} thread_state_t;

typedef struct thread {
    uint64_t       id;
    char           name[THREAD_NAME_SIZE];
    thread_state_t state;
    uintptr_t      sp;

    // Threads adopted from a boot flow have no stack of their own.
    void     *stack;
    uintptr_t stack_top;

    struct sched_hart *hart;
    struct process    *process;
    time_event_t       sleep_event;

    // Links the thread into a run queue or a wait queue, never both.
    struct thread *next;
} thread_t;

typedef struct sched_hart {
    spinlock_t      lock;
    struct mp_hart *mp;

    thread_t *current;
    thread_t *idle;
    thread_t *head;
    thread_t *tail;
    size_t    ready_count;

    // Freed by the next thread, as a dead thread can't free the stack it runs on.
    thread_t *dead;

    time_event_t slice;
    bool         slice_armed;
    bool         need_resched;
    bool         ready;
} sched_hart_t;

ngstatus_t sched_init();
[[noreturn]] void sched_run_idle();

ngstatus_t thread_create(const char *name, void (*entry)(void *arg), void *arg, thread_t **out_thread);
ngstatus_t thread_create_in(struct process *process, const char *name, void (*entry)(void *arg), void *arg, thread_t **out_thread);
[[noreturn]] void thread_exit();
thread_t  *thread_current();
ngstatus_t thread_sleep(uint64_t ns);

void sched_yield();
void sched_block(spinlock_t *lock);
void sched_wake(thread_t *thread);
void sched_kicked();
void sched_trap_exit();
[[noreturn]] void sched_thread_start(void (*entry)(void *arg), void *arg);

ngstatus_t arch_sched_init();
void       arch_sched_kick(struct mp_hart *hart);
uintptr_t  arch_thread_stack_init(uintptr_t top, void (*entry)(void *arg), void *arg);
void       arch_thread_switch(uintptr_t *old_sp, uintptr_t new_sp);
void       arch_thread_prepare(thread_t *thread);
