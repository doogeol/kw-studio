/* A judge between the driver of an SPI NOR flash and the controller: it sees the address of a memory command with all its 32
 * bits, before the controller drops those that do not fit into three address bytes. The model of the chip sees only the rest,
 * and that is a valid address.
 *
 * A test compiles the driver itself, with
 *     #include "spi_mem_tap.h"
 *     #define kw_spi_mem_owner spi_mem_tap_owner
 *     #include "../../../drivers/flash/spi_nor.c"
 *     #undef kw_spi_mem_owner
 * SPI NOR 플래시 드라이버와 컨트롤러 사이의 판정기다. 컨트롤러가 주소 3바이트에 들어가지 않는 비트를 버리기 전에 메모리 명령의
 * 32비트 주소 전체를 확인한다. 칩 모델에는 나머지만 보이므로 유효한 주소로 보인다. 테스트가 드라이버를 직접 컴파일한다.
 * spi_mem_tap.h를 포함하고 kw_spi_mem_owner를 spi_mem_tap_owner로 정의한 뒤 ../../../drivers/flash/spi_nor.c를 포함하고
 * kw_spi_mem_owner 정의를 해제한다. */
#ifndef SPI_MEM_TAP_H
#define SPI_MEM_TAP_H

#include <stdint.h>
#include "spi/spi_owner.h"

/* True size of the chip in bytes, not what the driver believes; 0: judges nothing.
 * 드라이버가 인식한 크기와 무관한 실제 칩 크기(바이트)다. 0이면 판정하지 않는다. */
extern uint32_t spi_mem_tap_size;
/* Commands so far; those that carry an address.
 * 지금까지의 전체 명령 수와 주소가 있는 명령 수 */
extern uint32_t spi_mem_tap_commands, spi_mem_tap_addressed;
/* kw_spi_mem_owner() behind the judge. A violation: an address, or the extent of the command, behind the end of the chip; an
 * erase whose address is not on its unit; an address with bits that its address bytes do not carry.
 * 판정기 뒤의 kw_spi_mem_owner()다. 주소나 명령 범위가 칩 끝을 넘거나, 지우기 주소가 단위에 맞지 않거나, 주소 바이트로 표현할
 * 수 없는 비트가 주소에 있으면 위반이다. */
int spi_mem_tap_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

#endif /* SPI_MEM_TAP_H / SPI_MEM_TAP_H 헤더 가드 */
