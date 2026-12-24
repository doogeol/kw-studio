/* kw-bl1 host tests: the board under test, with its options as variables (opt/options.h). This directory is the first
 * one of the include path, so #include_next finds the board the build has chosen. */
#ifndef T_BOARD_H
#define T_BOARD_H
#include_next <board.h>
#ifndef T_SHIPPED
#include "options.h"
#undef  KW_BL1_VERSION
#define KW_BL1_VERSION       t_opt.version
#undef  KW_BOARD_ID
#define KW_BOARD_ID          t_opt.board_id
#undef  KW_BL1_EMMC
#define KW_BL1_EMMC          t_opt.emmc
#undef  KW_BL1_NOR
#define KW_BL1_NOR           t_opt.nor
#undef  KW_BL1_STREAM
#define KW_BL1_STREAM        t_opt.stream
#undef  KW_BL1_TRIALS
#define KW_BL1_TRIALS        t_opt.trials
#undef  KW_BL1_TRIAL_WDT_S
#define KW_BL1_TRIAL_WDT_S   t_opt.trial_wdt_s
#undef  KW_BL1_ROUNDS
#define KW_BL1_ROUNDS        t_opt.rounds
#undef  KW_BL1_EMMC_RELIABLE
#define KW_BL1_EMMC_RELIABLE t_opt.reliable
#undef  KW_BL1_SIG_REQUIRED
#define KW_BL1_SIG_REQUIRED  t_sig_required
#undef  board_medium
#define board_medium()       t_opt.board_medium
#endif
#endif
