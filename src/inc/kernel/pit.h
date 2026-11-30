#ifndef HARNESS_PIT_H
#define HARNESS_PIT_H

#include <stdint.h>

#define PIT_DEFAULT_HZ 100
#define PIT_INPUT_HZ 1193182u

/* Channel 0, mode 3 (square wave). Returns 0 on success. */
int init_pit(uint32_t freq_hz);

#endif /* HARNESS_PIT_H */
