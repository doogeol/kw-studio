/* Board support the ARMv7-M port needs from the SoC integration.
 *
 * This is the ONLY part that depends on how the cores are wired together.
 * Implement these three functions for your SoC (see examples/smp_demo).
 * To inline them, put your own kw_board.h earlier on the include path. */
#ifndef KW_BOARD_H
#define KW_BOARD_H

#include <stdint.h>

/* Index of the calling core, 0..KW_CFG_NUM_CORES-1. Called with interrupts
 * masked, on every kernel entry: keep it to a register read. */
uint32_t kw_board_core_id(void);

/* Raise the inter-processor interrupt on `core`. The handler of that
 * interrupt on the target core must acknowledge it and call kw_ipi_isr().
 * Its priority must be maskable by the kernel (see KW_CFG_KERNEL_IRQ_PRIO). */
void kw_board_ipi_send(uint32_t core);

/* ---- only with KW_CFG_TICKLESS ----------------------------------------- */
/* A free-running counter that every core reads the same value from, at
 * KW_CFG_CLOCK_HZ. It must keep running while cores sleep. */
uint64_t kw_board_clock_cycles(void);

/* Arrange for an interrupt when the counter reaches `cycles` (all ones:
 * cancel). Setting a time already past must interrupt at once. The handler
 * calls kw_alarm_isr(); it must be able to wake a sleeping core. */
void kw_board_alarm_set(uint64_t cycles);

#endif /* KW_BOARD_H */
