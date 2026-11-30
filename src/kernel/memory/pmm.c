#include <kernel/config.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/pmm_allocator.h>
#include <kernel/serial.h>

/* Identity map covers the low 4GiB; anything above is out of reach for now. */
#define PMM_MAX_PHYS 0x100000000ULL
#define KERNEL_PHYS_BASE 0x100000ULL

extern uint8_t __kernel_end[];

extern const pmm_allocator_ops_t pmm_allocator_bitmap_ops;
extern const pmm_allocator_ops_t pmm_allocator_buddy_ops;

static const pmm_allocator_ops_t *active_ops;

static uint64_t page_align_up(uint64_t addr) {
    return (addr + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static int str_eq(const char *a, const char *b) {
    uint64_t i = 0;

    for (;;) {
        if (a[i] != b[i]) {
            return 0;
        }
        if (a[i] == '\0') {
            return 1;
        }
        i++;
    }
}

static int region_is_usable(uint32_t type) {
    switch (type) {
    case EfiConventionalMemory:
    case EfiBootServicesCode:
    case EfiBootServicesData:
        return 1;
    default:
        return 0;
    }
}

void init_pmm(const harness_boot_info_t *boot) {
    const uint8_t *ptr;
    const uint8_t *end;
    uint64_t max_end = 0;
    uint64_t kernel_start;
    uint64_t kernel_end;
    uint64_t managed_pages;

    if (boot == 0 || boot->magic != HARNESS_BOOT_INFO_MAGIC ||
        boot->descriptor_size == 0 || boot->memory_map == 0) {
        kfailure("PMM init failed: bad boot info\n");
        return;
    }

    if (str_eq(g_boot_config.pmm, "bitmap")) {
        pmm_allocator_set(&pmm_allocator_bitmap_ops);
    } else {
        if (!str_eq(g_boot_config.pmm, "buddy")) {
            kfailure("unknown pmm '%s', falling back to buddy\n", g_boot_config.pmm);
        }
        pmm_allocator_set(&pmm_allocator_buddy_ops);
    }
    active_ops = pmm_allocator_current();

    ptr = (const uint8_t *)(uintptr_t)boot->memory_map;
    end = ptr + boot->memory_map_size;
    while (ptr < end) {
        const memory_descriptor_t *desc = (const memory_descriptor_t *)(const void *)ptr;
        uint64_t region_end =
            desc->physical_start + desc->number_of_pages * PAGE_SIZE;

        if (region_is_usable(desc->type) && region_end > max_end) {
            max_end = region_end;
        }
        ptr += boot->descriptor_size;
    }

    if (max_end > PMM_MAX_PHYS) {
        max_end = PMM_MAX_PHYS;
    }

    managed_pages = max_end / PAGE_SIZE;
    if (active_ops == 0 || active_ops->init == 0 || active_ops->mark_used == 0 ||
        active_ops->mark_free == 0 ||
        active_ops->init(managed_pages) != 0) {
        kfailure("PMM init failed: backend '%s' rejected %u pages\n", active_ops->name,
                 (unsigned int)managed_pages);
        return;
    }

    /* Open every usable range, then take back what the kernel owns. */
    ptr = (const uint8_t *)(uintptr_t)boot->memory_map;
    while (ptr < end) {
        const memory_descriptor_t *desc = (const memory_descriptor_t *)(const void *)ptr;
        uint64_t region_end =
            desc->physical_start + desc->number_of_pages * PAGE_SIZE;

        if (region_is_usable(desc->type)) {
            active_ops->mark_free(desc->physical_start, region_end);
        }
        ptr += boot->descriptor_size;
    }

    /* Page zero is never handed out. */
    active_ops->mark_used(0, PAGE_SIZE);

    /* Kernel image. */
    kernel_start = KERNEL_PHYS_BASE;
    kernel_end = page_align_up((uint64_t)(uintptr_t)__kernel_end);
    active_ops->mark_used(kernel_start, kernel_end);

    /* BootInfo fixed page. */
    active_ops->mark_used(HARNESS_BOOT_INFO_ADDR, HARNESS_BOOT_INFO_ADDR + PAGE_SIZE);

    /* UEFI memory map + raw harness.cfg text (EfiLoaderData, reclaimed later
       only after parse_boot_config ran, which main() guarantees). */
    active_ops->mark_used(boot->memory_map, boot->memory_map + boot->memory_map_size);
    if (boot->config_addr != 0 && boot->config_size != 0) {
        active_ops->mark_used(boot->config_addr, boot->config_addr + boot->config_size);
    }

    ksuccess("PMM up: backend=%s managed=%u pages free=%u pages kernel=[%p-%p)\n",
             active_ops->name, (unsigned int)active_ops->total_pages(),
             (unsigned int)active_ops->free_pages(), (void *)kernel_start,
             (void *)kernel_end);
}

uint64_t alloc_page(void) {
    if (active_ops == 0 || active_ops->alloc_page == 0) {
        return PMM_INVALID_ADDR;
    }
    return active_ops->alloc_page();
}

void free_page(uint64_t addr) {
    if (active_ops != 0 && active_ops->free_page != 0) {
        active_ops->free_page(addr);
    }
}

uint64_t alloc_pages(uint64_t n) {
    if (active_ops == 0 || active_ops->alloc_pages == 0) {
        return PMM_INVALID_ADDR;
    }
    return active_ops->alloc_pages(n);
}

void free_pages(uint64_t addr, uint64_t n) {
    if (active_ops != 0 && active_ops->free_range != 0) {
        active_ops->free_range(addr, n);
    }
}

uint64_t pmm_total_pages(void) {
    if (active_ops == 0 || active_ops->total_pages == 0) {
        return 0;
    }
    return active_ops->total_pages();
}

uint64_t pmm_free_pages(void) {
    if (active_ops == 0 || active_ops->free_pages == 0) {
        return 0;
    }
    return active_ops->free_pages();
}
