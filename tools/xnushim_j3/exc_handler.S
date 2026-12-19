/*
 * Minimal early exception-vector diagnostic page for SC9830 XNU bring-up.
 * Mapped at 0xffff0000 (high vectors) during _start; on any exception it:
 *   1. reads DFSR/DFAR (data abort), IFSR/IFAR (prefetch abort), or LR
 *      with status 0xdead0000|vec (undef/other)
 *   2. clears the panel
 *   3. draws full-width horizontal bars (camera-perspective friendly):
 *      - magenta calibration bars at y=10..15, 680..685, 1240..1245
 *      - red vector bar at y=30+vec*10 .. +5
 *      - word0 = (vec<<28)|status: 32 green rows, bit i at
 *        y=130+i*8 .. +3 (bit0 topmost)
 *      - word1 = FAR (or LR for undef): 32 cyan rows, y=400+i*8 .. +3
 *      - word2 = SVC-mode LR (caller): 32 yellow rows, y=710+i*8 .. +3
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
        @ Save SVC-mode LR (the caller of the faulting function) in r12
        @ by briefly switching back to SVC mode; the Abort-mode LR only
        @ gives PC+8 inside the faulting routine.
        mrs     r6, cpsr
        bic     r6, r6, #0x1f
        orr     r6, r6, #0x13           @ SVC mode
        msr     cpsr_c, r6
        mov     r12, lr
        mrs     r6, cpsr
        bic     r6, r6, #0x1f
        orr     r6, r6, #0x17           @ back to Abort mode for handler
        msr     cpsr_c, r6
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

        @ Keep MMU/caches on; draw via uncached FB VA 0x9eb00000 sections.

        @ Clear framebuffer to black (921600 pixels)
        ldr     r0, =0x9eb74000
        ldr     r1, =921600
        ldr     r2, =0xff000000
clr_loop:
        str     r2, [r0], #4
        subs    r1, r1, #1
        bne     clr_loop

        @ Magenta calibration bars at y=10, 680, 1240 (height 6)
        ldr     r10, =0xffff00ff
        ldr     r0, =0x9eb74000 + 10*2880
        ldr     r1, =4320
        bl      fill_rows
        ldr     r0, =0x9eb74000 + 680*2880
        ldr     r1, =4320
        bl      fill_rows
        ldr     r0, =0x9eb74000 + 1240*2880
        ldr     r1, =4320
        bl      fill_rows

        @ Red vector bar at y = 30 + vec*10 (height 6)
        mov     r4, r8, lsr #28
        mov     r5, #10
        mul     r5, r4, r5
        add     r5, r5, #30
        ldr     r6, =2880
        mul     r5, r5, r6
        ldr     r0, =0x9eb74000
        add     r0, r0, r5
        ldr     r10, =0xffff0000
        ldr     r1, =4320
        bl      fill_rows

        @ word0 green rows: y=130+i*8, height 4
        mov     r11, r8
        ldr     r0, =0x9eb74000 + 130*2880
        ldr     r10, =0xff00ff00
        bl      draw_rows

        @ word1 cyan rows: y=400+i*8, height 4
        mov     r11, r9
        ldr     r0, =0x9eb74000 + 400*2880
        ldr     r10, =0xff00ffff
        bl      draw_rows

        @ word2 yellow rows: y=710+i*8, height 4 (LR)
        mov     r11, r12
        ldr     r0, =0x9eb74000 + 710*2880
        ldr     r10, =0xffffff00
        bl      draw_rows

halt:
        b       halt

@ r0 = fb top-left, r10 = color, r1 = word count
fill_rows:
        str     r10, [r0], #4
        subs    r1, r1, #1
        bne     fill_rows
        bx      lr

@ r11 = word, r0 = bit0 bar top pointer, r10 = color
draw_rows:
        mov     r2, r0
        ldr     r7, =23040              @ 8 rows * 2880 bytes pitch
        mov     r3, #32
dr_loop:
        tst     r11, #1
        beq     dr_next
        mov     r6, r2
        mov     r5, #2880               @ 4 rows * 720 words
dr_fill:
        str     r10, [r6], #4
        subs    r5, r5, #1
        bne     dr_fill
dr_next:
        add     r2, r2, r7
        mov     r11, r11, lsr #1
        subs    r3, r3, #1
        bne     dr_loop
        bx      lr
        .ltorg
