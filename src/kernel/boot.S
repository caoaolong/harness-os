/* x86-64 kernel entry for the OVMF/UEFI handoff. */
.section .text.entry, "ax", @progbits
.code64
.global _start
.type _start, @function

.set KERNEL_CODE_SELECTOR, 0x08
.set KERNEL_DATA_SELECTOR, 0x10

_start:
    cli
    cld

    /* HarnessBoot calls the kernel with BootInfo * in RCX (Microsoft x64 ABI).
       The C kernel uses the System V ABI, whose first argument is RDI. */
    movq %rcx, %r12

    /* Replace firmware descriptors with the kernel's own flat 64-bit GDT. */
    lgdt kernel_gdt_descriptor(%rip)

    /* Reload CS through the new descriptor and load all data selectors. */
    pushq $KERNEL_CODE_SELECTOR
    leaq .Llong_mode_entry(%rip), %rax
    pushq %rax
    lretq

.Llong_mode_entry:
    movl $KERNEL_DATA_SELECTOR, %eax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    /* Zero BSS, including the page tables and the kernel stack. */
    leaq __bss_start(%rip), %rdi
    leaq __bss_end(%rip), %rcx
    subq %rdi, %rcx
    xorl %eax, %eax
    rep stosb

    /* System V requires RSP to be 16-byte aligned immediately before CALL. */
    leaq kernel_stack_top(%rip), %rsp
    andq $-16, %rsp
    xorl %ebp, %ebp

    movq %r12, %rdi
    call kernel_main

.Lhalt:
    cli
.Lhalt_loop:
    hlt
    jmp .Lhalt_loop

.size _start, . - _start

.section .rodata
.balign 16
.global kernel_gdt
kernel_gdt:
    .quad 0
    /* 0x08: 64-bit code, present, ring 0, 4GiB limit. */
    .quad 0x00AF9A000000FFFF
    /* 0x10: 64-bit data, present, ring 0, 4GiB limit. */
    .quad 0x00CF92000000FFFF
kernel_gdt_end:

.balign 8
.global kernel_gdt_descriptor
kernel_gdt_descriptor:
    .word kernel_gdt_end - kernel_gdt - 1
    .quad kernel_gdt

.section .bss, "aw", @nobits
.balign 16
.global kernel_stack_bottom
kernel_stack_bottom:
    .skip 64 * 1024
.global kernel_stack_top
kernel_stack_top:

/* Three 2MiB mappings per GiB; four directories identity-map the first 4GiB. */
.balign 4096
.global kernel_pml4
kernel_pml4:
    .skip 4096
.balign 4096
.global kernel_pdpt
kernel_pdpt:
    .skip 4 * 4096
.balign 4096
.global kernel_page_directories
kernel_page_directories:
    .skip 4 * 4096
