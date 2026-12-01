#ifndef HARNESS_IDT_H
#define HARNESS_IDT_H

#include <stdint.h>

#define IDT_SIZE 256

#define GATE_TYPE_INTERRUPT (0xE << 8) /* 64-bit interrupt gate */
#define GATE_TYPE_TRAP (0xF << 8)      /* 64-bit trap gate */
#define GATE_ATTR_P (1 << 15)
#define GATE_ATTR_DPL0 (0 << 13)
#define GATE_ATTR_DPL3 (3 << 13)

/* Matches the push order in interrupt.S (low address -> high address). */
typedef struct exception_frame {
    /* Pushed by the stub. */
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t r11;
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
    uint64_t rdi;
    uint64_t rsi;
    uint64_t rbp;
    uint64_t rdx;
    uint64_t rcx;
    uint64_t rbx;
    uint64_t rax;
    uint64_t vector;
    uint64_t error_code;
    /* Pushed by the CPU. */
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
} exception_frame_t;

/* Long mode IDT entry: 16 bytes. */
typedef struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed)) idt_entry_t;

typedef struct idtr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) idtr_t;

void init_idt(void);
void set_interrupt_gate(int vector, uint64_t offset, uint16_t selector, uint16_t attr);
uint64_t idt_base(void);

/* AP entry: reload the shared IDT. */
void idt_reload(void);

/* Single C dispatcher for all CPU vectors. Returns the stack pointer to
   resume: usually the same frame, or the next task's frame after a
   timer/yield reschedule. */
uint64_t isr_dispatch(exception_frame_t *frame);

#endif /* HARNESS_IDT_H */
