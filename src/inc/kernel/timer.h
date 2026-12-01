#ifndef HARNESS_TIMER_H
#define HARNESS_TIMER_H

#include <stdint.h>

extern volatile uint64_t jiffies;

void timer_set_hz(uint32_t hz);
uint32_t timer_hz(void);
uint64_t jiffies_to_ms(uint64_t jf);

/* Milliseconds since the timer started ticking. */
uint64_t uptime_ms(void);

/* Per-CPU tick counter (all CPUs, including APs). */
uint64_t cpu_ticks(uint8_t apic_id);

/* IRQ0 handler: bumps jiffies, heartbeats, sends EOI. */
void handler_timer(void);

#endif /* HARNESS_TIMER_H */
