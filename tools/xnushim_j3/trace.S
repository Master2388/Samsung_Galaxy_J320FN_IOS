/*
 * Entry trampolines for XNU kernel functions (Run 45 progress tracing).
 * The first 8 bytes of each target are replaced with "ldr.w pc, [pc]"
 * + hook address by mkxnu_j3.py.  Each hook preserves args, logs one
 * marker character (only after exy_dbg_watch is armed at md1 S9), then
 * replays the displaced original instructions and resumes the function.
 */
        .syntax unified
        .text
        .thumb

        .thumb_func
        .global exy_trace_buf_biowait
exy_trace_buf_biowait:
        push    {r0-r3, r9, lr}
        movs    r0, #0x57               @ 'W'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        push    {r4-r7, lr}             @ displaced 0x800dc48c
        add     r7, sp, #12
        str.w   r8, [sp, #-4]!
        ldr     r12, =0x800dc495        @ resume 0x800dc494 (Thumb)
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_buf_brelse
exy_trace_buf_brelse:
        push    {r0-r3, r9, lr}
        movs    r0, #0x42               @ 'B'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        push    {r4-r7, lr}             @ displaced 0x800db6a8
        add     r7, sp, #12
        stmdb   sp!, {r8, sl}
        ldr     r12, =0x800db6b1
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_buf_invalidateblks
exy_trace_buf_invalidateblks:
        push    {r0-r3, r9, lr}
        movs    r0, #0x49               @ 'I'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        push    {r4-r7, lr}             @ displaced 0x800dbdf0
        add     r7, sp, #12
        stmdb   sp!, {r8, sl, fp}
        ldr     r12, =0x800dbdf9
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_msleep
exy_trace_msleep:
        push    {r0-r3, r9, lr}
        movs    r0, #0x53               @ 'S'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        push    {r4-r7, lr}             @ displaced 0x802b0d14
        add     r7, sp, #12
        stmdb   sp!, {r8, sl, fp}
        ldr     r12, =0x802b0d1d
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_wakeup
exy_trace_wakeup:
        push    {r0-r3, r9, lr}
        movs    r0, #0x4b               @ 'K'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        movs    r1, #0                  @ displaced 0x802b0ebc
        movs    r2, #0
        ldr     r12, =0x8002ca11        @ tail target 0x8002ca10 (Thumb)
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_lck_mtx_lock
exy_trace_lck_mtx_lock:
        push    {r0-r3, r9, lr}
        movs    r0, #0x6d               @ 'm'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        str.w   r7, [sp, #-4]!          @ displaced 0x800c2ae8
        mov     r7, sp
        mov     r2, r0
        ldr     r12, =0x800c2af1
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_lck_mtx_unlock
exy_trace_lck_mtx_unlock:
        push    {r0-r3, r9, lr}
        movs    r0, #0x75               @ 'u'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        str.w   r7, [sp, #-4]!          @ displaced 0x800c2b78
        mov     r7, sp
        mov     r2, r0
        ldr     r12, =0x800c2b81
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_lck_rw_done
exy_trace_lck_rw_done:
        push    {r0-r3, r9, lr}
        movs    r0, #0x44               @ 'D'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        push    {r4, r7, lr}            @ displaced 0x800c2774
        add     r7, sp, #4
        dmb     ish
        ldr     r12, =0x800c277d
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_lck_rw_lock_shared
exy_trace_lck_rw_lock_shared:
        push    {r0-r3, r9, lr}
        movs    r0, #0x6c               @ 'l'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        mrc     p15, 0, r1, c13, c0, 4  @ displaced 0x800c21c4
        ldr.w   r2, [r1, #136]          @ 0x88
        ldr     r12, =0x800c21cd
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_lck_rw_lock_exclusive
exy_trace_lck_rw_lock_exclusive:
        push    {r0-r3, r9, lr}
        movs    r0, #0x78               @ 'x'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        mrc     p15, 0, r1, c13, c0, 4  @ displaced 0x800c2208
        ldr.w   r2, [r1, #136]          @ 0x88
        ldr     r12, =0x800c2211
        bx      r12
        .ltorg

        .thumb_func
        .global exy_trace_thread_block
exy_trace_thread_block:
        push    {r0-r3, r9, lr}
        movs    r0, #0x74               @ 't'

        mov     r1, lr                  @ caller return address
        bl      exy_trace_char
        pop     {r0-r3, r9, lr}
        movs    r1, #0                  @ displaced 0x8002c8d8
        movs    r2, #0
        ldr     r12, =0x8002d5c5        @ tail target 0x8002d5c4
        bx      r12
        .ltorg
