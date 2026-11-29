# harness-os — AI-Native OS

从头开始的 AI 原生操作系统实验项目。设计原则：**把所有可利用资源优先倾斜给本地模型推理引擎和智能体服务**。

传统 OS 把进程/文件作为一等公民；harness-os 把 `inference`（推理引擎）和 `agent`（智能体服务）作为一等公民，内核只保留最必要的机制：内存、调度、IPC、驱动。

## 目录结构

```
harness-os/
  edk2/                 # UEFI 固件 + bootloader（从 csos-v2-teach 搬运，排除 Build/）
  src/
    kernel/             # 最小内核：内存 / 调度 / IPC
    inference/          # 本地模型推理引擎（最高优先级资源保障）
    agent/              # 智能体运行时 / 服务框架
    inc/                # 公共头文件（kernel + inference + agent 共享 ABI）
  qemu/
    hda-contents/       # UEFI 启动盘内容（BOOTX64.EFI, kernel.elf…）
  docs/
    ARCH.md             # 架构说明：为什么资源向推理/智能体倾斜
  Makefile
```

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
3. [ ] IDT / APIC / 定时器与调度器
4. [ ] 物理内存管理器与推理内存预留
5. [ ] 推理引擎：模型加载器 + KV-Cache 常驻内存
6. [ ] Agent ABI：system call `infer`, `embed`, `act`
