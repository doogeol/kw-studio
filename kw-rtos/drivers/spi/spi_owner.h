/* The door of the flash drivers to a chip select that belongs to a flash.
 *
 * Every flash node on an SPI bus closes its chip select to the bus API (kw/drivers/spi.h): kw_spi_transfer(), kw_spi_mem() and
 * their companions refuse it, and the controller drivers refuse it once more (KW_SPI_ISSUE). The driver of that flash comes in here.
 *
 * This file is not under include/, the function has no export line, and scripts/kwcheck.py and scripts/kwlint.py let nobody else
 * name it: a loadable module or an application cannot link against it.
 * 플래시 드라이버가 자기 칩 선택선을 쓰는 진입점이다. SPI 버스의 모든 플래시 노드는 버스 API(kw/drivers/spi.h)에서 자기 칩
 * 선택선을 막는다. kw_spi_transfer(), kw_spi_mem()과 관련 함수가 거부하고 컨트롤러 드라이버가 한 번 더 거부한다(KW_SPI_ISSUE).
 * 해당 플래시의 드라이버는 여기로 들어온다. 이 파일은 include/ 밖에 있고 함수에 내보내기 항목이 없다. scripts/kwcheck.py와
 * scripts/kwlint.py가 다른 곳에서 이 이름을 쓰지 못하게 하므로 적재형 모듈이나 응용에서 링크할 수 없다. */
#ifndef DRV_SPI_OWNER_H
#define DRV_SPI_OWNER_H

#include "devicetree_generated.h"
#include <kw/drivers/spi.h>

/* One memory command on the chip select that the devicetree gives to `owner`, a flash device. The caller holds the bus
 * (kw_spi_lock()). Bus and line are those of the generated row of `owner`, not what the caller has in RAM.
 *   KW_EPERM   owner has no row, or the caller does not hold that bus
 *   KW_EINVAL  as kw_spi_mem()
 *   KW_EGUARD  cfg->cs is not the line of the row: the copy of the driver is corrupt; a trip (kw/guard.h), nothing is sent
 *   else       the result of the controller
 * Thread or boot.
 * devicetree가 플래시 장치 `owner`에 지정한 칩 선택선으로 메모리 명령 하나를 실행한다. 호출자가 버스 락을 잡고 있어야
 * 한다(kw_spi_lock()). 버스와 선은 호출자의 RAM 대신 `owner`에 대해 생성된 행에서 가져온다. owner의 행이 없거나 해당 버스를
 * 잡지 않았으면 KW_EPERM이다. KW_EINVAL은 kw_spi_mem()과 같다. cfg->cs가 행의 선과 다르면 드라이버 사본이 손상된 것이다. 보호
 * 장치(kw/guard.h)가 발동하고 아무것도 보내지 않으며 KW_EGUARD를 반환한다. 그 외에는 컨트롤러의 결과를 반환한다. 스레드나 부팅
 * 중에 호출한다. */
int kw_spi_mem_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

/* The FIRST statement of probe() and resume() of a flash driver on SPI, with KW_SPI_LIFE_START, before it takes the bus, and of
 * suspend() and remove(), with KW_SPI_LIFE_STOP. Is it the driver core that calls? Somebody who has found the function in dev->drv
 * would reset a chip that is erasing or programming, and the driver would forget that it does.
 * KW_OK; KW_EGUARD: this device is not being started, or stopped, now, or it has no row in kw_spi_flash_cs[]: a trip (kw/guard.h)
 * with `what` in the place of the chip select. The driver returns it, has sent nothing and changed nothing of its data. Any
 * context.
 * SPI 플래시 드라이버에서 probe()와 resume()은 버스를 잡기 전 첫 문장에 KW_SPI_LIFE_START로, suspend()와 remove()는 첫 문장에
 * KW_SPI_LIFE_STOP으로 호출한다. 드라이버 코어가 호출했는지 확인한다. 누군가 dev->drv에서 함수를 찾아 지우거나 기록하는 중인
 * 칩을 초기화하면 드라이버가 진행 중인 작업을 잊는다. 성공은 KW_OK다. 현재 시작 또는 정지 중인 장치가 아니거나
 * kw_spi_flash_cs[]에 행이 없으면 KW_EGUARD다. 칩 선택선 대신 `what`을 기록해 보호 장치(kw/guard.h)를 발동한다. 드라이버는
 * 아무것도 보내지 않고 자체 데이터도 바꾸지 않은 채 이 값을 반환한다. 어느 문맥에서나 호출한다. */
int kw_spi_flash_life(const struct kw_device *flash, uint32_t what);

#if KW_DT_DMA_GRANTS > 0
/* 1 if the caller is the thread that holds `bus`, a ready or starting controller. For drivers/dma/dma_core.c. Any context: a handler
 * never holds it.
 * 준비됐거나 시작 중인 컨트롤러 `bus`를 잡은 스레드가 호출했으면 1이다. drivers/dma/dma_core.c용이다. 어느 문맥에서나 호출할
 * 수 있으나 핸들러는 버스를 소유하지 않는다. */
int kw_spi_is_mine(const struct kw_device *bus);
#endif

#if KW_CFG_SIM_BUS
/* Host: one more row of kw_spi_flash_cs[], for a test that makes its flash device at run time. All 0: none.
 * 호스트용으로 kw_spi_flash_cs[]에 행 하나를 추가한다. 실행 중에 플래시 장치를 만드는 테스트에 쓴다. 모두 0이면 없다. */
extern struct kw_spi_flash_cs kw_spi_test_flash;
#endif

#endif /* DRV_SPI_OWNER_H / DRV_SPI_OWNER_H 헤더 가드 */
