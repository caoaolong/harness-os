#ifndef HARNESS_SYSCALL_H
#define HARNESS_SYSCALL_H

#include <stdint.h>

#include <abi.h>
#include <kernel/idt.h>

void init_syscall(void);

/* Returns the frame to resume (same frame, or the next task after
   exit/yield reschedules). */
uint64_t handler_syscall(exception_frame_t *frame);

#endif /* HARNESS_SYSCALL_H */
