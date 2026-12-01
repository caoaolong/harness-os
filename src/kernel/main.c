#include <kernel/bootinfo.h>
#include <kernel/acpi.h>
#include <kernel/config.h>
#include <kernel/cpu.h>
#include <kernel/fb.h>
#include <kernel/gdt.h>
#include <kernel/idt.h>
#include <kernel/ioapic.h>
#include <kernel/kbd.h>
#include <kernel/lapic.h>
#include <kernel/memory/heap.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/paging.h>
#include <kernel/pic.h>
#include <kernel/pit.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/smp.h>
#include <kernel/syscall.h>
#include <kernel/timer.h>
#include <kernel/user.h>

#define HARNESS_KERNEL_STACK_BYTES (64U * 1024U)
#define SCHED_WORKERS_PER_CPU 2U

_Static_assert(sizeof(harness_boot_info_t) == 112, "BootInfo ABI must stay 112 bytes");

static void print_cpu_state(const char *stage)
{
    uint64_t cr0, cr4;
    uint32_t efer_low, efer_high;
    uint64_t efer;
    uint16_t cs;

    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    __asm__ volatile("mov $0xC0000080, %%ecx\n\trdmsr"
                     : "=a"(efer_low), "=d"(efer_high)
                     :
                     : "rcx", "memory");
    efer = ((uint64_t)efer_high << 32) | efer_low;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs));

    if (long_mode_active())
    {
        ksuccess("%s: long_mode=%u cs=0x%x cr0.pg=%u cr4.pae=%u efer.lma=%u\n",
                 stage, 1U, cs,
                 (unsigned int)((cr0 >> 31) & 1U),
                 (unsigned int)((cr4 >> 5) & 1U),
                 (unsigned int)((efer >> 10) & 1U));
    }
    else
    {
        kfailure("%s: long_mode=%u cs=0x%x cr0.pg=%u cr4.pae=%u efer.lma=%u\n",
                 stage, 0U, cs,
                 (unsigned int)((cr0 >> 31) & 1U),
                 (unsigned int)((cr4 >> 5) & 1U),
                 (unsigned int)((efer >> 10) & 1U));
    }
}

static volatile uint64_t g_worker_loops[256];

/* Kernel-thread demo: a burst of work, a short sleep, and a periodic
   line. Two threads per CPU let the timer demonstrate preemption, and
   the sleeps exercise the wake path. */
static void worker_thread(void)
{
    uint32_t cpu = sched_cpu_index();
    uint64_t next_report = (uint64_t)timer_hz() * 10u;

    for (;;)
    {
        uint64_t local = 0;
        uint32_t i;

        for (i = 0; i < 200000u; i++)
        {
            local++;
            cpu_pause();
        }
        __sync_fetch_and_add(&g_worker_loops[cpu], local);

        if (jiffies >= next_report)
        {
            next_report = jiffies + (uint64_t)timer_hz() * 10u;
            kprintf("[worker] pid=%u cpu=%u loops=%u\n",
                    (unsigned)sched_current()->pid, cpu,
                    (unsigned)g_worker_loops[cpu]);
        }
        sched_sleep_jiffies((uint64_t)timer_hz() / 10u);
    }
}

static void start_workers(void)
{
    uint32_t total = smp_cpu_count() * SCHED_WORKERS_PER_CPU;
    uint32_t i;

    for (i = 0; i < total; i++)
    {
        if (task_create(worker_thread, "worker") == 0)
        {
            kfailure("sched: worker %u create failed\n", i);
            break;
        }
    }
    ksuccess("sched: %u worker thread(s) across %u CPU(s)\n", total, smp_cpu_count());
}

