/*
 * Entry point of the SM-J320FN bring-up payload.
 *
 * The Samsung/Spreadtrum bootloader loads the kernel image to
 * 0x80008000 (see docs/HARDWARE.md) and jumps to its first byte with the
 * MMU off.  r0/r1/r2 still hold whatever the bootloader put there, so we
 * do not use them.
 */
        .syntax unified
        .arm

        .section .text.boot, "ax", %progbits
        .global _start
        .type _start, %function
_start:
        cpsid   aif
        /* Temporary SVC stack; the stack area itself lives in .bss. */
        ldr     sp, =__stack_svc_top

        /* Clear .bss */
        ldr     r0, =__bss_start
        ldr     r1, =__bss_end
        mov     r2, #0
1:      cmp     r0, r1
        strlo   r2, [r0], #4
        blo     1b

        /* Copy the relocatable high-vector block to physical 0x800F0000.
         * After the MMU is on, section 0xFFF00000 maps to 0x80000000, so
         * virtual 0xFFFF0000 (high vectors) aliases physical 0x800F0000. */
        ldr     r0, =hv_vectors
        ldr     r1, =0x800F0000
        ldr     r2, =hv_end
        subs    r2, r2, r0
        add     r2, r2, #3
        bic     r2, r2, #3
2:      cmp     r2, #0
        beq     3f
        ldr     r3, [r0], #4
        str     r3, [r1], #4
        subs    r2, r2, #4
        b       2b
3:
        /* Set up one stack per exception mode (I and F masked). */
        msr     cpsr_c, #0xd2           /* IRQ */
        ldr     sp, =__stack_irq_top
        msr     cpsr_c, #0xd7           /* ABT */
        ldr     sp, =__stack_abt_top
        msr     cpsr_c, #0xdb           /* UND */
        ldr     sp, =__stack_und_top
        msr     cpsr_c, #0xd1           /* FIQ */
        ldr     sp, =__stack_fiq_top
        msr     cpsr_c, #0xd3           /* SVC */
        ldr     sp, =__stack_svc_top

        /* VBAR = our vector table (in case the core honours VBAR). */
        ldr     r0, =vectors
        mcr     p15, 0, r0, c12, c0, 0
        dsb     sy
        isb     sy

        bl      main

        /* main() should not return; park the core safely. */
4:      wfi
        b       4b

        .section .bss.stacks, "aw", %nobits
        .align  3
__stack_svc_bottom:
        .space  0x4000
__stack_svc_top:
__stack_irq_bottom:
        .space  0x4000
__stack_irq_top:
__stack_abt_bottom:
        .space  0x4000
__stack_abt_top:
__stack_und_bottom:
        .space  0x4000
__stack_und_top:
__stack_fiq_bottom:
        .space  0x4000
__stack_fiq_top:
