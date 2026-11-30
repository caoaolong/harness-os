#ifndef HARNESS_CONFIG_H
#define HARNESS_CONFIG_H

#include <stdint.h>

#include <kernel/bootinfo.h>

typedef struct boot_config {
    int present;                /* harness.cfg valid (else builtin defaults) */
    char pmm[16];               /* default "bitmap" */
    uint64_t inference_reserve_size; /* bytes, 0 = auto */
    char debug[16];             /* default "serial" */
    int timeout;                /* default 3 (seconds, reserved) */
} boot_config_t;

extern boot_config_t g_boot_config;

/* Parse the raw harness.cfg text from BootInfo. Must run before init_pmm:
   the text lives in reclaimed EfiLoaderData pages. Missing or invalid
   config leaves builtin defaults in place. */
void parse_boot_config(const harness_boot_info_t *boot);

/* Print the effective config (call after serial + fb are up). */
void boot_config_summary(void);

#endif /* HARNESS_CONFIG_H */
