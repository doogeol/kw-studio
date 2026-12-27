/* The clock of the DMA controller under test.
 * 테스트할 DMA 컨트롤러의 클록 */
#ifndef DMACLK_H
#define DMACLK_H

extern int dmaclk_enables;      /* enables without their disable; a test may set it
                                 * 켠 뒤 아직 끄지 않은 횟수. 테스트에서 설정할 수 있다. */
extern int dmaclk_refuse;       /* 1: the next enable fails with KW_ETIMEOUT / 1이면 다음 활성화가 KW_ETIMEOUT으로 실패한다. */

#endif /* DMACLK_H / DMACLK_H 헤더 가드 */
