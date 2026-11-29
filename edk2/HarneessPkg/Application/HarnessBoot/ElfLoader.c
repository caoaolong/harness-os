#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseMemoryLib.h>
#include <Protocol/SimpleFileSystem.h>
#include <IndustryStandard/Elf64.h>

#include "ElfLoader.h"

#define KERNEL_MAX_PHYSICAL_ADDRESS 0x100000000ULL

EFI_STATUS
LoadElf64 (
  IN EFI_FILE_PROTOCOL     *Root,
  IN CHAR16                *FileName,
  OUT EFI_PHYSICAL_ADDRESS *EntryPoint,
  OUT EFI_PHYSICAL_ADDRESS *KernelBase
  )
{
  EFI_FILE_PROTOCOL *File;
  EFI_STATUS        Status;
  UINTN             ReadSize;
  UINTN             PhdrBytes;
  Elf64_Ehdr        Ehdr;
  Elf64_Phdr        *Phdrs;
  UINTN             Index;
  Elf64_Phdr        *Ph;
  UINTN             Pages;
  EFI_PHYSICAL_ADDRESS Addr;
  BOOLEAN            LoadedSegment;

  *EntryPoint = 0;
  *KernelBase = MAX_ADDRESS;
  LoadedSegment = FALSE;

  Status = Root->Open (Root, &File, FileName, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    Print (L"HarnessBoot: Open %s failed: %r\n", FileName, Status);
    return Status;
  }

  ReadSize = sizeof (Ehdr);
  Status = File->Read (File, &ReadSize, &Ehdr);
  if (EFI_ERROR (Status) || (ReadSize != sizeof (Ehdr)) ||
      Ehdr.e_ident[EI_MAG0] != ELFMAG0 ||
      Ehdr.e_ident[EI_MAG1] != ELFMAG1 ||
      Ehdr.e_ident[EI_MAG2] != ELFMAG2 ||
      Ehdr.e_ident[EI_MAG3] != ELFMAG3 ||
      Ehdr.e_ident[EI_CLASS] != ELFCLASS64 ||
      Ehdr.e_ident[EI_DATA] != ELFDATA2LSB ||
      Ehdr.e_type != ET_EXEC ||
      Ehdr.e_machine != EM_X86_64 ||
      (Ehdr.e_phnum == 0) ||
      (Ehdr.e_phentsize != sizeof (Elf64_Phdr))) {
    Print (L"HarnessBoot: invalid ELF64 header (Status=%r)\n", Status);
    File->Close (File);
    return EFI_UNSUPPORTED;
  }

  if (Ehdr.e_entry >= KERNEL_MAX_PHYSICAL_ADDRESS) {
    Print (L"HarnessBoot: kernel entry is outside the identity map: 0x%lx\n", Ehdr.e_entry);
    File->Close (File);
    return EFI_UNSUPPORTED;
  }

  PhdrBytes = (UINTN)Ehdr.e_phnum * Ehdr.e_phentsize;
  Phdrs = AllocatePool (PhdrBytes);
  if (Phdrs == NULL) {
    File->Close (File);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->SetPosition (File, Ehdr.e_phoff);
  if (!EFI_ERROR (Status)) {
    ReadSize = PhdrBytes;
    Status = File->Read (File, &ReadSize, Phdrs);
  }
  if (EFI_ERROR (Status) || (ReadSize != PhdrBytes)) {
    Print (L"HarnessBoot: cannot read ELF program headers: %r\n", Status);
    goto Done;
  }

  for (Index = 0; Index < Ehdr.e_phnum; Index++) {
    Ph = &Phdrs[Index];
    if (Ph->p_type != PT_LOAD) {
      continue;
    }

    if ((Ph->p_filesz > Ph->p_memsz) ||
        (Ph->p_memsz == 0) ||
        (Ph->p_vaddr != Ph->p_paddr) ||
        ((Ph->p_paddr & 0xFFF) != 0) ||
        (Ph->p_paddr >= KERNEL_MAX_PHYSICAL_ADDRESS) ||
        (Ph->p_memsz > KERNEL_MAX_PHYSICAL_ADDRESS - Ph->p_paddr)) {
      Print (L"HarnessBoot: invalid identity-mapped PT_LOAD segment %u\n", Index);
      Status = EFI_UNSUPPORTED;
      goto Done;
    }

    if ((Ph->p_flags & PF_X) != 0 &&
        (Ehdr.e_entry >= Ph->p_paddr) &&
        (Ehdr.e_entry < Ph->p_paddr + Ph->p_filesz)) {
      LoadedSegment = TRUE;
    }

    Pages = EFI_SIZE_TO_PAGES ((UINTN)Ph->p_memsz);
    Addr = (EFI_PHYSICAL_ADDRESS)Ph->p_paddr;

    /* OVMF NX policy: executable segment must use EfiLoaderCode. */
    Status = gBS->AllocatePages (AllocateAddress, EfiLoaderCode, Pages, &Addr);
    if (EFI_ERROR (Status)) {
      Print (L"HarnessBoot: AllocatePages(0x%lx, %u pages) failed: %r\n",
             Ph->p_paddr, Pages, Status);
      goto Done;
    }

    if (Addr < *KernelBase) {
      *KernelBase = Addr;
    }

    SetMem ((VOID *)(UINTN)Addr, (UINTN)Ph->p_memsz, 0);

    if (Ph->p_filesz != 0) {
      Status = File->SetPosition (File, Ph->p_offset);
      if (!EFI_ERROR (Status)) {
        ReadSize = (UINTN)Ph->p_filesz;
        Status = File->Read (File, &ReadSize, (VOID *)(UINTN)Addr);
      }
      if (EFI_ERROR (Status) || (ReadSize != Ph->p_filesz)) {
        Print (L"HarnessBoot: cannot read PT_LOAD segment %u: %r\n", Index, Status);
        goto Done;
      }
    }
  }

  if (!LoadedSegment) {
    Print (L"HarnessBoot: kernel entry 0x%lx is outside executable PT_LOAD segments\n", Ehdr.e_entry);
    Status = EFI_UNSUPPORTED;
    goto Done;
  }

  *EntryPoint = (EFI_PHYSICAL_ADDRESS)Ehdr.e_entry;
  Print (L"HarnessBoot: loaded kernel at 0x%lx, entry 0x%lx\n", *KernelBase, *EntryPoint);
  Status = EFI_SUCCESS;

Done:
  FreePool (Phdrs);
  File->Close (File);
  return Status;
}
