#pragma once

#include <ng/sched.h>
#include <ng/status.h>
#include <ng/time.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct mp_hart {
    // These three must stay first, in this order: the architecture's entry code reaches them at fixed offsets.
    struct mp_hart *self;
    uintptr_t       kernel_stack;
    uintptr_t       user_stack;

    uint32_t id;
    uint32_t hwid;

    void *prv_data;
    time_hart_t time;
    sched_hart_t sched;

    struct mp_hart *next;
} mp_hart_t;

ngstatus_t mp_init();
size_t     mp_hart_count();

mp_hart_t *mp_register_current();
mp_hart_t *mp_current();
mp_hart_t *mp_first_hart();
uint32_t   mp_current_hwid();

ngstatus_t mp_bringup_harts();
ngstatus_t mp_arch_finish_register(mp_hart_t *hart);
void       mp_arch_set_current(mp_hart_t *hart);
mp_hart_t *mp_arch_current();
