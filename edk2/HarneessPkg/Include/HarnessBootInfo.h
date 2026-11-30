#ifndef __HARNESS_BOOT_INFO_H__
#define __HARNESS_BOOT_INFO_H__

#include <Uefi.h>

// HarnessOS bootloader to kernel handoff, fixed page.
// Keep in sync with src/inc/harness_bootinfo.h
#define HARNESS_BOOT_INFO_ADDR  0x40000ULL
#define HARNESS_BOOT_INFO_MAGIC 0x4841524E455353ULL // "HARNESS"

typedef struct {
  UINT64 Magic;
  UINT64 FramebufferBase;
  UINT32 FramebufferWidth;
  UINT32 FramebufferHeight;
  UINT32 FramebufferPixelsPerScanline;
  UINT32 FramebufferPixelFormat;  // EFI_GRAPHICS_PIXEL_FORMAT
  UINT64 MemoryMap;               // EFI_MEMORY_DESCRIPTOR*
  UINT64 MemoryMapSize;           // bytes
  UINT64 DescriptorSize;
  UINT32 DescriptorVersion;
  UINT64 Rsdp;                    // ACPI RSDP, 0 if not found
  UINT64 InferenceReservedBase;   // AI inference reserved region
  UINT64 InferenceReservedSize;   // filled by kernel later, 0 for now
  UINT32 BootFlags;               // reserved
  UINT64 ConfigAddr;              // raw harness.cfg text (EfiLoaderData pages, 0 if absent)
  UINT64 ConfigSize;              // bytes of harness.cfg (0 if absent)
} HARNESS_BOOT_INFO;

STATIC_ASSERT (sizeof (HARNESS_BOOT_INFO) == 112, "Harness BootInfo ABI must stay 112 bytes");
STATIC_ASSERT (OFFSET_OF (HARNESS_BOOT_INFO, Rsdp) == 64, "Harness BootInfo Rsdp offset mismatch");
STATIC_ASSERT (OFFSET_OF (HARNESS_BOOT_INFO, InferenceReservedBase) == 72, "Harness BootInfo inference offset mismatch");

typedef VOID (*HARNESS_KERNEL_ENTRY)(HARNESS_BOOT_INFO *);

#endif
