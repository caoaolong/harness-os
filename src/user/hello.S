/* Minimal ring-3 program embedded into the kernel image.
   Syscall ABI: rax = number, rdi/rsi/rdx = args, int 0x80. */
#define SYS_WRITE 1
#define SYS_EXIT 2
#define SYS_YIELD 3

.section .text
.global _start
.type _start, @function
_start:
    movq $3, %r12
1:
    movq $SYS_WRITE, %rax
    movq $1, %rdi
    leaq msg(%rip), %rsi
    movq $msg_len, %rdx
    int $0x80

    movq $SYS_YIELD, %rax
    int $0x80

    decq %r12
    jnz 1b

    movq $SYS_EXIT, %rax
    xorq %rdi, %rdi
    int $0x80
2:
    jmp 2b

.section .rodata
msg:
    .ascii "hello from ring 3\n"
    .set msg_len, . - msg

.section .note.GNU-stack, "", @progbits
