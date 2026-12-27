/* SPI NOR flash: what the devicetree driver (spi_nor.c) and the interface with callbacks (spinor_cb.c) have in common:
 * waiting for the chip, the write enable, finding out whether a chip is there.
 *
 * Static functions over five that the including file defines before it includes this header:
 *
 *   nor_dev_t                                        type of its handle
 *   int nor_cmd(nor_dev_t d, uint32_t op)            one chip-select cycle with the opcode alone
 *   int nor_get(nor_dev_t d, uint32_t op, uint8_t *v, uint32_t n)      one cycle: the opcode, then n bytes into v
 *   uint32_t nor_pause(nor_dev_t d, uint32_t us)     waits; returns the microseconds that are KNOWN to have passed: 0 if
 *                                                    nobody knows. Such a file defines NOR_MAX_POLLS
 *   void nor_delay(nor_dev_t d, uint32_t us)         lets this time pass for certain; with KW_CFG_SPI_NOR_SOFT_RESET only
 *   uint8_t *nor_state(nor_dev_t d)                  one byte of the device: NOR_ST_*
 *
 * All results are KW_*. Thread or boot; the caller keeps everybody else away from the chip.
 * SPI NOR 플래시의 devicetree 드라이버(spi_nor.c)와 콜백 인터페이스(spinor_cb.c)가 공유하는 칩 대기, 쓰기 허용, 칩 감지
 * 기능이다. 이 헤더를 포함하는 파일은 정적 함수가 사용할 핸들 타입 nor_dev_t와 다음 함수 5개를 먼저 정의한다. int
 * nor_cmd(nor_dev_t d, uint32_t op)는 칩 선택 한 주기 동안 opcode만 보낸다. int nor_get(nor_dev_t d, uint32_t op, uint8_t *v,
 * uint32_t n)은 한 주기에 opcode를 보낸 뒤 n바이트를 v에 읽는다. uint32_t nor_pause(nor_dev_t d, uint32_t us)는 기다린 뒤
 * 확실히 경과한 시간을 마이크로초 단위로 반환한다. 알 수 없으면 0이며 이때는 파일에서 NOR_MAX_POLLS를 정의한다. void
 * nor_delay(nor_dev_t d, uint32_t us)는 지정한 시간이 확실히 지나도록 기다린다. KW_CFG_SPI_NOR_SOFT_RESET일 때만 쓴다. uint8_t
 * *nor_state(nor_dev_t d)는 장치의 NOR_ST_* 상태 1바이트를 가리킨다. 결과 코드는 모두 KW_*다. 스레드나 부팅 중에 호출하며
 * 호출자가 다른 쪽의 칩 접근을 막는다. */
#ifndef DRV_SPI_NOR_CMD_H
#define DRV_SPI_NOR_CMD_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>

/* Commands that every chip has (JEDEC).
 * 모든 칩이 지원하는 명령(JEDEC) */
#define NOR_OP_WREN     0x06u       /* write enable / 쓰기 허용 */
#define NOR_OP_RDSR     0x05u       /* read status register 1 / 상태 레지스터 1 읽기 */
#define NOR_OP_RDID     0x9Fu       /* read the JEDEC ID / JEDEC ID 읽기 */
#define NOR_OP_READ     0x03u
#define NOR_OP_PP       0x02u       /* page program / 페이지 프로그램 */
#define NOR_OP_SE4K     0x20u       /* erase 4 KiB / 4 KiB 지우기 */
#define NOR_OP_RSTEN    0x66u       /* reset enable, directly before / 바로 다음 리셋 명령을 허용한다. */
#define NOR_OP_RST      0x99u       /* reset / 리셋 */
#define NOR_SR_WIP      0x01u       /* status register 1: a write is in progress / 상태 레지스터 1에서 쓰기 진행 중을 나타낸다. */
#define NOR_SR_WEL      0x02u       /* write enable latch / 쓰기 허용 래치 */
#define NOR_RESET_US    100u        /* after NOR_OP_RST: until then the chip answers nothing
                                     * NOR_OP_RST 뒤 이 시간이 지날 때까지 칩은 응답하지 않는다. */
