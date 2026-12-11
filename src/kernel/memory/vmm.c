#include <kernel/config.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/serial.h>

#define ENTRIES_PER_TABLE 512

static uint64_t *master_pml4;

static inline uint64_t pte_addr(uint64_t entry) {
    return entry & PTE_ADDR_MASK;
}

static void flush_tlb_all(void) {
    uint64_t cr3;

    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
}

static void invlpg(uint64_t vaddr) {
    __asm__ volatile("invlpg (%0)" : : "r"(vaddr) : "memory");
}

static void load_cr3(uint64_t pml4_phys) {
    __asm__ volatile("mov %0, %%cr3" : : "r"(pml4_phys) : "memory");
}

static void zero_page(void *page) {
    uint64_t *p = (uint64_t *)page;
    uint64_t i;

    for (i = 0; i < PAGE_SIZE / sizeof(uint64_t); i++) {
        p[i] = 0;
    }
}

uint64_t read_cr2(void) {
    uint64_t value;

    __asm__ volatile("mov %%cr2, %0" : "=r"(value));
    return value;
}

uint64_t read_cr3(void) {
    uint64_t value;

    __asm__ volatile("mov %%cr3, %0" : "=r"(value));
    return value;
}

static uint64_t *table_from_entry(uint64_t entry) {
    if (!(entry & PTE_PRESENT)) {
        return 0;
    }
    /* Identity map: physical address doubles as pointer. */
    return (uint64_t *)(uintptr_t)pte_addr(entry);
}

static uint64_t *get_or_alloc_table(uint64_t *parent, uint64_t index) {
    uint64_t page;

    if (parent[index] & PTE_PRESENT) {
        if (parent[index] & PTE_HUGE) {
            return 0;
        }
        return table_from_entry(parent[index]);
    }

    page = alloc_page();
    if (page == PMM_INVALID_ADDR) {
        return 0;
    }
    zero_page((void *)(uintptr_t)page);
    parent[index] = (page & PTE_ADDR_MASK) | PTE_PRESENT | PTE_WRITABLE;
    return (uint64_t *)(uintptr_t)page;
}

static uint64_t *walk_leaf(uint64_t *pml4, uint64_t vaddr) {
    uint64_t *pdpt;
    uint64_t *pd;
    uint64_t *pt;

    if (pml4 == 0) {
        return 0;
    }
    pdpt = table_from_entry(pml4[(vaddr >> 39) & 0x1FF]);
    if (pdpt == 0 || (pml4[(vaddr >> 39) & 0x1FF] & PTE_HUGE)) {
        return 0;
    }
    pd = table_from_entry(pdpt[(vaddr >> 30) & 0x1FF]);
    if (pd == 0 || (pdpt[(vaddr >> 30) & 0x1FF] & PTE_HUGE)) {
        return 0;
    }
    pt = table_from_entry(pd[(vaddr >> 21) & 0x1FF]);
    if (pt == 0 || (pd[(vaddr >> 21) & 0x1FF] & PTE_HUGE)) {
        return 0;
    }
    return &pt[(vaddr >> 12) & 0x1FF];
}

int map_page_in(uint64_t *pml4, uint64_t vaddr, uint64_t paddr, uint64_t flags) {
    uint64_t *pdpt;
    uint64_t *pd;
    uint64_t *pt;
    uint64_t i4 = (vaddr >> 39) & 0x1FF;
    uint64_t i3 = (vaddr >> 30) & 0x1FF;
    uint64_t i2 = (vaddr >> 21) & 0x1FF;
    uint64_t i1 = (vaddr >> 12) & 0x1FF;

    if (pml4 == 0) {
        return -1;
    }
    if ((vaddr | paddr) & (PAGE_SIZE - 1)) {
        return -1;
    }

    flags |= PTE_PRESENT;
    flags &= ~PTE_HUGE;

    pdpt = get_or_alloc_table(pml4, i4);
    if (pdpt == 0) {
        return -1;
    }
    pd = get_or_alloc_table(pdpt, i3);
    if (pd == 0) {
        return -1;
    }
    pt = get_or_alloc_table(pd, i2);
    if (pt == 0) {
        return -1;
    }

    /* User mappings need U/S set at every level or the walk fails in
       ring 3 before the leaf is even reached. */
    if (flags & PTE_USER) {
        pml4[i4] |= PTE_USER;
        pdpt[i3] |= PTE_USER;
        pd[i2] |= PTE_USER;
    }

    pt[i1] = (paddr & PTE_ADDR_MASK) | flags;
    invlpg(vaddr);
    return 0;
}

