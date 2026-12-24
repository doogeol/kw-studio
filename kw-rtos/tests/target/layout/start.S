/* Start code of the layout test, ARMv6-M instructions only. One core uses its stack; the others stay in a
 * loop that needs none. Follows the start contract of kw/linker.h. */
#include "kw/kw_config.h"
#include <kw_soc.h>
    .syntax unified
    .cpu cortex-m0
    .thumb

    .section .kw_vectors, "a", %progbits
    .word kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE
    .word kw_reset
    .rept 14 + KW_DT_IRQ_LINES
    .word unexpected
    .endr

    .section .kw_hstack, "aw", %nobits
    .balign 8
    .global kw_arch_hstack
kw_arch_hstack:
    .space KW_CFG_NUM_CORES * KW_CFG_HANDLER_STACK_SIZE

    .section .kw_shared, "aw", %nobits
    .balign 4
    .global shared_word
shared_word:
    .space 4

    .section .text.kw_reset, "ax", %progbits
    .global kw_reset
    .thumb_func
kw_reset:
    ldr   r0, =KW_SOC_CORE_ID_ADDR
    ldr   r0, [r0]
    cmp   r0, #0
park:
    bne   park                          @ core 1..: before the first stack access
    ldr   r0, =kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE
    msr   msp, r0
    ldr   r0, =__kw_data_start          @ copy .data
    ldr   r1, =__kw_data_end
    ldr   r2, =__kw_data_load
    b     2f
1:  ldmia r2!, {r3}
    stmia r0!, {r3}
2:  cmp   r0, r1
    bne   1b
    movs  r3, #0
    ldr   r0, =__kw_bss_start           @ clear .bss
    ldr   r1, =__kw_bss_end
    b     4f
3:  stmia r0!, {r3}
4:  cmp   r0, r1
    bne   3b
    ldr   r0, =__kw_shared_start        @ clear .kw_shared
    ldr   r1, =__kw_shared_end
    b     6f
5:  stmia r0!, {r3}
6:  cmp   r0, r1
    bne   5b
    bl    main
    b     .
    .thumb_func
unexpected:
    b     .
    .ltorg
