/* Code in ROM, variables in RAM, no start code: the host sets up the cores.
 * 코드는 ROM에, 변수는 RAM에 둔다. 호스트가 코어를 준비하므로 시작 코드가 없다. */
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