int unmap_page_in(uint64_t *pml4, uint64_t vaddr) {
    uint64_t *leaf = walk_leaf(pml4, vaddr);

    if (leaf == 0 || !(*leaf & PTE_PRESENT)) {
        return -1;
    }
    *leaf = 0;
    invlpg(vaddr);
    return 0;
}

int map_page(uint64_t vaddr, uint64_t paddr, uint64_t flags) {
    return map_page_in(vmm_active_pml4(), vaddr, paddr, flags);
}

int unmap_page(uint64_t vaddr) {
    return unmap_page_in(vmm_active_pml4(), vaddr);
}

int translate_page(uint64_t vaddr, uint64_t *paddr_out) {
    uint64_t *leaf = walk_leaf(vmm_active_pml4(), vaddr);

    if (leaf == 0 || !(*leaf & PTE_PRESENT) || paddr_out == 0) {
        return -1;
    }
    *paddr_out = pte_addr(*leaf) | (vaddr & (PAGE_SIZE - 1));
    return 0;
}

int translate_page_in(uint64_t *pml4, uint64_t vaddr, uint64_t *paddr_out) {
    uint64_t *leaf = walk_leaf(pml4, vaddr);

    if (leaf == 0 || !(*leaf & PTE_PRESENT) || paddr_out == 0) {
        return -1;
    }
    *paddr_out = pte_addr(*leaf) | (vaddr & (PAGE_SIZE - 1));
    return 0;
}

uint64_t *vmm_master_pml4(void) {
    return master_pml4;
}

uint64_t *vmm_active_pml4(void) {
    /* CR3 is per-CPU; never cache it in a global. */
    return (uint64_t *)(uintptr_t)read_cr3();
}

void vmm_switch_active(uint64_t *root) {
    if (root == 0) {
        root = master_pml4;
    }
    /* Always load: the cached pointer would be global, but CR3 is per-CPU,
       so an SMP task switch must not trust another CPU's cache. */
    load_cr3((uint64_t)(uintptr_t)root);
}

