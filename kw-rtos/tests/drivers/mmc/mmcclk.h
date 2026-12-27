/* The clocks of the eMMC host under test: "kw,sim-mmcclk", clock 0 for the registers, clock 1 for the card side.
 * 테스트 대상 eMMC 호스트의 클록은 "kw,sim-mmcclk"의 클록 0이 레지스터용, 클록 1이 카드 쪽이다. */
#ifndef MMCCLK_H
#define MMCCLK_H

#include <stdint.h>

#define MMCCLK_CIU_HZ 104000000u
extern int mmcclk_on[2];            /* enables without their disable / 켠 뒤 아직 끄지 않은 횟수 */
extern int mmcclk_refuse[2];        /* what the next enable answers, once; 0: it works
                                     * 다음 활성화 한 번의 응답이다. 0이면 동작한다. */
extern uint32_t mmcclk_hz[2];
/* Rates and counts as after a reset.
 * 리셋 직후의 속도와 횟수 */
void mmcclk_reset(void);

#endif /* MMCCLK_H / MMCCLK_H 헤더 가드 끝 */
