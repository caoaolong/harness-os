#ifndef HARNESS_MEMORY_PMM_ALLOCATOR_H
#define HARNESS_MEMORY_PMM_ALLOCATOR_H

#include <stdint.h>
#include <stddef.h>

/* Physical page allocator backend interface. */

typedef struct pmm_allocator_ops {
    const char *name;

    /* Bring up the backend; managed_pages is the pages PMM manages. */
    int (*init)(uint64_t managed_pages);

    /* Mark physical [start, end) ranges during init_pmm. */
    void (*mark_used)(uint64_t start, uint64_t end);
    void (*mark_free)(uint64_t start, uint64_t end);

    uint64_t (*alloc_page)(void);
    void (*free_page)(uint64_t page);

    /* Contiguous alloc/free, n >= 1; failure returns PMM_INVALID_ADDR. */
    uint64_t (*alloc_pages)(uint64_t n);
    void (*free_range)(uint64_t page, uint64_t n);

    uint64_t (*total_pages)(void);
    uint64_t (*free_pages)(void);
} pmm_allocator_ops_t;

/* Active backend; buddy unless pmm_allocator_set() picked another. */
const pmm_allocator_ops_t *pmm_allocator_current(void);

/* Switch backend; must be called before init_pmm. */
void pmm_allocator_set(const pmm_allocator_ops_t *ops);

#endif /* HARNESS_MEMORY_PMM_ALLOCATOR_H */
