#pragma once

#include <ng/arch.h>
#include <ng/status.h>
#include <stdbool.h>
#include <stdint.h>

#define TRAP_VECTOR_SPURIOUS 0xFF

ngstatus_t trap_init(void);
void trap_load_current_cpu();
void trap_disable(void);
void trap_enable(void);
bool trap_is_enabled(void);
ngstatus_t trap_register(uint8_t vector, void (*handler)(arch_context_t *));
bool trap_is_registered(uint8_t vector);
