/* Behavioural model of the MODEL SPI controller "kw,placeholder-qspi": whole commands of memory chips. It describes no real
 * hardware: its registers are those of drivers/spi/xqspi.h, invented for the simulation. Written from their description, not
 * from the driver.
 *
 * Time as in xspi_model.h: a byte takes 8 / lines clocks of SCK, rounded down to whole microseconds; while the request line is
 * enabled at most half a FIFO passes in one tick(). The members that both models have carry the same names.
 * 메모리 칩의 명령 전체를 처리하는 가상 SPI 컨트롤러 "kw,placeholder-qspi"의 동작 모델이다. 실제 하드웨어가 아니라
 * 시뮬레이션용으로 만든 drivers/spi/xqspi.h의 레지스터를 사용한다. 드라이버 구현에 의존하지 않고 레지스터 설명을 바탕으로
 * 작성했다. 시간 계산은 xspi_model.h와 같다. 한 바이트에 SCK 8 / lines클록이 걸리며 마이크로초 미만은 버린다. 요청 라인이
 * 활성화된 동안 tick() 한 번에 최대 FIFO 절반만 전송한다. 두 모델의 공통 멤버는 이름이 같다. */
#ifndef XQSPI_MODEL_H
#define XQSPI_MODEL_H

#include "kw_regfile.h"
#include "spi_slave.h"

#define XQSPI_MODEL_CS   8u
#define XQSPI_MODEL_FIFO 32u
#define XQSPI_MODEL_SIZE 0x24u              /* bytes of the register block / 레지스터 블록의 바이트 수 */

struct xqspi_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[9];
    uint32_t clock_hz;                  /* input clock / 입력 클록 */
    uint32_t lines, depth;              /* what this instance has: data lines, bytes in the FIFO
                                         * 이 인스턴스의 데이터 라인 수와 FIFO 바이트 수 */
    uint32_t irq;                       /* interrupt line + 1; 0: not wired
                                         * 인터럽트 라인 번호에 1을 더한 값이다. 0이면 미연결이다. */
    uint32_t req[2];                    /* the levels + 1 that the ONE request line drives, 0: none. Two for a DMA controller with
                                         * an input for each direction
                                         * 요청 라인 하나가 구동하는 레벨 번호에 1을 더한 값이다. 0이면 없다. 방향마다 입력이
                                         * 있는 DMA 컨트롤러에는 두 개를 쓴다. */
    struct spi_slave *slave[XQSPI_MODEL_CS];
    uint32_t closed;                    /* bit n: nobody may select line n now; whoever does is a violation
                                         * 비트 n이 설정되면 누구도 라인 n을 선택할 수 없다. 선택하면 위반이다. */
    struct spi_slave *on;               /* the device of the running command / 실행 중인 명령의 대상 장치 */
    uint8_t fifo[XQSPI_MODEL_FIFO];
    uint32_t head, n;                   /* oldest byte in the FIFO, bytes in it
                                         * FIFO의 가장 오래된 바이트와 들어 있는 바이트 수 */
    uint32_t to_wire, to_push;          /* data bytes of the command that are not on the wire yet, that DATA still wants (out)
                                         * 아직 신호선에 올라가지 않은 명령의 데이터 바이트 수와 DATA가 더 받아야 할 바이트
                                         * 수(출력) */
    uint64_t done_at;                   /* end of what is on the wire: the header or a byte
                                         * 신호선에 있는 헤더 또는 한 바이트의 종료 시각 */
    uint8_t running, busy, header;      /* a command runs; something is on the wire; it is the header
                                         * 명령 실행 여부, 신호선 전송 여부, 전송 내용이 헤더인지 여부 */
    uint8_t shift, stuck, lost;         /* the byte that comes in; 1: nothing on the wire ends any more
                                         * 들어오는 바이트와 정지 여부다. 1이면 신호선의 전송이 더 이상 끝나지 않는다. */
    uint8_t done, err;                  /* STATUS.DONE, STATUS.ERR / STATUS.DONE과 STATUS.ERR 비트 */
    uint32_t lose;                      /* the n-th command from now does not reach the device, and never ends
                                         * 지금부터 n번째 명령은 장치에 도달하지 않고 끝나지 않는다. */
    /* Faults of the request line: [0] while data come in, [1] while they go out.
     * 요청 라인의 결함이다. [0]은 데이터가 들어올 때, [1]은 나갈 때 적용한다. */
    uint32_t stop_after[2];             /* the line stays low once the DMA controller has moved so many bytes; ~0 after the init
                                         * DMA 컨트롤러가 이 바이트 수만큼 옮기면 라인이 계속 Low로 유지된다. 초기화 직후에는
                                         * ~0이다. */
    uint32_t served[2];                 /* bytes that the DMA controller has moved / DMA 컨트롤러가 옮긴 바이트 수 */
    uint32_t fail_at;                   /* the n-th access to DATA from now, by anybody, cannot be served: STATUS.ERR. 0: none
                                         * 지금부터 누가 접근하든 n번째 DATA 접근을 처리하지 못해 STATUS.ERR가 설정된다. 0이면
                                         * 해당 없음이다. */
    uint32_t errors;                    /* how often STATUS.ERR was set / STATUS.ERR가 설정된 횟수 */
    uint32_t aborts;                    /* commands that ABORT has ended / ABORT로 끝낸 명령 수 */
    uint32_t setups;                    /* writes of CLKDIV / CLKDIV에 쓴 횟수 */
    uint32_t selects, bytes;            /* commands started, data bytes on the wire
                                         * 시작한 명령 수와 신호선의 데이터 바이트 수 */
    uint64_t clocks;                    /* SCK periods / SCK 주기 수 */
    uint32_t trace;                     /* a hash over all that has been on the wire, as in xspi_model.h
                                         * xspi_model.h처럼 신호선을 거친 모든 내용의 해시 */
};
extern const struct kw_sim_model_ops xqspi_model_ops;
extern const struct kw_sim_model_desc xqspi_model_desc;
/* Power-on state. cfg->irq[0]: the interrupt line, 0 = not wired. cfg->param[0]: input clock in Hz; param[1]: data lines, 0 = 1;
 * param[2]: bytes in the FIFO, 0 = 16; param[4], param[5]: levels of the request line + 1, 0 = none; link[0], link[1]: struct
 * spi_slave * of the devices at chip select 0 and 1.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인으로 0이면 미연결이다. cfg->param[0]은 입력 클록 주파수(Hz), param[1]은
 * 데이터 라인 수(0이면 1), param[2]는 FIFO 바이트 수(0이면 16)다. param[4]와 param[5]는 요청 라인 레벨에 1을 더한 값이며 0이면
 * 없다. link[0]과 link[1]은 칩 선택 0과 1에 연결된 장치의 struct spi_slave *다. */
void xqspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts a device at a chip select.
 * 칩 선택 라인에 장치를 연결한다. */
void xqspi_model_attach(struct xqspi_model *m, uint32_t cs, struct spi_slave *s);
/* The FIFO could not serve an access, now: STATUS.ERR is set and the command ends as by ABORT. Also from a hook of the bus.
 * 지금 FIFO가 접근을 처리하지 못한다. STATUS.ERR가 설정되고 ABORT 때처럼 명령이 끝난다. 버스 훅에서도 호출할 수 있다. */
void xqspi_model_error(struct xqspi_model *m);
/* Faults, as in xspi_model.h.
 * xspi_model.h와 같은 결함 설정이다. */
void xqspi_model_kill(void *model);
void xqspi_model_freeze(void *model);

#endif /* XQSPI_MODEL_H / XQSPI_MODEL_H 헤더 가드 */
