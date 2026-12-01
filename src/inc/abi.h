#ifndef HARNESS_ABI_H
#define HARNESS_ABI_H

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

/* AI services. */
#define SYS_INFER 0x100 /* infer(prompt_buf, len) -> token stream */
#define SYS_EMBED 0x101 /* embed(buf) -> vector */
#define SYS_ACT 0x102   /* agent action dispatch */

/* 推理内存预留标记：mlock，不换出 */
#define MEM_INFERENCE_RESERVED 0x1

#endif /* HARNESS_ABI_H */
