#include <ng/abort.h>
#include <ng/arch.h>
#include <ng/log.h>
#include <ng/mm/baseops.h>
#include <ng/mm/mmu.h>
#include <ng/mm/pmm.h>
#include <ng/mm/vaa.h>
#include <ng/mp.h>
#include <ng/proc.h>
#include <ng/sched.h>
#include <ng/sync/spinlock.h>
#include <ng/time.h>
#include <ng/trap.h>
#include <printf.h>
#include <stdint.h>

#define KLOG_COMPONENT "k/sched"

#define SCHED_SLICE_NS   (10 * 1'000'000ull)
#define SCHED_GUARD_SIZE PAGE_SIZE_4K

// Dead threads are kept with their stacks for reuse: unmapping a stack would need a TLB shootdown while scheduling.
static spinlock_t sched_free_lock = SPINLOCK_INIT;
static thread_t  *sched_free_threads;
static uint64_t   sched_next_id;
static bool       sched_ready;

static sched_hart_t *sched_current_hart() {
    auto hart = mp_current();
    return hart ? &hart->sched : nullptr;
}

static void sched_enqueue_locked(sched_hart_t *sh, thread_t *thread) {
    thread->next = nullptr;
    if (sh->tail) sh->tail->next = thread;
    else sh->head = thread;
    sh->tail = thread;
    sh->ready_count++;
}

static thread_t *sched_dequeue_locked(sched_hart_t *sh) {
    auto thread = sh->head;
    if (!thread) return nullptr;

    sh->head = thread->next;
    if (!sh->head) sh->tail = nullptr;
    thread->next = nullptr;
    sh->ready_count--;
    return thread;
}

static void sched_slice_expired(time_event_t *, void *ctx) {
    sched_hart_t *sh = ctx;
    sh->slice_armed  = false;
    sh->need_resched = true;
}

// The slice only matters when another thread is waiting for the HART.
static void sched_arm_slice_locked(sched_hart_t *sh) {
    if (sh->slice_armed || sh->current == sh->idle || !sh->ready_count) return;
    if (time_event_schedule(&sh->slice, time_since_boot() + SCHED_SLICE_NS) == NGS_OK) sh->slice_armed = true;
}

// Must run on the HART that owns sh.
static void sched_poke_locked(sched_hart_t *sh) {
    if (sh->current == sh->idle) sh->need_resched = true;
    else sched_arm_slice_locked(sh);
}

static void sched_after_switch(sched_hart_t *sh) {
    auto dead = sh->dead;
    if (!dead) return;
    sh->dead = nullptr;

    if (!dead->stack) {
        pmm_free_bytes(physptr(dead), sizeof(*dead));
        return;
    }

    scoped_spinlock_irqsr(&sched_free_lock);
    dead->next = sched_free_threads;
    sched_free_threads = dead;
}

// Called with sh->lock held and interrupts disabled. The lock is handed over to the next thread, which releases it.
static void sched_switch_locked(sched_hart_t *sh) {
    auto prev = sh->current;
    auto next = sched_dequeue_locked(sh);

    if (!next) {
        if (prev->state == THREAD_RUNNING) return;
        next = sh->idle;
    }

    if (prev->state == THREAD_RUNNING) {
        prev->state = THREAD_READY;
        if (prev != sh->idle) sched_enqueue_locked(sh, prev);
    }

    if (sh->slice_armed) {
        time_event_cancel(&sh->slice);
        sh->slice_armed = false;
    }

    next->state = THREAD_RUNNING;
    sh->current = next;
    sched_arm_slice_locked(sh);

    if (next->process != prev->process) mmu_pm_activate(next->process ? next->process->pagemap : pm_kernel);
    arch_thread_prepare(next);

    arch_thread_switch(&prev->sp, next->sp);
    sched_after_switch(sh);
}

static ngstatus_t sched_alloc_stack(thread_t *thread) {
    void *base;
    auto status = vaa_alloc(vaa_kernel_ctx, SCHED_GUARD_SIZE + THREAD_STACK_SIZE, &base);
    if (status != NGS_OK) return status;

    void *physical;
    status = pmm_alloc_pages(THREAD_STACK_SIZE / PAGE_SIZE_4K, &physical);
    if (status != NGS_OK) {
        vaa_free(vaa_kernel_ctx, base, SCHED_GUARD_SIZE + THREAD_STACK_SIZE);
        return status;
    }

    // The guard page below the stack stays unmapped, so an overflow faults.
    auto stack = (uintptr_t)base + SCHED_GUARD_SIZE;
    status = mmu_map_region(pm_kernel, stack, (uintptr_t)physical, prot_read | prot_write, cache_default, THREAD_STACK_SIZE);
    if (status != NGS_OK) {
        mmu_unmap_region(pm_kernel, stack, THREAD_STACK_SIZE);
        pmm_free_pages(physical, THREAD_STACK_SIZE / PAGE_SIZE_4K);
        vaa_free(vaa_kernel_ctx, base, SCHED_GUARD_SIZE + THREAD_STACK_SIZE);
        return status;
    }

    thread->stack     = (void *)stack;
    thread->stack_top = stack + THREAD_STACK_SIZE;
    return NGS_OK;
}

