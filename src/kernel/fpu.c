#include <kernel/cpu.h>
#include <kernel/fpu.h>
#include <kernel/memory/heap.h>
#include <kernel/sched.h>
#include <kernel/serial.h>

/* Control-register bits we care about (SDM Vol.3 2.5). */
#define CR0_MP (1ULL << 1)
#define CR0_EM (1ULL << 2)
#define CR0_TS (1ULL << 3)
#define CR0_NE (1ULL << 5)
#define CR4_OSFXSR (1ULL << 9)
#define CR4_OSXMMEXCPT (1ULL << 10)

/* Initialise to the architectural reset value: all exceptions masked. */
#define MXCSR_DEFAULT 0x1F80u

/* CPUID.01H:EDX[25] SSE, EDX[24] FXSR. Both are needed for fxsave64. */
#define CPUID_EDX_FXSR (1u << 24)
#define CPUID_EDX_SSE (1u << 25)

static uint8_t g_template[FPU_AREA_BYTES] __attribute__((aligned(16)));
static int g_ready;
static volatile int g_test_failed;

int fpu_ready(void) {
    return g_ready;
}

static int cpu_has_sse(void) {
    uint32_t eax = 0;
    uint32_t ebx = 0;
    uint32_t ecx = 0;
    uint32_t edx = 0;

    cpuid(1, &eax, &ebx, &ecx, &edx);
    (void)eax;
    (void)ebx;
    (void)ecx;
    return (edx & (CPUID_EDX_FXSR | CPUID_EDX_SSE)) ==
           (CPUID_EDX_FXSR | CPUID_EDX_SSE);
}

/* Turn SSE on for the current CPU. TS stays clear: state is saved eagerly
   at every switch instead of being trapped lazily, which keeps the
   scheduler simple and the driver code free of #NM handling. */
static void fpu_cpu_enable(void) {
    uint64_t cr0;
    uint64_t cr4;

    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~(CR0_EM | CR0_TS);
    cr0 |= CR0_MP | CR0_NE;
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= CR4_OSFXSR | CR4_OSXMMEXCPT;
    __asm__ volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
}

void fpu_init_cpu(void) {
    if (!g_ready) {
        return;
    }
    fpu_cpu_enable();
}

void fpu_init(void) {
    uint32_t mxcsr = MXCSR_DEFAULT;

    if (!cpu_has_sse()) {
        g_ready = 0;
        kfailure("fpu: CPUID reports no SSE/FXSR, tasks stay integer-only\n");
        return;
    }

    fpu_cpu_enable();
    __asm__ volatile("fninit");
    __asm__ volatile("ldmxcsr %0" : : "m"(mxcsr));
    __asm__ volatile("fxsave64 (%0)" : : "r"(g_template) : "memory");
    g_ready = 1;

    ksuccess("fpu: SSE on, %u-byte FXSAVE area per task, MXCSR=0x%x\n",
             (unsigned)FPU_AREA_BYTES, (unsigned)mxcsr);
}

void *fpu_area_create(void) {
    void *area;

    if (!g_ready) {
        return 0;
    }
    area = kmalloc(FPU_AREA_BYTES);
    if (area == 0) {
        return 0;
    }
    fpu_area_init(area);
    return area;
}

void fpu_area_init(void *area) {
    uint8_t *dst = (uint8_t *)area;
    uint32_t i;

    if (area == 0 || !g_ready) {
        return;
    }
    for (i = 0; i < FPU_AREA_BYTES; i++) {
        dst[i] = g_template[i];
    }
}

void fpu_area_free(void *area) {
    if (area != 0) {
        kfree(area);
    }
}

void fpu_save(void *area) {
    __asm__ volatile("fxsave64 (%0)" : : "r"(area) : "memory");
}

void fpu_restore(const void *area) {
    __asm__ volatile("fxrstor64 (%0)" : : "r"(area) : "memory");
}

