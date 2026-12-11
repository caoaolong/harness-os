# 引导链与内核启动

本文记录 `OVMF.fd -> HarnessBoot.efi -> kernel.elf` 这条链上每一段的契约，
以及内核自己建立执行环境（分页、GDT/TSS、IDT、FPU、SMP、调度）的顺序。
代码位置见每节末尾。

## 1. 启动链

```
OVMF.fd (UEFI 固件)
  └─ FAT ESP: \EFI\BOOT\BOOTX64.EFI   (edk2/HarneessPkg 构建出的 HarnessBoot.efi)
       ├─ 读 \harness.cfg             (纯文本 key=value，内核稍后解析)
       ├─ 读 \kernel.elf 到内存        (PE/COFF 之外的原始 ELF，由 loader 按 PT_LOAD 展开)
       ├─ 填 BootInfo @ 0x40000
       ├─ ExitBootServices
       └─ 跳转 kernel.elf 的 _start（Microsoft x64 ABI，BootInfo* 在 RCX）
            └─ src/kernel/boot.S: _start
                 ├─ cli / cld，RCX -> R12（转成 System V 的第一个参数）
                 ├─ lgdt 内核自带 GDT，lretq 重载 CS
                 ├─ 清 .bss（含页表与 64KiB 内核栈）
                 ├─ RSP = kernel_stack_top（16 字节对齐）
                 └─ call kernel_main(BootInfo*)
```

装载器与内核之间只有两样东西：`harness_boot_info_t` 和 `harness.cfg`。

## 2. BootInfo ABI

`0x40000` 固定页，magic `0x4841524E455353`（"HARNESS"），总长 112 字节。
两侧必须同步修改：`src/inc/kernel/bootinfo.h` 与
`edk2/HarneessPkg/Include/HarnessBootInfo.h`。`main.c` 用
`_Static_assert(sizeof == 112)` 把不一致变成编译错误——加字段时这个断言要一起改。

| 字段 | 含义 |
|---|---|
| `framebuffer_*` | GOP 帧缓冲基址/宽高/行跨度/像素格式 |
| `memory_map`, `memory_map_size`, `descriptor_size`, `descriptor_version` | UEFI 内存描述符数组（PMM 的唯一来源） |
| `rsdp` | ACPI RSDP，用于 MADT/LAPIC/IOAPIC |
| `inference_reserved_base/size` | 内核回写：切给推理引擎的物理区（0/0 = 未启用） |
| `config_addr/size` | `harness.cfg` 原文，位于 EfiLoaderData 页，PMM init 前必须解析完 |

## 3. 早期分页与长模式

OVMF 交棒时已在长模式（`cr0.pg=1`、`cr4.pae=1`、`efer.lma=1`），`main.c` 在
每一步之后都复查这一点。`paging_init()` 在内核 `.bss` 里预置了
PML4/PDPT/4×PD 的静态表，用 2MiB 大页身份映射前 4GiB，打开 PSE/NXE 后切 CR3，
让 CPU 摆脱固件页表。

`init_vmm()` 随后用 PMM 分配的页建一套 4KiB 页表（同样身份映射），
并把帧缓冲按 4KiB 逐页映射（`PTE_WRITE_THROUGH`）。两套表都活着：
早期那套只服务启动瞬间，正式运行用 4KiB 这套（`vmm_master_pml4()`）。

## 4. 初始化顺序（`kernel_main`）

顺序是有依赖的，改动前先看注释：

1. `serial_init` / `fb_init`：之后所有日志同时进 COM1 与 GOP。
2. `parse_boot_config`：必须在 `init_pmm` 之前，cfg 文本所在页会被 PMM 回收。
3. `paging_init`：先拿到可控页表，后面才敢用 CR3。
4. `init_gdt` / `init_idt` / `init_syscall`：TSS（每 CPU 一份，`rsp0` 由调度器改写）、
   256 项 IDT、`int 0x80` 的 DPL3 trap gate。
5. `fpu_init`：打开 SSE（清 CR0.EM/TS，置 CR0.MP/NE 与 CR4.OSFXSR|OSXMMEXCPT），
   抓一份复位态模板。**必须在创建任何任务之前**，否则首个上下文切换没有合法的保存区。
6. `init_pmm` / `init_vmm` / `init_heap`：物理页 -> 页表 -> 内核堆（16 字节对齐）。
7. `init_pic` / `init_pit` / `init_kbd`：老式中断路径兜底。
8. `init_acpi` / `init_lapic` / `init_apic_timer` / `init_smp` / `init_ioapic`：
   有 MADT+IOAPIC 时键盘走 IOAPIC，tick 由 APIC timer 提供，PIC 摘掉。
