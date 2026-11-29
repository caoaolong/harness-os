# harness-os 架构：资源向推理引擎和智能体倾斜

## 1. 目标

做 AI 原生 OS：本地模型推理是系统核心负载，不是普通应用。
所有设计向两个目标倾斜：

- `inference/`：本地推理引擎。模型权重 / KV-Cache 常驻内存，算力预留，不被普通任务挤占。
- `agent/`：智能体服务。`perceive -> infer -> act` 闭环是一等系统调用。

## 2. 分层

```
UEFI (edk2 OVMF + EfiBoot.efi)
  └─ kernel (最小机制：pmm/vmm, 调度, IPC, 驱动)
       ├─ inference service（常驻，最高优先级，mlock + 预留 CPU/内存）
       └─ agent runtime（多智能体，基于 inference ABI 编排工具/记忆）
```

内核不做策略：模型调度、记忆管理、工具调用全部上移到 `inference` + `agent`。

## 3. 资源倾斜规则

1. 内存：boot 时预留 `inference_reserved` 区，KV-Cache / 权重 mlock，不换出。
2. 调度：推理任务为实时类，普通任务只能用剩余时间片。
3. IPC：`infer/embed/act` 为快速系统调用，零拷贝共享 tensor buffer。
4. 启动顺序：`kernel -> inference -> agent -> shell/其他`。

## 4. 当前状态

- edk2 基座已从 `csos-v2-teach/edk2` 搬运，仅自研 `HarneessPkg` 纳入版本控制。
- `HarneessPkg/HarnessBoot` 已接管 UEFI 启动：加载 ELF64、传递 BootInfo、退出 Boot Services。
- 内核已进入并验证 x86-64 长模式：独立 GDT、64 KiB 栈、四级页表恒等映射前 4 GiB、COM1 串口输出。
- 当前中断保持关闭；下一步建立 IDT、物理内存管理和推理常驻区。
