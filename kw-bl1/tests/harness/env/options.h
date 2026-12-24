/* kw-bl1 host tests: the build options of BL1 as variables, so one program can sweep them instead of being compiled
 * for every combination. The other headers of this directory put them in the place of the constants.
 *
 * With T_SHIPPED nothing is replaced: the sources see exactly the numbers of soc/ and boards/, and t_opt only tells
 * the tests what these are. */
#ifndef T_OPTIONS_H
#define T_OPTIONS_H
#include <stdint.h>

struct t_opt {
    /* the media (KW_DT_BOOT_*), the options (KW_CFG_BL1_*) and the identity of the board */
    uint32_t emmc, nor, stream, trials, trial_wdt_s, rounds, reliable, version, board_id, board_medium;
    /* the chip */
    uint32_t code_base;                 /* first address of code RAM */
    /* hooks */
    uint32_t floor;                     /* what bl1_floor() returns */
    uint32_t pll;                       /* 1: kw_clock_init() is the real one, drivers/clock/clkc.c */
    uint32_t pll_lock_polls;            /* the clock controller reports "locked" at this poll */
    uint32_t wdt_present;               /* 0: the chip has no watchdog, kw_wdt_arm() does nothing */
    uint32_t wdt_running;               /* 1: it already runs when BL1 starts */
    uint32_t sig_result;                /* what bl1_sig_check() returns: 0 = accept */
};
extern struct t_opt t_opt;
extern uint32_t t_sig_required;         /* KW_CFG_BL1_SIG_REQUIRED: a plain name, because an #if of kw/bl1.h reads it too (as 0) */
#endif
