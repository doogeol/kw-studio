/* What test_pl330.c gets from the bench of the DMA-330 besides dma_bench.h.
 * DMA-330 테스트 환경이 dma_bench.h 외에 test_pl330.c에 제공하는 기능 */
#ifndef BENCH_PL330_H
#define BENCH_PL330_H

#include "devicetree_generated.h"
#include "pl330_model.h"

/* Enables of the clock of the controller that wait for their disable: 1 while its driver uses it, if it has a clock.
 * 컨트롤러 클록을 켠 뒤 아직 끄지 않은 횟수. 클록이 있다면 드라이버가 사용하는 동안 1이다. */
#if KW_DT_CLASS_CLOCK
#include "dmaclk.h"
#define BENCH_PL330_CLOCKS  dmaclk_enables
#else
#define BENCH_PL330_CLOCKS  0
#endif

extern struct pl330_model bench_pl330;

/* A build of the hardware, for dma_bench_reset(BENCH_PL330_CUSTOM).
 * dma_bench_reset(BENCH_PL330_CUSTOM)에 쓸 하드웨어 구성 */
struct bench_pl330_build {
    uint32_t nchan, nperiph, nevents;       /* channels, request interfaces, events / 채널, 요청 인터페이스, 이벤트 */
    uint32_t ns;                            /* 1: the manager is non-secure / 1이면 매니저가 비보안 상태다. */
    uint32_t lines, bus;                    /* MFIFO lines; bytes of the data bus / MFIFO 줄 수와 데이터 버스 바이트 수 */
    uint32_t rev;                           /* 0 = r0p0 .. 3 = r1p2 / 리비전 0 = r0p0 .. 3 = r1p2 */
};
#define BENCH_PL330_CUSTOM  2u
extern struct bench_pl330_build bench_pl330_custom;

/* Called by dma_bench_reset() between the power-on of the model and the probe, unless NULL. The test sets it back.
 * NULL이 아니면 dma_bench_reset()이 모델에 전원을 넣은 뒤 probe 전에 호출한다. 테스트에서 원래 값으로 돌린다. */
extern void (*bench_pl330_prepare)(struct pl330_model *m);

#endif /* BENCH_PL330_H / BENCH_PL330_H 헤더 가드 */
