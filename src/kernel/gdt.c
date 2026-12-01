#include <kernel/cpu.h>
#include <kernel/gdt.h>
#include <kernel/tss.h>

static tss64_t g_tss[GDT_TSS_SLOTS];
static gdt_entry_t gdt[GDT_SIZE];

/* APIC id selects this CPU's TSS descriptor and rsp0. CPUID works before
   the LAPIC MMIO window is mapped, so init_gdt can already pick the right
   slot for the BSP. */
static uint32_t tss_cpu(void) {
    return cpu_apic_id() & 0xFFu;
}

void set_gdt_entry(int selector, uint32_t base, uint32_t limit, uint16_t attr) {
    gdt_entry_t *entry;

    if (limit > 0xFFFFF) {
        attr |= SEG_ATTR_G;
        limit >>= 12;
    }
    entry = &gdt[selector >> 3];
    entry->limit_low = (uint16_t)(limit & 0xFFFF);
    entry->base_low = (uint16_t)(base & 0xFFFF);
    entry->base_middle = (uint8_t)((base >> 16) & 0xFF);
    entry->access = (uint8_t)(attr & 0xFF);
    entry->granularity = (uint8_t)(((attr >> 8) & 0xF0) | ((limit >> 16) & 0x0F));
    entry->base_high = (uint8_t)((base >> 24) & 0xFF);
}

static void load_gdt(void) {
    gdtr_t gdtr = {
        .limit = sizeof(gdt) - 1,
        .base = (uint64_t)(uintptr_t)gdt,
    };

    __asm__ volatile("lgdt %0" : : "m"(gdtr) : "memory");

    /* Far return reloads CS, then all data selectors. */
    __asm__ volatile(
        "pushq %[cs]\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n\t"
        "1:\n\t"
        "movw %[ds], %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%ss\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        :
        : [ cs ] "i"((uint64_t)KERNEL_CODE_SEG), [ ds ] "r"((uint16_t)KERNEL_DATA_SEG)
        : "rax", "memory");
}

/* A TSS descriptor occupies two GDT slots (16 bytes). */
static void set_tss_entry(int selector, uint64_t base, uint32_t limit) {
    gdt_entry_t *low = &gdt[selector >> 3];
    gdt_entry_t *high = &gdt[(selector >> 3) + 1];
    uint16_t attr = SEG_ATTR_P | SEG_ATTR_DPL0 | SEG_SYSTEM | SEG_TYPE_TSS;

    low->limit_low = (uint16_t)(limit & 0xFFFF);
    low->base_low = (uint16_t)(base & 0xFFFF);
    low->base_middle = (uint8_t)((base >> 16) & 0xFF);
    low->access = (uint8_t)(attr & 0xFF);
    low->granularity = (uint8_t)(((attr >> 8) & 0xF0) | ((limit >> 16) & 0x0F));
    low->base_high = (uint8_t)((base >> 24) & 0xFF);

    high->limit_low = (uint16_t)((base >> 32) & 0xFFFF);
    high->base_low = (uint16_t)((base >> 48) & 0xFFFF);
    high->base_middle = 0;
    high->access = 0;
    high->granularity = 0;
    high->base_high = 0;
}

static void load_tss(void) {
    uint16_t selector = (uint16_t)TSS_SEG_FOR_CPU(tss_cpu());

    __asm__ volatile("ltr %0" : : "r"(selector) : "memory");
}

void tss_set_rsp0(uint64_t rsp0) {
    g_tss[tss_cpu()].rsp0 = rsp0;
}

uint64_t gdt_base(void) {
    return (uint64_t)(uintptr_t)gdt;
}

void init_gdt(void) {
    int i;

    for (i = 0; i < GDT_SIZE; i++) {
        set_gdt_entry(i << 3, 0, 0, 0);
    }

    /* 0x08: 64-bit kernel code. */
    set_gdt_entry(KERNEL_CODE_SEG, 0, 0xFFFFFFFF,
                  SEG_ATTR_P | SEG_ATTR_DPL0 | SEG_NORMAL | SEG_TYPE_CODE | SEG_TYPE_RW |
                      SEG_ATTR_L | SEG_ATTR_G);

    /* 0x10: kernel data. */
    set_gdt_entry(KERNEL_DATA_SEG, 0, 0xFFFFFFFF,
                  SEG_ATTR_P | SEG_ATTR_DPL0 | SEG_NORMAL | SEG_TYPE_DATA | SEG_TYPE_RW |
                      SEG_ATTR_G);

    /* 0x1B: 32-bit compat user code (reserved for future STAR use). */
    set_gdt_entry(USER32_CS_SEG, 0, 0xFFFFFFFF,
                  SEG_ATTR_P | SEG_ATTR_DPL3 | SEG_NORMAL | SEG_TYPE_CODE | SEG_TYPE_RW |
                      SEG_ATTR_D | SEG_ATTR_G);

    /* 0x23: user data. */
    set_gdt_entry(USER_DATA_SEG, 0, 0xFFFFFFFF,
                  SEG_ATTR_P | SEG_ATTR_DPL3 | SEG_NORMAL | SEG_TYPE_DATA | SEG_TYPE_RW |
                      SEG_ATTR_G);

    /* 0x2B: 64-bit user code. */
    set_gdt_entry(USER_CODE_SEG, 0, 0xFFFFFFFF,
                  SEG_ATTR_P | SEG_ATTR_DPL3 | SEG_NORMAL | SEG_TYPE_CODE | SEG_TYPE_RW |
                      SEG_ATTR_L | SEG_ATTR_G);

    /* 0x30..: one TSS per possible APIC id. Each CPU LTRs its own
       descriptor, so an AP no longer inherits the BSP's busy TSS. */
    for (i = 0; i < GDT_TSS_SLOTS; i++) {
        int j;

        for (j = 0; j < (int)sizeof(g_tss[i]); j++) {
            ((volatile uint8_t *)&g_tss[i])[j] = 0;
        }
        g_tss[i].iomap_base = sizeof(g_tss[i]);
        set_tss_entry(TSS_SEG_FOR_CPU((uint32_t)i),
                      (uint64_t)(uintptr_t)&g_tss[i], sizeof(g_tss[i]) - 1);
    }

    load_gdt();
    load_tss();
}

void gdt_reload(void) {
    load_gdt();
    load_tss();
}

/* AP entry: reload the shared GDT and install this CPU's own TSS. */
void gdt_reload_ap(void) {
    load_gdt();
    load_tss();
}
