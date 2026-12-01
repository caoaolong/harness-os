#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/sched.h>
#include <kernel/uaccess.h>
#include <kernel/user.h>

static uint64_t *current_root(void) {
    task_t *t = sched_current();

    if (t != 0 && t->pml4 != 0) {
        return t->pml4;
    }
    return vmm_active_pml4();
}

int copy_from_user(void *dst, const void *usrc, uint64_t len) {
    uint64_t *root = current_root();
    uint8_t *d = (uint8_t *)dst;
    uint64_t va = (uint64_t)(uintptr_t)usrc;

    if (!user_range_ok(va, len)) {
        return -1;
    }
    while (len != 0) {
        uint64_t pa;
        uint64_t off = va & (PAGE_SIZE - 1);
        uint64_t chunk = PAGE_SIZE - off;
        const uint8_t *s;
        uint64_t i;

        if (chunk > len) {
            chunk = len;
        }
        if (translate_page_in(root, va, &pa) != 0) {
            return -1;
        }
        s = (const uint8_t *)(uintptr_t)pa;
        for (i = 0; i < chunk; i++) {
            d[i] = s[i];
        }
        d += chunk;
        va += chunk;
        len -= chunk;
    }
    return 0;
}

int copy_to_user(void *udst, const void *src, uint64_t len) {
    uint64_t *root = current_root();
    const uint8_t *s = (const uint8_t *)src;
    uint64_t va = (uint64_t)(uintptr_t)udst;

    if (!user_range_ok(va, len)) {
        return -1;
    }
    while (len != 0) {
        uint64_t pa;
        uint64_t off = va & (PAGE_SIZE - 1);
        uint64_t chunk = PAGE_SIZE - off;
        uint8_t *d;
        uint64_t i;

        if (chunk > len) {
            chunk = len;
        }
        if (translate_page_in(root, va, &pa) != 0) {
            return -1;
        }
        d = (uint8_t *)(uintptr_t)pa;
        for (i = 0; i < chunk; i++) {
            d[i] = s[i];
        }
        s += chunk;
        va += chunk;
        len -= chunk;
    }
    return 0;
}
