SECTIONS {
    . = 0x81000000;
    .image : {
        *(.header)
        *(.entry) *(.text*)
        . = ALIGN(4);
        __hooks_start = .; KEEP(*(.hooks)) __hooks_end = .;
        *(.rodata*) *(.data*) *(.sdata*) *(.sbss*) *(.bss*) *(COMMON)
        . = ALIGN(32);
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) *(.gnu*) }
}
