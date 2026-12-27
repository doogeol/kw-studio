/* What the bench of the DMA-250 lends to test_dma250.c besides dma_bench.h.
 * DMA-250 테스트 환경이 dma_bench.h 외에 test_dma250.c에 제공하는 기능 */
#ifndef BENCH_DMA250_H
#define BENCH_DMA250_H

#include "dma250_model.h"
#include "ram_model.h"

/* Values for dma_bench_reset() above the two common ones. In the four from
 * DMA250_NO_CONTEXT_RAM on the probe or every transfer must fail.
 * dma_bench_reset()의 공통 값 두 개 다음에 오는 값들이다. DMA250_NO_CONTEXT_RAM부터 네 가지는 probe가 실패하거나 전송이 매번
 * 실패해야 한다. */
enum bench_dma250_variant {
    DMA250_NO_TRIGGERS = 2,         /* a build without trigger inputs / 트리거 입력이 없는 빌드 */
    DMA250_BOOTED,                  /* channel 0 runs already when the driver comes
                                     * 드라이버가 들어올 때 채널 0이 이미 동작 중이다. */
    DMA250_OTHER_REVISION,
    DMA250_STALE_ERROR,             /* an earlier image has left a context error / 이전 이미지가 문맥 오류를 남겼다. */
    DMA250_NO_CONTEXT_RAM,          /* nothing answers where the context memory should be
                                     * 문맥 메모리가 있을 주소에서 아무것도 응답하지 않는다. */
    DMA250_TRUSTZONE,
    DMA250_OTHER_PRODUCT,
    DMA250_NEVER_STOPS,             /* channel 0 runs already and does not confirm a stop
                                     * 채널 0이 이미 동작 중이며 정지를 확인해 주지 않는다. */
    DMA250_LEFT_FLAGS,              /* transfers of all channels have ended, and nobody has served their interrupts
                                     * 모든 채널의 전송이 끝났고 아무도 인터럽트를 처리하지 않았다. */
};

extern struct dma250_model bench_dma250;
extern struct ram_model bench_dma250_context;       /* the context memory, if the node has one
                                                     * 노드에 문맥 메모리가 있으면 그 메모리 */

/* 1: the clock of the controller runs; it always does when the node has no gated clock. An access of the driver to a
 * register while it does not run is a violation.
 * 1이면 컨트롤러 클록이 동작한다. 노드에 게이트로 제어하는 클록이 없으면 항상 동작한다. 클록이 멈춘 동안 드라이버가 레지스터에
 * 접근하면 위반이다. */
int bench_dma250_clock(void);

#endif /* BENCH_DMA250_H / BENCH_DMA250_H 헤더 가드 */
