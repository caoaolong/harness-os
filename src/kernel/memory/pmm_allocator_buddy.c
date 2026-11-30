#include <kernel/memory/pmm.h>
#include <kernel/memory/pmm_allocator.h>

/* Binary buddy over [0, 4GiB): order o blocks hold 2^o pages.
 *
 * Per-page state byte: 0..20 = free block head of that order,
 * 0x80|o = allocated block head of order o, 0xFF = interior/unmanaged.
 * Free blocks carry an intrusive doubly linked list in their first
 * 16 bytes (next @+0, prev @+8, values are pfn+1 with 0 = null).
 * Freeing splits intersecting allocated blocks to singles first, so
 * free_pages() accepts the same (addr, n) it got from alloc_pages().
 */
#define BUDDY_MAX_ORDER 20
#define BUDDY_ORDERS (BUDDY_MAX_ORDER + 1)
#define BUDDY_MAX_PAGES (1ULL << BUDDY_MAX_ORDER)

#define BUDDY_STATE_ALLOCATED 0x80u
#define BUDDY_STATE_NONE 0xFFu

#define LINK_NEXT 0
#define LINK_PREV 8

static uint8_t page_state[BUDDY_MAX_PAGES];
static uint64_t free_head[BUDDY_ORDERS];
static uint64_t managed_pages;
static uint64_t nr_free_pages;

