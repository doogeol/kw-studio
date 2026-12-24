/* Multi-core test programs: code in ROM; variables start as zero, because RAM does (no start-up copying). */
MEMORY
{
    ROM (rx)  : ORIGIN = 0x00000000, LENGTH = 0x8000
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x4000
}
ENTRY(reset_handler)
SECTIONS
{
    .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) } > ROM
    .bss (NOLOAD) : { *(.bss*) *(COMMON) } > RAM
    __stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