void kernel_main(harness_boot_info_t *boot_info)
{
    serial_init();
    /* From here the kernel owns the display: the same unified log
       records go to COM1 serial and to the GOP framebuffer. */
    fb_init(boot_info);
    ksuccess("HarnessOS x86-64 kernel\n");

    if (boot_info == 0 || boot_info->magic != HARNESS_BOOT_INFO_MAGIC)
    {
        kfailure("invalid BootInfo at %p\n", (void *)boot_info);
        for (;;)
        {
            __asm__ volatile("cli\n\thlt");
        }
    }

    /* Parse harness.cfg now: the raw text lives in EfiLoaderData pages
       that PMM init will reclaim later. */
    parse_boot_config(boot_info);

    print_cpu_state("UEFI handoff");
    if (!long_mode_active())
    {
        kfailure("OVMF did not hand off in long mode\n");
        for (;;)
        {
            __asm__ volatile("cli\n\thlt");
        }
    }

    paging_init();

    if (!long_mode_active())
    {
        kfailure("long mode became inactive after paging_init\n");
        for (;;)
        {
            __asm__ volatile("cli\n\thlt");
        }
    }

    /* Replace the early boot.S GDT with the C-managed GDT + TSS,
       then install our own IDT so CPU exceptions no longer depend
       on the firmware tables left by ExitBootServices. */
    init_gdt();
    init_idt();
    init_syscall();

    if (!long_mode_active()) {
        kfailure("long mode became inactive after gdt/idt init\n");
        for (;;) {
            __asm__ volatile("cli\n\thlt");
        }
    }

    init_pmm(boot_info);
    init_vmm(boot_info);
    init_heap();

    init_pic();
    if (init_pit(PIT_DEFAULT_HZ) != 0) {
        kfailure("PIT init failed, timer IRQ stays masked\n");
    } else {
        timer_set_hz(PIT_DEFAULT_HZ);
    }
    init_kbd();

    init_acpi(boot_info);
    init_lapic();
    if (init_apic_timer(APIC_TIMER_DEFAULT_HZ) != 0) {
        kfailure("APIC timer unavailable, PIT keeps the tick\n");
    }
    init_smp();
    init_ioapic();

    ksuccess("PML4=%p identity_map=0x0-0xffffffff\n", (void *)read_cr3());
    ksuccess("kernel stack=%uKiB\n", HARNESS_KERNEL_STACK_BYTES / 1024U);
    ksuccess("GDT=%p IDT=%p\n", (void *)gdt_base(), (void *)idt_base());
    print_cpu_state("kernel page tables");
    ksuccess("BootInfo: fb=%ux%u @ %p mmap=%p rsdp=%p\n",
             boot_info->framebuffer_width, boot_info->framebuffer_height,
             (void *)(uintptr_t)boot_info->framebuffer_base,
             (void *)(uintptr_t)boot_info->memory_map,
             (void *)(uintptr_t)boot_info->rsdp);
    boot_config_summary();

    if (ioapic_active()) {
        /* Modern path: keyboard via IOAPIC; APIC timer owns vector 32.
           PIT stays masked at its RTE; PIC fully off the bus. */
        ioapic_route_isa_irq(1, 33, lapic_id());
        pic_disable();
        if (apic_timer_ready()) {
            ksuccess("interrupts: IRQ1 via IOAPIC, ticks via APIC timer\n");
        } else {
            kfailure("APIC timer failed, falling back to PIT IRQ0\n");
            ioapic_route_isa_irq(0, 32, lapic_id());
            ksuccess("interrupts: IRQ0/IRQ1 via IOAPIC (PIT tick)\n");
        }
    } else {
        /* No MADT/IOAPIC: fall back to the legacy PIC. */
        pic_unmask(0);
        pic_unmask(1);
        ksuccess("interrupts: IRQ0/IRQ1 via PIC\n");
    }
    init_sched();
    start_workers();
    user_spawn_shell();

    ksuccess("long-mode kernel ready; enabling interrupts\n");
    __asm__ volatile("sti");

    for (;;) {
        /* BSP idle: the scheduler resumes a task on the next tick */
        __asm__ volatile("hlt");
    }
}
