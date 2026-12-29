/*
 * The GPU firmware loads kernel.img to 0x8000 on a Raspberry Pi 1.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x8000;

    .text : {
        KEEP(*(.text.boot))
        *(.text*)
    }

    .rodata : {
        *(.rodata*)
    }

    .init_array : {
        . = ALIGN(4);
        __init_array_start = .;
        KEEP(*(.init_array*))
        __init_array_end = .;
    }

    .data : {
        *(.data*)
    }

    .bss (NOLOAD) : {
        . = ALIGN(8);
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    }

    /*
     * The firmware loads sdcard/ramdisk.bin to 0x100000 (config.txt,
     * ramfsaddr), 512 KiB are reserved for it up to 0x180000. The
     * kernel itself must stay below that.
     */
    ASSERT(. <= 0x100000, "kernel overlaps the ramdisk area at 0x100000")

    /*
     * Heap area. It starts behind the ramdisk area. 0x1C000000
     * assumes 512 MB RAM with the default 64 MB GPU split. The
     * framebuffer will later be reserved separately.
     */
    . = 0x180000;
    __heap_start = .;
    __heap_end = 0x1C000000;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
