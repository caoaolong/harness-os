#ifndef HARNESS_SCHED_H
#define HARNESS_SCHED_H

#include <stdint.h>

#include <kernel/idt.h>

/* Cooperative yield: a software interrupt routed through the same trap
   path as the timer, so a context switch always lands in a fully saved
   exception frame. */
#define SCHED_YIELD_VECTOR 34

#define SCHED_MAX_CPUS 256

typedef enum task_state {
    TASK_READY = 0,
    TASK_SLEEPING,
    TASK_DONE,
} task_state_t;

typedef struct task {
    uint64_t rsp;            /* saved stack pointer -> exception_frame_t */
    struct task *next;       /* per-CPU ready queue link */
    struct task *sleep_next; /* sleep list link */
    void (*entry)(void);
    const char *name;
    void *stack_page;
    void *fpu_area; /* 512-byte FXSAVE area, NULL when SSE is unavailable */
    int pid;
    task_state_t state;
    uint64_t wake_jiffies;
    uint64_t *pml4;      /* user address space, NULL for kernel threads */
    uint64_t kstack_top; /* ring-3 -> ring-0 stack top (TSS.rsp0) */
    uint8_t on_ready;
    uint8_t on_cpu;
    uint8_t is_idle;
    uint8_t is_user;
    uint8_t cpu; /* apic id of the runqueue / last CPU it ran on */
} task_t;

/* BSP: install this CPU's idle task and turn the scheduler on. */
void init_sched(void);

/* AP: adopt the shared tables and install this CPU's idle task. */
void sched_cpu_init(void);

/* Spawn a kernel thread; it is placed on a runqueue and preempted by the
   timer. Returns NULL on allocation failure. */
task_t *task_create(void (*entry)(void), const char *name);

/* Same, but pinned to one APIC id: used by the FPU self-test and, later,
   by inference workers that must own a core. */
task_t *task_create_on(void (*entry)(void), const char *name, uint32_t cpu);

/* Spawn a ring-3 task. pml4 owns the user mappings; the kernel stack is
   allocated here and becomes TSS.rsp0 while the task runs. */
task_t *task_create_user(uint64_t rip, uint64_t rsp, uint64_t *pml4,
                         const char *name);

/* This CPU's APIC id and the task currently running on it. */
uint32_t sched_cpu_index(void);
task_t *sched_current(void);

/* Task currently running on a given APIC id (NULL if that CPU is not up). */
task_t *sched_task_on_cpu(uint32_t cpu);

/* Give up the CPU now (int SCHED_YIELD_VECTOR). */
void sched_yield(void);

/* Sleep for jf jiffies (0 = plain yield). */
void sched_sleep_jiffies(uint64_t jf);

/* Timer hook: move expired sleepers back onto their runqueue. */
void sched_wake_sleepers(void);

/* Timer hook: pick the next task and return the stack pointer to resume. */
uint64_t schedule_from_irq(exception_frame_t *frame);

/* Free the address space, kernel stack, FPU area and task struct of every
   finished task. Idle loops call this: it must run with the kernel (master)
   address space active, never on the dying task's stack. */
void sched_reap_zombies(void);

/* Context switches performed on a CPU (diagnostics). */
uint64_t sched_switches(uint32_t cpu);

#endif /* HARNESS_SCHED_H */
