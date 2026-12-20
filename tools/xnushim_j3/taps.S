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
        .global exy_call_panic
exy_call_panic:                         @ replaces BL to _panic at 0x800cca2c
        push    {r0-r3, r12, lr}
        ldr     r12, =exy_panic_snap_fn
        ldr     r12, [r12]
        cmp     r12, #0
        beq     1f
        blx     r12
1:      pop     {r0-r3, r12, lr}
        ldr     r12, =0x80020f6d         @ original target (Thumb _panic body)
        bx      r12
        .ltorg
