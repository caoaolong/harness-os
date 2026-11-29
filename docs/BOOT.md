# HarnessOS 启动与长模式

## 启动链

```
OVMF.fd
  -> EFI/BOOT/BOOTX64.EFI (HarneessPkg/HarnessBoot)
  -> \kernel.elf (ELF64, physical load addresses)
  -> _start (src/kernel/boot.S)
  -> kernel_main (src/kernel/main.c)
```

`HarnessBoot` 从 UEFI 所在分区读取 `kernel.elf`，加载全部 `PT_LOAD`，在固定物理地址 `0x40000` 写入 `HARNESS_BOOT_INFO`，获取最终内存映射和 ACPI RSDP，随后调用 `ExitBootServices` 并进入内核。GOP 是可选的：没有图形输出时 framebuffer 字段保持为 0，串口机器仍可启动。

## 为什么没有“保护模式切长模式”的汇编

`OVMF` 的 X64 固件和 `HarnessBoot` 都编译为 x86-64 UEFI 应用。CPU 执行到内核入口时已经满足：

- `CR0.PG = 1`
- `CR4.PAE = 1`
- `EFER.LME = 1`
- `EFER.LMA = 1`
- `CS.L = 1`（64 位代码段）

因此正确做法不是退回 32 位保护模式再切换一次，而是**接管固件留下的长模式环境**，并安装内核自己的 GDT、栈和页表。

## 内核入口

`src/kernel/boot.S`：

1. `CLI` 关闭中断，`CLD` 清理方向标志。
2. OVMF 使用 Microsoft x64 ABI，首个参数在 `RCX`；HarnessOS C 代码使用 System V ABI，首个参数在 `RDI`。汇编将 `BootInfo *` 从 `RCX` 移到 `RDI`。
3. 加载内核 GDT，通过 far return 重载 `CS=0x08`，设置数据段 `DS/ES/FS/GS/SS=0x10`。
4. 清零 `.bss`，其中包含页表和 64 KiB 内核栈。
5. 按 System V ABI 对齐栈并调用 `kernel_main`。

## 分页

`src/kernel/paging.c` 建立 4 级页表：

```
PML4[0] -> PDPT
PDPT[0..3] -> 4 个页目录
每个页目录的 512 项 -> 512 个 2 MiB 大页
```

合计恒等映射 `0x00000000 - 0xffffffff`。恒等映射是当前 UEFI 交接阶段的最小方案，保证固件传来的低地址 BootInfo、帧缓冲和内存映射在切换页表后仍可访问。后续建立物理内存管理器和用户地址空间时，再拆分权限、映射高半内核并回收不需要的区域。

CPU 支持 NX 时启用 `EFER.NXE`；当前页表暂未设置 NX 位。

## 验证

```sh
make
make master
make qemu-smoke
```

`qemu-smoke` 使用无显示模式运行 QEMU，并在超时后检查串口日志。成功标志：

```text
[harness] UEFI handoff: long_mode=1 ... efer.lma=1
[harness] kernel page tables: long_mode=1 ... efer.lma=1
[harness] long-mode kernel ready; interrupts remain masked
```

## GDT

`boot.S` 先用一份 3 项的早期 GDT（null/code/data）完成 `CS` 重载和栈切换；
`kernel_main` 随后调用 `init_gdt()`（`src/kernel/gdt.c`）换上 C 语言管理的正式 GDT：

- `0x08` 64 位内核代码段，`0x10` 内核数据段
- `0x1B/0x23/0x2B` 预留用户段（32 位兼容代码/用户数据/64 位用户代码），后续切用户态时不 renumber
- `0x30` 单 CPU 64 位 TSS（`ltr` 已加载，`rsp0` 等用户态到来时再填）

## IDT

`init_idt()`（`src/kernel/idt.c` + `src/kernel/interrupt.S`）安装 256 项中断门，
默认全部指向 `isr_default`，CPU 异常向量 0–21 挂各自桩函数。
桩函数按有无 error code 统一压栈，保存全部通用寄存器后以 `RSP` 为 `RDI`
调用 `isr_dispatch()`，打印向量名/`RIP`/错误码（页错误额外打印 `CR2`）后停机。
已用临时 `ud2` 验证：`invalid_opcode vector=6` 路径正常。

当前仍 `CLI` 保持可屏蔽中断关闭；PIC/APIC、定时器、调度是下一步。
