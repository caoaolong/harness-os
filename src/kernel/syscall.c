#include <kernel/fb.h>
#include <kernel/gdt.h>
#include <kernel/idt.h>
#include <kernel/kbd.h>
#include <kernel/memory/pmm.h>
#include <kernel/sched.h>
#include <kernel/serial.h>
#include <kernel/smp.h>
#include <kernel/syscall.h>
#include <kernel/timer.h>
#include <kernel/uaccess.h>
#include <kernel/user.h>

extern void isr_syscall(void);

void init_syscall(void) {
    set_interrupt_gate(SYSCALL_VECTOR, (uint64_t)(uintptr_t)isr_syscall,
                       KERNEL_CODE_SEG,
                       GATE_ATTR_P | GATE_ATTR_DPL3 | GATE_TYPE_TRAP);
    ksuccess("syscall: int 0x80 DPL3 trap gate ready\n");
}

static uint64_t sys_read(exception_frame_t *frame) {
    char kbuf[64];
    uint64_t len = frame->rdx;
    int fd = (int)frame->rdi;
    uint64_t n = 0;
    int c;

    if (fd != 0 || len == 0) {
        return (uint64_t)-1;
    }
    if (len > sizeof(kbuf)) {
        len = sizeof(kbuf);
    }

    /* Block until a key is available; the timer wakes us on the next tick. */
    for (;;) {
        c = kbd_getc();
        if (c >= 0) {
            break;
        }
        sched_sleep_jiffies(1);
    }
    kbuf[n++] = (char)c;
    while (n < len && (c = kbd_getc()) >= 0) {
        kbuf[n++] = (char)c;
    }

    if (copy_to_user((void *)(uintptr_t)frame->rsi, kbuf, n) != 0) {
        return (uint64_t)-1;
    }
    return n;
}

static void sys_ps(void) {
    uint32_t i;

    kprintf("PID CPU STATE NAME\n");
    for (i = 0; i < smp_cpu_count(); i++) {
        uint8_t ap = smp_cpu_apic_id(i);
        task_t *t = sched_task_on_cpu(ap);

        if (t != 0) {
            kprintf("%u  %u  %u  %s\n", (unsigned)t->pid, (unsigned)ap,
                    (unsigned)t->state, t->name);
        }
    }
    kprintf("uptime %ums\n", (unsigned)uptime_ms());
}

static void sys_meminfo(exception_frame_t *frame) {
    harness_meminfo_t info;

    info.total_pages = pmm_total_pages();
    info.free_pages = pmm_free_pages();
    info.page_size = PAGE_SIZE;
    info.inference_base = inference_reserve_base();
    info.inference_size = inference_reserve_size();

    if (copy_to_user((void *)(uintptr_t)frame->rsi, &info, sizeof(info)) != 0) {
        frame->rax = (uint64_t)-1;
        return;
    }
    frame->rax = 0;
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
    case SYS_READ:
        frame->rax = sys_read(frame);
        break;
    case SYS_YIELD:
        return schedule_from_irq(frame);
    case SYS_GETPID:
        frame->rax = cur != 0 ? (uint64_t)(unsigned)cur->pid : 0;
        break;
    case SYS_UPTIME:
        frame->rax = uptime_ms();
        break;
    case SYS_PS:
        sys_ps();
        frame->rax = 0;
        break;
    case SYS_CLEAR:
        fb_clear();
        serial_write("\033[2J\033[H");
        frame->rax = 0;
        break;
    case SYS_MEMINFO:
        sys_meminfo(frame);
        break;
    case SYS_EXIT:
        if (cur != 0) {
            ksuccess("user: pid=%u exit(%u)\n", (unsigned)cur->pid,
                     (unsigned)frame->rdi);
            /* The scheduler queues the task for reaping as soon as it has
               switched away; see sched_reap_zombies(). */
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
