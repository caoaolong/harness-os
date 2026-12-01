#include <kernel/cpu.h>
#include <kernel/gdt.h>
#include <kernel/lapic.h>
#include <kernel/memory/heap.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/smp.h>
#include <kernel/spinlock.h>
#include <kernel/timer.h>
#include <kernel/tss.h>

typedef struct cpu_runqueue {
    task_t *head;
    task_t *tail;
    spinlock_t lock;
} cpu_runqueue_t;

/* Two contiguous pages: room for a trap frame plus a deep kprintf. */
#define TASK_STACK_PAGES 2ULL

static task_t g_idle[SCHED_MAX_CPUS];
static task_t *g_current[SCHED_MAX_CPUS];
static cpu_runqueue_t g_rq[SCHED_MAX_CPUS];
static uint64_t g_switches[SCHED_MAX_CPUS];

static task_t *g_sleep_head;
static spinlock_t g_sleep_lock = SPINLOCK_INIT;
static uint32_t g_rr_create;
static int g_next_pid = 1;
static int g_sched_on;

uint32_t sched_cpu_index(void) {
    if (!lapic_ready()) {
        return 0;
    }
    return lapic_id() & 0xFFu;
}

task_t *sched_current(void) {
    return g_current[sched_cpu_index()];
}

task_t *sched_task_on_cpu(uint32_t cpu) {
    if (cpu >= SCHED_MAX_CPUS) {
        return 0;
    }
    return g_current[cpu];
}

uint64_t sched_switches(uint32_t cpu) {
    if (cpu >= SCHED_MAX_CPUS) {
        return 0;
    }
    return g_switches[cpu];
}

static void idle_init(task_t *idle, uint32_t cpu) {
    idle->rsp = 0;
    idle->next = 0;
    idle->sleep_next = 0;
    idle->entry = 0;
    idle->name = "idle";
    idle->stack_page = 0;
    idle->pid = 0;
    idle->state = TASK_READY;
    idle->wake_jiffies = 0;
    idle->pml4 = 0;
    idle->kstack_top = 0;
    idle->on_ready = 0;
    idle->on_cpu = 1;
    idle->is_idle = 1;
    idle->is_user = 0;
    idle->cpu = (uint8_t)cpu;
}

/* Ready-queue helpers assume the runqueue lock is held. */
static void ready_enqueue_locked(uint32_t cpu, task_t *t) {
    if (t == 0 || t->is_idle || t->on_ready) {
        return;
    }
    t->cpu = (uint8_t)cpu;
    t->next = 0;
    if (g_rq[cpu].tail != 0) {
        g_rq[cpu].tail->next = t;
    } else {
        g_rq[cpu].head = t;
    }
    g_rq[cpu].tail = t;
    t->on_ready = 1;
}

static void ready_enqueue(uint32_t cpu, task_t *t) {
    uint64_t flags = spin_lock_irqsave(&g_rq[cpu].lock);

    ready_enqueue_locked(cpu, t);
    spin_unlock_irqrestore(&g_rq[cpu].lock, flags);
}

static task_t *ready_dequeue_locked(uint32_t cpu) {
    task_t *t = g_rq[cpu].head;

    if (t == 0) {
        return 0;
    }
    g_rq[cpu].head = t->next;
    if (g_rq[cpu].head == 0) {
        g_rq[cpu].tail = 0;
    }
    t->next = 0;
    t->on_ready = 0;
    return t;
}

static task_t *ready_dequeue(uint32_t cpu) {
    uint64_t flags = spin_lock_irqsave(&g_rq[cpu].lock);
    task_t *t = ready_dequeue_locked(cpu);

    spin_unlock_irqrestore(&g_rq[cpu].lock, flags);
    return t;
}

/* Round-robin placement across the CPUs that actually came online. */
static uint32_t pick_cpu(void) {
    uint32_t n = smp_cpu_count();
    uint32_t start;
    uint32_t i;

    if (n == 0) {
        return sched_cpu_index();
    }
    start = __sync_fetch_and_add(&g_rr_create, 1) % n;
    for (i = 0; i < n; i++) {
        uint8_t ap = smp_cpu_apic_id((start + i) % n);

        if (g_current[ap] != 0) {
            return ap;
        }
    }
    return sched_cpu_index();
}

