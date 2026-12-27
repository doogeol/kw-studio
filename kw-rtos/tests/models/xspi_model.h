/* Behavioural model of the MODEL SPI controller "kw,placeholder-spi". It describes no real hardware: its registers are those
 * of drivers/spi/xspi.h, invented for the simulation. Written from their description, not from the driver.
 *
 * Time. A byte takes 8 / lines clocks of SCK, rounded down to whole microseconds: above 8 million bytes per second it takes
 * none. While a request line to a DMA controller is enabled at most half a FIFO passes in one tick(), so that a DMA
 * model, which moves data in its own tick() only, is served in time as the real one would be.
 * 가상 SPI 컨트롤러 "kw,placeholder-spi"의 동작 모델이다. 실제 하드웨어가 아니라 시뮬레이션용으로 만든 drivers/spi/xspi.h의
 * 레지스터를 사용한다. 드라이버 구현에 의존하지 않고 레지스터 설명을 바탕으로 작성했다. 한 바이트에 SCK 8 / lines클록이 걸리며
 * 마이크로초 미만은 버린다. 초당 8백만 바이트를 넘으면 시간이 들지 않는다. DMA 컨트롤러로 가는 요청 라인이 활성화된 동안에는
 * tick() 한 번에 최대 FIFO 절반만 전송한다. 자체 tick() 안에서만 데이터를 옮기는 DMA 모델도 실제 장치처럼 제때 처리할 수
 * 있도록 하기 위해서다. */
#ifndef XSPI_MODEL_H
#define XSPI_MODEL_H

#include "kw_regfile.h"
#include "spi_slave.h"

#define XSPI_MODEL_CS   8u
#define XSPI_MODEL_FIFO 32u
#define XSPI_MODEL_SIZE 0x20u               /* bytes of the register block / 레지스터 블록의 바이트 수 */

struct xspi_fifo {
    uint8_t b[XSPI_MODEL_FIFO];
    uint32_t head, n;
};
struct xspi_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[6];
    uint32_t clock_hz;                  /* input clock / 입력 클록 */
    uint32_t lines, depth, rxdis;       /* what this instance has: data lines, bytes in each FIFO, CTRL.RXDIS
                                         * 이 인스턴스의 데이터 라인 수, 각 FIFO의 바이트 수, CTRL.RXDIS 지원 여부 */
    uint32_t req[2];                    /* request line of the receive and the transmit FIFO + 1; 0: not wired
                                         * 수신과 송신 FIFO의 요청 라인 번호에 1을 더한 값이다. 0이면 미연결이다. */
    struct spi_slave *slave[XSPI_MODEL_CS];
    uint32_t closed;                    /* bit n: nobody may select line n now; whoever does is a violation
                                         * 비트 n이 설정되면 누구도 라인 n을 선택할 수 없다. 선택하면 위반이다. */
    struct xspi_fifo rx, tx;
    uint64_t done_at;                   /* end of the byte on the wire / 신호선에 있는 바이트의 종료 시각 */
    uint8_t busy, shift, stuck, lost;   /* a byte is on the wire; what comes in with it
                                         * 바이트가 신호선에 있는지와 그때 함께 들어오는 값 */
    uint8_t ovr;                        /* STATUS.RXOVR / STATUS.RXOVR 비트 */
    uint32_t lose;                      /* the n-th chip-select cycle from now does not reach the device, and no byte of it ends
                                         * 지금부터 n번째 칩 선택 주기는 장치에 도달하지 않고 그 주기의 어떤 바이트도 끝나지
                                         * 않는다. */
    /* Faults of the request lines: [0] receive, [1] transmit.
     * 요청 라인의 결함이다. [0]은 수신, [1]은 송신이다. */
    uint32_t stop_after[2];             /* the line stays low once the DMA controller has moved so many bytes; ~0 after the init
                                         * DMA 컨트롤러가 이 바이트 수만큼 옮기면 라인이 계속 Low로 유지된다. 초기화 직후에는
                                         * ~0이다. */
    uint32_t hold[2];                   /* the line stays low until so many more bytes have been on the wire
                                         * 신호선에 이만큼의 바이트가 더 나갈 때까지 라인을 Low로 유지한다. */
    uint32_t served[2];                 /* bytes that the DMA controller has moved / DMA 컨트롤러가 옮긴 바이트 수 */
    uint32_t setups;                    /* writes of CLKDIV / CLKDIV에 쓴 횟수 */
    uint32_t selects, bytes;            /* chip-select cycles, bytes on the wire / 칩 선택 주기 수와 신호선의 바이트 수 */
    uint32_t overruns;                  /* bytes lost because the receive FIFO was full / 수신 FIFO가 가득 차서 잃은 바이트 수 */
    uint64_t clocks;                    /* SCK periods / SCK 주기 수 */
    uint32_t trace;                     /* a hash over all that has been on the wire: selects with mode, rate and number, and for every
                                         * clock the lines, who drove them and their levels
                                         * 신호선을 거친 모든 내용의 해시다. 선택 시의 모드와 속도, 번호, 클록마다 사용한
                                         * 라인과 구동 주체, 레벨을 포함한다. */
};
extern const struct kw_sim_model_ops xspi_model_ops;
extern const struct kw_sim_model_desc xspi_model_desc;
/* Power-on state. cfg->param[0]: input clock in Hz; param[1]: data lines, 0 = 1; param[2]: bytes in each FIFO, 0 = 16; param[3]:
 * 1 = without CTRL.RXDIS; param[4], param[5]: request lines of the receive and the transmit FIFO + 1, 0 = none; link[0],
 * link[1]: struct spi_slave * of the devices at chip select 0 and 1.
 * 전원을 켠 초기 상태다. cfg->param[0]은 입력 클록 주파수(Hz), param[1]은 데이터 라인 수(0이면 1), param[2]는 각 FIFO의 바이트
 * 수(0이면 16)다. param[3]이 1이면 CTRL.RXDIS가 없다. param[4]와 param[5]는 수신과 송신 FIFO의 요청 라인 번호에 1을 더한
 * 값이며 0이면 없다. link[0]과 link[1]은 칩 선택 0과 1에 연결된 장치의 struct spi_slave *다. */
void xspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts a device at a chip select.
 * 칩 선택 라인에 장치를 연결한다. */
void xspi_model_attach(struct xspi_model *m, uint32_t cs, struct spi_slave *s);
/* Faults. kill: power is gone, reads give all ones; freeze: nothing changes any more. Both also from a hook of the bus. The
 * member stuck = 1: no byte ends any more.
 * 결함 설정이다. kill이면 전원이 끊겨 모든 비트가 1로 읽히고 freeze이면 더 이상 아무것도 바뀌지 않는다. 둘 다 버스 훅에서도
 * 호출할 수 있다. 멤버 stuck = 1이면 더 이상 바이트 전송이 끝나지 않는다. */
void xspi_model_kill(void *model);
void xspi_model_freeze(void *model);

#endif /* XSPI_MODEL_H / XSPI_MODEL_H 헤더 가드 */
