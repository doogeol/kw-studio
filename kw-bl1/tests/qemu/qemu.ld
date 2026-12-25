/* Tests on QEMU: the memory of its boards mps2-an385, -an386 and -an500. CMakeLists.txt sets qemu_ram: it is not at the same
 * address on all of them. */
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
    end = .;                            /* the heap of newlib begins here and grows towards the stack */
    stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
