/* kw-bl1 host tests: the software options of BL1 as variables (options.h), behind the real header.
 * kw-bl1 호스트 테스트에서 실제 헤더 뒤에 BL1 소프트웨어 옵션을 변수로 둔다(options.h). */
#ifndef T_CONFIG_H
#define T_CONFIG_H
#include_next <kw/kw_config.h>
#ifndef T_SHIPPED
#include "options.h"
#undef  KW_CFG_BL1_VERSION
#define KW_CFG_BL1_VERSION       t_opt.version
#undef  KW_CFG_BL1_TRIALS
#define KW_CFG_BL1_TRIALS        t_opt.trials
#undef  KW_CFG_BL1_TRIAL_WDT_S
#define KW_CFG_BL1_TRIAL_WDT_S   t_opt.trial_wdt_s
#undef  KW_CFG_BL1_ROUNDS
#define KW_CFG_BL1_ROUNDS        t_opt.rounds
#undef  KW_CFG_BL1_EMMC_RELIABLE
#define KW_CFG_BL1_EMMC_RELIABLE t_opt.reliable
#undef  KW_CFG_BL1_SIG_REQUIRED
#define KW_CFG_BL1_SIG_REQUIRED  t_sig_required
#endif
#endif
