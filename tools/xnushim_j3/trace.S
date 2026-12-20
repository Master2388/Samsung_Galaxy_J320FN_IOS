/*
 * Targeted HFS mount milestone call wrappers (Run 48).
 * mkxnu_j3.py redirects selected `bl` call sites to these core
 * trampolines; each prints <digit> and tail-calls the original target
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

        CALLWRAP exy_call_1, 0x31, 0x80042c15  @ 1: kernel_thread_start (scanner)
        CALLWRAP exy_call_2, 0x32, 0x8025d7ad  @ 2: hfs_systemfile_lock(bitmap)
        CALLWRAP exy_call_3, 0x33, 0x8027607d  @ 3: ScanUnmapBlocks
        CALLWRAP exy_call_4, 0x34, 0x8002ca11  @ 4: wakeup(scan_var COMPLETED)
        CALLWRAP exy_call_5, 0x35, 0x800dbdf1  @ 5: buf_invalidateblks
        CALLWRAP exy_call_6, 0x36, 0x802446d1  @ 6: privatedir FILE_HARDLINKS
        CALLWRAP exy_call_7, 0x37, 0x802446d1  @ 7: privatedir DIR_HARDLINKS
        CALLWRAP exy_call_8, 0x38, 0x8025cc81  @ 8: hfs_remove_orphans
        CALLWRAP exy_call_9, 0x39, 0x8025d215  @ 9: hfs_erase_unused_nodes
        CALLWRAP exy_call_a, 0x61, 0x8023e9b1  @ a: hfs_recording_init
