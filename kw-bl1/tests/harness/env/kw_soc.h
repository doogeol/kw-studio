/* kw-bl1 host tests: the hooks of the chip under test. Three are the harness's own in every build: the trace of the fix-up
 * table and the two hooks of the eMMC host, without which the models of the hosts refuse to work. The optional ones
 * (signature, floor) exist unless T_SHIPPED.
 * kw-bl1 호스트 테스트의 대상 칩 훅이다. 모든 빌드에서 세 가지는 테스트 환경이 직접 제공한다. 수정 표 추적 훅과 eMMC 호스트 훅
 * 두 개다. 두 훅이 없으면 호스트 모델이 동작을 거부한다. 선택 사항인 서명과 하한값 훅은 T_SHIPPED가 없을 때만 제공한다. */
#ifndef T_SOC_H
#define T_SOC_H
void t_fix_ran(unsigned first_rom);
void t_emmc_clock_on(void);
void t_emmc_glue(void);
#define KWREF_ARM_FIX_TRACE(first_rom) t_fix_ran(first_rom)     /* soc/kwref_arm/fixups.c: which entries of the table ran
                                                                 * soc/kwref_arm/fixups.c에서 실행한 표 항목 */
#include_next <kw_soc.h>
#ifdef soc_fixups                       /* before include/kw/bl1.h gives the default: this chip has the table of kwref_arm
                                         * include/kw/bl1.h가 기본값을 주기 전에 이 칩이 kwref_arm의 표를 사용한다고 지정한다. */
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
