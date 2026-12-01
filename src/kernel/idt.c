#include <kernel/idt.h>
#include <kernel/gdt.h>
#include <kernel/kbd.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/syscall.h>
#include <kernel/timer.h>

static idt_entry_t idt[IDT_SIZE];

/* Assembly stubs (interrupt.S). */
extern void isr_divide_error(void);
extern void isr_debug(void);
extern void isr_nmi(void);
extern void isr_breakpoint(void);
extern void isr_overflow(void);
extern void isr_bound_range(void);
extern void isr_invalid_opcode(void);
extern void isr_device_na(void);
extern void isr_double_fault(void);
extern void isr_coprocessor(void);
extern void isr_invalid_tss(void);
extern void isr_segment_np(void);
extern void isr_stack_fault(void);
extern void isr_general_protect(void);
extern void isr_page_fault(void);
extern void isr_reserved_15(void);
extern void isr_x87_fpu(void);
extern void isr_alignment(void);
extern void isr_machine_check(void);
extern void isr_simd_fp(void);
extern void isr_virtualization(void);
extern void isr_control_protect(void);
extern void isr_default(void);
extern void isr_timer(void);
extern void isr_kbd(void);
extern void isr_yield(void);
extern void isr_syscall(void);
extern void isr_spurious7(void);
extern void isr_spurious15(void);
extern void isr_spurious(void);

void set_interrupt_gate(int vector, uint64_t offset, uint16_t selector, uint16_t attr) {
    idt_entry_t *entry;

    if (vector < 0 || vector >= IDT_SIZE) {
        return;
    }
    entry = &idt[vector];
    entry->offset_low = (uint16_t)(offset & 0xFFFF);
    entry->selector = selector;
    entry->ist = (uint8_t)(attr & 0x07);
    entry->type_attr = (uint8_t)((attr >> 8) & 0xFF);
    entry->offset_mid = (uint16_t)((offset >> 16) & 0xFFFF);
    entry->offset_high = (uint32_t)((offset >> 32) & 0xFFFFFFFF);
    entry->reserved = 0;
}

static void load_idt(void) {
    idtr_t idtr = {
        .limit = sizeof(idt) - 1,
        .base = (uint64_t)(uintptr_t)idt,
    };
    __asm__ volatile("lidt %0" : : "m"(idtr) : "memory");
}

void idt_reload(void) {
    load_idt();
}

static void install_gate(int vector, void (*stub)(void)) {
    set_interrupt_gate(vector, (uint64_t)(uintptr_t)stub, KERNEL_CODE_SEG,
                       GATE_ATTR_P | GATE_ATTR_DPL0 | GATE_TYPE_INTERRUPT);
}

static const char *vector_name(uint64_t vector) {
    switch (vector) {
    case 0: return "divide_error";
    case 1: return "debug";
    case 2: return "nmi";
    case 3: return "breakpoint";
    case 4: return "overflow";
    case 5: return "bound_range";
    case 6: return "invalid_opcode";
    case 7: return "device_not_available";
    case 8: return "double_fault";
    case 9: return "coprocessor_segment";
    case 10: return "invalid_tss";
    case 11: return "segment_not_present";
    case 12: return "stack_fault";
    case 13: return "general_protection";
    case 14: return "page_fault";
    case 15: return "reserved_15";
    case 16: return "x87_fpu";
    case 17: return "alignment_check";
    case 18: return "machine_check";
    case 19: return "simd_fp";
    case 20: return "virtualization";
    case 21: return "control_protection";
    case 32: return "irq0_timer";
    case 33: return "irq1_keyboard";
    case 34: return "sched_yield";
    case 39: return "irq7_spurious";
    case 47: return "irq15_spurious";
    case SYSCALL_VECTOR: return "syscall";
    case 256: return "default";
    default: return "unknown";
    }
}

static uint64_t read_cr2(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr2, %0" : "=r"(value));
    return value;
}

uint64_t isr_dispatch(exception_frame_t *frame) {
    /* Timer and yield are the preemption points: handle the device
       work, then let the scheduler choose who resumes next. */
    if (frame->vector == 32) {
        handler_timer();
        return schedule_from_irq(frame);
    }
    if (frame->vector == SCHED_YIELD_VECTOR) {
        return schedule_from_irq(frame);
    }
    if (frame->vector == 33) {
        handler_kbd();
        return (uint64_t)(uintptr_t)frame;
    }
    if (frame->vector == SYSCALL_VECTOR) {
        return handler_syscall(frame);
    }
    if (frame->vector == 39 || frame->vector == 47 || frame->vector == 255) {
        /* Spurious PIC IRQ: no EOI, just return. */
        return (uint64_t)(uintptr_t)frame;
    }
    if ((frame->cs & 3u) == 3u) {
        /* A ring-3 fault kills only that task; the kernel keeps going. */
        kfailure("user fault: %s vector=%u err=0x%x rip=0x%p cr2=0x%p\n",
                 vector_name(frame->vector), (unsigned int)frame->vector,
                 (unsigned int)frame->error_code, (void *)frame->rip,
                 (void *)read_cr2());
        if (sched_current() != 0) {
            sched_current()->state = TASK_DONE;
        }
        return schedule_from_irq(frame);
    }
    if (frame->vector == 14) {
        kfailure("page_fault err=0x%x rip=0x%p cr2=0x%p\n",
                 (unsigned int)frame->error_code, (void *)frame->rip,
                 (void *)read_cr2());
    } else {
        kfailure("%s vector=%u err=0x%x rip=0x%p\n", vector_name(frame->vector),
                 (unsigned int)frame->vector, (unsigned int)frame->error_code,
                 (void *)frame->rip);
    }
    for (;;) {
        __asm__ volatile("cli\n\thlt");
    }
    return (uint64_t)(uintptr_t)frame;
}

uint64_t idt_base(void) {
    return (uint64_t)(uintptr_t)idt;
}

void init_idt(void) {
    int i;
    void (*default_stub)(void) = isr_default;

    for (i = 0; i < IDT_SIZE; i++) {
        install_gate(i, default_stub);
    }

    install_gate(0, isr_divide_error);
    install_gate(1, isr_debug);
    install_gate(2, isr_nmi);
    install_gate(3, isr_breakpoint);
    install_gate(4, isr_overflow);
    install_gate(5, isr_bound_range);
    install_gate(6, isr_invalid_opcode);
    install_gate(7, isr_device_na);
    install_gate(8, isr_double_fault);
    install_gate(9, isr_coprocessor);
    install_gate(10, isr_invalid_tss);
    install_gate(11, isr_segment_np);
    install_gate(12, isr_stack_fault);
    install_gate(13, isr_general_protect);
    install_gate(14, isr_page_fault);
    install_gate(15, isr_reserved_15);
    install_gate(16, isr_x87_fpu);
    install_gate(17, isr_alignment);
    install_gate(18, isr_machine_check);
    install_gate(19, isr_simd_fp);
    install_gate(20, isr_virtualization);
    install_gate(21, isr_control_protect);
    install_gate(32, isr_timer);
    install_gate(33, isr_kbd);
    install_gate(SCHED_YIELD_VECTOR, isr_yield);
    install_gate(39, isr_spurious7);
    install_gate(47, isr_spurious15);
    install_gate(255, isr_spurious);

    load_idt();
}
