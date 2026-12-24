/* Linker script for kw-rtos modules of the old format KWM1 (scripts/kwmod_v1.py). The module is linked at address 0;
 * the loader adds the real load address to every absolute word. */
ENTRY(kwm_info)

SECTIONS
{
    . = 0;
    .text :
    {
        KEEP(*(.kwm.info))
        *(.text*)
        *(.glue_7) *(.glue_7t) *(.vfp11_veneer) *(.v4_bx)
        *(.rodata*)
        . = ALIGN(4);
    }
    .data :
    {
        *(.data*)
        . = ALIGN(4);
    }
    .bss (NOLOAD) :
    {
        *(.bss*)
        *(COMMON)
        . = ALIGN(8);
    }
    /DISCARD/ :
    {
        *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*)
        *(.init_array*) *(.fini_array*) *(.preinit_array*)
    }
}
