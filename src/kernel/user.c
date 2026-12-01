#include <kernel/memory/pmm.h>
#include <kernel/memory/vmm.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/user.h>

/* Flat ring-3 image embedded by user_blob.S (.incbin). */
extern const uint8_t user_blob_start[];
extern const uint8_t user_blob_end[];

int user_range_ok(uint64_t va, uint64_t len) {
    if (len == 0) {
        return 1;
    }
    if (va < USER_IMAGE_BASE) {
        return 0;
    }
    if (va + len < va) {
        return 0;
    }
    if (va + len > USER_IMAGE_END) {
        return 0;
    }
    return 1;
}

static void zero_page(void *page) {
    uint8_t *p = (uint8_t *)page;
    uint64_t i;

    for (i = 0; i < PAGE_SIZE; i++) {
        p[i] = 0;
    }
}

void user_spawn_demo(void) {
    uint64_t *pml4;
    uint64_t blob_size;
    uint64_t pages;
    uint64_t stack_page;
    task_t *t;
    uint64_t i;

    pml4 = vmm_new_user_pml4(USER_IMAGE_BASE, USER_IMAGE_END);
    if (pml4 == 0) {
        kfailure("user: address space alloc failed\n");
        return;
    }

    blob_size = (uint64_t)(user_blob_end - user_blob_start);
    pages = (blob_size + PAGE_SIZE - 1) / PAGE_SIZE;
    for (i = 0; i < pages; i++) {
        uint64_t phys = alloc_page();
        uint8_t *dst;
        uint64_t off = i * PAGE_SIZE;
        uint64_t chunk = blob_size - off;
        uint64_t j;

        if (phys == PMM_INVALID_ADDR) {
            kfailure("user: image page %u alloc failed\n", (unsigned)i);
            return;
        }
        dst = (uint8_t *)(uintptr_t)phys;
        zero_page(dst);
        if (chunk > PAGE_SIZE) {
            chunk = PAGE_SIZE;
        }
        for (j = 0; j < chunk; j++) {
            dst[j] = user_blob_start[off + j];
        }
        if (map_page_in(pml4, USER_IMAGE_BASE + off, phys,
                        PTE_PRESENT | PTE_USER) != 0) {
            kfailure("user: image map failed at 0x%p\n",
                     (void *)(uintptr_t)(USER_IMAGE_BASE + off));
            return;
        }
    }

    stack_page = alloc_page();
    if (stack_page == PMM_INVALID_ADDR) {
        kfailure("user: stack page alloc failed\n");
        return;
    }
    zero_page((void *)(uintptr_t)stack_page);
    if (map_page_in(pml4, USER_STACK_VADDR, stack_page,
                    PTE_PRESENT | PTE_WRITABLE | PTE_USER) != 0) {
        kfailure("user: stack map failed\n");
        return;
    }

    t = task_create_user(USER_IMAGE_BASE, USER_STACK_TOP - 8, pml4, "ring3-demo");
    if (t == 0) {
        kfailure("user: task_create_user failed\n");
        return;
    }

    ksuccess("user: pid=%u ring3 rip=0x%p rsp=0x%p\n", (unsigned)t->pid,
             (void *)(uintptr_t)USER_IMAGE_BASE,
             (void *)(uintptr_t)(USER_STACK_TOP - 8));
}
