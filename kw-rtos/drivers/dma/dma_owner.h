/* The door of an SPI controller with a flash to a DMA channel.
 *
 * The registers of such a controller are closed to DMA (kw/drivers/dma.h): kw_dma_start() refuses them, and the drivers of the DMA
 * controllers refuse them once more (KW_DMA_ISSUE). The data phases of the flash still go by DMA. They come in here, and the one
 * thing that is open for them is the data register, for the channels that the node of the SPI controller names in its `dmas`: the
 * rows of kw_dma_grants[], made by the generator from the key "dma-data" of the binding.
 *
 * This file is not under include/, the function has no export line, and scripts/kwcheck.py and scripts/kwlint.py let nobody but
 * drivers/spi/spi_dma.c name it: a loadable module or an application cannot link against it.
 * 플래시가 있는 SPI 컨트롤러에서 DMA 채널로 들어가는 진입점이다. 이 컨트롤러의 레지스터는 DMA 접근을 막는다(kw/drivers/dma.h).
 * kw_dma_start()가 거부하고 DMA 컨트롤러 드라이버가 한 번 더 거부한다(KW_DMA_ISSUE). 그래도 플래시 데이터 단계는 DMA로
 * 처리한다. 이 진입점을 통해 SPI 컨트롤러 노드의 `dmas`에 지정된 채널에 한해 데이터 레지스터만 허용한다. 생성기가 바인딩의
 * "dma-data" 키에서 만든 kw_dma_grants[]의 행이 이를 정한다. 이 파일은 include/ 밖에 있고 함수에 내보내기 항목이 없다.
 * scripts/kwcheck.py와 scripts/kwlint.py가 drivers/spi/spi_dma.c에서만 이름을 쓰게 하므로 적재형 모듈이나 응용에서 링크할 수
 * 없다. */
#ifndef DRV_DMA_OWNER_H
#define DRV_DMA_OWNER_H

#include "devicetree_generated.h"
#include <kw/drivers/dma.h>

#if KW_DT_DMA_GRANTS > 0
#include "spi/spi_owner.h"

/* kw_dma_start() for a data phase of an SPI controller. A transfer whose device side is not closed IS kw_dma_start(): the data
 * register of a controller without a flash. For the others the row says which bus the caller has to hold.
 *   KW_EPERM   the transfer is a row, and the caller does not hold that bus (a handler never does): no trip, nothing touched
 *   KW_EGUARD  no row: another register, channel, controller or direction: a trip (kw/guard.h), nothing touched
 *   else       as kw_dma_start()
 * *x belongs to the caller alone, on its stack: kw_dma_start() takes a copy, this does not.
 * Thread or boot.
 * SPI 컨트롤러 데이터 단계용 kw_dma_start()다. 장치 쪽이 차단되지 않은 전송(플래시가 없는 컨트롤러의 데이터 레지스터)은
 * kw_dma_start()와 같다. 나머지는 표의 행이 호출자가 잡아야 할 버스를 지정한다. 행이 있는데 버스를 잡지 않았으면(핸들러는 절대
 * 잡지 않음) KW_EPERM이다. 보호 장치는 발동하지 않고 아무것도 건드리지 않는다. 다른 레지스터, 채널, 컨트롤러 또는 방향이라
 * 행이 없으면 보호 장치(kw/guard.h)가 발동해 KW_EGUARD가 되며 아무것도 건드리지 않는다. 그 외에는 kw_dma_start()와 같다. *x는
 * 호출자만 쓰며 스택에 있다. kw_dma_start()는 복사하지만 이 함수는 복사하지 않는다. 스레드나 부팅 중에 호출한다. */
int kw_dma_start_owner(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x);
#else
static inline int kw_dma_start_owner(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    return kw_dma_start(dev, chan, x);
}
#endif

#endif /* DRV_DMA_OWNER_H / DRV_DMA_OWNER_H 헤더 가드 */
