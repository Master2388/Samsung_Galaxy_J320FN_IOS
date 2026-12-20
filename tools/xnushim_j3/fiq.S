/*
 * SC9830 tbd FIQ handler and get_timebase / get_decrementer for the
 * iPhone4,1 n94 kernelcache shim (adapted from m0xnu fiq.S, GPL-3.0).
 *
 * r8 = cpu_data, r10 = timer_base (GPTIMER0 VA returned by exy_timer_init).
 * Timer: GPTIMER0 timer1 = free-running 32.768 kHz timebase (count up,
 * returned as 32-bit inverted CNT_RD); timer0 one-shot = decrementer,
 * GIC SPI 28 (ID 60) routed as Group 0 FIQ.
 */
        .syntax unified
        .arm

        .global exy_fiq
exy_fiq:
        mrc     p15, 0, r9, c0, c0, 5   @ MPIDR
        and     r9, r9, #3              @ cpu_id 0..3
        ldr     sp, =gicc
        ldr     sp, [sp]                @ GICv2 CPU interface (banked)
        ldr     r12, [sp, #0x0c]        @ GICC_IAR
        ubfx    sp, r12, #0, #10
        mov     r11, sp                 @ save interrupt ID
        cmp     sp, #60                 @ timer0 -> clear TMR_INT(0)
        bne     5f
        ldr     sp, [r10, #0x0c]        @ TMR_INT(0)
        orr     sp, sp, #8              @ clear bit 3
        str     sp, [r10, #0x0c]
        b       4f
5:
        cmp     r11, #63                @ AP system timer -> ack SYSCNT
        bne     4f
        mov     sp, #8
        ldr     r9, =0x40230000
        str     sp, [r9, #8]            @ SYSCNT_CTL = 8 (clear)
        mrc     p15, 0, r9, c0, c0, 5
        and     r9, r9, #3
4:
        ldr     sp, =gicc
        ldr     sp, [sp]
        str     r12, [sp, #0x10]        @ GICC_EOIR
        ubfx    sp, r12, #0, #10
        cmp     sp, #16                 @ SGI? hand back as group 1 IRQ
        bhs     2f
        mov     r12, #1
        lsl     r12, r12, r9
        orr     sp, sp, r12, lsl #16
        orr     sp, sp, #0x8000         @ NSATT = 1 (group 1)
        ldr     r12, =gicd
        ldr     r12, [r12]
        dsb
        str     sp, [r12, #0xf00]       @ GICD_SGIR
2:
        ldr     sp, =exy_fiq_sample
        add     r12, sp, r9, lsl #2
        ldr     r12, [r12, #16]
        add     r12, r12, #1
        add     sp, sp, r9, lsl #2
        str     r12, [sp, #16]
        cmp     r9, #0
        bne     3f
        ldr     sp, =exy_fiq_sample
        str     lr, [sp]
        ldr     r12, [sp, #4]
        add     r12, r12, #1
        str     r12, [sp, #4]
        ldr     r12, [r10, #0x30]       @ GPTIMER0 timer1 CNT_RD
        str     r12, [sp, #8]
        mrs     r12, spsr
        str     r12, [sp, #12]
        ldr     r12, =exy_fiq_id
        str     r11, [r12]
        @ Call exy_debug_poll only after armed (the .drv region is not
        @ executable until later in XNU init).
        ldr     r12, =exy_dbg_watch
        ldr     r12, [r12]
        cmp     r12, #0
        beq     8f
        ldr     sp, =exy_fiq_stack
        add     sp, sp, #2048
        stmdb   sp!, {r0-r12, lr}
        ldr     r12, =exy_debug_poll
        blx     r12
        ldmia   sp!, {r0-r12, lr}
8:
3:
        mrs     r12, spsr
        tst     r12, #0x80              @ IRQs masked while decrementer expired?
        beq     1f
        ldr     r12, [r8, #0x30]
        tst     r12, #0x80000000
        beq     1f
        ldr     r12, =gicd
        ldr     r12, [r12]
        mov     sp, #1
        lsl     sp, sp, r9
        lsl     sp, sp, #16
        orr     sp, sp, #0x8000         @ NSATT = 1, SGI 0
        dsb
        str     sp, [r12, #0xf00]
1:
        mvn     sp, #0
        str     sp, [r8, #0x70]         @ cpu_data decrementer = expired
        ldr     r9, =exy_fiq
        ldr     pc, =0x800c6c4c         @ generic fleh_fiq
        .ltorg

/*
 * tbd get_timebase/get_decrementer(_, _, _, cpu_data): no stack use.
 * r12 = timer_base (cpu_data+0x84) = GPTIMER0 VA.
 */
        .global exy_get_timebase
exy_get_timebase:
        ldr     r12, [r3, #0x84]
        ldr     r0, [r12, #0x30]        @ timer1 CNT_RD counts down
        mvn     r0, r0                  @ count up (32-bit wraps every 36 h)
        mov     r1, #0
        ldr     r2, [r3, #0x50]         @ + cpu_data timebase offset
        adds    r0, r0, r2
        ldr     r2, [r3, #0x54]
        adc     r1, r1, r2
        bx      lr

        .global exy_get_decrementer
exy_get_decrementer:                    @ ticks to exy_deadline[cpu]
        ldr     r12, [r3, #0x84]
        ldr     r0, [r12, #0x30]
        mvn     r0, r0
        mov     r1, #0
        ldrh    r12, [r3, #0]
        and     r12, r12, #3
        ldr     r2, =exy_deadline
        add     r12, r2, r12, lsl #3
        ldrd    r2, r3, [r12]
        subs    r0, r2, r0
        sbcs    r1, r3, r1
        movlt   r0, #0
        bxlt    lr
        cmp     r1, #0
        cmpeq   r0, #0x80000000
        mvnhs   r0, #0x80000000
        bx      lr
        .ltorg

        .data
        .balign 32
        .global exy_fiq_sample
exy_fiq_sample:
        .word   0, 0, 0, 0, 0, 0, 0, 0
        .global exy_fiq_id
exy_fiq_id:
        .word   0
