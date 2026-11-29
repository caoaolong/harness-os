#ifndef __ELF_LOADER_H__
#define __ELF_LOADER_H__

#include <Uefi.h>

EFI_STATUS
LoadElf64 (
  IN EFI_FILE_PROTOCOL   *Root,
  IN CHAR16              *FileName,
  OUT EFI_PHYSICAL_ADDRESS *EntryPoint,
  OUT EFI_PHYSICAL_ADDRESS *KernelBase
  );

#endif
