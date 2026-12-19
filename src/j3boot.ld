/*
 * Link at the address where the SM-J320FN bootloader enters the kernel.
 * Stock boot.img uses kernel_offset 0x8000 with an implicit 0x80000000
 * DRAM base; the ARM Linux zreladdr for this board is 0x80008000
 * (arch/arm/mach-sc/Makefile.boot).
 */
ENTRY(_start)

SECTIONS
{
    . = 0x80008000;
    __image_start = .;

    .text : ALIGN(4096) {
        KEEP(*(.text.boot))
        KEEP(*(.vectors))
        *(.text .text.*)
    }

    .rodata : ALIGN(4096) {
        *(.rodata .rodata.*)
    }

    .data : ALIGN(4096) {
        *(.data .data.*)
        *(.got .got.*)
    }

    __bss_start = .;
    .bss : ALIGN(4096) {
        *(.bss .bss.*)
        *(COMMON)
    }
    __bss_end = .;

    . = ALIGN(4096);
    __image_end = .;
    __image_size = __image_end - __image_start;

    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
