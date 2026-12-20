/*
 * Targeted HFS mount milestone call wrappers (Run 49).
 * mkxnu_j3.py redirects selected `bl` call sites to these core
 * trampolines; each prints <marker> and tail-calls the original target
 * with arguments and LR preserved.
 */
        .syntax unified
        .text
        .thumb

.macro CALLWRAP name, mark, target
        .thumb_func
        .global \name
\name:
        push    {r0-r3, r9, lr}
        movs    r0, #\mark
        bl      exy_mark_char
        pop     {r0-r3, r9, lr}
        ldr     r12, =\target
        bx      r12
        .ltorg
.endm

/* print marker before and after a 4-arg call, preserving return value r0 */
.macro CALLWRAP4_BOTH name, mark, mark2, target
        .thumb_func
        .global \name
\name:
        push    {r4, r5, r9, lr}
        push    {r0-r3}
        movs    r0, #\mark
        bl      exy_mark_char
        pop     {r0-r3}
        ldr     r12, =\target
        blx     r12
        mov     r5, r0
        movs    r0, #\mark2
        bl      exy_mark_char
        mov     r0, r5
        pop     {r4, r5, r9, pc}
        .ltorg
.endm

        CALLWRAP exy_call_1, 0x31, 0x80042c15  @ 1: kernel_thread_start (scanner)
        CALLWRAP exy_call_2, 0x32, 0x8025d7ad  @ 2: hfs_systemfile_lock(bitmap)
        CALLWRAP exy_call_3, 0x33, 0x8027607d  @ 3: ScanUnmapBlocks
        CALLWRAP exy_call_4, 0x34, 0x8002ca11  @ 4: wakeup(scan_var COMPLETED)
        CALLWRAP4_BOTH exy_call_5a, 0x35, 0x65, 0x800dbdf1 @ 5 .. e: buf_invalidateblks
        CALLWRAP exy_call_6, 0x36, 0x802446d1  @ 6: privatedir FILE_HARDLINKS
        CALLWRAP exy_call_7, 0x37, 0x802446d1  @ 7: privatedir DIR_HARDLINKS
        CALLWRAP exy_call_8, 0x38, 0x8025cc81  @ 8: hfs_remove_orphans
        CALLWRAP4_BOTH exy_call_9a, 0x39, 0x69, 0x8025d215 @ 9 .. i: hfs_erase_unused_nodes
        CALLWRAP exy_call_b, 0x62, 0x800c2ae9  @ b: lck_mtx_lock before mount return
        CALLWRAP exy_call_c, 0x63, 0x800c2b79  @ c: lck_mtx_unlock before mount return

        CALLWRAP exy_call_l, 0x6c, 0x801043ed  @ l: VNOP_IOCTL DKIOCISVIRTUAL
        CALLWRAP4_BOTH exy_call_q4, 0x71, 0x51, 0x80245995 @ q/Q: hfs_generate_volume_notifications
        CALLWRAP4_BOTH exy_call_r4, 0x72, 0x52, 0x802573c9 @ r/R: hfs_flushvolumeheader
        CALLWRAP exy_call_s, 0x73, 0x80025029  @ s: kfree (end of hfs_mountfs)
