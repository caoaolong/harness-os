#ifndef HARNESS_PIT_H
#define HARNESS_PIT_H

#include <stdint.h>

#define PIT_DEFAULT_HZ 100
#define PIT_INPUT_HZ 1193182u
#define PIT_CALIBRATE_MS 10u

/* Channel 0, mode 3 (square wave). Returns 0 on success. */
int init_pit(uint32_t freq_hz);

/* Channel 2, mode 0 one-shot, for APIC timer calibration. */
int pit_ch2_oneshot_start(uint32_t duration_ms);
int pit_ch2_expired(void);
void pit_ch2_stop(void);

#endif /* HARNESS_PIT_H */