static void task_bootstrap(void) {
    task_t *t = sched_current();

    if (t != 0 && t->entry != 0) {
        t->entry();
    }
    /* Entry returned: mark done and never run again. */
    t->state = TASK_DONE;
    for (;;) {
        sched_yield();
    }
}

void init_sched(void) {
    uint32_t cpu = sched_cpu_index();

    g_next_pid = 1;
    g_rr_create = 0;
    g_sleep_head = 0;
    idle_init(&g_idle[cpu], cpu);
    g_current[cpu] = &g_idle[cpu];
    g_sched_on = 1;

    ksuccess("sched: per-CPU runqueues ready (BSP cpu=%u)\n", cpu);
}

void sched_cpu_init(void) {
    uint32_t cpu = sched_cpu_index();

    idle_init(&g_idle[cpu], cpu);
    g_current[cpu] = &g_idle[cpu];
}

task_t *task_create(void (*entry)(void), const char *name) {
    task_t *t;
    uint8_t *stack;
    uintptr_t top;
    exception_frame_t *frame;
    uint32_t target;
    uint64_t i;

    if (!g_sched_on || entry == 0) {
        return 0;
    }

    t = (task_t *)kmalloc(sizeof(*t));
    if (t == 0) {
        return 0;
    }
    stack = (uint8_t *)(uintptr_t)alloc_pages(TASK_STACK_PAGES);
    if (stack == 0) {
        kfree(t);
        return 0;
    }
    for (i = 0; i < PAGE_SIZE * TASK_STACK_PAGES; i++) {
        stack[i] = 0;
    }

    t->entry = entry;
    t->name = name != 0 ? name : "task";
    t->stack_page = stack;
    t->pid = __sync_fetch_and_add(&g_next_pid, 1);
    t->state = TASK_READY;
    t->sleep_next = 0;
    t->next = 0;
    t->wake_jiffies = 0;
    t->pml4 = 0;
    t->kstack_top = 0;
    t->on_ready = 0;
    t->on_cpu = 0;
    t->is_idle = 0;
    t->is_user = 0;
    t->cpu = 0;

    /* Craft the trap frame the first iretq will consume, so a new task
       enters task_bootstrap at ring 0 with interrupts enabled. */
    top = (uintptr_t)stack + PAGE_SIZE * TASK_STACK_PAGES;
    frame = (exception_frame_t *)(top - sizeof(*frame));
    for (i = 0; i < sizeof(*frame); i++) {
        ((uint8_t *)frame)[i] = 0;
    }
    frame->rip = (uint64_t)(uintptr_t)task_bootstrap;
    frame->cs = KERNEL_CODE_SEG;
    frame->rflags = 0x202; /* IF=1, reserved bit 1 */
    frame->rsp = top - 8;  /* ABI: 8 mod 16 at function entry */
    frame->ss = KERNEL_DATA_SEG;
    t->rsp = (uint64_t)(uintptr_t)frame;
    t->kstack_top = top;

    target = pick_cpu();
    t->cpu = (uint8_t)target;
    ready_enqueue(target, t);

    return t;
}

