#ifndef HARNESS_SPINLOCK_H
#define HARNESS_SPINLOCK_H

#include <stdint.h>

#include <kernel/cpu.h>

typedef struct spinlock {
    volatile uint32_t locked;
} spinlock_t;

#define SPINLOCK_INIT { 0 }

static inline uint64_t spin_lock_irqsave(spinlock_t *lock) {
    uint64_t flags;

    __asm__ volatile("pushfq\n\tpop %0" : "=r"(flags) : : "memory");
    __asm__ volatile("cli" ::: "memory");
    while (__sync_lock_test_and_set(&lock->locked, 1) != 0) {
        cpu_pause();
    }
    return flags;
}

static inline void spin_unlock_irqrestore(spinlock_t *lock, uint64_t flags) {
    __sync_lock_release(&lock->locked);
    if (flags & (1u << 9)) {
        __asm__ volatile("sti" ::: "memory");
    }
}

static inline void spin_lock(spinlock_t *lock) {
    while (__sync_lock_test_and_set(&lock->locked, 1) != 0) {
        cpu_pause();
    }
}

static inline void spin_unlock(spinlock_t *lock) {
    __sync_lock_release(&lock->locked);
}

#endif /* HARNESS_SPINLOCK_H */
