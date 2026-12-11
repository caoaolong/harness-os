# harness-os — AI-Native OS

从头开始的 AI 原生操作系统实验项目。设计原则：**把所有可利用资源优先倾斜给本地模型推理引擎和智能体服务**。

传统 OS 把进程/文件作为一等公民；harness-os 把 `inference`（推理引擎）和 `agent`（智能体服务）作为一等公民，内核只保留最必要的机制：内存、调度、IPC、驱动。

## 目录结构

```
harness-os/
  edk2/                 # UEFI 固件 + bootloader（从 csos-v2-teach 搬运，排除 Build/）
  src/
    kernel/             # 最小内核：内存 / 调度 / IPC / 驱动 / FPU
    inference/          # 本地模型推理引擎（最高优先级资源保障）
    agent/              # 智能体运行时 / 服务框架
    user/               # ring-3 程序（当前是交互式 shell）
    inc/                # 公共头文件（kernel + user + inference + agent 共享 ABI）
  qemu/
    hda-contents/       # UEFI 启动盘内容（BOOTX64.EFI, kernel.elf, harness.cfg）
  docs/
    ARCH.md             # 架构说明：为什么资源向推理/智能体倾斜
    BOOT.md             # 引导链、BootInfo ABI、初始化顺序、系统调用与调试
  Makefile
```

## 当前状态（M1 完成）

- 内核：4 层分页、PMM（buddy/bitmap）、内核堆、PIC/PIT、ACPI/LAPIC/IOAPIC、
  SMP（4 核，每核运行队列）、抢占式调度、`int 0x80` 系统调用。
- 推理资源：`harness.cfg` 的 `inference_reserve=256M` 已真实从 PMM 切出并钉死。
- 用户态：ring-3 shell（`help echo uptime pid ps mem clear exit`）。
- 可靠性：每任务 512B FXSAVE 区 + 切换时 `fxsave64/fxrstor64`，启动自检验证不串值；
  `exit` 后地址空间、内核栈、FPU 区、task 全部回收。

## 环境要求（沿用 csos-v2-teach）

- MSVC VS2026, Cygwin GNU Make 4.4.1
- x86_64-elf-gcc 13.2.0, QEMU 9.1.91
- Python 3.6+（edk2 BaseTools 用）
- OVMF 本地产物：首次可运行 `make ovmf-build` 生成

## 快速开始

```bat
cd edk2
edksetup.bat
build -a X64 -t VS2026 -p HarneessPkg/HarneessPkg.dsc -b DEBUG
```

```sh
make qemu           # 带显示启动，CPU 冻结在入口等待 GDB，保持该终端运行再按 F5
```

UEFI 链：`OVMF.fd` -> `HarnessBoot.efi` -> `kernel.elf` -> 64 位内核入口 -> `inference` + `agent` 常驻服务。

长模式实现与验证说明见 [`docs/BOOT.md`](docs/BOOT.md)。

## 路线图

1. [x] edk2 基座搬运完成
2. [x] HarnessOS UEFI 引导程序与 x86-64 长模式内核入口
3. [x] IDT / APIC / 定时器与抢占式多核调度器
4. [x] 物理内存管理器与推理内存预留（buddy/bitmap 双后端）
5. [x] 用户态：ring-3 shell、`int 0x80`、FPU/SSE 上下文、进程与地址空间回收
6. [ ] 推理内存池：预留区上的 arena 分配器 + 用量统计（M2）
7. [ ] 推理引擎：模型装载通道 + HMF 模型格式 + KV-Cache 常驻（M3）
8. [ ] 计算内核：int8 GEMM / RMSNorm / attention，`SYS_INFER` 流式返回（M4）
9. [ ] Agent ABI：`SYS_ACT` 闭环 + 调度优先级类（M5）

阶段划分与验收标准见 [`docs/ARCH.md`](docs/ARCH.md)，启动链与 ABI 见
[`docs/BOOT.md`](docs/BOOT.md)。
