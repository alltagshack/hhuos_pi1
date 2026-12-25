SECTIONS
{
    _START = 0x80000;     /* Kernel load address for AArch64 */
    . = _START;
    .text : { KEEP(*(.text.boot)) *(.text .text.* .gnu.linkonce.t*) }
    .rodata : { *(.rodata .rodata.* .gnu.linkonce.r*) }
    PROVIDE(_data = .);
    .data : { *(.data .data.* .gnu.linkonce.d*) }
    .bss (NOLOAD) : {
        . = ALIGN(16);
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end = .;
    }
    /* align to END to a 16 Byte boundery */
    . = ALIGN(16);
    /* Kernel size should by < 262KB or modify _STACKADDR_.. */
    _END = .;

   /DISCARD/ : { *(.comment) *(.gnu*) *(.note*) *(.eh_frame*) }
}
__bss_size = (__bss_end - __bss_start)>>3;

/* 0.5 MB Kernel stack size */
_STACKADDR     =  _START;

/* alternative: _END + 0x80000; */
_STACKADDR_EL1 = 0x140000;

/* hypervisor calls UNUSED!! */
_STACKADDR_EL2 = 0x1C0000;
