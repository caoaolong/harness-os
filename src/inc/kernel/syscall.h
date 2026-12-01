#ifndef HARNESS_SYSCALL_H
#define HARNESS_SYSCALL_H

#include <stdint.h>

#include <kernel/idt.h>

/* int 0x80: DPL3 trap gate. Hardware loads TSS.rsp0 atomically, so the
   kernel stack switch cannot be raced by an IRQ (unlike a software
   SYSCALL entry that has to switch stacks itself). */
#define SYSCALL_VECTOR 0x80

#define SYS_WRITE 1
#define SYS_EXIT 2
#define SYS_YIELD 3

void init_syscall(void);

/* Returns the frame to resume (same frame, or the next task after
   exit/yield reschedules). */
uint64_t handler_syscall(exception_frame_t *frame);

#endif /* HARNESS_SYSCALL_H */
