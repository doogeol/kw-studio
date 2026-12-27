/* Memory of the test firmware. A derived chip replaces the two origins (test_modules_m0.py). The arena of fw.c for modules is
 * in .bss or, on the derived chip, behind the image in code RAM.
 * 테스트 펌웨어의 메모리다. 파생 칩은 두 시작 주소를 바꾼다(test_modules_m0.py). fw.c의 모듈용 영역은 .bss에 있고 파생
 * 칩에서는 코드 RAM의 이미지 뒤에 있다. */
MEMORY
{
    CODE (rwx) : ORIGIN = 0x00000000, LENGTH = 64K
    DATA (rw)  : ORIGIN = 0x20000000, LENGTH = 48K
}
ENTRY(emu_boot)
__aeabi_unwind_cpp_pr0 = 0;                /* as in arch/common/image.ld.in: no unwinder for the tables of libgcc.a
                                            * arch/common/image.ld.in처럼 libgcc.a의 테이블 때문에 언와인더가 들어오지 않게
                                            * 한다. */
__aeabi_unwind_cpp_pr1 = 0;
SECTIONS
{
    .text : { KEEP(*(.pad)) KEEP(*(.text.keep)) *(.text*) *(.rodata*) . = ALIGN(4); } > CODE
    __code_free = ALIGN(ADDR(.text) + SIZEOF(.text), 8);
    .data : { KEEP(*(.datapad)) *(.data*) . = ALIGN(4); } > DATA
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(8); __bss_end = .; } > DATA
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
