/* Tests on QEMU: the memory of its boards mps2-an385, -an386 and -an500. CMakeLists.txt sets qemu_ram: it is not at the same
 * address on all of them.
 * QEMU 테스트에서 사용하는 mps2-an385, -an386, -an500 보드의 메모리다. 보드마다 주소가 달라 CMakeLists.txt에서 qemu_ram을
 * 설정한다. */
MEMORY
{
    CODE (rx) : ORIGIN = 0x00000000, LENGTH = 4M
    RAM (rw)  : ORIGIN = qemu_ram, LENGTH = 16M
}
ENTRY(reset)
SECTIONS
{
    .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) *(.eh_frame*) } > CODE
    .ARM.extab : { *(.ARM.extab*) } > CODE
    .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > CODE
    .data : { *(.data*) } > RAM
    .bss (NOLOAD) : { . = ALIGN(8); *(.bss*) *(COMMON) . = ALIGN(8); } > RAM
    end = .;                            /* the heap of newlib begins here and grows towards the stack
                                         * newlib의 힙은 여기서 시작해 스택 방향으로 커진다 */
    stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
