# harness-os 架构说明

## 1. 为什么存在

传统 OS 把「进程」和「文件」当一等公民，AI 只是跑在上面的一堆用户态库。
harness-os 反过来：**`inference`（本地推理引擎）和 `agent`（智能体服务）是内核态
一等公民**，进程、文件、shell 都退化成服务它们的手段。

内核因此只保留四个机制：

| 机制 | 现状 |
|---|---|
| 内存 | PMM（buddy/bitmap 双后端）+ 4KiB 分页 + 内核堆 + **推理预留区** |
| 调度 | 每 CPU 运行队列、抢占式 RR、sleep 链表、僵尸回收 |
| IPC | 系统调用 `int 0x80`（`SYS_*`），`SYS_INFER/EMBED/ACT` 已定义待实现 |
| 驱动 | GOP 帧缓冲、COM1、PS/2 键盘、PIT/APIC timer、LAPIC/IOAPIC、ACPI |

文件系统、动态链接、POSIX 兼容性都不在路线上。

## 2. 内存：把最大的一块连续 RAM 先钉死

启动时 `harness.cfg` 里的 `inference_reserve`（默认 `256M`）会让 PMM 从**最高的
可用连续块**里切出一段，标记为已占用并记进 `inference_reserve_base()/size()`，
此后任何 `alloc_page()` 都不会拿到它；BootInfo 也会回写这两个值。

- 现阶段这块内存的状态是「已预留、未使用」，`mem` 命令能看到它的地址与大小。
- M2 会在它上面实现 arena 分配器（对齐 bump + free list + 用量统计），
  让权重与 KV-Cache 直接落在物理连续、永不换出的页上——这台机器上没有 swap，
  “mlock” 是结构性成立而不是靠 flag。
- 预算参考：512MiB 机器上 PMM 管 130780 页（约 511MiB），
  切掉 256MiB 后内核+用户态仍有约 247MiB 空闲，跑玩具模型足够。

`pmm=buddy` / `pmm=bitmap` 可切换后端；两者都实现同一组 `pmm_allocator_ops_t`，
切换只影响外部碎片行为，不影响预留区语义。

## 3. 调度：先把「能跑、能退、能回收」做对

- 每个 CPU 一条运行队列 + 一个 idle 任务；`pick_cpu()` 建任务时轮转分配。
- `int 0x80` 的 `SYS_YIELD`、`int 34` 的 `sched_yield`、定时器 tick 都走
  `schedule_from_irq`，因此上下文切换永远发生在完整保存的异常帧上。
- 睡眠任务挂在全局链表上，由 tick 唤醒并回自己的运行队列。
- 任务置 `TASK_DONE` 后由切换路径挂到僵尸链表，**只有在 CR3 已离开它的页表之后**
  才允许回收；实际释放发生在 idle 循环（`sched_reap_zombies`），
  此时栈、FPU 区、页表、`task_t` 都不再被任何 CPU 引用。

尚未做：优先级/权重、CPU 亲和（`task_create_on` 已提供最小能力）、
时间片统计。M5 会给 inference 一个高优先级类，这才是“资源倾斜”的可验证形态。

## 4. 用户态：固定窗口，先跑通再加功能

- 每个用户进程一个 PML4：内核半区原样共享，用户半区用私有 PD 罩住
  一个 2MiB 固定窗口（`USER_IMAGE_BASE = 0x4000000000`）。
- ring-3 镜像是单段扁平 blob（`user_blob.S` 用 `.incbin` 嵌进内核），
  没有 libc、没有动态链接；`.data/.bss` 靠整窗映射零页兜底。
- `copy_from_user/copy_to_user` 校验范围并逐页翻译，内核不直接解引用用户指针。
- 进程退出：`SYS_EXIT` -> 僵尸 -> `vmm_free_user_pml4` 逐级释放
  （用户页、PT、私有 PD、克隆的 PDPT、PML4），`mem` 的空闲页数会回到基线。

## 5. 为什么先补 FPU/SSE

推理必然用浮点/SIMD。原实现只保存 15 个通用寄存器，CR0.TS/EM 与
CR4.OSFXSR 也没设置——任何 SSE 指令都会在任务切换后读到别人的寄存器内容。
M1 的做法是**急切切换**：不做 lazy FPU（不玩 CR0.TS + #NM），每次切换
`fxsave64`/`fxrstor64` 各 512 字节。代价是每次切换多约 1KiB 内存流量，
换来的是没有 #NM 处理路径、没有 “FPU owner” 状态机，正确性可以被一条自检覆盖。

AVX 未启用（需要 XSAVE + XCR0），M4 做向量化 kernel 时再补，届时切换区会扩到
XSAVE 格式并用 `xgetbv` 决定保存宽度。

## 6. 阶段划分与验收

| 阶段 | 内容 | 验收 |
|---|---|---|
| M1 ✅ | FPU/SSE 上下文、进程回收、`SYS_MEMINFO`+`mem`、文档 | 自检 PASS；`exit` 后 `reclaimed` 日志；`mem` 数字自洽 |
| M2 | 推理内存池：预留区上的 arena + 统计 + `SYS_INFER_MEM` 视图 | 分配/释放不越界、不落入 PMM、`mem` 显示 pinned 使用量 |
| M3 | 模型装载：BootInfo 追加 model payload，HarnessBoot 读 `\model.hmf`，HMF 头校验 | 校验和错误的模型被拒绝，权重完整拷进 arena |
| M4 | 计算内核：标量 int8 GEMM + RMSNorm + 单层 attention + KV-Cache，`SYS_INFER` 流式返回 | `infer <prompt>` 在 shell 里逐 token 出字 |
| M5 | Agent 运行时：`SYS_ACT` 闭环、常驻 agent 任务、调度优先级类 | `ps` 显示 class；推理线程在负载下仍拿到稳定时间片 |

## 7. 已知取舍

- **低 4GiB 身份映射**：内核指针 = 物理地址，简单但把可用 RAM 限制在 4GiB，
  且缺少 W^X / 页级保护。等推理要超过 4GiB 时再引入高半区映射。
- **单窗口用户态**：地址空间固定 2MiB，够跑 shell 和演示 agent，不足以跑多进程应用。
- **不做 lazy FPU**：切换成本固定但可预测；等 profile 出热点再优化。
- **没有文件系统**：模型与配置都通过引导器/`incbin` 进入内存。
- **没有自动化测试**：目前靠启动自检（FPU）+ 串口日志人工核对；M2 起建议加
  `make smoke`，把无头 QEMU + 日志断言固化下来。
