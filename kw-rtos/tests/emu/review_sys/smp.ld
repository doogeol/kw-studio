/* Multi-core test programs: code in ROM; variables start as zero, because RAM does (no start-up copying).
 * 멀티코어 테스트 프로그램이다. 코드는 ROM에 둔다. RAM이 0으로 시작하므로 변수도 처음에는 0이다. 기동 시 복사하지 않는다. */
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
