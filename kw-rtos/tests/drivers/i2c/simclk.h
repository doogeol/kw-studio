/* Clock controller of the bus tests, see bindings/clock/simclk.json.
 * 버스 테스트의 클록 컨트롤러다. bindings/clock/simclk.json을 참조한다. */
#ifndef SIMCLK_H
#define SIMCLK_H

#include <stdint.h>

extern int simclk_on[4];        /* enables of clocks 0 to 3 minus their disables; below 0: a disable too many
                                 * 클록 0~3의 켠 횟수에서 끈 횟수를 뺀 값이다. 0보다 작으면 너무 많이 껐다. */
extern int simclk_fail;         /* what the next enables return; KW_OK: they work
                                 * 다음 활성화 요청의 반환값이다. KW_OK면 성공한다. */

#endif /* SIMCLK_H / SIMCLK_H 헤더 가드 끝 */
