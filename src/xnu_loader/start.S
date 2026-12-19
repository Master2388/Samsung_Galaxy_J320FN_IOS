/*
 * XNU loader entry (linked at 0x93000000).  Stage1 copied this binary to
 * 0x93000000 and passed r0 = compressed XNU source, r1 = compressed size.
 */
        .syntax unified
        .arm

        .section .text.boot, "ax", %progbits
        .global _start
        .type _start, %function
_start:
        cpsid   aif
        msr     cpsr_c, #0xd3           @ SVC mode (like j3boot main)
        ldr     sp, =__stack_top
        /* preserve r0/r1 arguments while clearing .bss */
        ldr     r2, =__bss_start
        ldr     r3, =__bss_end
        mov     r4, #0
1:      cmp     r2, r3
        strlo   r4, [r2], #4
        blo     1b
        bl      loader_main
2:      b       2b

/*
 * loader_jump(uint32_t entry, uint32_t boot_args):
 * mask interrupts, invalidate caches/TLB, turn MMU/caches off, enter XNU.
 */
        .global loader_jump
        .type loader_jump, %function
loader_jump:
        cpsid   aif
        mov     r2, #0
        mcr     p15, 0, r2, c7, c5, 0   @ ICIALLU
        mcr     p15, 0, r2, c7, c5, 6   @ BPIALL
        mcr     p15, 0, r2, c8, c7, 0   @ TLBIALL
        dsb
        isb
        mrc     p15, 0, r3, c1, c0, 0
        bic     r3, r3, #(1 << 0)       @ M
        bic     r3, r3, #(1 << 2)       @ C
        bic     r3, r3, #(1 << 12)      @ I
        mcr     p15, 0, r3, c1, c0, 0
        dsb
        isb
        /* Use a stack inside XNU's 120 MiB RAM window so it stays mapped once
         * XNU enables its MMU (the loader itself lives at 0x93000000). */
        ldr     sp, =0x877e0000
        mov     r12, r0                 @ entry
        mov     r0, r1                  @ boot_args in r0
        bx      r12

        .section .bss.stacks, "aw", %nobits
        .align  3
__stack_bottom:
        .space  0x8000
__stack_top:
