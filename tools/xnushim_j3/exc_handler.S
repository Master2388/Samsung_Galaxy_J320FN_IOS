/*
 * Minimal early exception-vector diagnostic page for SC9830 XNU bring-up.
 * Mapped at 0xffff0000 (high vectors) during _start; on any exception it:
 *   1. reads DFSR/DFAR (data abort), IFSR/IFAR (prefetch abort), or LR (undef)
 *   2. disables MMU/caches so physical framebuffer writes are safe
 *   3. clears the panel, draws a red vector-type bar at y=40+vec*12,
 *      word0 = (vec<<28)|status as 32 green bit blocks at y=300,
 *      word1 = FAR/LR as 32 cyan bit blocks at y=340 (bit0 at x=40,
 *      20 px pitch, 16 px blocks)
 *   4. loops forever.
 */
        .syntax unified
        .arm

        .global exc_page
exc_page:
        b       vec0
        b       vec1
        b       vec2
        b       vec3
        b       vec4
        b       vec5
        b       vec6
        b       vec7

vec0:   mov     r0, #0
        b       common
vec1:   mov     r0, #1
        b       common
vec2:   mov     r0, #2
        b       common
vec3:   mov     r0, #3
        b       common
vec4:   mov     r0, #4
        b       common
vec5:   mov     r0, #5
        b       common
vec6:   mov     r0, #6
        b       common
vec7:   mov     r0, #7
        b       common

common:
        cmp     r0, #4
        beq     do_data
        cmp     r0, #3
        beq     do_pref
        ldr     r2, =0xdead0000
        orr     r2, r2, r0
        mov     r3, lr
        b       got
do_data:
        mrc     p15, 0, r2, c5, c0, 0   @ DFSR
        mrc     p15, 0, r3, c6, c0, 0   @ DFAR
        b       got
do_pref:
        mrc     p15, 0, r2, c5, c0, 1   @ IFSR
        mrc     p15, 0, r3, c6, c0, 2   @ IFAR
got:
        mov     r8, r0, lsl #28
        ldr     r4, =0x0fffffff
        and     r2, r2, r4
        orr     r8, r8, r2              @ word0 = vec<<28 | status
        mov     r9, r3                  @ word1 = FAR / LR

        @ Keep the MMU/caches as-is: we run at the high-vector alias
        @ 0xffff0000 and the framebuffer section is mapped uncached at
        @ VA=PA 0x9eb00000 by the entry MMU patch, so draw via VA without
        @ disabling translation (disabling MMU here would make PC fetch
        @ from physical 0xffff0xxx and hang).

        @ Clear framebuffer to black
        ldr     r0, =0x9eb74000
        ldr     r1, =921600
        ldr     r2, =0xff000000
clr_loop:
        str     r2, [r0], #4
        subs    r1, r1, #1
        bne     clr_loop

        @ Red vector bar at y = 40 + vec*12 (8 rows, full width)
        mov     r4, r8, lsr #28
        mov     r5, #12
        mul     r5, r4, r5
        add     r5, r5, #40
        ldr     r6, =2880
        mul     r5, r5, r6
        ldr     r0, =0x9eb74000
        add     r0, r0, r5
        ldr     r1, =0xffff0000
        ldr     r2, =5760
vec_bar:
        str     r1, [r0], #4
        subs    r2, r2, #1
        bne     vec_bar

        @ word0 bits at y=300, green
        mov     r11, r8
        ldr     r0, =0x9eb74000 + 300*2880 + 40
        ldr     r10, =0xff00ff00
        bl      draw_bits

        @ word1 bits at y=340, cyan
        mov     r11, r9
        ldr     r0, =0x9eb74000 + 340*2880 + 40
        ldr     r10, =0xff00ffff
        bl      draw_bits

halt:
        b       halt

@ r11 = 32-bit word, r0 = fb top-left of bit0 block, r10 = color
draw_bits:
        mov     r1, #32
        mov     r2, r0
        ldr     r7, =2880
db_bit:
        tst     r11, #1
        beq     db_zero
        mov     r3, r2
        mov     r4, #16
db_row:
        mov     r5, #16
        mov     r6, r3
db_col:
        str     r10, [r6], #4
        subs    r5, r5, #1
        bne     db_col
        add     r3, r3, r7
        subs    r4, r4, #1
        bne     db_row
db_zero:
        add     r2, r2, #80
        mov     r11, r11, lsr #1
        subs    r1, r1, #1
        bne     db_bit
        bx      lr
        .ltorg
