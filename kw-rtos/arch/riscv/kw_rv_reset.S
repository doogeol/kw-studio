/* kw-rtos, RV32: entry of the image, trap table, parking of the other cores. NEVER ASSEMBLED, NEVER RUN on a CPU:
 * tests/emu/test_riscv.py interprets the text. */
#include <kw/kw_arch.h>
#include <kw/boot_share.h>
#include <kw_soc_asm.inc>

    .section .kw_vectors, "ax", @progbits
    .global kw_vectors
    .type kw_vectors, @function
kw_vectors:
    j     kw_reset                      # the first instruction of the image is its entry
    .balign KW_SOC_MTVEC_ALIGN
    .option push
    .option norvc
kw_rv_trap_table:                       # 32 jumps of 4 bytes: serves cores that go to the base and cores that index
    .rept 32
    j     kw_rv_trap
    .endr
    .option pop
    .size kw_vectors, . - kw_vectors

/* Entered by core 0 from whatever ran before (interrupts masked, machine mode), and by every core of a chip that starts at
 * the image itself. No stack yet, and the registers hold nothing that is used. */
    .section .text.kw_reset, "ax", @progbits
    .global kw_reset
    .type kw_reset, @function
kw_reset:
    csrci mstatus, 8
    csrw  mie, zero
#if KW_DT_NUM_CPUS > 1
    kw_soc_core_id_asm a0, t0           # a0 = number of this core
    bnez  a0, kw_arch_park
#endif
    la    sp, kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE    # core 0: top of its handler stack
    la    tp, kw_rv_harts               # record 0; cleared with .bss
    la    t0, __kw_data_start
    la    t1, __kw_data_end
    la    t2, __kw_data_load
1:  bgeu  t0, t1, 2f
    lw    t3, 0(t2)
    sw    t3, 0(t0)
    addi  t0, t0, 4
    addi  t2, t2, 4
    j     1b
2:  la    t0, __kw_bss_start
    la    t1, __kw_bss_end
    call  fill_zero
    la    t0, __kw_shared_start
    la    t1, __kw_shared_end
    call  fill_zero                     # lock words: no other core runs this image yet
    call  kw_rv_hart_init               # not earlier: the trap entry needs the record
#if KW_CFG_BOOT
    call  kw_boot_init                  # information block and request, before anything depends on them
#if KW_CFG_BOOT_REQUIRE_INFO
    bnez  a0, unfit
#endif
#endif
    call  kw_soc_early_init
#if KW_CFG_BOARD_CLOCK_INIT
    call  kw_board_clock_init           # at every start: an earlier stage may have left any clock tree
    bnez  a0, unfit
#endif
    call  main                          # does not return
    j     .
#if (KW_CFG_BOOT && KW_CFG_BOOT_REQUIRE_INFO) || KW_CFG_BOARD_CLOCK_INIT
unfit:
    li    a0, 6
    li    a1, 0
    call  kw_fatal_hook
    j     .
#endif
    .size kw_reset, . - kw_reset

    .type fill_zero, @function
fill_zero:                              # [t0, t1) := 0, word aligned
    bgeu  t0, t1, 1f
    sw    zero, 0(t0)
    addi  t0, t0, 4
    j     fill_zero
1:  ret
    .size fill_zero, . - fill_zero

/* Traps of the calling hart go to this image from here on. Changes t0 only. Boot, every core: sp and tp are valid. */
    .global kw_rv_hart_init
    .type kw_rv_hart_init, @function
kw_rv_hart_init:
    la    t0, kw_rv_trap_table
    csrw  mtvec, t0                     # mode 0: every trap to the base. A core that can only index ignores the mode
#if KW_CFG_RISCV_SMRNMI
    csrsi 0x744, 8                      # mnstatus.NMIE: 0 after a reset, and until then no interrupt is taken
#endif
#if KW_CFG_RISCV_SMDBLTRP
    li    t0, 0x400
    csrc  0x310, t0                     # mstatush.MDT: 1 after a reset, and until then mstatus.MIE cannot be set
#endif
    ret
    .size kw_rv_hart_init, . - kw_rv_hart_init

#if KW_DT_NUM_CPUS > 1
/* a0 = number of the core, 1 or above. Waits at the gate of this core in the shared block (kw/boot_share.h) until core 0
 * releases it. Registers only: this image may have no stack for the core. A core with a number that the image is not
 * built for (KW_CFG_NUM_CORES or above) waits here for ever, because nobody opens its gate; the gates belong to all cores
 * of the chip, so its words are nobody else's. */
    .global kw_arch_park
    .type kw_arch_park, @function
kw_arch_park:
    li    t0, KW_DT_NUM_CPUS
    bgeu  a0, t0, .                     # a core the devicetree does not know has no gate
    addi  t0, a0, -1
    li    t1, KW_BOOT_GATE_SIZE
    mul   t0, t0, t1
    li    t1, KW_BOOT_SHARE_BASE + KW_BOOT_GATE_OFFSET
    add   t0, t0, t1                    # &KW_BOOT_SHARE->gate[core - 1]
    li    t1, KW_BOOT_STOP
1:  lw    t2, 0(t0)                     # phase 1: see core 0 act in THIS boot
    bne   t2, t1, 1b
    li    t1, KW_BOOT_GO
    li    t3, KW_BOOT_SEEN
2:  sw    t3, 4(t0)                     # phase 2: answer until released
    lw    t2, 0(t0)
    bne   t2, t1, 2b
    fence r, rw                         # entry was written before GO
    fence.i                             # and so was the code behind it
    lw    t2, 8(t0)
    jr    t2                            # entry(core): a0 still holds the core
    .size kw_arch_park, . - kw_arch_park
#endif

    .weak kw_soc_early_init
    .type kw_soc_early_init, @function
kw_soc_early_init:
    ret
    .size kw_soc_early_init, . - kw_soc_early_init
