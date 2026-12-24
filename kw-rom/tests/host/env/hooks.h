/* Host tests: a layer over the hooks.h of the chip under test. It stands first on the include path, takes over what the
 * chip says and then names every hook of the chip that the harness wants to control (bus.c, model_wdt.c, test_hook.c).
 * A test can so change a strap, a reset reason or a watchdog from one start to the next without another build.
 *
 * #include_next (GNU C, also in clang) finds the file of the same name further down the include path. */
#ifndef KW_TEST_HOOKS_H
#define KW_TEST_HOOKS_H
#include_next <hooks.h>
#define KW_TEST_ENV 1                   /* the tests may use the settings of struct start and struct wdt */

void     t_early_init(void);
uint32_t t_reset_reason(void);
void     t_wdt_kick(void);
int      t_wdt_arm(uint32_t s);
void     t_emmc_clock_on(void);
void     t_emmc_glue(void);
int      t_stream_allowed(void);
#undef  chip_early_init
#define chip_early_init()     t_early_init()
#undef  chip_reset_reason
#define chip_reset_reason()   t_reset_reason()
#undef  chip_wdt_kick
#define chip_wdt_kick()       t_wdt_kick()
#undef  chip_wdt_arm
#define chip_wdt_arm(s)       t_wdt_arm(s)
#undef  chip_emmc_clock_on
#define chip_emmc_clock_on()  t_emmc_clock_on()
#undef  chip_emmc_glue
#define chip_emmc_glue()      t_emmc_glue()
#undef  chip_stream_allowed
#define chip_stream_allowed() t_stream_allowed()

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
