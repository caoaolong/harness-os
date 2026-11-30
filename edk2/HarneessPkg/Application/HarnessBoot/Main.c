#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseMemoryLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/GraphicsOutput.h>
#include <Guid/Acpi.h>

#include "BootConfig.h"
#include "ElfLoader.h"
#include <HarnessBootInfo.h>

STATIC
EFI_STATUS
FindAcpiRsdp (
  OUT UINT64 *Rsdp
  )
{
  EFI_STATUS Status;
  VOID       *Table;

  *Rsdp = 0;

  Status = EfiGetSystemConfigurationTable (&gEfiAcpiTableGuid, &Table);
  if (EFI_ERROR (Status)) {
    Status = EfiGetSystemConfigurationTable (&gEfiAcpi10TableGuid, &Table);
  }

  if (EFI_ERROR (Status) || (Table == NULL)) {
    return EFI_NOT_FOUND;
  }

  *Rsdp = (UINT64)(UINTN)Table;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_LOADED_IMAGE_PROTOCOL       *LoadedImage;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
  EFI_FILE_PROTOCOL               *Root;
  EFI_GRAPHICS_OUTPUT_PROTOCOL    *Gop;
  EFI_STATUS                      Status;
  EFI_PHYSICAL_ADDRESS            EntryPoint;
  EFI_PHYSICAL_ADDRESS            KernelBase;
  EFI_PHYSICAL_ADDRESS            BootInfoPhys;
  HARNESS_BOOT_INFO               *BootInfo;
  BOOLEAN                         HasFramebuffer;
  EFI_MEMORY_DESCRIPTOR           *MemMap;
  UINTN                           MemMapSize;
  UINTN                           MapKey;
  UINTN                           DescriptorSize;
  UINT32                          DescriptorVersion;
  UINTN                           Retry;
  EFI_PHYSICAL_ADDRESS            CfgAddr;
  UINTN                           CfgSize;

  (VOID)SystemTable;

  LoadedImage = NULL;
  Fs          = NULL;
  Root        = NULL;
  Gop         = NULL;
  MemMap      = NULL;
  HasFramebuffer = FALSE;

  Print (L"HarnessOS Boot v1.0 (HarneessPkg)\n");

  /* Step 1: GOP is optional; serial-only machines must still reach the kernel. */
  Status = gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  if (EFI_ERROR (Status) || (Gop == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL)) {
    Print (L"HarnessBoot: GOP unavailable, continuing without framebuffer\n");
  } else if (Gop->Mode->Info->PixelFormat == PixelBltOnly) {
    Print (L"HarnessBoot: PixelBltOnly unsupported, continuing without framebuffer\n");
  } else {
    HasFramebuffer = TRUE;
  }

  /* Step 2: Open ESP volume */
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
  if (EFI_ERROR (Status)) {
    Print (L"HarnessBoot: LoadedImage failed: %r\n", Status);
    return Status;
  }

  Status = gBS->HandleProtocol (LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status)) {
    Print (L"HarnessBoot: SimpleFileSystem failed: %r\n", Status);
    return Status;
  }

  Status = Fs->OpenVolume (Fs, &Root);
  if (EFI_ERROR (Status)) {
    Print (L"HarnessBoot: OpenVolume failed: %r\n", Status);
    return Status;
  }

  /* grub.cfg-style config: load and keep raw text for the kernel. */
  /* Missing file is fine: CfgAddr/CfgSize stay 0, kernel uses defaults. */
  CfgAddr = 0;
  CfgSize = 0;
  {
    EFI_STATUS CfgStatus = LoadBootConfig (Root, L"\\harness.cfg", &CfgAddr, &CfgSize);
    if (EFI_ERROR (CfgStatus) && (CfgStatus != EFI_NOT_FOUND)) {
      Print (L"HarnessBoot: harness.cfg load error: %r (continue with defaults)\n", CfgStatus);
      CfgAddr = 0;
      CfgSize = 0;
    }
  }

  /* Step 3: Load kernel.elf */
  Status = LoadElf64 (Root, L"\\kernel.elf", &EntryPoint, &KernelBase);
  if (EFI_ERROR (Status)) {
    Print (L"HarnessBoot: LOAD KERNEL.ELF failed: %r\n", Status);
    return Status;
  }
  (VOID)KernelBase;

  /* Step 4: Allocate fixed BootInfo page */
  BootInfoPhys = HARNESS_BOOT_INFO_ADDR;
  Status = gBS->AllocatePages (AllocateAddress, EfiLoaderData, 1, &BootInfoPhys);
  if (EFI_ERROR (Status)) {
    Print (L"HarnessBoot: Allocate BootInfo failed: %r\n", Status);
    return Status;
  }

  BootInfo = (HARNESS_BOOT_INFO *)(UINTN)BootInfoPhys;
  ZeroMem (BootInfo, sizeof (*BootInfo));
  BootInfo->Magic = HARNESS_BOOT_INFO_MAGIC;
  if (HasFramebuffer) {
    BootInfo->FramebufferBase = Gop->Mode->FrameBufferBase;
    BootInfo->FramebufferWidth = Gop->Mode->Info->HorizontalResolution;
    BootInfo->FramebufferHeight = Gop->Mode->Info->VerticalResolution;
    BootInfo->FramebufferPixelsPerScanline = Gop->Mode->Info->PixelsPerScanLine;
    BootInfo->FramebufferPixelFormat = (UINT32)Gop->Mode->Info->PixelFormat;
  }

  if (EFI_ERROR (FindAcpiRsdp (&BootInfo->Rsdp))) {
    Print (L"HarnessBoot: ACPI RSDP not found (continue)\n");
    BootInfo->Rsdp = 0;
  }

  /* AI-native: inference reserved region filled by kernel later */
  BootInfo->InferenceReservedBase = 0;
  BootInfo->InferenceReservedSize = 0;
  BootInfo->BootFlags = 0;
  BootInfo->ConfigAddr = (UINT64)CfgAddr;
  BootInfo->ConfigSize = (UINT64)CfgSize;

  if (HasFramebuffer) {
    Print (L"HarnessBoot: FB %ux%u @0x%lx\n",
           BootInfo->FramebufferWidth, BootInfo->FramebufferHeight,
           BootInfo->FramebufferBase);
  } else {
    Print (L"HarnessBoot: framebuffer unavailable\n");
  }

  /* Step 5: ExitBootServices with MapKey retry, then jump to kernel */
  for (Retry = 0; Retry < 5; Retry++) {
    MemMap = NULL;
    MemMapSize = 0;
    MapKey = 0;
    DescriptorSize = 0;
    DescriptorVersion = 0;

    Status = gBS->GetMemoryMap (&MemMapSize, MemMap, &MapKey, &DescriptorSize, &DescriptorVersion);
    if (Status != EFI_BUFFER_TOO_SMALL) {
      Print (L"HarnessBoot: GetMemoryMap size failed: %r\n", Status);
      return Status;
    }

    MemMapSize += SIZE_4KB;
    MemMap = AllocatePool (MemMapSize);
    if (MemMap == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }

    Status = gBS->GetMemoryMap (&MemMapSize, MemMap, &MapKey, &DescriptorSize, &DescriptorVersion);
    if (EFI_ERROR (Status)) {
      FreePool (MemMap);
      MemMap = NULL;
      Print (L"HarnessBoot: GetMemoryMap failed: %r\n", Status);
      return Status;
    }

    BootInfo->MemoryMap = (UINT64)(UINTN)MemMap;
    BootInfo->MemoryMapSize = (UINT64)MemMapSize;
    BootInfo->DescriptorSize = (UINT64)DescriptorSize;
    BootInfo->DescriptorVersion = DescriptorVersion;

    Status = gBS->ExitBootServices (ImageHandle, MapKey);
    if (!EFI_ERROR (Status)) {
      break;
    }
    FreePool (MemMap);
    MemMap = NULL;
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  ((HARNESS_KERNEL_ENTRY)(UINTN)EntryPoint)(BootInfo);

  return EFI_SUCCESS;
}
