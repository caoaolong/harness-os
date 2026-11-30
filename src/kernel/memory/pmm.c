#include <kernel/acpi.h>
#include <kernel/config.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/pmm_allocator.h>
#include <kernel/serial.h>
#include <kernel/smp.h>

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

/* Carved-out inference region: pinned RAM for weights/KV-Cache.
   Never handed out by the allocator; the model loader will use it
   directly once it lands. 0/0 = disabled. */
static uint64_t inference_base;
static uint64_t inference_size;

uint64_t inference_reserve_base(void) {
    return inference_base;
}

uint64_t inference_reserve_size(void) {
    return inference_size;
}

typedef struct reserved_range {
    uint64_t start;
    uint64_t end;
} reserved_range_t;

#define INFERENCE_MAX_RESERVED 8

static void keep_range(reserved_range_t *kept, uint64_t *count, uint64_t start,
                       uint64_t end) {
    if (end > start && *count < INFERENCE_MAX_RESERVED) {
        kept[*count].start = start;
        kept[*count].end = end;
        (*count)++;
    }
}

/* Highest want-sized fit inside [start, region_end) avoiding kept ranges.
   Returns 0 when nothing fits (0 can never be a valid base: page zero
   is always kept). */
static uint64_t top_fit(uint64_t start, uint64_t region_end, uint64_t want,
                        const reserved_range_t *kept, uint64_t kept_count) {
    uint64_t candidate = (region_end - want) & ~(PAGE_SIZE - 1);

    while (candidate >= start) {
        uint64_t i;
        int clear = 1;

        for (i = 0; i < kept_count; i++) {
            if (candidate < kept[i].end && kept[i].start < candidate + want) {
                clear = 0;
                if (kept[i].start < want || kept[i].start - want < start) {
                    return 0;
                }
                candidate = (kept[i].start - want) & ~(PAGE_SIZE - 1);
                break;
            }
        }
        if (clear) {
            return candidate;
        }
    }
    return 0;
}

/* Claim a top-down contiguous block that avoids every range PMM already
   owns (kernel, BootInfo, memmap, cfg text, page zero). */
static void carve_inference_reserve(const harness_boot_info_t *boot,
                                    const reserved_range_t *kept, uint64_t kept_count,
                                    uint64_t max_end) {
    const uint8_t *ptr;
    const uint8_t *end;
    uint64_t want;
    uint64_t best_base = 0;

    want = (g_boot_config.inference_reserve_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (want == 0) {
        ksuccess("inference reserve: disabled (inference_reserve=0/auto)\n");
        return;
    }

    ptr = (const uint8_t *)(uintptr_t)boot->memory_map;
    end = ptr + boot->memory_map_size;
    while (ptr < end) {
        const memory_descriptor_t *desc = (const memory_descriptor_t *)(const void *)ptr;
        uint64_t start = desc->physical_start;
        uint64_t region_end = start + desc->number_of_pages * PAGE_SIZE;
        uint64_t candidate;

        if (desc->type != EfiConventionalMemory && desc->type != EfiBootServicesCode &&
            desc->type != EfiBootServicesData) {
            ptr += boot->descriptor_size;
            continue;
        }
        if (region_end > max_end) {
            region_end = max_end;
        }
        if (region_end < start + want || region_end - want < start) {
            ptr += boot->descriptor_size;
            continue;
        }
        candidate = top_fit(start, region_end, want, kept, kept_count);
        if (candidate != 0 && candidate > best_base) {
            best_base = candidate;
        }
        ptr += boot->descriptor_size;
    }

    if (best_base == 0) {
        kfailure("inference reserve: no contiguous %uMiB block, disabled\n",
                 (unsigned int)(want >> 20));
        return;
    }

    active_ops->mark_used(best_base, best_base + want);
    inference_base = best_base;
    inference_size = want;
    ksuccess("inference reserve: base=%p size=%uMiB pinned, PMM will not hand out\n",
             (void *)best_base, (unsigned int)(want >> 20));
}

void init_pmm(harness_boot_info_t *boot) {
    const uint8_t *ptr;
    const uint8_t *end;
    uint64_t max_end = 0;
    uint64_t kernel_start;
    uint64_t kernel_end;
    uint64_t managed_pages;
    reserved_range_t kept[INFERENCE_MAX_RESERVED];
    uint64_t kept_count = 0;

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
    keep_range(kept, &kept_count, 0, PAGE_SIZE);

    /* Kernel image. */
    kernel_start = KERNEL_PHYS_BASE;
    kernel_end = page_align_up((uint64_t)(uintptr_t)__kernel_end);
    active_ops->mark_used(kernel_start, kernel_end);
    keep_range(kept, &kept_count, kernel_start, kernel_end);

    /* BootInfo fixed page. */
    active_ops->mark_used(HARNESS_BOOT_INFO_ADDR, HARNESS_BOOT_INFO_ADDR + PAGE_SIZE);
    keep_range(kept, &kept_count, HARNESS_BOOT_INFO_ADDR, HARNESS_BOOT_INFO_ADDR + PAGE_SIZE);

    /* AP trampoline page (SIPI vector); APs execute from here in real mode. */
    active_ops->mark_used(SMP_TRAMPOLINE_PHYS, SMP_TRAMPOLINE_PHYS + PAGE_SIZE);
    keep_range(kept, &kept_count, SMP_TRAMPOLINE_PHYS, SMP_TRAMPOLINE_PHYS + PAGE_SIZE);

    /* UEFI memory map + raw harness.cfg text (EfiLoaderData, reclaimed later
       only after parse_boot_config ran, which main() guarantees). */
    active_ops->mark_used(boot->memory_map, boot->memory_map + boot->memory_map_size);
    keep_range(kept, &kept_count, boot->memory_map, boot->memory_map + boot->memory_map_size);
    if (boot->config_addr != 0 && boot->config_size != 0) {
        active_ops->mark_used(boot->config_addr, boot->config_addr + boot->config_size);
        keep_range(kept, &kept_count, boot->config_addr,
                   boot->config_addr + boot->config_size);
    }

    carve_inference_reserve(boot, kept, kept_count, max_end);
    boot->inference_reserved_base = inference_base;
    boot->inference_reserved_size = inference_size;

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
