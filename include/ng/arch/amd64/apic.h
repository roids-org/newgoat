#pragma once

#include <ng/status.h>
#include <stdbool.h>
#include <stdint.h>

void pic_disable();

ngstatus_t lapic_init_current_cpu();
uint32_t   lapic_id();
void       lapic_eoi();
ngstatus_t lapic_ipi(uint32_t dest_apic_id, uint8_t vector);
ngstatus_t lapic_tmr_init();

ngstatus_t ioapic_init();
ngstatus_t ioapic_irq_to_gsi(uint8_t irq, uint32_t *out_gsi,
                             uint16_t *out_flags);
ngstatus_t ioapic_route_gsi(uint32_t gsi, uint8_t vector, uint32_t dest_apic_id,
                            uint16_t flags, bool masked);
ngstatus_t ioapic_route_irq(uint8_t irq, uint8_t vector, uint32_t dest_apic_id,
                            bool masked);
ngstatus_t ioapic_mask_gsi(uint32_t gsi);
ngstatus_t ioapic_unmask_gsi(uint32_t gsi);
ngstatus_t ioapic_mask_irq(uint8_t irq);
ngstatus_t ioapic_unmask_irq(uint8_t irq);
