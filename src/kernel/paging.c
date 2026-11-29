#include <kernel/paging.h>

#define PAGE_PRESENT (1ULL << 0)
#define PAGE_WRITE   (1ULL << 1)
#define PAGE_HUGE    (1ULL << 7)

#define CR0_PG (1ULL << 31)
#define CR4_PAE (1ULL << 5)
#define CR4_PSE (1ULL << 4)

#define MSR_EFER 0xC0000080U
#define EFER_LME (1ULL << 8)
#define EFER_LMA (1ULL << 10)
#define EFER_NXE (1ULL << 11)

#define CPUID_EXTENDED_MAX 0x80000000U
#define CPUID_EXTENDED_FEATURES 0x80000001U
#define CPUID_NX (1U << 20)

extern uint64_t kernel_pml4[];
extern uint64_t kernel_pdpt[];
extern uint64_t kernel_page_directories[];

static inline uint64_t read_cr0(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr0, %0" : "=r"(value));
    return value;
}

static inline uint64_t read_cr4(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr4, %0" : "=r"(value));
    return value;
}

static inline void write_cr4(uint64_t value) {
    __asm__ volatile("mov %0, %%cr4" : : "r"(value) : "memory");
}

static inline void write_cr3(uint64_t value) {
    __asm__ volatile("mov %0, %%cr3" : : "r"(value) : "memory");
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

static int nx_supported(void) {
    uint32_t eax, ebx, ecx, edx;

    __asm__ volatile("cpuid"
                     : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(CPUID_EXTENDED_MAX), "c"(0));
    if (eax < CPUID_EXTENDED_FEATURES) {
        return 0;
    }

    __asm__ volatile("cpuid"
                     : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(CPUID_EXTENDED_FEATURES), "c"(0));
    (void)ebx;
    return (edx & CPUID_NX) != 0;
}

int long_mode_active(void) {
    uint64_t cr0 = read_cr0();
    uint64_t cr4 = read_cr4();
    uint64_t efer = read_msr(MSR_EFER);
    return (cr0 & CR0_PG) != 0 &&
           (cr4 & CR4_PAE) != 0 &&
           (efer & EFER_LME) != 0 &&
           (efer & EFER_LMA) != 0;
}

void paging_init(void) {
    uint64_t cr0 = read_cr0();
    uint64_t cr4 = read_cr4();
    uint64_t efer = read_msr(MSR_EFER);
    uint64_t pml4_address = (uint64_t)(uintptr_t)kernel_pml4;
    uint64_t pdpt_address = (uint64_t)(uintptr_t)kernel_pdpt;
    uint64_t directory_address;
    uint32_t directory_index;
    uint32_t entry_index;

    kernel_pml4[0] = pdpt_address | PAGE_PRESENT | PAGE_WRITE;

    for (directory_index = 0; directory_index < 4; ++directory_index) {
        directory_address = (uint64_t)(uintptr_t)&kernel_page_directories[directory_index * 512];
        kernel_pdpt[directory_index] = directory_address | PAGE_PRESENT | PAGE_WRITE;

        for (entry_index = 0; entry_index < 512; ++entry_index) {
            uint64_t physical_address =
                ((uint64_t)directory_index * 512 + entry_index) * (2ULL * 1024 * 1024);
            kernel_page_directories[directory_index * 512 + entry_index] =
                physical_address | PAGE_PRESENT | PAGE_WRITE | PAGE_HUGE;
        }
    }

    /* PAE and 2MiB pages are prerequisites for the new CR3 value. */
    cr4 |= CR4_PAE | CR4_PSE;
    write_cr4(cr4);

    if (nx_supported()) {
        efer |= EFER_NXE;
        write_msr(MSR_EFER, efer);
    }

    write_cr3(pml4_address);

    /* OVMF already enabled PG; keep it enabled while replacing its page tables. */
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0 | CR0_PG) : "memory");
}

void cpu_relax(void) {
    __asm__ volatile("pause" ::: "memory");
}
