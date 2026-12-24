/* kw-rtos: the clock hook of a board. It needs neither a clock device nor the driver model: the reset code calls it before
 * any device exists. */
#ifndef KW_CLOCK_HOOK_H
#define KW_CLOCK_HOOK_H

#include "kw/kw_config.h"
#include "kw/kw_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Brings oscillators, PLLs and clock tree to the state that the devicetree of the board describes, with the CPU at
 * KW_CFG_CPU_HZ. A board that has such a function sets KW_CFG_BOARD_CLOCK_INIT=1 in its board.cmake and defines it; on every
 * other board the call is this empty function and the firmware runs with the clocks it finds.
 *
 * The firmware calls it at EVERY start, whatever an earlier stage says about the clocks: one that has set the same CPU
 * clock may have set other peripheral clocks, and wrong baud rates would come without a message. So the hook begins by
 * selecting a clock source that is safe in every state, works from the reset state as well as from any tree that a loader
 * has left, and may run again when the work is already done.
 *
 * KW_OK or a negative code; at start a failure ends in kw_fatal_hook(6). Boot, core 0, interrupts masked, after
 * kw_soc_early_init() and before main(). */
#if KW_CFG_BOARD_CLOCK_INIT
int kw_board_clock_init(void);
#else
static inline int kw_board_clock_init(void) { return KW_OK; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_CLOCK_HOOK_H */
