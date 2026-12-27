/* Driver dwcmshc ("snps,dwcmshc-sdhci"): Synopsys DWC_mshc, an eMMC host with the registers of the SD Host Controller standard.
 * Its data, and the one function that a register-level test calls directly. Everybody else uses kw/emmc.h.
 * dwcmshc 드라이버("snps,dwcmshc-sdhci")는 SD Host Controller 표준 레지스터를 갖춘 eMMC 호스트 Synopsys DWC_mshc용이다.
 * 드라이버 데이터와 레지스터 수준 테스트에서 직접 호출하는 함수 하나를 정의한다. 다른 곳에서는 kw/emmc.h를 쓴다. */
#ifndef DRV_DWCMSHC_H
#define DRV_DWCMSHC_H

#include <kw/dma_map.h>
#include <kw/drivers/mmc.h>

#define DWCMSHC_ADMA_LINES 4u           /* 4 x 127 blocks = 508 blocks per request / 요청당 4 x 127블록 = 508블록 */

struct dwcmshc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data
                                         * 클래스가 dev->data에서 찾으므로 맨 앞에 둔다. */
    struct kw_mmc_req *req;             /* running request, NULL: idle. Shared with the handler, as all up to `dma`
                                         * 진행 중인 요청이며 NULL이면 유휴 상태다. 여기부터 `dma`까지 모두 핸들러와 공유한다. */
    uint8_t *buf;                       /* next byte that PIO moves / PIO가 옮길 다음 바이트 */
    uint32_t base_hz;                   /* input of the divider: rate of clock "core" / 분주기 입력은 "core" 클록의 속도다. */
    uint16_t blocks;                    /* blocks still to move by PIO / PIO가 더 옮겨야 하는 블록 수 */
    uint16_t vendor;                    /* offset of the vendor area, 0: none / 벤더 영역의 오프셋. 0이면 없다. */
    uint8_t  phase;                     /* what the handler waits for, SDH_PH_* of dwcmshc.c
                                         * 핸들러가 기다리는 항목. dwcmshc.c의 SDH_PH_* 값이다. */
    uint8_t  dma;                       /* 1: the running data phase uses ADMA2 / 1이면 현재 데이터 단계에서 ADMA2를 쓴다. */
    uint8_t  state;                     /* what is to be undone: DWCMSHC_ST_* / 되돌릴 항목을 나타내는 DWCMSHC_ST_* 값 */
    uint8_t  reserved;
#if KW_CFG_MMC_DMA
    uint32_t buf_bus;                   /* bus address of the buffer of the running request / 진행 중인 요청 버퍼의 버스 주소 */
    uint32_t tbl_bus;                   /* the same of adma, which stays mapped from probe() to remove()
                                         * probe()부터 remove()까지 매핑을 유지하는 adma의 버스 주소 */
    KW_DMA_BUF(adma, DWCMSHC_ADMA_LINES * 8u);
#endif
};
#define DWCMSHC_ST_CLOCKS 0x01u         /* the clocks are on: only then may a register be touched
                                         * 클록이 켜져 있다. 이때만 레지스터에 접근할 수 있다. */
#define DWCMSHC_ST_TABLE  0x02u         /* the descriptor table is mapped / 디스크립터 표가 매핑되어 있다. */

/* Brings the controller up from any state: reset of everything, vendor area, bus power, status enables; the card clock is off
 * afterwards. The clocks of the device are on. KW_OK; KW_ENODEV: no controller answers (its version register reads 0x0000 or
 * 0xFFFF); KW_ETIMEOUT: the reset does not end; KW_EINVAL: the rate of clock "core" is unknown. Thread.
 * 어떤 상태에서든 컨트롤러를 가동한다. 전체를 리셋하고 벤더 영역, 버스 전원, 상태 활성화 비트를 설정한다. 작업 뒤 카드 클록은
 * 꺼져 있고 장치 클록은 켜져 있다. 성공하면 KW_OK, 컨트롤러가 응답하지 않으면(버전 레지스터가 0x0000 또는 0xFFFF) KW_ENODEV,
 * 리셋이 끝나지 않으면 KW_ETIMEOUT, "core" 클록 속도를 알 수 없으면 KW_EINVAL이다. 스레드에서 호출한다. */
int dwcmshc_hw_init(const struct kw_device *dev);

#endif /* DRV_DWCMSHC_H / DRV_DWCMSHC_H 헤더 가드 끝 */