static ngstatus_t sched_alloc_struct(thread_t **out_thread) {
    void *physical;
    auto status = pmm_alloc_bytes(sizeof(thread_t), &physical);
    if (status != NGS_OK) return status;

    thread_t *thread = hhdmptr(physical);
    memset(thread, 0, sizeof(*thread));
    *out_thread = thread;
    return NGS_OK;
}

static ngstatus_t sched_alloc_thread(thread_t **out_thread) {
    {
        scoped_spinlock_irqsr(&sched_free_lock);
        if (sched_free_threads) {
            *out_thread = sched_free_threads;
            sched_free_threads = sched_free_threads->next;
            return NGS_OK;
        }
    }

    thread_t *thread;
    auto status = sched_alloc_struct(&thread);
    if (status != NGS_OK) return status;

    status = sched_alloc_stack(thread);
    if (status != NGS_OK) {
        pmm_free_bytes(physptr(thread), sizeof(*thread));
        return status;
    }

    *out_thread = thread;
    return NGS_OK;
}

static void sched_setup_thread(thread_t *thread, const char *name, sched_hart_t *sh, thread_state_t state) {
    thread->id    = __atomic_fetch_add(&sched_next_id, 1, __ATOMIC_RELAXED);
    thread->state = state;
    thread->hart  = sh;
    thread->process = nullptr;
    thread->next  = nullptr;
    thread->sleep_event = (time_event_t) {};
    snprintf(thread->name, sizeof(thread->name), "%s", name);
}

// Picks the HART with the fewest threads wanting to run. The counts are read without locks, so it's only a hint.
static sched_hart_t *sched_pick_hart() {
    sched_hart_t *best = nullptr;
    size_t best_load = SIZE_MAX;

    for (auto hart = mp_first_hart(); hart; hart = hart->next) {
        auto sh = &hart->sched;
        if (!__atomic_load_n(&sh->ready, __ATOMIC_ACQUIRE)) continue;

        size_t load = __atomic_load_n(&sh->ready_count, __ATOMIC_RELAXED) +
                      (__atomic_load_n(&sh->current, __ATOMIC_RELAXED) != sh->idle);
        if (load < best_load) {
            best = sh;
            best_load = load;
        }
    }

    return best;
}

static void sched_idle_loop(void *) {
    for (;;) {
        trap_enable();
        arch_halt();
    }
}

static void sched_sleep_expired(time_event_t *, void *ctx) {
    sched_wake(ctx);
}

// Turns the current boot flow into a thread. On secondary HARTs, that flow becomes the idle thread.
static ngstatus_t sched_init_current_hart(const char *flow_name) {
    auto hart = mp_current();
    if (!hart) return NGS_NOT_INITIALIZED;

    auto sh = &hart->sched;
    *sh = (sched_hart_t) {
        .lock  = SPINLOCK_INIT,
        .mp    = hart,
        .slice = { .callback = sched_slice_expired, .ctx = sh },
    };

    char idle_name[THREAD_NAME_SIZE];
    snprintf(idle_name, sizeof(idle_name), "idle%u", hart->id);

    thread_t *flow;
    auto status = sched_alloc_struct(&flow);
    if (status != NGS_OK) return status;
    sched_setup_thread(flow, flow_name ? flow_name : idle_name, sh, THREAD_RUNNING);

    if (flow_name) {
        thread_t *idle;
        status = sched_alloc_thread(&idle);
        if (status != NGS_OK) {
            pmm_free_bytes(physptr(flow), sizeof(*flow));
            return status;
        }

        sched_setup_thread(idle, idle_name, sh, THREAD_READY);
        idle->sp = arch_thread_stack_init(idle->stack_top, sched_idle_loop, nullptr);
        sh->idle = idle;
    } else sh->idle = flow;

    sh->current = flow;
    __atomic_store_n(&sh->ready, true, __ATOMIC_RELEASE);
    return NGS_OK;
}

ngstatus_t sched_init() {
    auto status = arch_sched_init();
    if (status != NGS_OK) return status;

    status = sched_init_current_hart("kmain");
    if (status != NGS_OK) return status;

    sched_ready = true;
    return NGS_OK;
}

[[noreturn]] void sched_run_idle() {
    auto status = sched_ready ? sched_init_current_hart(nullptr) : NGS_NOT_INITIALIZED;
    if (status != NGS_OK) klwarn("Couldn't start the scheduler on this HART: %s", ngstatus_string(status));

    sched_idle_loop(nullptr);
    __builtin_unreachable();
}

