#include <kernel/gdt.h>
#include <kernel/idt.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/syscall.h>
#include <kernel/uaccess.h>
#include <kernel/user.h>

extern void isr_syscall(void);

void init_syscall(void) {
    set_interrupt_gate(SYSCALL_VECTOR, (uint64_t)(uintptr_t)isr_syscall,
                       KERNEL_CODE_SEG,
                       GATE_ATTR_P | GATE_ATTR_DPL3 | GATE_TYPE_TRAP);
    ksuccess("syscall: int 0x80 DPL3 trap gate ready\n");
}

uint64_t handler_syscall(exception_frame_t *frame) {
    task_t *cur = sched_current();
    uint64_t num = frame->rax;

    switch (num) {
    case SYS_WRITE: {
        char buf[256];
        uint64_t len = frame->rdx;

        if (len > sizeof(buf) - 1) {
            len = sizeof(buf) - 1;
        }
        if (copy_from_user(buf, (const void *)(uintptr_t)frame->rsi, len) != 0) {
            frame->rax = (uint64_t)-1;
            break;
        }
        buf[len] = '\0';
        kprintf("%s", buf);
        frame->rax = len;
        break;
    }
    case SYS_YIELD:
        return schedule_from_irq(frame);
    case SYS_EXIT:
        if (cur != 0) {
            ksuccess("user: pid=%u exit(%u)\n", (unsigned)cur->pid,
                     (unsigned)frame->rdi);
            /* TODO: reap the task and free its PML4 + kernel stack. */
            cur->state = TASK_DONE;
        }
        return schedule_from_irq(frame);
    default:
        kfailure("user: pid=%u bad syscall %u\n",
                 cur != 0 ? (unsigned)cur->pid : 0u, (unsigned)num);
        frame->rax = (uint64_t)-1;
        break;
    }
    return (uint64_t)(uintptr_t)frame;
}
