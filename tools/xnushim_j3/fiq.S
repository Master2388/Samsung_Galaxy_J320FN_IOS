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
        @ Diagnostic: record every FIQ entry (interrupted SPSR mode, LR,
        @ a small ring) to persistent shim data for panic snapshots.
        @ Uses only r9/r12/sp (all scratch in this handler) and preserves
        @ r0-r8/r10/lr.
        ldr     sp, =exy_fiq_dbg
        ldr     r12, =exy_fiq
        cmp     r9, r12
        beq     Ldbg_sb_ok
        ldr     r12, [sp, #4]
        add     r12, r12, #1
        str     r12, [sp, #4]
Ldbg_sb_ok:
        ldr     r12, [sp, #0]
        add     r12, r12, #1
        str     r12, [sp, #0]
        mrs     r12, spsr
        str     lr, [sp, #32]
        str     r12, [sp, #36]
        ldr     r9, [sp, #0]
        and     r9, r9, #3
        add     r9, sp, r9, lsl #3
        str     lr, [r9, #64]
        str     r12, [r9, #68]
        and     r9, r12, #0x1f
        cmp     r9, #0x10
        beq     Ldbg_u
        cmp     r9, #0x13
        beq     Ldbg_s
        cmp     r9, #0x12
        beq     Ldbg_i
        cmp     r9, #0x11
        beq     Ldbg_f
        ldr     r9, [sp, #28]
        add     r9, r9, #1
        str     r9, [sp, #28]
        b       Ldbg_path
Ldbg_u:
        ldr     r9, [sp, #8]
        add     r9, r9, #1
        str     r9, [sp, #8]
        b       Ldbg_path
Ldbg_s:
        ldr     r9, [sp, #12]
        add     r9, r9, #1
        str     r9, [sp, #12]
        b       Ldbg_path
Ldbg_i:
        ldr     r9, [sp, #16]
        add     r9, r9, #1
        str     r9, [sp, #16]
        b       Ldbg_path
Ldbg_f:
        ldr     r9, [sp, #20]
        add     r9, r9, #1
        str     r9, [sp, #20]
Ldbg_path:
        tst     r12, #0x80
        bne     Ldbg_p_i1
        and     r9, r12, #0xf
        cmp     r9, #0
        beq     Ldbg_p_user
        ldr     r9, [sp, #44]
        add     r9, r9, #1
        str     r9, [sp, #44]
        b       Ldbg_done
Ldbg_p_user:
        ldr     r9, [sp, #40]
        add     r9, r9, #1
        str     r9, [sp, #40]
        b       Ldbg_done
Ldbg_p_i1:
        ldr     r9, [sp, #48]
        add     r9, r9, #1
        str     r9, [sp, #48]
Ldbg_done:
        ldr     sp, =gpt0               @ use current (possibly remapped) timer VA
        ldr     r10, [sp]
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
        cmp     r11, #61                @ core 1's timer -> clear APTIMER0 TMR_INT(0)
        bne     6f
        ldr     r9, =apt0
        ldr     r9, [r9]
        ldr     sp, [r9, #0x0c]
        orr     sp, sp, #8
        str     sp, [r9, #0x0c]
        ldr     r9, =exy_apt_ticks      @ proves that core 1's own timer works
        ldr     sp, [r9]
        add     sp, sp, #1
        str     sp, [r9]
        mrc     p15, 0, r9, c0, c0, 5
        and     r9, r9, #3
        b       4f
6:
        cmp     r11, #63                @ AP system timer -> ack SYSCNT
        bne     4f
        mov     sp, #8
        ldr     r9, =syscnt
        ldr     r9, [r9]
        str     sp, [r9, #8]            @ SYSCNT_CTL = 8 (clear), high VA
        mrc     p15, 0, r9, c0, c0, 5
        and     r9, r9, #3
4:
        ldr     sp, =gicc
        ldr     sp, [sp]
        str     r12, [sp, #0x10]        @ GICC_EOIR
        ubfx    sp, r12, #0, #10
        cmp     sp, #15                 @ SGI? hand back as group 1 IRQ.  SGI 15 is core 0
        bhs     2f                      @ asking core 1 for a sample: nothing to hand back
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
        beq     7f
        ldr     sp, =exy_core1_sample   @ for the status line
        str     lr, [sp]
        mrs     r12, spsr
        str     r12, [sp, #4]
        b       3f
7:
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
        ldr     r12, =exy_fiq_regs
        stmia   r12, {r0-r7}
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

/*
 * pmap_startup's loop hands every page from the end of the kernel to the end of memory to the VM.
 * Its "cmp r9, r3; beq done" (0x80033086) calls this instead: r3 = next page, r9 = end.  Pages the
 * phone reserves for the modem are stepped over.  They stay mapped but iOS never uses them.
 */
        .thumb
        .thumb_func
        .global exy_page_skip
exy_page_skip:
        push    {r0, r1, r2}
        ldr     r0, =exy_mem_holes
1:      ldm     r0!, {r1, r2}
        cbz     r1, 2f
        cmp     r3, r1
        blo     1b
        cmp     r3, r2
        bhs     1b
        mov     r3, r2
        b       1b
2:      pop     {r0, r1, r2}
        cmp     r9, r3
        beq     3f
        bx      lr
3:      ldr     pc, =0x800330f3         @ loop done
        .ltorg
        .arm

/*
 * Core 1 arrives here from the boot ROM: MMU and caches off, physical = virtual.
 * Sets up its own (banked) interrupt registers and enters the kernel's start_cpu.
 */
        .section .drv.text, "ax", %progbits
        .balign 4
        .global exy_smp_entry
exy_smp_entry:
        cpsid   aif, #0x13
        mrc     p15, 0, r2, c0, c0, 5
        and     r2, r2, #3
        ldr     r0, =0x12001000         @ GICD
        mvn     r1, #0
        str     r1, [r0, #0x180]        @ banked IDs 0..31: off, not pending, group 1
        str     r1, [r0, #0x280]
        mvn     r1, #0x8000             @ except SGI 15: group 0 (FIQ)
        str     r1, [r0, #0x080]
        ldr     r1, =0x80808080
        add     r3, r0, #0x400
        mov     r4, #8
1:      str     r1, [r3], #4
        subs    r4, r4, #1
        bne     1b
        ldr     r1, =0x8001
        str     r1, [r0, #0x100]        @ SGI 0 (IPI), SGI 15 (sample)
        ldr     r0, =0x12002000         @ GICC
        mov     r1, #0xf0
        str     r1, [r0, #0x04]
        mov     r1, #0x0f               @ as on core 0
        str     r1, [r0, #0x00]
        ldr     r3, =exy_smp_entered
        mov     r4, #1
        str     r4, [r3, r2, lsl #2]
        ldr     r0, =exy_smp_boot_info
        ldr     r3, =exy_smp_cpu_data_pa
        ldr     r1, [r3, r2, lsl #2]
        dsb
        isb
        ldr     pc, =0x800c7010         @ start_cpu
        .ltorg

        .data
        .balign 4
exy_mem_holes:                          @ start, end; sorted (Samsung DTS /memreserve/)
        .word   0x87800000, 0x87d00000  @ shared memory with the modem
        .word   0x89600000, 0x8d980000  @ modem
        .word   0x94000000, 0x94010000  @ PRAM_PA in mkxnu_j3.py: the kernel's panic log
        .word   0, 0
        .balign 32
        .global exy_fiq_sample
exy_fiq_sample:
        .word   0, 0, 0, 0, 0, 0, 0, 0
        .global exy_core1_sample
exy_core1_sample:                       @ core 1's last FIQ: lr, spsr
        .word   0, 0
        .global exy_apt_ticks
exy_apt_ticks:                          @ interrupts from core 1's own timer
        .word   0
        .global exy_fiq_id
exy_fiq_id:
        .word   0
        .global exy_fiq_dbg
        .balign 32
exy_fiq_dbg:
        /* 0 total, 4 bad_sb, 8 cnt_user, 12 cnt_svc, 16 cnt_irq,
         * 20 cnt_fiq, 24 cnt_abt, 28 cnt_other, 32 last_lr,
         * 36 last_spsr, 40 path_user, 44 path_cd4(I=0 kernel),
         * 48 path_p3(I=1), 52..60 spare, 64..127 ring of 8 (lr,spsr) */
        .space  96
