#ifndef HARNESS_MEMORY_PMM_H
#define HARNESS_MEMORY_PMM_H

#include <stdint.h>

#include <kernel/bootinfo.h>

#define PAGE_SIZE 4096ULL

/* alloc failure value (success may legitimately return 0x0). */
#define PMM_INVALID_ADDR ((uint64_t)-1)

/* UEFI memory types we treat as free RAM after ExitBootServices. */
typedef enum {
    EfiReservedMemoryType,
    EfiLoaderCode,
    EfiLoaderData,
    EfiBootServicesCode,
    EfiBootServicesData,
    EfiRuntimeServicesCode,
    EfiRuntimeServicesData,
    EfiConventionalMemory,
    EfiUnusableMemory,
    EfiACPIReclaimMemory,
    EfiACPIMemoryNVS,
    EfiMemoryMappedIO,
    EfiMemoryMappedIOPortSpace,
    EfiPalCode,
    EfiPersistentMemory,
    EfiMaxMemoryType
} efi_memory_type_t;

/* Matches the UEFI descriptor layout; walk with descriptor_size steps. */
typedef struct memory_descriptor {
    uint32_t type;
    uint32_t pad;
    uint64_t physical_start;
    uint64_t virtual_start;
    uint64_t number_of_pages;
    uint64_t attribute;
} memory_descriptor_t;

/* Scan the UEFI memory map and bring up the configured backend. */
/* Carves the inference reserve, then writes it back into BootInfo. */
void init_pmm(harness_boot_info_t *boot);

/* Single page alloc/free; failure returns PMM_INVALID_ADDR. */
uint64_t alloc_page(void);
void free_page(uint64_t addr);

/* Contiguous pages, n >= 1; free must mirror the alloc range. */
uint64_t alloc_pages(uint64_t n);
void free_pages(uint64_t addr, uint64_t n);

uint64_t pmm_total_pages(void);
uint64_t pmm_free_pages(void);

/* Pinned inference region carved at init (0/0 = disabled). */
uint64_t inference_reserve_base(void);
uint64_t inference_reserve_size(void);

#endif /* HARNESS_MEMORY_PMM_H */