static uint64_t page_align_up(uint64_t addr) {
    return (addr + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static uint64_t page_align_down(uint64_t addr) {
    return addr & ~(PAGE_SIZE - 1);
}

static uint64_t link_get(uint64_t pfn, uint64_t off) {
    return *(const volatile uint64_t *)(pfn * PAGE_SIZE + off);
}

static void link_set(uint64_t pfn, uint64_t off, uint64_t value) {
    *(volatile uint64_t *)(pfn * PAGE_SIZE + off) = value;
}

static uint64_t ceil_order(uint64_t n) {
    uint64_t order = 0;

    while ((1ULL << order) < n) {
        order++;
    }
    return order;
}

static uint64_t align_order(uint64_t pfn) {
    uint64_t order = 0;

    if (pfn == 0) {
        return BUDDY_MAX_ORDER;
    }
    while (order < BUDDY_MAX_ORDER && (pfn & ((1ULL << (order + 1)) - 1)) == 0) {
        order++;
    }
    return order;
}

static void insert_free(uint64_t order, uint64_t pfn) {
    uint64_t head = free_head[order];

    page_state[pfn] = (uint8_t)order;
    link_set(pfn, LINK_NEXT, head);
    link_set(pfn, LINK_PREV, 0);
    if (head != 0) {
        link_set(head - 1, LINK_PREV, pfn + 1);
    }
    free_head[order] = pfn + 1;
    nr_free_pages += 1ULL << order;
}

static void unlink_free(uint64_t order, uint64_t pfn) {
    uint64_t next = link_get(pfn, LINK_NEXT);
    uint64_t prev = link_get(pfn, LINK_PREV);

    if (prev != 0) {
        link_set(prev - 1, LINK_NEXT, next);
    } else {
        free_head[order] = next;
    }
    if (next != 0) {
        link_set(next - 1, LINK_PREV, prev);
    }
    page_state[pfn] = BUDDY_STATE_NONE;
    nr_free_pages -= 1ULL << order;
}

/* Split the free block containing pfn down to a single page.
   Returns 1 with pfn isolated (still counted out of nr_free). */
static int isolate_to_single(uint64_t pfn) {
    uint64_t order;
    uint64_t base;

    for (order = BUDDY_MAX_ORDER;; order--) {
        base = pfn & ~((1ULL << order) - 1);
        if (page_state[base] == (uint8_t)order) {
            break;
        }
        if (order == 0) {
            return 0;
        }
    }

    unlink_free(order, base);
    while (order > 0) {
        uint64_t half;

        order--;
        half = 1ULL << order;
        if (pfn < base + half) {
            insert_free(order, base + half);
        } else {
            insert_free(order, base);
            base += half;
        }
    }
    return base == pfn;
}

/* Free one allocated order-0 page with buddy coalescing. */
static void free_single(uint64_t pfn) {
    uint64_t order = 0;
    uint64_t buddy;

    page_state[pfn] = BUDDY_STATE_NONE;
    while (order < BUDDY_MAX_ORDER) {
        buddy = pfn ^ (1ULL << order);
        if (buddy >= managed_pages || page_state[buddy] != (uint8_t)order) {
            break;
        }
        unlink_free(order, buddy);
        if (buddy < pfn) {
            pfn = buddy;
        }
        order++;
    }
    insert_free(order, pfn);
}

static int buddy_allocator_init(uint64_t pages) {
    uint64_t i;

    if (pages == 0 || pages > BUDDY_MAX_PAGES) {
        return -1;
    }
    for (i = 0; i < BUDDY_MAX_PAGES; i++) {
        page_state[i] = BUDDY_STATE_NONE;
    }
    for (i = 0; i < BUDDY_ORDERS; i++) {
        free_head[i] = 0;
    }
    managed_pages = pages;
    nr_free_pages = 0;
    return 0;
}

static int range_clear(uint64_t first, uint64_t n) {
    uint64_t i;

    for (i = 0; i < n; i++) {
        if (page_state[first + i] != BUDDY_STATE_NONE) {
            return 0;
        }
    }
    return 1;
}

static void buddy_mark_free(uint64_t start, uint64_t end) {
    uint64_t first = page_align_up(start) / PAGE_SIZE;
    uint64_t last = page_align_down(end) / PAGE_SIZE;

    if (last > managed_pages) {
        last = managed_pages;
    }
    while (first < last) {
        uint64_t remain = last - first;
        uint64_t order = align_order(first);

        while ((1ULL << order) > remain) {
            order--;
        }
        if (order > BUDDY_MAX_ORDER) {
            order = BUDDY_MAX_ORDER;
        }
        while (order > 0 && !range_clear(first, 1ULL << order)) {
            order--;
        }
        if (!range_clear(first, 1ULL << order)) {
            first++;
            continue;
        }
        insert_free(order, first);
        first += 1ULL << order;
    }
}

static void buddy_mark_used(uint64_t start, uint64_t end) {
    uint64_t first = page_align_down(start) / PAGE_SIZE;
    uint64_t last = page_align_up(end) / PAGE_SIZE;
    uint64_t pfn;

    if (last > managed_pages) {
        last = managed_pages;
    }
    for (pfn = first; pfn < last; pfn++) {
        uint8_t st = page_state[pfn];

        /* Allocated heads carry 0x80|order; 0xFF means interior of a free
           block (or unmanaged) and must still go through isolate. */
        if (st != BUDDY_STATE_NONE && (st & BUDDY_STATE_ALLOCATED) != 0) {
            continue;
        }
        if (st <= BUDDY_MAX_ORDER || st == BUDDY_STATE_NONE) {
            if (isolate_to_single(pfn)) {
                page_state[pfn] = BUDDY_STATE_ALLOCATED;
            }
        }
    }
}

static uint64_t buddy_pop_head(uint64_t order) {
    uint64_t head = free_head[order];

    if (head == 0) {
        return (uint64_t)-1;
    }
    unlink_free(order, head - 1);
    return head - 1;
}

static uint64_t buddy_alloc_pages(uint64_t n) {
    uint64_t order;
    uint64_t found;
    uint64_t pfn;

    if (n == 0) {
        return PMM_INVALID_ADDR;
    }
    order = ceil_order(n);
    if (order > BUDDY_MAX_ORDER) {
        return PMM_INVALID_ADDR;
    }
    for (found = order; found <= BUDDY_MAX_ORDER; found++) {
        if (free_head[found] != 0) {
            break;
        }
    }
    if (found > BUDDY_MAX_ORDER) {
        return PMM_INVALID_ADDR;
    }
    pfn = buddy_pop_head(found);
    while (found > order) {
        found--;
        insert_free(found, pfn + (1ULL << found));
    }
    page_state[pfn] = (uint8_t)(BUDDY_STATE_ALLOCATED | order);
    return pfn * PAGE_SIZE;
}

static uint64_t buddy_alloc_page(void) {
    return buddy_alloc_pages(1);
}

static void buddy_free_one(uint64_t pfn) {
    if (pfn < managed_pages && page_state[pfn] == BUDDY_STATE_ALLOCATED) {
        free_single(pfn);
    }
}

static void buddy_free_pages(uint64_t addr, uint64_t n) {
    uint64_t s = addr / PAGE_SIZE;
    uint64_t e = s + n;
    uint64_t pfn;

    if (e > managed_pages) {
        e = managed_pages;
    }
    pfn = s;
    while (pfn < e) {
        uint8_t st = page_state[pfn];

        if (st == BUDDY_STATE_ALLOCATED) {
            free_single(pfn);
            pfn++;
            continue;
        }
        if (st <= BUDDY_MAX_ORDER) {
            pfn++; /* already free */
            continue;
        }
        if ((st & BUDDY_STATE_ALLOCATED) != 0 &&
            (st & ~BUDDY_STATE_ALLOCATED) <= BUDDY_MAX_ORDER) {
            /* Allocated block head: split to singles, free the covered ones. */
            uint64_t o = (uint64_t)(st & ~BUDDY_STATE_ALLOCATED);
            uint64_t base = pfn & ~((1ULL << o) - 1);
            uint64_t i;

            for (i = 0; i < (1ULL << o); i++) {
                page_state[base + i] = BUDDY_STATE_ALLOCATED;
            }
            for (i = 0; i < (1ULL << o); i++) {
                uint64_t q = base + i;

                if (q >= s && q < e) {
                    free_single(q);
                }
            }
            pfn = base + (1ULL << o);
            continue;
        }
        {
            /* 0xFF: interior of a free block (already free, skip), interior
               of an allocated block (split it, free covered singles), or
               unmanaged (skip). */
            uint64_t o;
            int in_free = 0;
            int split = 0;

            for (o = BUDDY_MAX_ORDER; o >= 1; o--) {
                uint64_t base = pfn & ~((1ULL << o) - 1);

                if (page_state[base] == (uint8_t)o) {
                    in_free = 1;
                    break;
                }
            }
            if (!in_free) {
                for (o = BUDDY_MAX_ORDER; o >= 1; o--) {
                    uint64_t base = pfn & ~((1ULL << o) - 1);
                    uint64_t i;

                    if (page_state[base] !=
                        (uint8_t)(BUDDY_STATE_ALLOCATED | o)) {
                        continue;
                    }
                    for (i = 0; i < (1ULL << o); i++) {
                        page_state[base + i] = BUDDY_STATE_ALLOCATED;
                    }
                    for (i = 0; i < (1ULL << o); i++) {
                        uint64_t q = base + i;

                        if (q >= s && q < e) {
                            free_single(q);
                        }
                    }
                    pfn = base + (1ULL << o);
                    split = 1;
                    break;
                }
            }
            if (!split) {
                pfn++;
            }
        }
    }
}

static void buddy_free_page(uint64_t addr) {
    buddy_free_one(addr / PAGE_SIZE);
}

static void buddy_free_range(uint64_t addr, uint64_t n) {
    buddy_free_pages(addr, n);
}

static uint64_t buddy_total_pages(void) {
    return managed_pages;
}

static uint64_t buddy_free_pages_count(void) {
    return nr_free_pages;
}

const pmm_allocator_ops_t pmm_allocator_buddy_ops = {
    "buddy",
    buddy_allocator_init,
    buddy_mark_used,
    buddy_mark_free,
    buddy_alloc_page,
    buddy_free_page,
    buddy_alloc_pages,
    buddy_free_range,
    buddy_total_pages,
    buddy_free_pages_count,
};
