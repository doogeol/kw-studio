/* Chip models behind the controllers of the SPI test world, and one device of driver spi_nor whose configuration a test
 * changes at run time.
 * SPI 테스트 환경의 컨트롤러에 연결된 칩 모델과 테스트가 실행 중에 설정을 바꾸는 spi_nor 드라이버의 장치 하나다. */
#ifndef NOR_WORLD_H
#define NOR_WORLD_H

#include "devicetree_generated.h"

/* This fixture has one more flash device, with a different configuration in each test.
 * 이 테스트에만 매번 설정을 바꾸는 플래시 장치 한 개를 추가한다. */
extern const struct kw_device nor;
KW_THIN int nor_world_member(const struct kw_device *d) { return d == &nor || KW_DT_IS_FLASH(d); }
#undef KW_DT_IS_FLASH
#define KW_DT_IS_FLASH(d) nor_world_member(d)

#include "flash/spi_nor.h"
#include "flash/spi_nor_parts.h"
#include <kw/drivers/flash.h>
#include <kw/dtcfg/spi_nor.h>
#include "nor_chip_model.h"
#include "spi_world.h"

#define NOR_ARRAY (16u << 20)
extern struct nor_chip nor_hw;              /* the chip at chip select 0 of all four controllers
                                             * 컨트롤러 네 개 각각의 칩 선택 0에 연결된 칩 */
extern uint8_t nor_array[NOR_ARRAY];

/* The device: `nor`, with a configuration in RAM.
 * RAM에 설정을 둔 장치 nor */
extern struct spi_nor_cfg nor_conf;
extern struct spi_nor_data nor_priv;
extern struct kw_devstate nor_state_;

/* A fresh world on the kernel stand-in: bus, controllers (probed), a new chip of this part with an erased array, and `nor`
 * on this controller with four lines, 50 MHz, permanent locks allowed and the part named if it shares its ID.
 * 커널 대역에 새 테스트 환경을 만든다. 버스, probe를 마친 컨트롤러, 배열을 지운 해당 부품의 새 칩, 이 컨트롤러에 연결된 nor를
 * 준비한다. nor는 라인 네 개와 50 MHz를 사용하고 영구 잠금을 허용하며 ID를 공유하면 부품 이름을 지정한다. */
void nor_world(const struct kw_device *bus, uint32_t part);
/* The same without erasing the array.
 * 배열을 지우지 않고 같은 환경을 만든다. */
void nor_world_keep(const struct kw_device *bus, uint32_t part);
/* Probes `nor` as the driver core does. Returns the result of the probe.
 * 드라이버 코어처럼 nor를 probe하고 그 결과를 반환한다. */
int nor_start_(void);
/* Status write commands that the chip has decoded, volatile ones included.
 * 휘발성 쓰기를 포함해 칩이 해석한 상태 쓰기 명령 수 */
uint32_t nor_sr_commands(void);
/* 1 if nobody holds one of the buses.
 * 아무도 버스를 점유하지 않았으면 1이다. */
int nor_buses_free(void);

#endif /* NOR_WORLD_H / NOR_WORLD_H 헤더 가드 */
