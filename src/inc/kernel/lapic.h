#ifndef HARNESS_LAPIC_H
#define HARNESS_LAPIC_H

#include <stdint.h>

#define LAPIC_SPURIOUS_VECTOR 0xFF

void init_lapic(void);

/* No-op when LAPIC is unavailable (UP fallback path). */
void lapic_eoi(void);

/* Local APIC ID of this CPU; invalid without init_lapic. */
uint32_t lapic_id(void);

/* INIT assert/deassert + two SIPIs at the given 4K vector page. */
void lapic_start_ap(uint32_t apic_id, uint8_t vector_page);

/* AP entry: enable SVR only (MMIO already mapped by the BSP). */
void lapic_ap_init(void);

/* 0 until init_lapic succeeds; smp uses it to fall back to UP. */
int lapic_ready(void);
uint32_t lapic_bsp_id(void);

#endif /* HARNESS_LAPIC_H */
