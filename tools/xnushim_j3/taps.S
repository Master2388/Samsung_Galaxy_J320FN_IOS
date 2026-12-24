/*
 * Taps for the J3 XNU shim: kernel function entries patched to
 * "ldr.w pc, [pc]" jump here; we capture arguments and continue in the
 * original (same displaced bytes/return addresses as m0xnu taps.S).
 */
        .syntax unified
        .arm

        .global exy_tap_conslog
exy_tap_conslog:                        @ conslog_putc(char): every kernel printf char
        push    {r0-r5, r12, lr}
        bl      exy_putc
        pop     {r0-r5, r12, lr}
        push    {r4, r5, r7, lr}        @ displaced original bytes at 0x800287bc
        add     r7, sp, #8
        movw    r5, #0xde9e
        ldr     pc, =0x800287c5
        .ltorg

        .global exy_cons_putc
exy_cons_putc:                          @ replaces pe_serial serial_putc(unit, line, c)
        push    {r0-r3, r12, lr}        @ until our framebuffer is up, tap XNU's
        mov     r0, r2                  @ native early video console too
        bl      exy_putc
        ldr     r0, =exy_fb_ready
        ldr     r0, [r0]
        cmp     r0, #0
        popne   {r0-r3, r12, pc}        @ own FB console active: done
        pop     {r0-r3, r12, lr}
        ldr     pc, =0x800ce3c9         @ original video console putc (Thumb)
        .ltorg

        .thumb
        .balign 2
        .thumb_func
        .global exy_panic_entry_a
exy_panic_entry_a:                      @ replaces _panic entry 0x80020ec0 (sub sp,#12; push {r4-r7,lr})
        push    {r0-r3, r12, lr}
        ldr     r0, [sp, #0]
        ldr     r1, [sp, #20]
        movs    r2, #1
        ldr     r12, =exy_panic_entry_fn
        ldr     r12, [r12]
        cmp     r12, #0
        beq     1f
        blx     r12
1:      pop     {r0-r3, r12, lr}
        sub     sp, #12
        push    {r4-r7, lr}
        b.w     0x80020ec4

        .balign 2
        .thumb_func
        .global exy_panic_entry_b
exy_panic_entry_b:                      @ replaces panic variant entry 0x80020f6c (sub sp,#4; push {r4-r7,lr})
        push    {r0-r3, r12, lr}
        ldr     r0, [sp, #0]
        ldr     r1, [sp, #20]
        movs    r2, #2
        ldr     r12, =exy_panic_entry_fn
        ldr     r12, [r12]
        cmp     r12, #0
        beq     1f
        blx     r12
1:      pop     {r0-r3, r12, lr}
        sub     sp, #4
        push    {r4-r7, lr}
        b.w     0x80020f70
        .ltorg

/* The kernel's 32-bit divide answers 0 when dividing by 0; that exit (0x803931e8) comes here.  XNU turns the ticks left
 * over from a whole second into microseconds by dividing by "ticks per microsecond", which is 0 at 32768 Hz.  About 110
 * places do it, all through this divide.  ticks * 1000000 / 32768 = ticks * 15625 / 512.  A larger number is not such a
 * remainder and still gives 0.  tests/clock_test.c checks the formula. */
        .thumb
        .balign 2
        .thumb_func
        .global exy_div0_usec
exy_div0_usec:
        cmp     r0, #0x8000
        bhs     1f
        movw    r1, #15625
        muls    r0, r1, r0
        lsrs    r0, r0, #9
        bx      lr
1:      movs    r0, #0
        bx      lr

/* The wait in the kernel's idle helper (0x800c835c, entered with interrupts masked, so one that is already there ends the WFI at
 * once).  Its WFI at 0x800c838c, a nop since Run 125, branches here (mkxnu_j3.py).  Rests only when exy_rest is set (rest.h).
 * May use r3 and r12: the helper is called from C and keeps its own values in r0 to r2. */
        .arm
        .balign 4
        .global exy_idle_wait
exy_idle_wait:
        ldr     r3, =exy_rest
        ldr     r3, [r3]
        cmp     r3, #0
        beq     1f
        mrc     p15, 0, r3, c0, c0, 5
        and     r3, r3, #3
        ldr     r12, =exy_rests         @ how often, one cache line for each core
        add     r12, r12, r3, lsl #6
        ldr     r3, [r12]
        add     r3, r3, #1
        str     r3, [r12]
        dsb
        wfi
1:      ldr     pc, =0x800c8390
        .ltorg