static int map_framebuffer(const harness_boot_info_t *boot) {
    uint64_t base;
    uint64_t size;
    uint64_t end;
    uint64_t pa;

    if (boot == 0 || boot->framebuffer_base == 0 || boot->framebuffer_width == 0 ||
        boot->framebuffer_height == 0 || boot->framebuffer_pixels_per_scanline == 0) {
        return 0;
    }

    base = boot->framebuffer_base & ~(PAGE_SIZE - 1);
    size = (uint64_t)boot->framebuffer_pixels_per_scanline *
           (uint64_t)boot->framebuffer_height * 4ULL;
    end = (boot->framebuffer_base + size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

    for (pa = base; pa < end; pa += PAGE_SIZE) {
        if (map_page_in(master_pml4, pa, pa,
                        PTE_PRESENT | PTE_WRITABLE | PTE_WRITE_THROUGH) != 0) {
            kfailure("VMM: framebuffer map failed at 0x%p\n", (void *)pa);
            return -1;
        }
    }
    return 0;
}

void init_vmm(const harness_boot_info_t *boot) {
    uint64_t phys_end;
    uint64_t pa;
    uint64_t pml4_page;

    phys_end = pmm_total_pages() * PAGE_SIZE;
    if (phys_end == 0) {
        kfailure("VMM init failed: PMM not ready\n");
        return;
    }

    pml4_page = alloc_page();
    if (pml4_page == PMM_INVALID_ADDR) {
        kfailure("VMM init failed: no page for PML4\n");
        return;
    }
    zero_page((void *)(uintptr_t)pml4_page);
    master_pml4 = (uint64_t *)(uintptr_t)pml4_page;

    for (pa = 0; pa < phys_end; pa += PAGE_SIZE) {
        if (map_page_in(master_pml4, pa, pa, PTE_PRESENT | PTE_WRITABLE) != 0) {
            kfailure("VMM init failed: identity map stuck at 0x%p\n", (void *)pa);
            return;
        }
    }

    if (map_framebuffer(boot) != 0) {
        return;
    }

    load_cr3((uint64_t)(uintptr_t)master_pml4);
    flush_tlb_all();

    ksuccess("VMM up: CR3=0x%p identity 0x0-0x%p 4K pages\n", (void *)read_cr3(),
             (void *)phys_end);
}

/* The user window must fit inside one 1 GiB PDPT slot, which keeps the
   private PD table small and lets the kernel share slot 0 verbatim. */
static int user_slot_ok(uint64_t start, uint64_t end, uint64_t *slot_out) {
    uint64_t s = (start >> 30) & 0x1FF;
    uint64_t e = ((end - 1) >> 30) & 0x1FF;

    if (end <= start || s != e) {
        return -1;
    }
    *slot_out = s;
    return 0;
}

static void copy_page(void *dst, const void *src) {
    uint64_t *d = (uint64_t *)dst;
    const uint64_t *s = (const uint64_t *)src;
    uint64_t i;

    for (i = 0; i < PAGE_SIZE / sizeof(uint64_t); i++) {
        d[i] = s[i];
    }
}

uint64_t *vmm_new_user_pml4(uint64_t start, uint64_t end) {
    uint64_t *master = vmm_master_pml4();
    uint64_t *pml4;
    uint64_t *pdpt;
    uint64_t *pd;
    uint64_t *master_pdpt;
    uint64_t slot;
    uint64_t pml4_page;
    uint64_t pdpt_page;
    uint64_t pd_page;
    uint32_t i;

    if (master == 0 || user_slot_ok(start, end, &slot) != 0) {
        return 0;
    }
    pml4_page = alloc_page();
    pdpt_page = alloc_page();
    pd_page = alloc_page();
    if (pml4_page == PMM_INVALID_ADDR || pdpt_page == PMM_INVALID_ADDR ||
        pd_page == PMM_INVALID_ADDR) {
        if (pml4_page != PMM_INVALID_ADDR) {
            free_page(pml4_page);
        }
        if (pdpt_page != PMM_INVALID_ADDR) {
            free_page(pdpt_page);
        }
        if (pd_page != PMM_INVALID_ADDR) {
            free_page(pd_page);
        }
        return 0;
    }

    pml4 = (uint64_t *)(uintptr_t)pml4_page;
    pdpt = (uint64_t *)(uintptr_t)pdpt_page;
    pd = (uint64_t *)(uintptr_t)pd_page;

    zero_page(pml4);
    zero_page(pd);

    /* Keep every kernel half unchanged (identity map, framebuffer). */
    for (i = 1; i < ENTRIES_PER_TABLE; i++) {
        pml4[i] = master[i];
    }
    if (!(master[0] & PTE_PRESENT)) {
        free_page(pml4_page);
        free_page(pdpt_page);
        free_page(pd_page);
        return 0;
    }
    master_pdpt = table_from_entry(master[0]);
    if (master_pdpt == 0) {
        free_page(pml4_page);
        free_page(pdpt_page);
        free_page(pd_page);
        return 0;
    }

    /* Clone the kernel PDPT, then shadow the user slot with a private PD
       so two address spaces never share user mappings. */
    copy_page(pdpt, master_pdpt);
    pdpt[slot] = pd_page | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    pml4[0] = (master[0] & ~PTE_ADDR_MASK) | (pdpt_page & PTE_ADDR_MASK) | PTE_USER;

    return pml4;
}

/* Tear down an address space built by vmm_new_user_pml4: every page table
   under the private PD, every page mapped by it, then the tables
   themselves. The kernel half is shared with the master table and must not
   be touched, which is why the walk starts at the user slot. */
int vmm_free_user_pml4(uint64_t *pml4, uint64_t start, uint64_t end) {
    uint64_t *pdpt;
    uint64_t *pd;
    uint64_t slot;
    uint32_t i;
    uint32_t j;

    if (pml4 == 0 || pml4 == master_pml4 ||
        user_slot_ok(start, end, &slot) != 0) {
        return -1;
    }
    if (!(pml4[0] & PTE_PRESENT)) {
        return -1;
    }
    pdpt = table_from_entry(pml4[0]);
    if (pdpt == 0 || !(pdpt[slot] & PTE_PRESENT)) {
        return -1;
    }
    pd = table_from_entry(pdpt[slot]);
    if (pd == 0) {
        return -1;
    }

    for (i = 0; i < ENTRIES_PER_TABLE; i++) {
        uint64_t *pt;

        if (!(pd[i] & PTE_PRESENT) || (pd[i] & PTE_HUGE)) {
            continue;
        }
        pt = table_from_entry(pd[i]);
        if (pt == 0) {
            continue;
        }
        for (j = 0; j < ENTRIES_PER_TABLE; j++) {
            if (pt[j] & PTE_PRESENT) {
                if (!(pt[j] & PTE_HUGE)) {
                    free_page(pte_addr(pt[j]));
                }
                pt[j] = 0;
            }
        }
        free_page((uint64_t)(uintptr_t)pt);
        pd[i] = 0;
    }

    free_page((uint64_t)(uintptr_t)pd);
    free_page((uint64_t)(uintptr_t)pdpt);
    free_page((uint64_t)(uintptr_t)pml4);
    return 0;
}
