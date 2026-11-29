#include <kernel/bootinfo.h>
#include <kernel/gdt.h>
#include <kernel/idt.h>
#include <kernel/paging.h>
#include <kernel/serial.h>

#define HARNESS_KERNEL_STACK_BYTES (64U * 1024U)

_Static_assert(sizeof(harness_boot_info_t) == 96, "BootInfo ABI must stay 96 bytes");

static void print_cpu_state(const char *stage) {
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

    kprintf("[harness] %s: long_mode=%u cs=0x%x cr0.pg=%u cr4.pae=%u efer.lma=%u\n",
            stage, long_mode_active(), cs,
            (unsigned int)((cr0 >> 31) & 1U),
            (unsigned int)((cr4 >> 5) & 1U),
            (unsigned int)((efer >> 10) & 1U));
}

extern uint64_t kernel_pml4[];

void kernel_main(harness_boot_info_t *boot_info) {
    serial_init();
    serial_write("\n[harness] HarnessOS x86-64 kernel\n");

    if (boot_info == 0 || boot_info->magic != HARNESS_BOOT_INFO_MAGIC) {
        kprintf("[harness] PANIC: invalid BootInfo at %p\n", (void *)boot_info);
        for (;;) {
            __asm__ volatile("cli\n\thlt");
        }
    }

    print_cpu_state("UEFI handoff");
    if (!long_mode_active()) {
        serial_write("[harness] PANIC: OVMF did not hand off in long mode\n");
        for (;;) {
            __asm__ volatile("cli\n\thlt");
        }
    }

    paging_init();

    if (!long_mode_active()) {
        serial_write("[harness] PANIC: long mode became inactive after paging_init\n");
        for (;;) {
            __asm__ volatile("cli\n\thlt");
        }
    }

    /* Replace the early boot.S GDT with the C-managed GDT + TSS,
       then install our own IDT so CPU exceptions no longer depend
       on the firmware tables left by ExitBootServices. */
    init_gdt();
    init_idt();

    if (!long_mode_active()) {
        serial_write("[harness] PANIC: long mode became inactive after gdt/idt init\n");
        for (;;) {
            __asm__ volatile("cli\n\thlt");
        }
    }

    kprintf("[harness] PML4=%p identity_map=0x0-0xffffffff\n", (void *)kernel_pml4);
    kprintf("[harness] kernel stack=%uKiB\n", HARNESS_KERNEL_STACK_BYTES / 1024U);
    kprintf("[harness] GDT=%p IDT=%p\n", (void *)gdt_base(), (void *)idt_base());
    print_cpu_state("kernel page tables");
    kprintf("[harness] BootInfo: fb=%ux%u @ %p mmap=%p rsdp=%p\n",
            boot_info->framebuffer_width, boot_info->framebuffer_height,
            (void *)(uintptr_t)boot_info->framebuffer_base,
            (void *)(uintptr_t)boot_info->memory_map,
            (void *)(uintptr_t)boot_info->rsdp);
    serial_write("[harness] long-mode kernel ready; interrupts remain masked\n");

    for (;;) {
        __asm__ volatile("cli\n\thlt");
    }
}
