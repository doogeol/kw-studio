/* Memory layout of the C test programs: code and constants in ROM, .data copied to RAM by the start code. */
MEMORY
{
    ROM (rx)  : ORIGIN = 0x00000000, LENGTH = 0x40000
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x40000
}
ENTRY(reset_handler)
__aeabi_unwind_cpp_pr0 = 0;                /* as in arch/common/image.ld.in: no unwinder for the tables of libgcc.a */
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
