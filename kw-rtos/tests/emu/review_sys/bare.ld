/* Code in ROM, variables in RAM, no start code: the host sets up the cores. */
MEMORY
{
    ROM (rx)  : ORIGIN = 0x00000000, LENGTH = 0x8000
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x1000
}
SECTIONS
{
    .vectors : { LONG(0x20001000) . = 0x100; } > ROM
    .text : { *(.text*) *(.rodata*) } > ROM
    .bss (NOLOAD) : { *(.bss*) *(COMMON) } > RAM
}
