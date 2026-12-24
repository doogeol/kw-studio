/* kw-rom: start code for Cortex-M: vector table, reset, parking of the secondary cores, relay of exceptions, jump into
 * an image. ARMv6-M instructions only, so one file serves every Cortex-M.
 *
 * Every core enters rom_reset. Only core 0 writes RAM; the others wait in rom_park with registers only until the
 * firmware releases them through their gate (contract 5.4). A core that leaves reset later goes the same way.
 * On a CPU without VTOR the table has all 48 entries and hands each exception to the table of the running image, whose
 * address is the first word of data RAM (contract 5.5); 0 there = the ROM itself handles it, by a reset. */
#include <devicetree_facts.h>
    .syntax unified
    .thumb
#include <kw_levels.h>                  /* comments: a new file of the SoC builds this again: cmake/kw_dts.cmake */
#include <kw_soc_asm.inc>               /* soc_core_id_asm, soc_ram_guard_asm: macros of the SoC */

#if !defined(KW_DT_VECTOR_RELAY) || !defined(KW_DT_NUM_CPUS)
#error "devicetree_facts.h must define KW_DT_VECTOR_RELAY and KW_DT_NUM_CPUS"
#endif

    .section .vectors, "a", %progbits
    .global rom_vectors
rom_vectors:
    .word KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE
    .word rom_reset
#if KW_DT_VECTOR_RELAY
    .rept 46                            @ 14 system exceptions + all 32 lines of ARMv6-M
    .word rom_relay
    .endr
#else
    .rept 14                            @ the ROM enables no interrupt; an image brings its own table (VTOR)
    .word rom_fault
    .endr
#endif

    .section .text.rom_reset, "ax", %progbits
    .global rom_reset
    .thumb_func
rom_reset:
    cpsid i
#if KW_DT_NUM_CPUS > 1
    soc_core_id_asm r0, r1             @ PLACEHOLDER: how a core reads its number
#else
    movs  r0, #0
#endif
    soc_ram_guard_asm                  @ empty unless RAM must be written before it is read
#if KW_DT_NUM_CPUS > 1
    cmp   r0, #0
    bne   rom_park
#endif
    movs  r0, #0                        @ core 0 only: a core released later must not wipe the word
    ldr   r1, =KW_DT_DATA_RAM_BASE
    str   r0, [r1, #0]                  @ relay word: the ROM takes exceptions itself (contract 5)
    ldr   r0, =__bss_start
    ldr   r1, =__bss_end
    movs  r2, #0
1:  cmp   r0, r1
    bhs   2f
    stmia r0!, {r2}
    b     1b
2:  bl    rom_main
    b     .

#if KW_DT_NUM_CPUS > 1
    .thumb_func
rom_park:                               @ r0 = core (1..); registers only
    cmp   r0, #KW_DT_NUM_CPUS
    bhs   .
    subs  r1, r0, #1
    movs  r2, #12
    muls  r1, r2, r1
    ldr   r2, =KW_DT_DATA_RAM_BASE + 48
    adds  r1, r1, r2
    ldr   r3, =0x53544F50
1:  ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   1b
    ldr   r3, =0x474F4F4F
    ldr   r4, =0x5345454E
2:  str   r4, [r1, #4]
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dsb                                 @ core 0 has written the code this core jumps to: complete, and nothing fetched before
    isb
    ldr   r2, [r1, #8]
    bx    r2
#endif

#if KW_DT_VECTOR_RELAY
    .thumb_func
rom_relay:                              @ r0-r3, r12 are stacked: free. LR = EXC_RETURN stays
    ldr   r1, =KW_DT_DATA_RAM_BASE
    ldr   r1, [r1, #0]
    cmp   r1, #0
    beq   1f
    mrs   r0, ipsr
    lsls  r0, r0, #2
    ldr   r1, [r1, r0]
    bx    r1
1:  bl    rom_fault
#endif

    .global rom_jump
    .thumb_func
rom_jump:                               @ r0 = address of the image's vector table
    dsb
    isb
    ldr   r2, [r0, #0]
    ldr   r3, [r0, #4]
    msr   msp, r2
    ldr   r0, =KW_DT_DATA_RAM_BASE
    ldr   r1, =0x4342574B
    bx    r3
    .ltorg
