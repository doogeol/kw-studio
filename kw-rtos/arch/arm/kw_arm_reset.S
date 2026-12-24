/* kw-rtos, Cortex-M: entry of the image and parking of the other cores. ARMv6-M instructions only: used on every
 * Cortex-M. */
#include "kw/kw_arch.h"
#include "kw/boot_share.h"
#include <kw_soc_asm.inc>
    .syntax unified
    .thumb

/* Entered by core 0 from whatever ran before (interrupts masked, privileged, on MSP), and by every core of a chip that
 * starts at the image itself. No stack yet, and the registers hold nothing that is used. */
    .section .text.kw_reset, "ax", %progbits
    .global kw_reset
    .type kw_reset, %function
    .thumb_func
kw_reset:
    cpsid i
#if KW_DT_NUM_CPUS > 1
    kw_soc_core_id_asm r0, r1           @ r0 = number of this core
    cmp   r0, #0
    bne   kw_arch_park
#endif
    ldr   r0, =kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE
    mov   sp, r0                        @ core 0: top of its handler stack
    ldr   r0, =__kw_data_start
    ldr   r1, =__kw_data_end
    ldr   r2, =__kw_data_load
1:  cmp   r0, r1
    bhs   2f
    ldmia r2!, {r3}
    stmia r0!, {r3}
    b     1b
2:  ldr   r0, =__kw_bss_start
    ldr   r1, =__kw_bss_end
    bl    fill_zero
    ldr   r0, =__kw_shared_start
    ldr   r1, =__kw_shared_end
    bl    fill_zero                     @ lock words: no other core runs this image yet
#if KW_CFG_VECTOR_MODE == KW_VECTOR_VTOR
    ldr   r1, =0xE000ED08               @ VTOR belongs to the core that writes it
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
    dsb
#elif KW_CFG_VECTOR_MODE == KW_VECTOR_REMAP
    ldr   r0, =kw_vectors
    bl    kw_soc_vector_remap
#else
    ldr   r1, =KW_BOOT_SHARE_BASE       @ relay word: the ROM forwards the exceptions of every core to this table
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
#endif
#if defined(__ARM_ARCH_7EM__)
    bl    kw_arm_cpu_init               @ FPU on or off before the first C code that may use it
#endif
#if KW_CFG_KERNEL_IRQ_PRIO
    movs  r0, #KW_CFG_KERNEL_IRQ_PRIO   @ boot context counts as masked in every build: KW_ARCH_KEY_UNMASKED() looks at
    msr   basepri, r0                   @ BASEPRI only here (ARMv7-M; kw_arch_start() clears it)
#endif
#if KW_CFG_BOOT
    bl    kw_boot_init                  @ information block and request, before anything depends on them
#if KW_CFG_BOOT_REQUIRE_INFO
    cmp   r0, #0
    bne   unfit
#endif
#endif
    bl    kw_soc_early_init
#if KW_CFG_BOARD_CLOCK_INIT
    bl    kw_board_clock_init           @ at every start: an earlier stage may have left any clock tree
    cmp   r0, #0
    bne   unfit
#endif
    bl    main                          @ does not return
    b     .
#if (KW_CFG_BOOT && KW_CFG_BOOT_REQUIRE_INFO) || KW_CFG_BOARD_CLOCK_INIT
unfit:
    movs  r0, #6
    movs  r1, #0
    bl    kw_fatal_hook
    b     .
#endif
    .size kw_reset, . - kw_reset

    .type fill_zero, %function
    .thumb_func
fill_zero:                              @ [r0, r1) := 0, word aligned
    movs  r2, #0
1:  cmp   r0, r1
    bhs   2f
    stmia r0!, {r2}
    b     1b
2:  bx    lr
    .size fill_zero, . - fill_zero

#if KW_DT_NUM_CPUS > 1
/* r0 = number of the core, 1 or above. Waits at the gate of this core in the shared block (kw/boot_share.h) until core 0
 * releases it. Registers only: this image may have no stack for the core. A core with a number that the image is not
 * built for (KW_CFG_NUM_CORES or above) waits here for ever, because nobody opens its gate; the gates belong to all cores
 * of the chip, so its words are nobody else's. */
    .global kw_arch_park
    .type kw_arch_park, %function
    .thumb_func
kw_arch_park:
    cmp   r0, #KW_DT_NUM_CPUS           @ a core the devicetree does not know has no gate
    bhs   .
    subs  r1, r0, #1
    movs  r2, #KW_BOOT_GATE_SIZE
    muls  r1, r2, r1
    ldr   r2, =KW_BOOT_SHARE_BASE + KW_BOOT_GATE_OFFSET
    adds  r1, r1, r2                    @ &KW_BOOT_SHARE->gate[core - 1]
    ldr   r3, =KW_BOOT_STOP
1:  ldr   r2, [r1, #0]                  @ phase 1: see core 0 act in THIS boot
    cmp   r2, r3
    bne   1b
    ldr   r3, =KW_BOOT_GO
    ldr   r4, =KW_BOOT_SEEN
2:  str   r4, [r1, #4]                  @ phase 2: answer until released
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dmb                                 @ entry was written before GO
    ldr   r2, [r1, #8]
    bx    r2                            @ entry(core): r0 still holds the core
    .size kw_arch_park, . - kw_arch_park
#endif
    .ltorg

    .weak kw_soc_early_init
    .type kw_soc_early_init, %function
    .thumb_func
kw_soc_early_init:
    bx    lr
    .size kw_soc_early_init, . - kw_soc_early_init
