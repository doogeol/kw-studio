/* kw-bl1 host tests: the hooks of the chip under test. Three are the harness's own in every build: the trace of the fix-up
 * table and the two hooks of the eMMC host, without which the models of the hosts refuse to work. The optional ones
 * (signature, floor) exist unless T_SHIPPED. */
#ifndef T_SOC_H
#define T_SOC_H
void t_fix_ran(unsigned first_rom);
void t_emmc_clock_on(void);
void t_emmc_glue(void);
#define KWREF_ARM_FIX_TRACE(first_rom) t_fix_ran(first_rom)     /* soc/kwref_arm/fixups.c: which entries of the table ran */
#include_next <kw_soc.h>
#ifdef soc_fixups                       /* before include/kw/bl1.h gives the default: this chip has the table of kwref_arm */
#define T_FIX_TABLE 1
#else
#define T_FIX_TABLE 0
#endif
#undef  soc_emmc_clock_on
#define soc_emmc_clock_on()      t_emmc_clock_on()
#undef  soc_emmc_glue
#define soc_emmc_glue()          t_emmc_glue()
#ifndef T_SHIPPED
#include "options.h"
struct kw_img_hdr;
int  t_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig);
#define bl1_sig_check(h, p, s)   t_sig_check(h, p, s)
#define bl1_floor()              t_opt.floor
#endif
#endif
