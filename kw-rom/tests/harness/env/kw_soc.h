/* Host tests: a layer over the kw_soc.h of the SoC under test. It stands first on the include path, takes over what the
 * SoC says and then names every hook of the SoC that the harness wants to control (bus.c, test_hook.c).
 * A test can so change a reset reason or a clock gate from one start to the next without another build.
 *
 * #include_next (GNU C, also in clang) finds the file of the same name further down the include path. */
#ifndef KW_TEST_SOC_H
#define KW_TEST_SOC_H
#include_next <kw_soc.h>
#define KW_TEST_ENV 1                   /* the tests may use the settings of struct start and struct wdt */

void     t_early_init(void);
uint32_t t_reset_reason(void);
void     t_emmc_clock_on(void);
void     t_emmc_glue(void);
int      t_stream_allowed(void);
#undef  soc_early_init
#define soc_early_init()     t_early_init()
#undef  soc_reset_reason
#define soc_reset_reason()   t_reset_reason()
#undef  soc_emmc_clock_on
#define soc_emmc_clock_on()  t_emmc_clock_on()
#undef  soc_emmc_glue
#define soc_emmc_glue()      t_emmc_glue()
#undef  soc_stream_allowed
#define soc_stream_allowed() t_stream_allowed()

#ifdef KW_TEST_CHECK_HOOKS              /* the two hooks whose presence changes what the ROM contains */
struct kw_img_hdr;
uint32_t t_floor(uint32_t type);
int      t_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig);
#undef  rom_floor
#define rom_floor(type)       t_floor(type)
#undef  rom_sig_check
#define rom_sig_check(h, payload, sig) t_sig_check((h), (payload), (sig))
#endif
#endif
