/* Arm PrimeCell DMA controllers PL080 and PL081: the RAM of a device and its start. See kw/drivers/dma.h for the use.
 * Arm PrimeCell DMA 컨트롤러 PL080과 PL081의 장치별 RAM과 초기화. 사용법은 kw/drivers/dma.h를 참고한다. */
#ifndef KW_DMA_PL080_H
#define KW_DMA_PL080_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/drivers/dma.h>
#if KW_CFG_PL080_LLI > 0
#include <kw/dma_map.h>
#endif

/* Channels that the driver can serve: the controller has at most 8.
 * 드라이버가 처리할 수 있는 채널 수. 컨트롤러에는 최대 8개가 있다. */
#define PL080_SLOTS (KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8)

/* Protected by ctlr.lock.
 * ctlr.lock으로 보호한다. */
struct pl080_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it / 첫 멤버다. 클래스 코어에서 쓴다. */
#if KW_CFG_PL080_LLI > 0
    uint32_t lli_bus;                       /* bus address of lli[]; 0 = not mapped yet
                                             * lli[]의 버스 주소. 0이면 아직 매핑하지 않았다. */
    uint16_t lli_free;                      /* bit i = 1: list item i is free / 비트 i가 1이면 목록 항목 i가 비어 있다. */
    uint16_t lli_used[PL080_SLOTS];         /* the items of the present chain of each channel, or of its last one
                                             * 채널별 현재 연결 목록 또는 마지막 연결 목록의 항목 */
    /* Item i = lli[4 i .. 4 i + 3] = SrcAddr, DestAddr, LLI, Control. The controller reads them.
     * 항목 i = lli[4 i .. 4 i + 3] = SrcAddr, DestAddr, LLI, Control이다. 컨트롤러가 읽는다. */
    uint32_t lli[KW_DMA_SIZE(16u * KW_CFG_PL080_LLI) / 4u] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
#endif
};

/* Brings the controller up: `probe` and `resume` of the driver, so it can run again at any time while no transfer runs.
 * Channels that something before this firmware left running are stopped.
 * KW_OK; the error of kw_clk_enable(); KW_ENODEV: the identification registers do not belong to the IP that the node names, or
 * report more than 8 channels; KW_EINVAL: the node asks for bus master 2 of a controller that has one; KW_EIO: a channel does
 * not stop; the error of kw_dma_map() for the list items. After an error the clock is off again and nothing is mapped.
 * Thread or boot.
 * 드라이버의 `probe`와 `resume`에서 컨트롤러를 가동한다. 전송이 없을 때는 언제든 다시 실행할 수 있다. 이 펌웨어 전에 켜 둔
 * 채널은 멈춘다. 성공은 KW_OK다. kw_clk_enable()의 오류, 목록 항목에 대한 kw_dma_map()의 오류도 반환한다. 식별 레지스터가
 * 노드에 지정한 IP와 다르거나 채널이 8개를 넘으면 KW_ENODEV다. 마스터가 하나인데 노드가 버스 마스터 2를 요청하면 KW_EINVAL,
 * 채널이 멈추지 않으면 KW_EIO다. 오류가 나면 클록을 다시 끄고 매핑을 남기지 않는다. 스레드나 부팅 중에 호출한다. */
int pl080_hw_init(const struct kw_device *dev);

#endif /* KW_DMA_PL080_H / KW_DMA_PL080_H 헤더 가드 */
