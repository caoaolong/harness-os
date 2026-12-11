#ifndef HARNESS_MEMORY_VMM_H
#define HARNESS_MEMORY_VMM_H

#include <stdint.h>

#include <kernel/bootinfo.h>

/* Page-table entry flags (x86-64 PTE layout). */
#define PTE_PRESENT (1ULL << 0)
#define PTE_WRITABLE (1ULL << 1)
#define PTE_USER (1ULL << 2)
#define PTE_WRITE_THROUGH (1ULL << 3)
#define PTE_CACHE_DISABLE (1ULL << 4)
#define PTE_ACCESSED (1ULL << 5)
#define PTE_DIRTY (1ULL << 6)
#define PTE_HUGE (1ULL << 7)
#define PTE_NX (1ULL << 63)

#define PTE_ADDR_MASK 0x000FFFFFFFFFF000ULL

/* Build a fresh 4-level table set: 4KiB identity map of PMM-managed RAM
   plus the framebuffer, then switch CR3 to it. */
void init_vmm(const harness_boot_info_t *boot);

/* Map/unmap one 4KiB page in an explicit root. Unmap drops the mapping
   only; the physical page is not freed. Returns 0 on success. */
int map_page_in(uint64_t *pml4, uint64_t vaddr, uint64_t paddr, uint64_t flags);
int unmap_page_in(uint64_t *pml4, uint64_t vaddr);

/* Same, on the active root. */
int map_page(uint64_t vaddr, uint64_t paddr, uint64_t flags);
int unmap_page(uint64_t vaddr);

/* Resolve a mapped virtual address; returns 0 and fills *paddr_out. */
int translate_page(uint64_t vaddr, uint64_t *paddr_out);

/* Same, in an explicit root (used by syscalls on the caller's PML4). */
int translate_page_in(uint64_t *pml4, uint64_t vaddr, uint64_t *paddr_out);

/* Fresh user address space: kernel half shared, [start,end) shadowed with
   a private PD table. The range must fit one 1 GiB PDPT slot. */
uint64_t *vmm_new_user_pml4(uint64_t start, uint64_t end);

/* Release everything vmm_new_user_pml4 and map_page_in created for that
   window: mapped pages, PTs, the private PD, the cloned PDPT and the PML4.
   Returns 0 on success, -1 if the root is not a user address space. */
int vmm_free_user_pml4(uint64_t *pml4, uint64_t start, uint64_t end);

/* Master root is the long-lived kernel table; active is what CR3 tracks.
   Task switch will move active between roots; single root for now. */
uint64_t *vmm_master_pml4(void);
uint64_t *vmm_active_pml4(void);
void vmm_switch_active(uint64_t *root);

uint64_t read_cr2(void);
uint64_t read_cr3(void);

#endif /* HARNESS_MEMORY_VMM_H */
