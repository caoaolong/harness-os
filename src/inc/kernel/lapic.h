#ifndef HARNESS_LAPIC_H
#define HARNESS_LAPIC_H

#include <stdint.h>

#define LAPIC_SPURIOUS_VECTOR 0xFF
#define APIC_TIMER_VECTOR 32
#define APIC_TIMER_DEFAULT_HZ 100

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

/* APIC timer, divide by 16. init_apic_timer calibrates against PIT ch2. */
void lapic_timer_start(uint32_t init_count, uint8_t vector);
void lapic_timer_stop(void);
void lapic_timer_calib_start(void);
uint32_t lapic_timer_current(void);
int init_apic_timer(uint32_t freq_hz);

/* Start the calibrated periodic timer (BSP calibrates, APs reuse later). */
void apic_timer_start_calibrated(void);

/* Nonzero once init_apic_timer has calibrated. */
int apic_timer_ready(void);

#endif /* HARNESS_LAPIC_H */
