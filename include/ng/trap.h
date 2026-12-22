#pragma once

#include <ng/arch.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stdint.h>

#define TRAP_VECTOR_SPURIOUS 0xFF

typedef void (*trap_handler_t)(arch_context_t *context);

void trap_init();
void trap_load_current_cpu();

void trap_disable();
void trap_enable();
bool trap_is_enabled();

ngstatus_t trap_register(uint8_t vector, trap_handler_t handler);
bool       trap_is_registered(uint8_t vector);
