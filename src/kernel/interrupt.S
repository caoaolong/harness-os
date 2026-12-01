/* Minimal x86-64 interrupt stubs. Reference: csos-v2-teach/src/kernel/interrupt.S.
   Pushes a dummy error code when the CPU does not, then the vector number,
   saves all general registers and calls isr_dispatch(frame) with RSP in RDI. */

.macro DEF_ISR name, vec, has_err
.text
.global \name
.type \name, @function
\name:
.if \has_err == 0
    pushq $0
.endif
    pushq $\vec
    jmp isr_common_stub
.endm

.text
.code64
.global isr_common_stub
.type isr_common_stub, @function
isr_common_stub:
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    cld
    movq %rsp, %rdi
    call isr_dispatch
    /* isr_dispatch returns the frame to resume (same task or a switched
       one); adopt it before unwinding the saved registers. */
    movq %rax, %rsp

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax

    addq $(2 * 8), %rsp
    iretq
.size isr_common_stub, . - isr_common_stub

/* CPU exceptions 0-21. has_err=1 vectors: 8, 10-14, 17, 21. */
DEF_ISR isr_divide_error,    0,  0
DEF_ISR isr_debug,           1,  0
DEF_ISR isr_nmi,             2,  0
DEF_ISR isr_breakpoint,      3,  0
DEF_ISR isr_overflow,        4,  0
DEF_ISR isr_bound_range,     5,  0
DEF_ISR isr_invalid_opcode,  6,  0
DEF_ISR isr_device_na,       7,  0
DEF_ISR isr_double_fault,    8,  1
DEF_ISR isr_coprocessor,     9,  0
DEF_ISR isr_invalid_tss,     10, 1
DEF_ISR isr_segment_np,      11, 1
DEF_ISR isr_stack_fault,     12, 1
DEF_ISR isr_general_protect, 13, 1
DEF_ISR isr_page_fault,      14, 1
DEF_ISR isr_reserved_15,     15, 0
DEF_ISR isr_x87_fpu,         16, 0
DEF_ISR isr_alignment,       17, 1
DEF_ISR isr_machine_check,   18, 0
DEF_ISR isr_simd_fp,         19, 0
DEF_ISR isr_virtualization,  20, 0
DEF_ISR isr_control_protect, 21, 1
DEF_ISR isr_default,         256, 0

/* Hardware IRQs: no CPU error code; vector selects the C handler. */
DEF_ISR isr_timer,           32, 0
DEF_ISR isr_kbd,             33, 0
DEF_ISR isr_yield,           34, 0
DEF_ISR isr_syscall,        128, 0
DEF_ISR isr_spurious7,      39, 0
DEF_ISR isr_spurious15,     47, 0
DEF_ISR isr_spurious,       255, 0
