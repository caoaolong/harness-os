#ifndef HARNESS_SMP_H
#define HARNESS_SMP_H

#include <stdint.h>

/* AP trampoline lives here: SIPI vector page, identity-mapped, reserved
   from the PMM so nothing else claims it. */
#define SMP_TRAMPOLINE_PHYS 0x8000ULL

/* BSP: bring up the remaining MADT CPUs via INIT-SIPI. */
void init_smp(void);

/* AP entry point (jumped to from the trampoline, 64-bit, own stack). */
void ap_main(void);

/* CPUs seen at boot, BSP first (index 0). Valid after init_smp. */
uint32_t smp_cpu_count(void);
uint8_t smp_cpu_apic_id(uint32_t index);

#endif /* HARNESS_SMP_H */
