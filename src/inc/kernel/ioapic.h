#ifndef HARNESS_IOAPIC_H
#define HARNESS_IOAPIC_H

#include <stdint.h>

/* ISA IRQ numbers land on these IDT vectors (same as the old PIC map). */
#define IOAPIC_IRQ_BASE 32

/* Map all MADT IOAPICs and mask every redirection entry. */
void init_ioapic(void);

/* Route one ISA IRQ to an IDT vector on the given local APIC. */
void ioapic_route_isa_irq(uint8_t isa_irq, uint8_t vector, uint32_t dest_lapic_id);

/* True once routing is up; IRQ delivery then bypasses the PIC. */
int ioapic_active(void);

/* EOI for an ISA IRQ, routed to whichever controller owns it. */
void irq_eoi(uint8_t isa_irq);

#endif /* HARNESS_IOAPIC_H */
