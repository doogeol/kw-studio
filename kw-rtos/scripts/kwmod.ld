/* kw-rtos module (.kwm), all CPU kinds. Linked at address 0; the loader adds the load address to every
 * address word. Link with -q -e 0. The input patterns of the other architecture match nothing.
 * 모든 CPU 종류에 쓰는 kw-rtos 모듈(.kwm)이다. 주소 0에 링크하고 로더가 각 주소 워드에 로드 주소를 더한다. -q -e 0으로
 * 링크한다. 다른 아키텍처의 입력 패턴에는 아무것도 일치하지 않는다. */
PHDRS                                               /* no segment that is writable and executable: ld 2.39 and later warn of one
                                                     * 쓰기와 실행이 모두 가능한 세그먼트가 있으면 ld 2.39 이상에서 경고하므로
                                                     * 만들지 않는다. */
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
/* The unwind tables of libgcc.a, discarded below, name these. As numbers they keep the C++ unwinder out of a module: the
 * signed 64-bit division of GCC 10 for a Cortex-M0 has such tables.
 * 아래에서 버리는 libgcc.a의 언와인드 테이블이 이 심벌을 참조한다. 숫자로 정의해 C++ 언와인더가 모듈에 들어오지 않게 한다. GCC
 * 10의 Cortex-M0용 부호 있는 64비트 나눗셈에 이런 테이블이 있다. */
__aeabi_unwind_cpp_pr0 = 0;
__aeabi_unwind_cpp_pr1 = 0;
SECTIONS
{
    . = 0;
    .text :
    {
        __kwm_self = .;                             /* image word 0: how the module names itself to the firmware (kw/device.h)
                                                     * 이미지 워드 0은 모듈이 펌웨어에 자기 이름을 알리는
                                                     * 방식이다(kw/device.h). */
        *(.text .text.*)
        *(.glue_7) *(.glue_7t) *(.vfp11_veneer) *(.v4_bx)
        *(.kwm.imp)                                 /* generated: veneers and import slots / 생성되는 veneer와 가져오기 slot */
        *(.rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        __kwm_text_end = .;                         /* nothing before this point is written after loading
                                                     * 로드 후에는 이 지점 앞의 영역에 쓰지 않는다. */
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
    .kwm.info 0xF0000000 (INFO) :                   /* read by the packer, not part of the image
                                                     * 패커가 읽지만 이미지에는 들어가지 않는다. */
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
