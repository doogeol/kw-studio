/* kw-rtos, RV32: the one trap entry and exit, with the context switch; the step from boot code to the idle thread; entry of
 * a released core. NEVER ASSEMBLED, NEVER RUN on a CPU: tests/emu/test_riscv.py interprets the text. */
#include "kw/kw_arch.h"

    .macro frame op                     # \op = sw or lw: every register but sp, gp, tp and t0
    \op   ra,   0(sp)
    \op   t1,   8(sp)
    \op   t2,  12(sp)
    \op   s0,  16(sp)
    \op   s1,  20(sp)
    \op   a0,  24(sp)
    \op   a1,  28(sp)
    \op   a2,  32(sp)
    \op   a3,  36(sp)
    \op   a4,  40(sp)
    \op   a5,  44(sp)
    \op   a6,  48(sp)
    \op   a7,  52(sp)
    \op   s2,  56(sp)
    \op   s3,  60(sp)
    \op   s4,  64(sp)
    \op   s5,  68(sp)
    \op   s6,  72(sp)
    \op   s7,  76(sp)
    \op   s8,  80(sp)
    \op   s9,  84(sp)
    \op   s10, 88(sp)
    \op   s11, 92(sp)
    \op   t3,  96(sp)
    \op   t4, 100(sp)
    \op   t5, 104(sp)
    \op   t6, 108(sp)
    .endm

    .section .text.kw_rv_trap, "ax", @progbits
    .global kw_rv_trap
    .type kw_rv_trap, @function
kw_rv_trap:                             # MIE = 0; on the stack of whatever was interrupted
    addi  sp, sp, -KW_RV_FRAME
    sw    t0,   4(sp)
    frame sw
    csrr  t0, mepc                      # a second trap before this point would lose them
    sw    t0, KW_RV_F_MEPC(sp)
    csrr  t0, mstatus
    sw    t0, KW_RV_F_MSTATUS(sp)
    mv    s0, sp                        # s0 = frame; survives the C calls
    lbu   t0, KW_RV_H_NEST(tp)
    addi  t1, t0, 1
    sb    t1, KW_RV_H_NEST(tp)
    bnez  t0, 1f                        # nested: already on the handler stack
    lw    t1, KW_RV_H_ISTACK(tp)
    beqz  t1, 1f                        # boot code: it runs on the handler stack itself
    mv    sp, t1
1:  csrr  a0, mcause
    mv    a1, s0
    call  kw_rv_trap_c                  # void kw_rv_trap_c(uint32_t mcause, uint32_t *frame)
    mv    a0, s0
    lbu   t0, KW_RV_H_NEST(tp)
    addi  t0, t0, -1
    bnez  t0, 3f                        # back into an interrupted handler: no switch
2:  lbu   t1, KW_RV_H_PEND(tp)          # nest stays 1: the switch runs as a handler
    beqz  t1, 3f
    sb    zero, KW_RV_H_PEND(tp)
    call  kw_sched_swap                 # a0 = frame of the thread to resume
    li    t0, 0
    j     2b                            # the scheduler may have pended a switch for this hart again
3:  sb    t0, KW_RV_H_NEST(tp)
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
    addi  t0, tp, KW_RV_H_SCRATCH
    sc.w  t1, zero, (t0)                # drop any LR reservation of the old thread
#endif
    mv    sp, a0                        # the old stack is not used from here on
    lw    t0, KW_RV_F_MEPC(sp)
    csrw  mepc, t0
    lw    t0, KW_RV_F_MSTATUS(sp)
    csrw  mstatus, t0                   # MIE is 0 in a saved mstatus: no interrupt before mret
    frame lw
    lw    t0,   4(sp)
    addi  sp, sp, KW_RV_FRAME
    mret
    .size kw_rv_trap, . - kw_rv_trap

    .section .text.kw_rv_yield, "ax", @progbits
    .global kw_rv_yield
    .type kw_rv_yield, @function
kw_rv_yield:                            # thread context, interrupts masked, a switch is pended
    ecall                               # traps with interrupts masked, too
    ret
    .size kw_rv_yield, . - kw_rv_yield

    .section .text.kw_rv_enter_idle, "ax", @progbits
    .global kw_rv_enter_idle
    .type kw_rv_enter_idle, @function
kw_rv_enter_idle:                       # a0 = top of the idle stack; interrupts masked
    mv    sp, a0
    lbu   t0, KW_RV_H_PEND(tp)
    beqz  t0, 1f
    ecall                               # saves the idle context here and switches to the first thread
1:  csrsi mstatus, 8
    call  kw_idle_loop
    j     .
    .size kw_rv_enter_idle, . - kw_rv_enter_idle

#if KW_CFG_NUM_CORES > 1
/* a0 = number of the core, interrupts masked, no stack: from the gate of kw/boot_share.h, wherever the core waited. */
    .section .text.kw_arch_secondary_entry, "ax", @progbits
    .global kw_arch_secondary_entry
    .type kw_arch_secondary_entry, @function
kw_arch_secondary_entry:
    li    t0, KW_CFG_HANDLER_STACK_SIZE
    addi  t1, a0, 1
    mul   t1, t1, t0
    la    sp, kw_arch_hstack
    add   sp, sp, t1                    # top of this core's handler stack
    li    t0, KW_RV_HART_SIZE
    mul   t1, a0, t0
    la    tp, kw_rv_harts
    add   tp, tp, t1                    # its record: zero since core 0 has cleared .bss
    sb    a0, KW_RV_H_CORE(tp)
    call  kw_rv_hart_init
#if KW_CFG_ATOMIC_SELFTEST
    li    a0, 2
    call  kw_arch_atomic_selftest
#endif
    call  kw_kernel_start               # does not return
    j     .
    .size kw_arch_secondary_entry, . - kw_arch_secondary_entry
#endif
