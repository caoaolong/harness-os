#ifndef HARNESS_CPU_H
#define HARNESS_CPU_H

#include <stdint.h>

static inline void cpu_pause(void) {
    __asm__ volatile("pause");
}

static inline uint64_t read_msr(uint32_t msr) {
    uint32_t low, high;

    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return ((uint64_t)high << 32) | low;
}

static inline void write_msr(uint32_t msr, uint64_t value) {
    uint32_t low = (uint32_t)value;
    uint32_t high = (uint32_t)(value >> 32);

    __asm__ volatile("wrmsr" : : "a"(low), "d"(high), "c"(msr) : "memory");
}

static inline void cpuid(uint32_t leaf, uint32_t *eax, uint32_t *ebx, uint32_t *ecx,
                         uint32_t *edx) {
    uint32_t a, b, c, d;

    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(0));
    if (eax != 0) {
        *eax = a;
    }
    if (ebx != 0) {
        *ebx = b;
    }
    if (ecx != 0) {
        *ecx = c;
    }
    if (edx != 0) {
        *edx = d;
    }
}

/* CPUID.01:EBX[31:24]: initial APIC ID. Available before LAPIC MMIO is
   mapped, so the per-CPU TSS can be selected during early GDT setup. */
static inline uint32_t cpu_apic_id(void) {
    uint32_t eax, ebx, ecx, edx;

    __asm__ volatile("cpuid"
                     : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(1), "c"(0));
    (void)eax;
    (void)ecx;
    (void)edx;
    return ebx >> 24;
}

/* CPUID.01:EDX[9]: local APIC present. */
static inline int cpu_has_apic(void) {
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;

    cpuid(1, &eax, &ebx, &ecx, &edx);
    (void)eax;
    (void)ebx;
    (void)ecx;
    return (edx & (1u << 9)) != 0;
}

#endif /* HARNESS_CPU_H */
