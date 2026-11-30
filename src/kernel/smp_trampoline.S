/* AP trampoline: copied to physical 0x8000, entered via SIPI in real
 * mode (CS=0x800, IP=0). All absolute addresses are computed against the
 * runtime base 0x8000: 0x8000 + (label - start).
 *
 * Layout adapted from csos-v2-teach/src/kernel/smp_trampoline.S.
 */
.globl smp_trampoline_start
.globl smp_trampoline_end
.globl tramp_bootinfo

.set TRAMP_BASE, 0x8000

.section .rodata
.align 16
smp_trampoline_start:
.code16
    cli
    cld
    xor     %ax, %ax
    mov     %ax, %ds
    mov     %ax, %es
    mov     %ax, %ss
    mov     %ax, %fs
    mov     %ax, %gs

    /* GDTR lives inside the trampoline page. */
    lgdtl   TRAMP_BASE + (tramp_gdtr - smp_trampoline_start)

    /* Enter protected mode. */
    mov     %cr0, %eax
    or      $1, %eax
    mov     %eax, %cr0

    ljmp    $0x08, $(TRAMP_BASE + (tramp_pm32 - smp_trampoline_start))

.code32
tramp_pm32:
    mov     $0x10, %ax
    mov     %ax, %ds
    mov     %ax, %es
    mov     %ax, %ss
    mov     %ax, %fs
    mov     %ax, %gs

    /* PAE */
    mov     %cr4, %eax
    or      $(1 << 5), %eax
    mov     %eax, %cr4

    /* CR3 comes from the BSP page tables (low 32 bits). */
    mov     TRAMP_BASE + (tramp_bootinfo - smp_trampoline_start) + 8, %eax
    mov     %eax, %cr3

    /* EFER.LME */
    mov     $0xC0000080, %ecx
    rdmsr
    or      $(1 << 8), %eax
    wrmsr

    /* Enable paging: enter IA-32e compatibility mode. */
    mov     %cr0, %eax
    or      $(1 << 31), %eax
    mov     %eax, %cr0

    ljmp    $0x18, $(TRAMP_BASE + (tramp_lm64 - smp_trampoline_start))

.code64
tramp_lm64:
    mov     $0x20, %ax
    mov     %ax, %ds
    mov     %ax, %es
    mov     %ax, %ss
    mov     %ax, %fs
    mov     %ax, %gs

    movabs  $(TRAMP_BASE + (tramp_bootinfo - smp_trampoline_start)), %rbx
    mov     16(%rbx), %rsp          /* stack */
    mov     24(%rbx), %rax          /* entry = ap_main */
    jmp     *%rax

/* bootinfo: filled by the BSP after copying. */
.align 8
tramp_bootinfo:
    .long   0       /* 0: started */
    .long   0       /* 4: pad */
    .quad   0       /* 8: cr3 */
    .quad   0       /* 16: stack */
    .quad   0       /* 24: entry */

.align 16
tramp_gdt:
    .quad   0x0000000000000000          /* 0x00 null */
    .quad   0x00CF9A000000FFFF          /* 0x08 32-bit code */
    .quad   0x00CF92000000FFFF          /* 0x10 32-bit data */
    .quad   0x00AF9A000000FFFF          /* 0x18 64-bit code L=1 */
    .quad   0x00AF92000000FFFF          /* 0x20 64-bit data */

tramp_gdt_end:

.align 16
tramp_gdtr:
    .word   tramp_gdt_end - tramp_gdt - 1
    .long   TRAMP_BASE + (tramp_gdt - smp_trampoline_start)

smp_trampoline_end:
