/* kw-bl1, Cortex-M: vector table, entry, jump. ARMv6-M instructions only, used on every Cortex-M.
 * A CPU without a vector base register has its vectors in the ROM, which hands every exception to the table that the
 * relay word at the start of data RAM names (contract 5.5); the others have VTOR. */
#include <devicetree_facts.h>
    .syntax unified
    .thumb

    .section .vectors, "a", %progbits
    .global bl1_vectors
bl1_vectors:
    .word __stack_top
    .word bl1_reset
    .rept 14                            @ BL1 enables no interrupt: only NMI and faults can arrive
    .word bl1_fault
    .endr

    .section .text.bl1_reset, "ax", %progbits
    .global bl1_reset
    .thumb_func
bl1_reset:                              @ from the ROM: r0 = shared block, r1 = magic, MSP = word 0, interrupts masked
    cpsid i
    ldr   r2, =bl1_vectors
#if KW_DT_VECTOR_RELAY
    ldr   r3, =KW_DT_DATA_RAM_BASE
    str   r2, [r3, #0]                  @ relay word: exceptions come to this table
#else
    ldr   r3, =0xE000ED08
    ldr   r4, [r3, #0]                  @ VTOR of the ROM, put back before the jump
    str   r2, [r3, #0]
#endif
    ldr   r2, =__bss_start
    ldr   r3, =__bss_end
    movs  r5, #0
1:  cmp   r2, r3
    bhs   2f
    stmia r2!, {r5}
    b     1b
2:
#if !KW_DT_VECTOR_RELAY
    ldr   r2, =bl1_rom_vtor
    str   r4, [r2, #0]
#endif
    bl    bl1_main
    b     .

    .global bl1_jump
    .thumb_func
bl1_jump:                               @ r0 = address of the firmware's vector table
#if KW_DT_VECTOR_RELAY
    movs  r2, #0
    ldr   r3, =KW_DT_DATA_RAM_BASE
    str   r2, [r3, #0]                  @ exceptions go to the ROM again until the firmware takes them
#else
    ldr   r2, =bl1_rom_vtor
    ldr   r2, [r2, #0]
    ldr   r3, =0xE000ED08
    str   r2, [r3, #0]
#endif
    dsb
    isb
    ldr   r2, [r0, #0]
    ldr   r3, [r0, #4]
    msr   msp, r2
    ldr   r0, =KW_DT_DATA_RAM_BASE
    ldr   r1, =0x4342574B
    bx    r3
    .ltorg
#if !KW_DT_VECTOR_RELAY
    .bss
    .global bl1_rom_vtor
bl1_rom_vtor: .word 0
#endif
