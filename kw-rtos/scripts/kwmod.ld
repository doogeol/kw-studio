/* kw-rtos module (.kwm), all CPU kinds. Linked at address 0; the loader adds the load address to every
 * address word. Link with -q -e 0. The input patterns of the other architecture match nothing. */
PHDRS                                               /* no segment that is writable and executable: ld 2.39 and later warn of one */
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
/* The unwind tables of libgcc.a, discarded below, name these. As numbers they keep the C++ unwinder out of a module: the
 * signed 64-bit division of GCC 10 for a Cortex-M0 has such tables. */
__aeabi_unwind_cpp_pr0 = 0;
__aeabi_unwind_cpp_pr1 = 0;
SECTIONS
{
    . = 0;
    .text :
    {
        __kwm_self = .;                             /* image word 0: how the module names itself to the firmware (kw/device.h) */
        *(.text .text.*)
        *(.glue_7) *(.glue_7t) *(.vfp11_veneer) *(.v4_bx)
        *(.kwm.imp)                                 /* generated: veneers and import slots */
        *(.rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        __kwm_text_end = .;                         /* nothing before this point is written after loading */
    } :text
    .data :
    {
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
    } :data
    .bss (NOLOAD) :
    {
        *(.bss .bss.* .sbss .sbss.* .scommon)
        *(COMMON)
        . = ALIGN(4);
    }
    .kwm.info 0xF0000000 (INFO) :                   /* read by the packer, not part of the image */
    {
        KEEP(*(.kwm.info))
    } :NONE
    .kwm.reject 0xF1000000 (INFO) :
    {
        KEEP(*(.init_array* .fini_array* .preinit_array* .ctors* .dtors*))
        *(.got* .plt* .iplt* .rel.iplt* .rela.iplt* .tdata* .tbss*)
    }
    ASSERT(SIZEOF(.kwm.reject) == 0,
           "a module cannot have constructors, a GOT, a PLT or thread-local data")
    ASSERT(SIZEOF(.kwm.info) == 0 || SIZEOF(.kwm.info) == 40,
           "a module has at most one KW_MODULE() or KW_APP()")
    /DISCARD/ :
    {
        *(.ARM.exidx* .ARM.extab* .eh_frame* .comment .note* .riscv.attributes)
    }
}
