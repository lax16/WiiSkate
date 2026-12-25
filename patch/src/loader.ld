SECTIONS {
    . = 0x80004000;
    .image : { *(.entry) *(.text*) *(.rodata*) *(.data*) }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) *(.gnu*) }
}
