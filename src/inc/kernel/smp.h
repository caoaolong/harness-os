#ifndef HARNESS_SMP_H
#define HARNESS_SMP_H

/* AP trampoline lives here: SIPI vector page, identity-mapped, reserved
   from the PMM so nothing else claims it. */
#define SMP_TRAMPOLINE_PHYS 0x8000ULL

/* BSP: bring up the remaining MADT CPUs via INIT-SIPI. */
void init_smp(void);

/* AP entry point (jumped to from the trampoline, 64-bit, own stack). */
void ap_main(void);

#endif /* HARNESS_SMP_H */
