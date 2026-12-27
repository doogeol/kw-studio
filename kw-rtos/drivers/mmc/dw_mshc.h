/* Driver of the Synopsys DesignWare Mobile Storage Host Controller, "snps,dw-mshc": its data, for the generated tables.
 * Synopsys DesignWare Mobile Storage Host Controller("snps,dw-mshc") 드라이버의 생성 표용 데이터다. */
#ifndef DRV_DW_MSHC_H
#define DRV_DW_MSHC_H

#include <stdint.h>
#include <kw/drivers/mmc.h>
#include <kw/dma_map.h>

/* Descriptors of the internal DMA. Each covers 4096 bytes: 64 blocks per request while the DMA is in use.
 * 내부 DMA의 디스크립터다. 각각 4096바이트를 담당하므로 DMA 사용 시 요청당 64블록이다. */
#define DW_MSHC_DESCS 8u

/* Everything but the class part is private to the driver.
 * 클래스 부분을 제외하면 모두 드라이버 전용이다. */
struct dw_mshc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data
                                         * 클래스가 dev->data에서 찾으므로 맨 앞에 둔다. */
    struct kw_mmc_req *req;             /* the running request, NULL: idle. Shared with the handler
                                         * 진행 중인 요청을 핸들러와 공유한다. NULL이면 유휴 상태다. */
    uint8_t *buf;                       /* the next word that the handler moves / 핸들러가 옮길 다음 워드 */
    uint32_t words;                     /* 32-bit words that the handler still has to move
                                         * 핸들러가 더 옮겨야 하는 32비트 워드 수 */
    uint16_t fifo_depth;                /* words / 워드 수 */
    uint16_t data_off;                  /* offset of the FIFO window / FIFO 창의 오프셋 */
    uint8_t  phase;                     /* DW_PH_* of dw_mshc.c / dw_mshc.c의 DW_PH_* 값 */
    uint8_t  dma;                       /* 1: the internal DMA moves the data of the running request
                                         * 1이면 내부 DMA가 현재 요청의 데이터를 옮긴다. */
    uint8_t  div;                       /* CLKDIV in force; valid while host.actual_hz is not 0
                                         * 적용 중인 CLKDIV 값. host.actual_hz가 0이 아닐 때 유효하다. */
    uint8_t  state;                     /* DW_ST_*: what probe() and resume() have switched on
                                         * DW_ST_*는 probe()와 resume()이 켠 항목을 나타낸다. */
#if KW_CFG_MMC_DMA
    uint32_t buf_bus;                   /* bus address of the mapped req->buf / 매핑된 req->buf의 버스 주소 */
    uint32_t desc_bus;                  /* bus address of desc, mapped from probe() to remove()
                                         * probe()부터 remove()까지 매핑되는 desc의 버스 주소 */
    KW_DMA_BUF(desc, DW_MSHC_DESCS * 16u);
#endif
};

/* Brings the controller to its idle state: resets, FIFO thresholds, time-outs at their maximum, interrupts masked, card
 * clock off, RST_n released. The clocks of the node are on. Touches the hardware only and may run again at any time while no
 * request runs. KW_OK; KW_ENODEV: VERID reads all zeros or all ones, no controller answers; KW_ENOTSUP: the FIFO is not 32
 * bits wide; KW_EINVAL: the rate of the clock "ciu" is not known; KW_ETIMEOUT: a reset does not end or the controller does
 * not take the clock setting. Thread.
 * 컨트롤러를 유휴 상태로 돌린다. 리셋하고 FIFO 임계값을 설정하며 타임아웃을 최댓값으로 둔다. 인터럽트를 마스킹하고 카드 클록을
 * 끄며 RST_n을 해제한다. 노드의 클록은 켜져 있다. 하드웨어만 건드리며 진행 중인 요청이 없을 때 언제든 다시 실행할 수 있다.
 * 성공하면 KW_OK다. VERID가 모두 0 또는 모두 1로 읽혀 컨트롤러가 응답하지 않으면 KW_ENODEV다. FIFO 폭이 32비트가 아니면
 * KW_ENOTSUP, "ciu" 클록 속도를 알 수 없으면 KW_EINVAL, 리셋이 끝나지 않거나 컨트롤러가 클록 설정을 받아들이지 않으면
 * KW_ETIMEOUT이다. 스레드에서 호출한다. */
int dw_mshc_hw_init(const struct kw_device *dev);

#endif /* DRV_DW_MSHC_H / DRV_DW_MSHC_H 헤더 가드 끝 */
