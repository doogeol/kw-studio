/* Driver spi_nor ("jedec,spi-nor"): SPI NOR flash behind class "flash", on any controller of class "spi".
 * spi_nor 드라이버("jedec,spi-nor"). "spi" 클래스의 모든 컨트롤러에서 SPI NOR 플래시를 "flash" 클래스로 제공한다. */
#ifndef DRV_SPI_NOR_H
#define DRV_SPI_NOR_H

#include <stdint.h>
#include <kw/drivers/spi.h>
#include <kw/span.h>

#define SPI_NOR_MAX_SIZE    0x01000000u     /* 16 MiB: what 3 address bytes reach
                                             * 16 MiB는 주소 3바이트로 접근할 수 있는 범위다. */

struct spi_nor_family;                      /* spi_nor_parts.h / spi_nor_parts.h 참조 */

/* Data of one chip: 56 bytes. The driver has no lock of its own: all of it changes under the lock of the bus, which every
 * operation holds. There is no copy of the protection in force: the chip is asked each time.
 * 칩 하나의 데이터는 56바이트다. 드라이버 자체 잠금은 없다. 모든 작업이 버스 잠금을 잡고 그 안에서만 데이터를 바꾼다. 적용
 * 중인 보호 설정을 별도로 복사하지 않고 매번 칩에서 읽는다. */
struct spi_nor_data {
    struct kw_spi_config spi;               /* clock: the lower one of the node and of what the chip takes
                                             * 클록은 노드 값과 칩 허용값 중 낮은 쪽을 쓴다. */
    uint32_t size;                          /* bytes: for the checks of what a caller says
                                             * 호출자가 전달한 값을 검사할 때 쓰는 바이트 수 */
    struct kw_seal top;                     /* the same, sealed: for the last check of an address before it leaves
                                             * 같은 값을 봉인해 주소를 보내기 직전 마지막으로 검사한다. */
    const struct spi_nor_family *fam;       /* what this maker does; for an unknown chip one that does nothing
                                             * 제조사별 동작. 모르는 칩은 아무것도 하지 않는 동작을 쓴다. */
    uint16_t erase_min;                     /* 4096 or 256 / 4096 또는 256 */
    uint8_t id[3];                          /* JEDEC ID / JEDEC ID 값 */
    uint8_t state;                          /* NOR_ST_* (spi_nor_cmd.h) / NOR_ST_* 값(spi_nor_cmd.h) */
    uint8_t st[3];                          /* the STORED values of the status registers. The registers show volatile settings,
                                             * too, which must never be written back for good
                                             * 상태 레지스터의 비휘발성 저장값. 레지스터에는 휘발성 설정도 보이므로 이를 그대로
                                             * 다시 영구 저장하면 안 된다. */
    uint8_t part;                           /* KW_NOR_*, 0: unknown / KW_NOR_* 값. 0이면 알 수 없다. */
    uint8_t rd, wr;                         /* commands in use for reading and programming: rows of the tables in spi_nor.c
                                             * 읽기와 프로그램에 쓰는 명령. spi_nor.c의 표에서 해당 행을 가리킨다. */
    uint8_t ambiguous;                      /* 1: several parts have this ID and the node names none
                                             * 1이면 같은 ID를 쓰는 부품이 여러 개이고 노드에서 부품을 지정하지 않았다. */
    uint8_t op_4k;                          /* opcode that erases 4 KiB; 0: there is none (an unknown chip)
                                             * 4 KiB를 지우는 opcode. 0이면 없다(모르는 칩). */
    uint8_t sec_now;                        /* number + 1 of the security register that the call which has the bus may change, 0:
                                             * none: for the last check of an address
                                             * 주소를 마지막으로 검사할 때 쓴다. 버스를 잡은 호출이 변경할 수 있는 보안
                                             * 레지스터 번호에 1을 더한 값이며 0이면 없다. */
    uint32_t sec_open;                      /* kw_flash_sec_unlock(): the same for the next call. Atomic: every call closes it,
                                             * also one that is refused before it has the bus
                                             * kw_flash_sec_unlock()은 다음 호출에 같은 값을 지정한다. 버스를 잡기 전에 거부된
                                             * 호출까지 모든 호출이 권한을 닫으므로 원자적으로 처리한다. */
    /* Erase commands of this chip whose wait leaves the bus free. At most one runs: begun == ended, or begun == ended + 1.
     * Whoever sees its end first counts it, which need not be the thread that began it. 32 bits: hundreds of erases of others
     * may end while that thread sleeps, and a count that wraps would show its own as still running.
     * 이 칩의 지우기 명령 중 기다리는 동안 버스를 놓는 명령을 센다. 실행 중인 명령은 최대 하나로 begun == ended 또는 begun ==
     * ended + 1이다. 완료를 먼저 확인한 쪽에서 세며 시작한 스레드와 다를 수 있다. 그 스레드가 자는 동안 다른 지우기가 수백 번
     * 끝날 수 있고 카운터가 한 바퀴 돌아오면 자기 작업이 진행 중인 것으로 보이므로 32비트를 쓴다. */
    uint32_t begun, ended;
    uint8_t failed;                         /* how the last eight ended, the newest in bit 0; 1: with an error
                                             * 최근 여덟 번의 결과. 비트 0이 가장 최근이며 1이면 오류가 났다. */
    /* A stored status write whose end was not read back: the chip may hold the new value, and st[] holds the old one.
     * 비휘발성 상태 쓰기가 끝난 뒤 값을 다시 읽지 못했다. 칩에는 새 값이 있을 수 있고 st[]에는 이전 값이 남아 있다. */
    uint8_t unsure;                         /* bit n: register n + 1; until a stored write of it is read back. NOR_UNSURE_QE
                                             * 비트 n은 레지스터 n + 1에 해당하며 비휘발성 쓰기 뒤 값을 다시 읽을 때까지
                                             * 유지한다. NOR_UNSURE_QE 참조. */
    uint8_t asked[2];                       /* registers 1, 2: the one-time and lock bits that such a write was to change
                                             * 레지스터 1, 2에서 이 쓰기로 바꾸려던 일회성 비트와 잠금 비트 */
};

#endif /* DRV_SPI_NOR_H / DRV_SPI_NOR_H 헤더 가드 끝 */
