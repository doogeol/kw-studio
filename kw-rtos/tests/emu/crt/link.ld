/* Memory layout of the C test programs: code and constants in ROM, .data copied to RAM by the start code.
 * C 테스트 프로그램의 메모리 배치다. 코드와 상수는 ROM에 두고 시작 코드가 .data를 RAM으로 복사한다. */
MEMORY
{
    ROM (rx)  : ORIGIN = 0x00000000, LENGTH = 0x40000
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x40000
}
ENTRY(reset_handler)
__aeabi_unwind_cpp_pr0 = 0;                /* as in arch/common/image.ld.in: no unwinder for the tables of libgcc.a
                                            * arch/common/image.ld.in처럼 libgcc.a의 테이블 때문에 언와인더가 들어오지 않게
                                            * 한다. */
__aeabi_unwind_cpp_pr1 = 0;
SECTIONS
{
    .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) . = ALIGN(4); } > ROM
    __data_load = LOADADDR(.data);
    .data : { __data_start = .; *(.data*) . = ALIGN(4); __data_end = .; } > RAM AT > ROM
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    __stack_top = ORIGIN(RAM) + LENGTH(RAM);
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
