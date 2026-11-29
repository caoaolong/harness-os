#ifndef HARNESS_ABI_H
#define HARNESS_ABI_H
// harness-os 公共 ABI：kernel / inference / agent 共享
// 资源倾斜：推理和智能体是一等公民

#define SYS_INFER  0x100  // infer(prompt_buf, len) -> token stream
#define SYS_EMBED  0x101  // embed(buf) -> vector
#define SYS_ACT    0x102  // agent action dispatch

// 推理内存预留标记：mlock，不换出
#define MEM_INFERENCE_RESERVED 0x1

#endif /* HARNESS_ABI_H */
