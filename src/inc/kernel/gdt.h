#ifndef HARNESS_GDT_H
#define HARNESS_GDT_H

#include <stdint.h>

/* Selectors match the classic layout so a future user-mode switch
   does not renumber the TSS descriptor. */
#define KERNEL_CODE_SEG (1 * 8)
#define KERNEL_DATA_SEG (2 * 8)
#define USER32_CS_SEG (3 * 8 | 3)
#define USER_DATA_SEG (4 * 8 | 3)
#define USER_CODE_SEG (5 * 8 | 3)
#define TSS_SEG (6 * 8)

/* One TSS per possible APIC id; each descriptor takes two GDT slots. */
#define GDT_TSS_BASE_INDEX 6
#define GDT_TSS_SLOTS 256
#define GDT_SIZE (GDT_TSS_BASE_INDEX + GDT_TSS_SLOTS * 2)

/* Selector of the TSS owned by a CPU (16 bytes per descriptor). */
#define TSS_SEG_FOR_CPU(cpu) (TSS_SEG + ((cpu) & 0xFF) * 16)

#define SEG_ATTR_G (1 << 15)
#define SEG_ATTR_D (1 << 14)
#define SEG_ATTR_L (1 << 13) /* Long mode: code L=1, D=0 */
#define SEG_ATTR_P (1 << 7)

#define SEG_ATTR_DPL0 (0 << 5)
#define SEG_ATTR_DPL3 (3 << 5)

#define SEG_SYSTEM (0 << 4)
#define SEG_NORMAL (1 << 4)
#define SEG_TYPE_DATA (0 << 3)
#define SEG_TYPE_CODE (1 << 3)
#define SEG_TYPE_RW (1 << 1)
#define SEG_TYPE_TSS (9 << 0)

typedef struct gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high;
} __attribute__((packed)) gdt_entry_t;

typedef struct gdtr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) gdtr_t;

void init_gdt(void);
void set_gdt_entry(int selector, uint32_t base, uint32_t limit, uint16_t attr);
uint64_t gdt_base(void);

/* AP entry: reload the shared kernel GDT + TSS selector, no rebuild. */
void gdt_reload(void);

/* AP entry: reload GDT but leave TR alone; the shared TSS descriptor
   is already marked busy by the BSP's LTR, and a second LTR would #GP
   before the AP has an IDT. Per-CPU TSS comes later. */
void gdt_reload_ap(void);

#endif /* HARNESS_GDT_H */