#define NOR_PAGE        256u        /* a program command stays inside one page / 프로그램 명령은 한 페이지 안에서만 실행한다. */
#define NOR_SECTOR      4096u

/* State byte of a device; 0: not initialised.
 * 장치의 상태 바이트. 0이면 초기화 전이다. */
#define NOR_ST_READY    0x01u
#define NOR_ST_BUSY     0x02u       /* set from a write enable, or a command of the user, until the chip has been seen ready: it
                                     * may be at work
                                     * 쓰기 허용이나 사용자 명령을 보낸 뒤 칩이 준비된 것을 확인할 때까지 설정한다. 칩이 작업
                                     * 중일 수 있다. */
#define NOR_ST_OTP      0x04u       /* the chip may still be in the OTP mode (spi_nor.c)
                                     * 칩이 아직 OTP 모드일 수 있다(spi_nor.c). */
#define NOR_ST_ERASE    0x08u       /* with NOR_ST_BUSY: an erase runs whose thread sleeps with the bus free (spi_nor.c)
                                     * NOR_ST_BUSY와 함께 설정되면 지우기가 진행 중이고 담당 스레드는 버스를 놓고 잠들어
                                     * 있다(spi_nor.c). */
#define NOR_ST_ASKED    0x10u       /* somebody else has wanted the chip during that erase (spi_nor.c)
                                     * 지우기 중에 다른 쪽에서 칩을 요청했다(spi_nor.c). */
#define NOR_ST_SIZE     0x20u       /* the ID and the table of the chip tell different sizes: it is not written (spi_nor.c)
                                     * ID와 칩의 표가 가리키는 크기가 달라 쓰지 않는다(spi_nor.c). */

/* Reads the status register until the chip is ready. Never gives up before `ms` milliseconds (at most 600,000) are known to
 * have passed, and looks once more after the last pause: ten looks 100 us apart, then one per millisecond.
 * 칩이 준비될 때까지 상태 레지스터를 읽는다. `ms`밀리초(최대 600,000)가 확실히 지나기 전에는 포기하지 않고 마지막 대기 뒤에도
 * 한 번 더 확인한다. 처음 열 번은 100 us 간격으로, 그 뒤에는 밀리초마다 한 번씩 확인한다. */
static int nor_wait(nor_dev_t d, uint32_t ms)
{
    uint32_t waited = 0u, step = 100u;
#ifdef NOR_MAX_POLLS
    uint32_t polls = 0u;
#endif
    uint8_t sr;
    int r;

    for (;;) {
        r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
        if (r != KW_OK)
            return r;
        if ((sr & NOR_SR_WIP) == 0u) {
            *nor_state(d) &= (uint8_t)~NOR_ST_BUSY;
            return KW_OK;
        }
        if (waited >= ms * 1000u)
            return KW_ETIMEOUT;
#ifdef NOR_MAX_POLLS
        if (++polls > NOR_MAX_POLLS)
            return KW_ETIMEOUT;
#endif
        waited += nor_pause(d, step);
        if (waited >= 1000u)
            step = 1000u;
    }
}

/* First step of every operation. A chip that is still at work, because the wait behind a write timed out or the bus failed
 * in it, ignores a read, and the bus then gives FFh, which must not pass for data: one look at the status, and no second
 * wait.
 * 모든 작업의 첫 단계다. 쓰기 뒤 대기 시간이 초과되거나 대기 중 버스 오류가 나서 칩이 계속 작업 중이면 읽기를 무시한다. 이때
 * 버스에서 오는 FFh를 데이터로 받으면 안 된다. 상태만 한 번 확인하고 다시 기다리지 않는다. */
