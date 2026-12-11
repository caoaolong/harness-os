#ifndef HARNESS_USER_H
#define HARNESS_USER_H

#include <stdint.h>

/* User window: 256 GiB, far above any identity-mapped RAM, and small
   enough to fit one 1 GiB PDPT slot (see vmm_new_user_pml4). */
#define USER_IMAGE_BASE 0x0000004000000000ULL
#define USER_REGION_SIZE 0x0000000000200000ULL /* 2 MiB */
#define USER_IMAGE_END (USER_IMAGE_BASE + USER_REGION_SIZE)

/* Stack sits inside the same window, above the tiny demo image. */
#define USER_STACK_VADDR (USER_IMAGE_BASE + 0x00100000ULL)
#define USER_STACK_SIZE 0x1000ULL
#define USER_STACK_TOP (USER_STACK_VADDR + USER_STACK_SIZE)

/* Fixed image window: the flat blob plus room for .data/.bss, mapped
   as zeroed pages so globals do not fault. */
#define USER_IMAGE_PAGES 16ULL
#define USER_IMAGE_SIZE (USER_IMAGE_PAGES * 0x1000ULL)

/* True when [va, va+len) stays inside the user window. */
int user_range_ok(uint64_t va, uint64_t len);

/* Map the embedded ring-3 shell image and start it on the scheduler. */
void user_spawn_shell(void);

/* Release a user address space created for the fixed window above. Called
   by the scheduler when the task that owned it is reaped. */
void user_free_address_space(uint64_t *pml4);

#endif /* HARNESS_USER_H */
