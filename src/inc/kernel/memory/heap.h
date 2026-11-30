#ifndef HARNESS_MEMORY_HEAP_H
#define HARNESS_MEMORY_HEAP_H

#include <stddef.h>

/* Call after init_vmm; grabs pages from PMM and manages them as a
   first-fit free list. */
void init_heap(void);

/* 16-byte aligned payload; NULL on failure (including size == 0). */
void *kmalloc(size_t size);

/* NULL-safe; invalid pointers are reported and ignored. */
void kfree(void *ptr);

#endif /* HARNESS_MEMORY_HEAP_H */
