#ifndef HARNESS_ABI_H
#define HARNESS_ABI_H

#include <stdint.h>

// harness-os 公共 ABI：kernel / user / inference / agent 共享
// 资源倾斜：推理和智能体是一等公民

/* int 0x80: DPL3 trap gate. rax = number, rdi/rsi/rdx = args. */
#define SYSCALL_VECTOR 0x80

/* Base system calls. */
#define SYS_WRITE 1
#define SYS_EXIT 2
#define SYS_YIELD 3
#define SYS_READ 4
#define SYS_GETPID 5
#define SYS_UPTIME 6
#define SYS_PS 7
#define SYS_CLEAR 8
#define SYS_MEMINFO 9 /* meminfo(rsi = harness_meminfo_t *) */

/* AI services. */
#define SYS_INFER 0x100 /* infer(prompt_buf, len) -> token stream */
#define SYS_EMBED 0x101 /* embed(buf) -> vector */
#define SYS_ACT 0x102   /* agent action dispatch */

/* 推理内存预留标记：mlock，不换出 */
#define MEM_INFERENCE_RESERVED 0x1

/* SYS_MEMINFO payload. 所有字段为字节/页数，避免用户态再换算位宽。 */
typedef struct harness_meminfo {
    uint64_t total_pages;
    uint64_t free_pages;
    uint64_t page_size;
    uint64_t inference_base;
    uint64_t inference_size;
} harness_meminfo_t;

#endif /* HARNESS_ABI_H */
