#include <kernel/memory/bitmap.h>
#include <kernel/memory/pmm.h>
#include <kernel/memory/pmm_allocator.h>

/* Identity map covers 4GiB; 1 bit per 4KiB page = 128KiB static storage. */
#define BITMAP_MAX_PHYS 0x100000000ULL
#define BITMAP_MAX_PAGES (BITMAP_MAX_PHYS / PAGE_SIZE)
#define BITMAP_BYTES (BITMAP_MAX_PAGES / 8)

/* 1 = used, 0 = free. */
static uint8_t page_bitmap_storage[BITMAP_BYTES];
static bitmap_t page_bitmap;
static uint64_t managed_pages;
static uint64_t nr_free_pages;

static uint64_t page_align_up(uint64_t addr) {
    return (addr + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static uint64_t page_align_down(uint64_t addr) {
    return addr & ~(PAGE_SIZE - 1);
}

static int bitmap_allocator_init(uint64_t pages) {
    if (pages == 0 || pages > BITMAP_MAX_PAGES) {
        return -1;
    }

    bitmap_init(&page_bitmap, page_bitmap_storage, BITMAP_MAX_PAGES);
    /* Start all-used; init_pmm opens the usable ranges. */
    bitmap_set_all(&page_bitmap, 1);
    nr_free_pages = 0;
    managed_pages = pages;
    page_bitmap.size = pages;
    return 0;
}

static void bitmap_mark_used(uint64_t start, uint64_t end) {
    uint64_t page;
    uint64_t first = page_align_down(start) / PAGE_SIZE;
    uint64_t last = page_align_up(end) / PAGE_SIZE;

    if (last > managed_pages) {
        last = managed_pages;
    }
    for (page = first; page < last; page++) {
        if (!bitmap_test(&page_bitmap, page)) {
            bitmap_set(&page_bitmap, page);
            if (nr_free_pages > 0) {
                nr_free_pages--;
            }
        }
    }
}

static void bitmap_mark_free(uint64_t start, uint64_t end) {
    uint64_t page;
    uint64_t first = page_align_up(start) / PAGE_SIZE;
    uint64_t last = page_align_down(end) / PAGE_SIZE;

    if (last > managed_pages) {
        last = managed_pages;
    }
    for (page = first; page < last; page++) {
        if (bitmap_test(&page_bitmap, page)) {
            bitmap_clear(&page_bitmap, page);
            nr_free_pages++;
        }
    }
}

static uint64_t bitmap_alloc_page(void) {
    uint64_t page = bitmap_find_first_clear(&page_bitmap);

    if (page == (uint64_t)-1 || page >= managed_pages) {
        return PMM_INVALID_ADDR;
    }
    bitmap_set(&page_bitmap, page);
    nr_free_pages--;
    return page * PAGE_SIZE;
}

static void bitmap_free_page(uint64_t addr) {
    uint64_t page = addr / PAGE_SIZE;

    if (page < managed_pages && bitmap_test(&page_bitmap, page)) {
        bitmap_clear(&page_bitmap, page);
        nr_free_pages++;
    }
}

static uint64_t bitmap_alloc_pages(uint64_t n) {
    uint64_t page;
    uint64_t run;
    uint64_t i;

    if (n == 0 || n > managed_pages) {
        return PMM_INVALID_ADDR;
    }
    for (page = 0; page + n <= managed_pages; page++) {
        for (run = 0; run < n; run++) {
            if (bitmap_test(&page_bitmap, page + run)) {
                break;
            }
        }
        if (run == n) {
            for (i = 0; i < n; i++) {
                bitmap_set(&page_bitmap, page + i);
            }
            nr_free_pages -= n;
            return page * PAGE_SIZE;
        }
        page += run;
    }
    return PMM_INVALID_ADDR;
}

static void bitmap_free_range(uint64_t addr, uint64_t n) {
    uint64_t first = addr / PAGE_SIZE;
    uint64_t i;

    for (i = 0; i < n && first + i < managed_pages; i++) {
        if (bitmap_test(&page_bitmap, first + i)) {
            bitmap_clear(&page_bitmap, first + i);
            nr_free_pages++;
        }
    }
}

static uint64_t bitmap_total_pages(void) {
    return managed_pages;
}

static uint64_t bitmap_free_pages_count(void) {
    return nr_free_pages;
}

const pmm_allocator_ops_t pmm_allocator_bitmap_ops = {
    "bitmap",
    bitmap_allocator_init,
    bitmap_mark_used,
    bitmap_mark_free,
    bitmap_alloc_page,
    bitmap_free_page,
    bitmap_alloc_pages,
    bitmap_free_range,
    bitmap_total_pages,
    bitmap_free_pages_count,
};
