/* Memory of the test firmware. A derived chip replaces the two origins (test_modules_m0.py). The arena of fw.c for modules is
 * in .bss or, on the derived chip, behind the image in code RAM. */
MEMORY
{
    CODE (rwx) : ORIGIN = 0x00000000, LENGTH = 64K
    DATA (rw)  : ORIGIN = 0x20000000, LENGTH = 48K
}
ENTRY(emu_boot)
__aeabi_unwind_cpp_pr0 = 0;                /* as in arch/common/image.ld.in: no unwinder for the tables of libgcc.a */
__aeabi_unwind_cpp_pr1 = 0;
SECTIONS
{
    .text : { KEEP(*(.pad)) KEEP(*(.text.keep)) *(.text*) *(.rodata*) . = ALIGN(4); } > CODE
    __code_free = ALIGN(ADDR(.text) + SIZEOF(.text), 8);
    .data : { KEEP(*(.datapad)) *(.data*) . = ALIGN(4); } > DATA
    .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(8); __bss_end = .; } > DATA
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