static int nor_settle(nor_dev_t d)
{
    uint8_t sr;
    int r;

    if ((*nor_state(d) & NOR_ST_BUSY) == 0u)
        return KW_OK;
    r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
    if (r != KW_OK)
        return r;
    if ((sr & NOR_SR_WIP) != 0u)
        return KW_ETIMEOUT;
    *nor_state(d) &= (uint8_t)~NOR_ST_BUSY;
    return KW_OK;
}

/* Write enable; the chip must show that it took it. KW_EIO: it did not. nor_wait() follows behind the command.
 * 쓰기를 허용하고 칩이 받아들였는지 확인한다. 받아들이지 않으면 KW_EIO다. 명령 뒤에는 nor_wait()를 호출한다. */
static int nor_wren(nor_dev_t d)
{
    uint8_t sr;
    int r;

    *nor_state(d) |= NOR_ST_BUSY;
    r = nor_cmd(d, NOR_OP_WREN);
    if (r == KW_OK)
        r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
    if (r != KW_OK)
        return r;
    return (sr & NOR_SR_WEL) != 0u ? KW_OK : KW_EIO;
}

/* Reads the ID of the chip. ms: how long an erase may still run that a reset of the CPU has cut off from its firmware.
 * KW_OK: id is valid and the chip is ready; KW_ENODEV: no chip answers; KW_ETIMEOUT: one answers but stays busy.
 * 칩 ID를 읽는다. ms는 CPU 리셋으로 펌웨어와 연결이 끊긴 지우기가 더 진행될 수 있는 시간이다. id가 유효하고 칩이 준비되면
 * KW_OK, 응답이 없으면 KW_ENODEV, 응답하지만 계속 사용 중이면 KW_ETIMEOUT이다. */
static int nor_detect(nor_dev_t d, uint8_t id[3], uint32_t ms)
{
    uint32_t attempt;
    uint8_t sr;
    int r;

#if KW_CFG_SPI_NOR_SOFT_RESET
    r = nor_cmd(d, NOR_OP_RSTEN);
    if (r == KW_OK)
        r = nor_cmd(d, NOR_OP_RST);
    if (r != KW_OK)
        return r;
    nor_delay(d, NOR_RESET_US);     /* not nor_pause(): a chip that is not back yet looks like none at all
                                     * 아직 복귀하지 않은 칩은 없는 것처럼 보이므로 nor_pause()를 쓰지 않는다. */
#endif
    for (attempt = 0u;; attempt++) {
        r = nor_get(d, NOR_OP_RDID, id, 3u);
        if (r != KW_OK)
            return r;
        if (!((id[0] == 0x00u && id[1] == 0x00u) || (id[0] == 0xFFu && id[1] == 0xFFu)))
            return nor_wait(d, ms);
        if (attempt != 0u)
            return KW_ENODEV;
        r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
        if (r != KW_OK)
            return r;
        if (sr == 0xFFu)
            return KW_ENODEV;           /* nobody drives the line / 선을 구동하는 쪽이 없다. */
        /* A busy chip does not give its ID. The erase may also have ended between the two reads: then the ID is there now.
         * 작업 중인 칩은 ID를 보내지 않는다. 두 번 읽는 사이에 지우기가 끝났다면 이제 ID가 나온다. */
        if ((sr & NOR_SR_WIP) != 0u) {
            r = nor_wait(d, ms);
            if (r != KW_OK)
                return r;
        }
    }
}

/* Bytes of a chip by the capacity code of its ID, or 0: not one of 64 KiB to 16 MiB.
 * ID의 용량 코드로 구한 칩의 바이트 수. 64 KiB에서 16 MiB 사이의 지원 용량이 아니면 0이다. */
static uint32_t nor_size(uint32_t code)
{
    return code >= 0x10u && code <= 0x18u ? 1u << code : 0u;
}

#endif /* DRV_SPI_NOR_CMD_H / DRV_SPI_NOR_CMD_H 헤더 가드 끝 */
