/* TEST: an SPI controller for machines that have none. Line 0 is a flash chip of 4 MiB that says EFh 40h 16h and holds a pattern, line 1
 * a device that answers every command with 5Ah.
 * SPI 컨트롤러가 없는 장비를 위한 테스트용 컨트롤러다. 라인 0은 EFh 40h 16h로 응답하고 패턴을 담은 4 MiB 플래시 칩이다. 라인
 * 1은 모든 명령에 5Ah로 응답하는 장치다. */
#ifndef RAMSPI_H
#define RAMSPI_H

#include <kw/drivers/spi.h>

struct ramspi_data {
    struct kw_spi_bus bus;                  /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
    uint32_t ctrl;                          /* the "register": number of the line in bits 8 to 10
                                             * "레지스터"의 비트 8~10에 라인 번호가 있다 */
    volatile uint32_t selects[2];           /* commands that have reached each line / 각 라인에 전달된 명령 */
    volatile uint32_t changes;              /* those to the flash that would change it / 플래시 내용을 변경할 명령 */
    void (*volatile inside)(void);          /* called in the data phase of the next command to the flash, once
                                             * 플래시에 보내는 다음 명령의 데이터 단계에서 한 번 호출한다 */
};
#define RAMSPI_CS KW_MASK(10, 8)

/* Byte `at` of the flash.
 * 플래시의 `at`번째 바이트. */
static inline uint8_t ramspi_byte(uint32_t at) { return (uint8_t)(at * 3u + (at >> 8)); }

#endif /* RAMSPI_H / RAMSPI_H 끝 */
