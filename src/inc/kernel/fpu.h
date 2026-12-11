#ifndef HARNESS_FPU_H
#define HARNESS_FPU_H

#include <stddef.h>
#include <stdint.h>

/* x86-64 FXSAVE area: x87, MXCSR and XMM0-15 in 512 bytes (SDM Vol.1
   10.5.1). Must be 16-byte aligned; kmalloc payloads are. */
#define FPU_AREA_BYTES 512u

/* Enable SSE on this CPU (clear CR0.EM/TS, set CR0.MP/NE and
   CR4.OSFXSR|OSXMMEXCPT) and capture the reset state every new task starts
   from. Called once on the BSP before the scheduler exists. */
void fpu_init(void);

/* Per-CPU half of fpu_init: APs call this before their first task runs.
   Same MSRs/CRs, no template work. */
void fpu_init_cpu(void);

/* Non-zero when SSE is usable and per-task areas may be saved/restored. */
int fpu_ready(void);

/* Allocate a task's 512-byte save area from the heap and fill it with the
   reset state. Returns NULL when SSE is unavailable or memory is short. */
void *fpu_area_create(void);

/* Give a caller-owned area (idle tasks use a static one) its reset state. */
void fpu_area_init(void *area);

/* Heap-owned area release; NULL-safe. */
void fpu_area_free(void *area);

/* Raw state transfer used by the context switch. Callers must pass an
   aligned, non-NULL area. */
void fpu_save(void *area);
void fpu_restore(const void *area);

/* Boot-time proof that state survives a real switch: two kernel threads
   pinned to this CPU fill XMM0-7 with their own tag, yield, then verify. */
void fpu_selftest_start(void);

#endif /* HARNESS_FPU_H */
