/* 16 KiB of ROM and 128 KiB of RAM: the memory map of the example in the README. */
MEMORY
{
    ROM (rx)  : ORIGIN = 0x00000000, LENGTH = 0x4000
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x20000
}
ENTRY(reset_handler)
SECTIONS
{
    .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) . = ALIGN(4); } > ROM
    __data_load = LOADADDR(.data);
    .data : { __data_start = .; *(.data*) . = ALIGN(4); __data_end = .; } > RAM AT > ROM
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    __stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