task_t *task_create_user(uint64_t rip, uint64_t rsp, uint64_t *pml4,
                         const char *name) {
    task_t *t;
    uint8_t *stack;
    uintptr_t top;
    exception_frame_t *frame;
    uint32_t target;
    uint64_t i;

    if (!g_sched_on || pml4 == 0) {
        return 0;
    }

    t = (task_t *)kmalloc(sizeof(*t));
    if (t == 0) {
        return 0;
    }
    stack = (uint8_t *)(uintptr_t)alloc_pages(TASK_STACK_PAGES);
    if (stack == 0) {
        kfree(t);
        return 0;
    }
    for (i = 0; i < PAGE_SIZE * TASK_STACK_PAGES; i++) {
        stack[i] = 0;
    }

    t->entry = 0;
    t->name = name != 0 ? name : "user";
    t->stack_page = stack;
    t->pid = __sync_fetch_and_add(&g_next_pid, 1);
    t->state = TASK_READY;
    t->sleep_next = 0;
    t->next = 0;
    t->wake_jiffies = 0;
    t->pml4 = pml4;
    t->on_ready = 0;
    t->on_cpu = 0;
    t->is_idle = 0;
    t->is_user = 1;
    t->cpu = 0;

    /* First iretq drops to ring 3: CS/SS carry RPL=3, so the CPU pops
       SS:RSP too and loads them into the user context. */
    top = (uintptr_t)stack + PAGE_SIZE * TASK_STACK_PAGES;
    frame = (exception_frame_t *)(top - sizeof(*frame));
    for (i = 0; i < sizeof(*frame); i++) {
        ((uint8_t *)frame)[i] = 0;
    }
    frame->rip = rip;
    frame->cs = USER_CODE_SEG;
    frame->rflags = 0x202; /* IF=1, reserved bit 1 */
    frame->rsp = rsp;
    frame->ss = USER_DATA_SEG;
    t->rsp = (uint64_t)(uintptr_t)frame;
    t->kstack_top = top;

    target = pick_cpu();
    t->cpu = (uint8_t)target;
    ready_enqueue(target, t);

    return t;
}

void sched_yield(void) {
    __asm__ volatile("int %0" : : "i"(SCHED_YIELD_VECTOR) : "memory");
}

void sched_sleep_jiffies(uint64_t jf) {
    task_t *cur = sched_current();
    uint64_t flags;

    if (!g_sched_on || cur == 0 || cur->is_idle) {
        return;
    }
    if (jf == 0) {
        sched_yield();
        return;
    }

    flags = spin_lock_irqsave(&g_sleep_lock);
    cur->state = TASK_SLEEPING;
    cur->wake_jiffies = jiffies + jf;
    cur->sleep_next = g_sleep_head;
    g_sleep_head = cur;
    spin_unlock_irqrestore(&g_sleep_lock, flags);

    sched_yield();
}

void sched_wake_sleepers(void) {
    task_t **pp;
    task_t *t;
    uint64_t flags = spin_lock_irqsave(&g_sleep_lock);

    pp = &g_sleep_head;
    while (*pp != 0) {
        t = *pp;
        if (jiffies >= t->wake_jiffies) {
            *pp = t->sleep_next;
            t->sleep_next = 0;
            t->state = TASK_READY;
            if (!t->on_cpu) {
                ready_enqueue((uint32_t)t->cpu, t);
            }
        } else {
            pp = &t->sleep_next;
        }
    }
    spin_unlock_irqrestore(&g_sleep_lock, flags);
}

/* Move this CPU onto the task's address space and arm the TSS stack for
   the next ring-3 -> ring-0 transition. read_cr3() is per-CPU, so an SMP
   switch never trusts another CPU's cached root. */
static void activate_task(task_t *t) {
    uint64_t *root = t->pml4 != 0 ? t->pml4 : vmm_master_pml4();
    uint64_t want = (uint64_t)(uintptr_t)root;

    if (read_cr3() != want) {
        vmm_switch_active(root);
    }
    if (t->kstack_top != 0) {
        tss_set_rsp0(t->kstack_top);
    }
}

uint64_t schedule_from_irq(exception_frame_t *frame) {
    uint32_t cpu;
    task_t *cur;
    task_t *next;

    if (!g_sched_on || frame == 0) {
        return (uint64_t)(uintptr_t)frame;
    }

    cpu = sched_cpu_index();
    cur = g_current[cpu];
    if (cur == 0) {
        return (uint64_t)(uintptr_t)frame;
    }

    cur->rsp = (uint64_t)(uintptr_t)frame;

    if (!cur->is_idle) {
        cur->on_cpu = 0;
        if (cur->state == TASK_READY) {
            ready_enqueue(cpu, cur);
        }
    }

    next = ready_dequeue(cpu);
    if (next == 0) {
        next = &g_idle[cpu];
    } else {
        next->on_cpu = 1;
        next->cpu = (uint8_t)cpu;
    }

    if (next != cur) {
        g_switches[cpu]++;
    }
    g_current[cpu] = next;
    activate_task(next);
    return next->rsp;
}
