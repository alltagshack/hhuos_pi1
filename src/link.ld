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
     * Heap area. 0x1C000000 assumes 512 MB RAM with the default 64 MB GPU
     * split. The framebuffer will later be reserved separately.
     */
    . = ALIGN(8);
    __heap_start = .;
    __heap_end = 0x1C000000;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
