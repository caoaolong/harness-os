# harness-os 顶层 Makefile — AI-Native OS
CC      = x86_64-elf-gcc
LD      = x86_64-elf-ld
OBJCOPY = x86_64-elf-objcopy

SRC_DIR    = src
KERNEL_DIR = $(SRC_DIR)/kernel
INC_DIR    = $(SRC_DIR)/inc
BUILD_DIR  = build

KERNEL = $(BUILD_DIR)/kernel.elf

# Ring-3 shell: freestanding C, linked at USER_IMAGE_BASE, flattened
# and embedded into the kernel by src/kernel/user_blob.S (.incbin).
USER_DIR = $(SRC_DIR)/user
USER_OBJ = $(BUILD_DIR)/user/shell.o
USER_ELF = $(BUILD_DIR)/user/shell.elf
USER_BIN = $(BUILD_DIR)/user/shell.bin

# No libc in ring 3: keep the image position-independent-inert (large
# code model for the 256 GiB window) and put zeroed globals in .data so
# they are actually loaded, since only the flat blob is mapped.
USER_CFLAGS = -std=c11 -ffreestanding -fno-builtin -fno-stack-protector \
              -mno-red-zone -fno-pic -fno-pie -mcmodel=large \
              -fno-zero-initialized-in-bss -fno-common -O0 \
              -Wall -Wextra -Werror -I$(INC_DIR)

CFLAGS = -std=c11 -ffreestanding -mno-red-zone -fno-pic -fno-pie -fno-stack-protector -g -O0 -mcmodel=large -fno-asynchronous-unwind-tables -fno-unwind-tables -I$(INC_DIR) -MMD -MP -Wall -Wextra -Werror
ASFLAGS = -g -mcmodel=large

KERNEL_SRCS_C = $(wildcard $(KERNEL_DIR)/*.c) $(wildcard $(KERNEL_DIR)/*/*.c)
KERNEL_SRCS_S = $(wildcard $(KERNEL_DIR)/*.S) $(wildcard $(KERNEL_DIR)/*/*.S)
KERNEL_OBJS = $(patsubst $(SRC_DIR)/%.S,$(BUILD_DIR)/%.o,$(KERNEL_SRCS_S)) \
              $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(KERNEL_SRCS_C))
KERNEL_DEPS = $(KERNEL_OBJS:.o=.d)

# Symmetric multiprocessing: APs are started via INIT-SIPI (needs >1).
SMP ?= 4

all: $(KERNEL)

-include $(KERNEL_DEPS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.S
	mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c -o $@ $<

# The blob object needs the flattened user image to exist first.
$(BUILD_DIR)/kernel/user_blob.o: $(USER_BIN)

$(USER_OBJ): $(USER_DIR)/shell.c
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c -o $@ $<

$(USER_ELF): $(USER_OBJ) $(USER_DIR)/user.ld
	mkdir -p $(dir $@)
	$(LD) -T $(USER_DIR)/user.ld -o $@ $(USER_OBJ)

$(USER_BIN): $(USER_ELF)
	$(OBJCOPY) -O binary $< $@

$(KERNEL): $(KERNEL_OBJS) $(KERNEL_DIR)/kernel.ld
	mkdir -p $(dir $@)
	$(LD) -T $(KERNEL_DIR)/kernel.ld -e _start -o $@ $(KERNEL_OBJS)

# edk2: HarnessOS bootloader. NOTE: recipes run under /bin/sh (Cygwin make),
# so .bat must go through cmd.exe, and edksetup env must be loaded first.
edk2-build:
	cd edk2 && cmd.exe /C 'chcp 65001 >nul && set "PYTHONUTF8=1" && set "VSLANG=1033" && edksetup.bat >nul && build -a X64 -t VS2026 -p HarneessPkg/HarneessPkg.dsc -b DEBUG'

# OVMF firmware: one-time manual build (slow, ~10min), kept out of default path.
#   cd edk2 && cmd.exe /C "edksetup.bat && build -a X64 -t VS2026 -p OvmfPkg/OvmfPkgX64.dsc -b NOOPT"
ovmf-build:
	cd edk2 && cmd.exe /C 'chcp 65001 >nul && set "PYTHONUTF8=1" && set "VSLANG=1033" && edksetup.bat >nul && build -a X64 -t VS2026 -p OvmfPkg/OvmfPkgX64.dsc -b NOOPT'

master: $(KERNEL) edk2-build
	mkdir -p qemu/hda-contents/EFI/BOOT
	cp -f edk2/Build/HarneessPkg/DEBUG_VS2026/X64/HarnessBoot.efi qemu/hda-contents/EFI/BOOT/BOOTX64.EFI
	cp -f $(KERNEL) qemu/hda-contents/kernel.elf
	cp -f qemu/harness.cfg qemu/hda-contents/harness.cfg

qemu: master
	qemu-system-x86_64 \
		-s -S -m 512M -smp $(SMP) \
		-bios edk2/Build/OvmfX64/NOOPT_VS2026/FV/OVMF.fd \
		-drive format=raw,file=fat:rw:qemu/hda-contents \
		-net none -vga std -serial stdio \
		-debugcon file:debug.log \
		-global isa-debugcon.iobase=0x402

clean:
	rm -rf $(BUILD_DIR)
