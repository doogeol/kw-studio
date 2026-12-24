/* kw-bl1 host tests: the hooks of the chip under test. Four are the harness's own in every build: the trace of the
 * fix-up table, the watchdog service, which also is the clock of the device models, and the two hooks of the eMMC host,
 * without which the models of the hosts refuse to work. The optional ones (watchdog, signature, floor, clock) exist unless
 * T_SHIPPED. */
#ifndef T_HOOKS_H
#define T_HOOKS_H
void t_fix_ran(unsigned first_rom);
void t_wdt_kick(const char *function);
void t_emmc_clock_on(void);
void t_emmc_glue(void);
#define KWC1_FIX_TRACE(first_rom) t_fix_ran(first_rom)      /* chips/kwc1/fixups.c: which entries of the table ran */
#include_next <hooks.h>
#undef  chip_wdt_kick
#define chip_wdt_kick()           t_wdt_kick(__func__)      /* the clock of the models: which function spends time */
#undef  chip_emmc_clock_on
#define chip_emmc_clock_on()      t_emmc_clock_on()
#undef  chip_emmc_glue
#define chip_emmc_glue()          t_emmc_glue()
#ifndef T_SHIPPED
#include "options.h"
struct kw_img_hdr;
int  t_wdt_arm(uint32_t seconds);
int  t_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig);
#define chip_wdt_arm(s)           t_wdt_arm(s)
#define bl1_sig_check(h, p, s)    t_sig_check(h, p, s)
#define bl1_floor()               t_opt.floor
#undef  chip_clock_init
#define chip_clock_init()         (t_opt.pll ? kwc1_clock_init() : 0u)
#endif
#endif
