#include <kernel/acpi.h>
#include <kernel/cpu.h>
#include <kernel/fpu.h>
#include <kernel/gdt.h>
#include <kernel/idt.h>
#include <kernel/lapic.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/smp.h>

#define SMP_TRAMPOLINE_PHYS 0x8000ULL
#define SMP_TRAMPOLINE_PAGE (SMP_TRAMPOLINE_PHYS >> 12)
#define SMP_MAX_CPUS 16

static uint8_t g_cpu_ids[SMP_MAX_CPUS];
static uint32_t g_cpu_count;

uint32_t smp_cpu_count(void) {
    return g_cpu_count;
}

uint8_t smp_cpu_apic_id(uint32_t index) {
    if (index >= g_cpu_count) {
        return 0xFF;
    }
    return g_cpu_ids[index];
}

extern char smp_trampoline_start[];
extern char smp_trampoline_end[];
extern char tramp_bootinfo[];

/* Must match tramp_bootinfo in smp_trampoline.S. */
typedef struct smp_bootinfo {
    volatile uint32_t started;
    uint32_t pad;
    uint64_t cr3;
    uint64_t stack;
    uint64_t entry;
} smp_bootinfo_t;

static smp_bootinfo_t *bootinfo_at_trampoline(void) {
    uintptr_t off = (uintptr_t)(tramp_bootinfo - smp_trampoline_start);

    return (smp_bootinfo_t *)(uintptr_t)(SMP_TRAMPOLINE_PHYS + off);
}

static void mem_copy(void *dst, const void *src, uint64_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    uint64_t i;

    for (i = 0; i < n; i++) {
        d[i] = s[i];
    }
}

static int start_one_ap(uint32_t apic_id) {
    void *stack_page;
    uint8_t *stack_top;
    smp_bootinfo_t *bi;
    size_t tramp_size;
    uint64_t cr3;
    uint32_t spins;

    tramp_size = (size_t)(smp_trampoline_end - smp_trampoline_start);
    if (tramp_size > PAGE_SIZE) {
        kfailure("SMP AP %u: trampoline too big\n", apic_id);
        return -1;
    }

    stack_page = (void *)(uintptr_t)alloc_page();
    if (stack_page == 0) {
        kfailure("SMP AP %u: no stack page\n", apic_id);
        return -1;
    }
    {
        uint8_t *p = (uint8_t *)stack_page;
        uint64_t i;

        for (i = 0; i < PAGE_SIZE; i++) {
            p[i] = 0;
        }
    }
    stack_top = (uint8_t *)stack_page + PAGE_SIZE;

    mem_copy((void *)(uintptr_t)SMP_TRAMPOLINE_PHYS, smp_trampoline_start,
             (uint64_t)tramp_size);

    cr3 = read_cr3();
    if (cr3 > 0xFFFFFFFFull) {
        kfailure("SMP AP %u: CR3 above 4GiB\n", apic_id);
        return -1;
    }

    bi = bootinfo_at_trampoline();
    bi->started = 0;
    bi->pad = 0;
    bi->cr3 = cr3;
    bi->stack = (uint64_t)(uintptr_t)stack_top;
    bi->entry = (uint64_t)(uintptr_t)ap_main;

    lapic_start_ap(apic_id, (uint8_t)SMP_TRAMPOLINE_PAGE);

    for (spins = 0; spins < 10000000u; spins++) {
        if (bi->started) {
            ksuccess("SMP AP apic_id=%u acknowledged\n", apic_id);
            return 0;
        }
        cpu_pause();
    }

    kfailure("SMP AP apic_id=%u start timeout\n", apic_id);
    return -1;
}

void init_smp(void) {
    const madt_info_t *madt;
    uint32_t bsp_id;
    uint32_t i;
    uint32_t started = 0;
    uint32_t present = 0;

    madt = acpi_madt();
    if (madt == 0) {
        ksuccess("SMP: no MADT, uniprocessor boot\n");
        return;
    }
    if (!lapic_ready()) {
        ksuccess("SMP: LAPIC unavailable, uniprocessor boot\n");
        return;
    }

    bsp_id = lapic_id();
    g_cpu_ids[0] = (uint8_t)bsp_id;
    g_cpu_count = 1;
    for (i = 0; i < madt->cpu_count; i++) {
        if ((madt->cpus[i].flags & 1u) != 0) {
            present++;
        }
    }
    ksuccess("SMP: BSP apic_id=%u, %u enabled CPU(s)\n", bsp_id, present);

    for (i = 0; i < madt->cpu_count; i++) {
        const acpi_cpu_t *cpu = &madt->cpus[i];

        if ((cpu->flags & 1u) == 0) {
            continue;
        }
        if (cpu->apic_id == (uint8_t)bsp_id) {
            continue;
        }
        if (g_cpu_count < SMP_MAX_CPUS && start_one_ap(cpu->apic_id) == 0) {
            g_cpu_ids[g_cpu_count++] = cpu->apic_id;
            started++;
        }
    }

    ksuccess("SMP: brought up %u AP(s)\n", started);
}

void ap_main(void) {
    gdt_reload_ap();
    idt_reload();
    fpu_init_cpu();
    lapic_ap_init();
    apic_timer_start_calibrated();
    sched_cpu_init();

    ksuccess("SMP AP apic_id=%u online\n", lapic_id());
    bootinfo_at_trampoline()->started = 1;

    __asm__ volatile("sti");
    for (;;) {
        __asm__ volatile("hlt");
        sched_reap_zombies();
    }
}
