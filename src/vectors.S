/*
 * ARMv7 exception vectors and entry stubs.
 *
 * Frame passed to exception_handler_c(sp, type):
 *   [sp+0]  SPSR
 *   [sp+4]  r0 ... [sp+52] r12
 *   [sp+56] adjusted LR (faulting instruction address for aborts)
 */
        .syntax unified
        .arm

        .section .vectors, "ax", %progbits
        .align  5
        .global vectors
vectors:
        b       _start                  /* 0x00 reset */
        b       undef_entry             /* 0x04 undefined instruction */
        b       svc_entry               /* 0x08 supervisor call */
        b       prefetch_entry          /* 0x0c prefetch abort */
        b       data_entry              /* 0x10 data abort */
        b       .                       /* 0x14 reserved */
        b       irq_entry               /* 0x18 IRQ */
        b       fiq_entry               /* 0x1c FIQ */

/*
 * High-vector image: copied to physical 0x80000000 by _start and aliased
 * at 0xFFFF0000 by the MMU, so SCTLR.V=1 (classic high vectors) works on
 * every ARMv7-A core regardless of whether VBAR is honoured.
 *
 * All branches inside this block are relative and the absolute targets
 * are loaded from a literal pool that is copied along with the block.
 */
        .section .hv, "ax", %progbits
        .align  5
        .global hv_vectors
        .global hv_end
hv_vectors:
        b       hv_reset
        b       hv_undef
        b       hv_svc
        b       hv_prefetch
        b       hv_data
        b       .
        b       hv_irq
        b       hv_fiq
hv_reset:
        ldr     pc, =_start
hv_undef:
        ldr     pc, =undef_entry
hv_svc:
        ldr     pc, =svc_entry
hv_prefetch:
        ldr     pc, =prefetch_entry
hv_data:
        ldr     pc, =data_entry
hv_irq:
        ldr     pc, =irq_entry
hv_fiq:
        ldr     pc, =fiq_entry
        .ltorg
hv_end:

        .section .text, "ax", %progbits

        .macro  SAVE_FRAME
        stmfd   sp!, {r0-r12, lr}
        mrs     r0, spsr
        stmfd   sp!, {r0}
        .endm

undef_entry:
        sub     lr, lr, #4
        SAVE_FRAME
        mov     r0, sp
        mov     r1, #1
        bl      exception_handler_c
        b       .

svc_entry:
        SAVE_FRAME
        mov     r0, sp
        mov     r1, #2
        bl      exception_handler_c
        b       .

prefetch_entry:
        sub     lr, lr, #4
        SAVE_FRAME
        mov     r0, sp
        mov     r1, #3
        bl      exception_handler_c
        b       .

data_entry:
        sub     lr, lr, #8
        SAVE_FRAME
        mov     r0, sp
        mov     r1, #4
        bl      exception_handler_c
        b       .

fiq_entry:
        sub     lr, lr, #4
        SAVE_FRAME
        mov     r0, sp
        mov     r1, #7
        bl      exception_handler_c
        b       .

irq_entry:
        sub     lr, lr, #4
        SAVE_FRAME
        bl      irq_dispatch_c
        ldmfd   sp!, {r0}
        msr     spsr_cxsf, r0
        ldmfd   sp!, {r0-r12, pc}^
