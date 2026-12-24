/* kw-bl1 host tests: the build options of BL1 as variables, so one program can sweep them instead of being compiled
 * for every combination. opt/board.h, opt/chip.h and opt/hooks.h put them in the place of the constants.
 *
 * With T_SHIPPED nothing is replaced: the sources see exactly the numbers of chips/ and boards/, and t_opt only tells
 * the tests what these are. */
#ifndef T_OPTIONS_H
#define T_OPTIONS_H
#include <stdint.h>

struct t_opt {
    /* board.h, same meaning as the KW_BL1_* option of that name */
    uint32_t emmc, nor, stream, trials, trial_wdt_s, rounds, reliable, version, board_id, board_medium;
    /* chip.h */
    uint32_t code_base;                 /* first address of code RAM */
    /* hooks */
    uint32_t floor;                     /* what bl1_floor() returns */
    uint32_t pll;                       /* 1: chip_clock_init() is the real one of chips/kwc1 */
    uint32_t pll_lock_polls;            /* the clock controller reports "locked" at this poll */
    uint32_t wdt_present;               /* 0: the chip has no watchdog, chip_wdt_arm() does nothing */
    uint32_t wdt_running;               /* 1: it already runs when BL1 starts */
    uint32_t sig_result;                /* what bl1_sig_check() returns: 0 = accept */
};
extern struct t_opt t_opt;
extern uint32_t t_sig_required;         /* KW_BL1_SIG_REQUIRED: a plain name, because an #if of bl1.h reads it too (as 0) */
#endif
