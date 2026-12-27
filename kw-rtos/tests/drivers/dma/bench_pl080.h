/* What the bench of the PL080 and the PL081 lends to its own tests, beyond dma_bench.h.
 * PL080과 PL081 테스트 환경이 dma_bench.h 외에 자체 테스트에 제공하는 기능 */
#ifndef BENCH_PL080_H
#define BENCH_PL080_H

#include "clk_reg_model.h"
#include "pl080_model.h"

extern struct pl080_model pl080_hw;     /* the controller; dma_bench_reset() makes a new one with all knobs at rest
                                         * 컨트롤러. dma_bench_reset()이 모든 조절값을 기본 상태로 둔 새 컨트롤러를 만든다. */
extern struct clk_reg_model pl080_clk;  /* the clock controller in front of it / 앞단의 클록 컨트롤러 */
int pl080_clock_on(void);               /* 1: the bus clock of the controller runs / 1이면 컨트롤러의 버스 클록이 동작한다. */

/* Variants of dma_bench_reset(), builds of the hardware: 0 is what the devicetree says, with the combined interrupt line.
 * dma_bench_reset()에 지정할 하드웨어 구성. 0이면 devicetree에 적힌 구성에 통합 인터럽트 선을 쓴다. */
#define PL080_BENCH_4_CHANNELS  1u      /* a PL080 with four channels; the PL081 stays as it is
                                         * 채널 네 개짜리 PL080. PL081은 그대로 둔다. */
#define PL080_BENCH_TWO_LINES   2u      /* the terminal count line and the error line are wired, not the combined one
                                         * 통합 선 대신 전송 수 완료선과 오류선을 연결한다. */
#define PL080_BENCH_OTHER_PART  3u      /* a PL081 where the devicetree says PL080, and the other way round
                                         * devicetree가 PL080을 지정한 곳에 PL081을 쓰고 그 반대도 적용한다. */
#define PL080_BENCH_ONE_MASTER  4u      /* a PL080 with one bus master / 버스 마스터가 하나인 PL080 */
#define PL080_BENCH_16_CHANNELS 5u      /* PeriphID3 reports more channels than there are registers for
                                         * PeriphID3이 레지스터가 있는 수보다 많은 채널을 보고한다. */
#define PL080_BENCH_REVISION_0  6u      /* another revision in PeriphID2 / PeriphID2에 다른 리비전 지정 */

/* The knobs that every dma_bench_reset() sets, hence the hardware under all cases, the common ones included. With
 * PL080_BENCH_ERRATA=1 they begin with everything at once that real hardware may do: the erratum of the reads, a terminal count
 * request at the end of every block, time between a terminal count and what follows, a stop that takes two ticks.
 * dma_bench_reset()이 매번 설정하므로 공통 테스트를 포함한 모든 테스트의 하드웨어에 적용되는 조절값이다.
 * PL080_BENCH_ERRATA=1이면 실제 하드웨어에서 생길 수 있는 일을 처음부터 한꺼번에 적용한다. 읽기 정오표, 각 블록 끝의 전송 수
 * 완료 요청, 완료와 다음 동작 사이의 지연, 두 틱 걸리는 정지가 해당한다. */
struct pl080_bench_knobs { uint32_t erratum_756021, tc_every_block, tc_lead, disable_delay; };
extern struct pl080_bench_knobs pl080_bench_knobs;
/* Reads that the erratum 756021 has changed, in all worlds before the present one.
 * 현재 환경 이전의 모든 환경에서 정오표 756021로 인해 달라진 읽기 횟수 */
extern uint32_t pl080_bench_corrupted;

#endif /* BENCH_PL080_H / BENCH_PL080_H 헤더 가드 */