[[noreturn]] void sched_thread_start(void (*entry)(void *arg), void *arg) {
    auto sh = sched_current_hart();
    sched_after_switch(sh);
    spinlock_release(&sh->lock);
    trap_enable();

    entry(arg);
    thread_exit();
}

ngstatus_t thread_create(const char *name, void (*entry)(void *arg), void *arg, thread_t **out_thread) {
    return thread_create_in(nullptr, name, entry, arg, out_thread);
}

ngstatus_t thread_create_in(process_t *process, const char *name, void (*entry)(void *arg), void *arg, thread_t **out_thread) {
    if (!sched_ready) return NGS_NOT_INITIALIZED;
    if (!name || !entry) return NGS_INVALID_PARAMETER;

    auto sh = sched_pick_hart();
    if (!sh) return NGS_NOT_READY;

    thread_t *thread;
    auto status = sched_alloc_thread(&thread);
    if (status != NGS_OK) return status;

    sched_setup_thread(thread, name, sh, THREAD_READY);
    thread->process = process;
    thread->sp = arch_thread_stack_init(thread->stack_top, entry, arg);
    if (out_thread) *out_thread = thread;

    bool remote;
    {
        scoped_spinlock_irqsr(&sh->lock);
        sched_enqueue_locked(sh, thread);

        remote = sh != sched_current_hart();
        if (!remote) sched_poke_locked(sh);
    }

    if (remote) arch_sched_kick(sh->mp);
    return NGS_OK;
}

[[noreturn]] void thread_exit() {
    auto sh = sched_current_hart();
    if (!sh || !sh->ready) kabort("thread_exit() called outside of a thread");

    trap_disable();
    spinlock_acquire(&sh->lock);
    if (sh->current == sh->idle) kabort("The idle thread tried to exit");

    sh->current->state = THREAD_DEAD;
    sh->dead = sh->current;
    sched_switch_locked(sh);

    kabort("A dead thread was scheduled again");
}

thread_t *thread_current() {
    auto sh = sched_current_hart();
    return sh && sh->ready ? sh->current : nullptr;
}

ngstatus_t thread_sleep(uint64_t ns) {
    auto sh = sched_current_hart();
    if (!sh || !sh->ready) return NGS_NOT_READY;

    auto thread = sh->current;
    if (thread == sh->idle) return NGS_INVALID_PARAMETER;

    irq_state_t state;
    spinlock_acquire_irqsave(&sh->lock, &state);

    // The event fires on this HART, which can't take interrupts until the switch below is done.
    thread->sleep_event = (time_event_t) { .callback = sched_sleep_expired, .ctx = thread };
    auto status = time_event_schedule(&thread->sleep_event, time_since_boot() + ns);
    if (status == NGS_OK) {
        thread->state = THREAD_BLOCKED;
        sched_switch_locked(sh);
    }

    spinlock_release_irqrestore(&sh->lock, state);
    return status;
}

void sched_yield() {
    auto sh = sched_current_hart();
    if (!sh || !sh->ready) return;

    irq_state_t state;
    spinlock_acquire_irqsave(&sh->lock, &state);
    sched_switch_locked(sh);
    spinlock_release_irqrestore(&sh->lock, state);
}

// Called with lock held and interrupts disabled; returns with lock released and interrupts still disabled.
// Taking the HART's lock before releasing lock means a waker can't see the thread until it is switched out.
void sched_block(spinlock_t *lock) {
    auto sh = sched_current_hart();

    spinlock_acquire(&sh->lock);
    sh->current->state = THREAD_BLOCKED;
    spinlock_release(lock);

    sched_switch_locked(sh);
    spinlock_release(&sh->lock);
}

void sched_wake(thread_t *thread) {
    auto sh = thread->hart;
    bool kick = false;

    {
        scoped_spinlock_irqsr(&sh->lock);
        if (thread->state != THREAD_BLOCKED) return;

        thread->state = THREAD_READY;
        sched_enqueue_locked(sh, thread);

        if (sh == sched_current_hart()) sched_poke_locked(sh);
        else kick = true;
    }

    if (kick) arch_sched_kick(sh->mp);
}

void sched_kicked() {
    auto sh = sched_current_hart();
    if (!sh || !sh->ready) return;

    scoped_spinlock_irqsr(&sh->lock);
    sched_poke_locked(sh);
}

// Interrupts don't nest, so this runs at the end of the outermost one, with no lock held.
void sched_trap_exit() {
    auto sh = sched_current_hart();
    if (!sh || !sh->ready || !sh->need_resched) return;

    sh->need_resched = false;
    sched_yield();
}