/* --- context-switch self-test ------------------------------------- */

#define XMM_WRITE(n) __asm__ volatile("movd %0, %%xmm" #n : : "r"(tag) : "xmm" #n)
#define XMM_READ(n, out) __asm__ volatile("movd %%xmm" #n ", %0" : "=r"(out))

static void xmm_fill(uint32_t tag) {
    XMM_WRITE(0);
    XMM_WRITE(1);
    XMM_WRITE(2);
    XMM_WRITE(3);
    XMM_WRITE(4);
    XMM_WRITE(5);
    XMM_WRITE(6);
    XMM_WRITE(7);
}

/* Returns the index of the first register that no longer holds tag, or -1.
   *got receives the value that was found there. */
static int xmm_check(uint32_t tag, uint32_t *got) {
    uint32_t v = 0;
    int bad = -1;

    XMM_READ(0, v);
    if (v != tag) {
        bad = 0;
        *got = v;
    }
    XMM_READ(1, v);
    if (v != tag && bad < 0) {
        bad = 1;
        *got = v;
    }
    XMM_READ(2, v);
    if (v != tag && bad < 0) {
        bad = 2;
        *got = v;
    }
    XMM_READ(3, v);
    if (v != tag && bad < 0) {
        bad = 3;
        *got = v;
    }
    XMM_READ(4, v);
    if (v != tag && bad < 0) {
        bad = 4;
        *got = v;
    }
    XMM_READ(5, v);
    if (v != tag && bad < 0) {
        bad = 5;
        *got = v;
    }
    XMM_READ(6, v);
    if (v != tag && bad < 0) {
        bad = 6;
        *got = v;
    }
    XMM_READ(7, v);
    if (v != tag && bad < 0) {
        bad = 7;
        *got = v;
    }
    return bad;
}

#define FPU_TEST_ROUNDS 8

/* Both test threads are pinned to the same CPU, so every yield forces a
   real switch through another task's save area. A missing fxsave/fxrstor
   leaves the other thread's tag in the registers and fails the check. */
static void fpu_test_thread(void) {
    task_t *self = sched_current();
    uint32_t tag;
    uint64_t switches;
    int round;

    if (self == 0) {
        return;
    }
    tag = 0x5A5A0000u | ((uint32_t)self->pid & 0xFFu);
    switches = sched_switches(sched_cpu_index());

    for (round = 0; round < FPU_TEST_ROUNDS; round++) {
        uint32_t got = 0;
        int bad;

        xmm_fill(tag);
        sched_yield();
        bad = xmm_check(tag, &got);
        if (bad >= 0) {
            g_test_failed = 1;
            kfailure("fpu: selftest FAILED pid=%d round=%d xmm%d=0x%x want 0x%x\n",
                     self->pid, round, bad, (unsigned)got, (unsigned)tag);
            return;
        }
    }

    switches = sched_switches(sched_cpu_index()) - switches;
    if (switches == 0) {
        kfailure("fpu: selftest saw no context switch, result inconclusive\n");
        return;
    }
    if (!g_test_failed) {
        ksuccess("fpu: selftest ok pid=%d tag=0x%x rounds=%d switches=%lu\n",
                 self->pid, (unsigned)tag, FPU_TEST_ROUNDS, (unsigned long)switches);
    }
}

void fpu_selftest_start(void) {
    uint32_t cpu;
    task_t *t;

    if (!g_ready) {
        return;
    }
    cpu = sched_cpu_index();

    /* Two threads only: one would exercise the timer path, two prove the
       areas are per-task rather than per-CPU. */
    t = task_create_on(fpu_test_thread, "fpu-test-a", cpu);
    if (t == 0) {
        kfailure("fpu: selftest thread creation failed\n");
        return;
    }
    t = task_create_on(fpu_test_thread, "fpu-test-b", cpu);
    if (t == 0) {
        kfailure("fpu: selftest second thread creation failed\n");
    }
}