9. `init_sched` -> `fpu_selftest_start` -> `user_spawn_shell` -> `sti`。

## 5. SMP

AP 由 `init_smp()` 通过 INIT-SIPI 启动，实模式蹦床固定拷到物理 `0x8000`。
每个 AP 依次执行 `gdt_reload_ap`（LTR 自己的 TSS 槽）-> `idt_reload` ->
`fpu_init_cpu`（CR0/CR4 是每核状态）-> `lapic_ap_init` ->
`apic_timer_start_calibrated` -> `sched_cpu_init`（装上本核 idle 任务）。

运行队列、睡眠链表、僵尸链表都是内核全局结构；`t->cpu` 记录任务归属队列。
`activate_task()` 在每次切换时按任务切换 CR3（内核线程回到 master 表）并改写
本核 TSS 的 `rsp0`，所以 SMP 下不存在“信任另一核 CR3 缓存”的问题。

## 6. 系统调用

`int 0x80` 是 DPL3 trap gate：`rax` 选号，`rdi/rsi/rdx` 传参，返回值写回 `rax`。
用户缓冲区一律经 `copy_from_user` / `copy_to_user` 校验（必须落在 `USER_IMAGE_BASE`
的 2MiB 窗口内且页已映射），内核绝不直接解引用用户指针。

当前 ABI（`src/inc/abi.h`）：

| 号 | 名称 | 语义 |
|---|---|---|
| 1 | `SYS_WRITE` | `write(fd, buf, len)`，只支持 fd=1 |
| 2 | `SYS_EXIT` | 置 `TASK_DONE`，由调度器排队回收 |
| 3 | `SYS_YIELD` | 立即让出 CPU |
| 4 | `SYS_READ` | `read(0, buf, len)`，阻塞到有按键 |
| 5–8 | `GETPID` / `UPTIME` / `PS` / `CLEAR` | 诊断与清屏 |
| 9 | `SYS_MEMINFO` | 写回 `harness_meminfo_t`（PMM 总量/空闲、页大小、推理预留） |
| 0x100–0x102 | `SYS_INFER` / `SYS_EMBED` / `SYS_ACT` | 仅定义，M4/M5 实现 |

## 7. FPU / SSE 上下文

每任务一块 512 字节、16 字节对齐的 FXSAVE 区（`fpu_area_create`，来自内核堆）；
idle 任务用每核静态区。切换路径：

```
schedule_from_irq:   cli -> fxsave64(cur)   ...   fxrstor64(next) -> iretq
```

`cli` 是必需项：`int 0x80` 是 trap gate，用户态进来时 IF=1，
若不关中断，嵌套的定时器会在切换中途再存一次帧，把 FPU 区和运行队列都写坏。
`iretq` 会从保存的 rflags 恢复 IF。

启动时 `fpu_selftest_start()` 会起两个钉在同一核上的内核线程：各自把 XMM0–7
写成自己的 tag，反复 yield，再校验。去掉 `fxrstor` 重跑会立刻看到
`xmm0=0x5a5a0002 want 0x5a5a0001`——说明这个自检确实能抓到泄漏。

AVX 需要 XSAVE 与 XCR0，尚未启用；M4 前若要用 AVX 必须先补这一层。

## 8. 编译、运行、观察

```sh
make -j4            # 内核 + ring-3 shell
make master         # 内核 + edk2 HarnessBoot，并同步到 qemu/hda-contents
make qemu           # -s -S：冻结在入口等 GDB（VS Code 按 F5）
make qemu SMP=1     # 单核排查
```

- 内核日志：COM1 + 帧缓冲，统一带 `[SUCCESS]` / `[FAILURE]` 前缀。
- `debug.log` 只有 OVMF 的 debugcon 输出，不含内核日志。
- 无头验证（不进图形界面，直接抓串口）：

```sh
( sleep 10; echo "sendkey m-e-m-ret"; sleep 2; echo "quit" ) \
  | qemu-system-x86_64 -m 512M -smp 4 \
      -bios edk2/Build/OvmfX64/NOOPT_VS2026/FV/OVMF.fd \
      -drive format=raw,file=fat:rw:qemu/hda-contents \
      -net none -vga std -display none \
      -serial file:build/serial.log -monitor stdio -no-reboot
```
