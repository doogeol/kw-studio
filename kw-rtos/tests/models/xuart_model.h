/* Behavioural model of the invented UART "kw,placeholder-uart" (registers: drivers/serial/xuart.h).
 *
 * Two FIFOs and a shift register that sends one byte per frame (start, data, parity and stop bits) at the programmed
 * divider, in virtual time. Reported as violations: DATA read from an empty FIFO or written to a full one, a divider of 0,
 * any register access while the clock of the block is off, and what the register file reports by itself.
 * 가상 UART "kw,placeholder-uart"의 동작 모델이다(레지스터는 drivers/serial/xuart.h). FIFO 두 개와 시프트 레지스터 하나를
 * 쓴다. 설정한 분주값에 맞춰 가상 시간으로 프레임(시작, 데이터, 패리티, 정지 비트)마다 한 바이트를 보낸다. 빈 FIFO에서 DATA
 * 읽기, 가득 찬 FIFO에 DATA 쓰기, 분주값 0, 블록 클록이 꺼진 동안의 레지스터 접근과 레지스터 파일 자체가 보고한 문제를
 * 위반으로 기록한다. */
#ifndef XUART_MODEL_H
#define XUART_MODEL_H

#include "kw_regfile.h"

#define XUART_MODEL_FIFO 64u            /* the deepest FIFO / FIFO의 최대 깊이 */
#define XUART_MODEL_OUT  65536u         /* bytes on the wire that nobody has taken yet
                                         * 신호선에 나갔지만 아직 아무도 가져가지 않은 바이트 */

struct xuart_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[4];                    /* one word per register / 레지스터마다 한 워드 */
    uint32_t line;
    uint32_t depth;                     /* of each FIFO / 각 FIFO의 값 */
    uint32_t clock_hz;
    const uint32_t *gate;               /* bit gate_bit of this word is 1 while the clock runs. NULL: always
                                         * 클록이 도는 동안 이 워드의 gate_bit가 1이다. NULL이면 항상 동작한다. */
    uint32_t gate_bit;
    uint16_t rx[XUART_MODEL_FIFO];      /* as DATA is read: byte and flags / DATA를 읽었을 때의 바이트와 플래그 */
    uint32_t rx_head, rx_count;
    uint8_t  tx[XUART_MODEL_FIFO];
    uint32_t tx_head, tx_count;
    uint8_t  out[XUART_MODEL_OUT];
    uint32_t out_head, out_count, out_lost;
    uint8_t  shift, shifting;
    uint8_t  lost;                      /* a received byte found the FIFO full: the next one gets OE
                                         * 수신 바이트가 도착했을 때 FIFO가 가득 차면 다음 바이트에 OE가 설정된다. */
    uint8_t  erratum;                   /* the transmitter starts only when BAUDDIV is written while EN is 1
                                         * EN이 1인 상태에서 BAUDDIV를 써야 송신기가 시작된다. */
    uint8_t  started;
    uint8_t  hold;                      /* the other side does not want bytes: counts while CTRL.FLOW is 1
                                         * 상대편이 바이트를 받으려 하지 않는다. CTRL.FLOW가 1일 때만 반영한다. */
    uint8_t  frozen;                    /* the shift register stands still / 시프트 레지스터가 멈춰 있다. */
    uint64_t shift_end;                 /* nanoseconds / 나노초 단위 */
    uint32_t nread, nwrite;             /* accesses to DATA / DATA 접근 횟수 */
    uint32_t aborted;                   /* bytes that were waiting or on their way when EN went to 0
                                         * EN이 0이 될 때 대기 중이거나 전송 중이던 바이트 */
};
extern const struct kw_sim_model_ops xuart_model_ops;
extern const struct kw_sim_model_desc xuart_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line. cfg->param[0]: depth of the FIFOs, 1 to 64, 0 = 16. param[1]: 1 = the chip
 * has the erratum of "kw,erratum-tx-stall". param[3]: rate of the input clock in Hz, 0 = 8,000,000.
 * cfg->link[0]: words (uint32_t) in which bit number param[2] is 1 while the clock of the block runs, or NULL.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인이다. cfg->param[0]은 FIFO 깊이로 1~64이며 0이면 16이다. param[1]이 1이면
 * 칩에 "kw,erratum-tx-stall" 문제가 있다. param[3]은 입력 클록 주파수(Hz)이며 0이면 8,000,000이다. cfg->link[0]은 블록 클록이
 * 동작할 때 param[2]번 비트가 1인 워드(uint32_t)들이거나 NULL이다. */
void xuart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The other end of the line and the test controls. model: a struct xuart_model. While other threads use the bus: only
 * inside kw_sim_bus_call().
 * 회선 반대편과 테스트 제어 함수다. model은 struct xuart_model이다. 다른 스레드가 버스를 쓰는 동안에는 kw_sim_bus_call()
 * 안에서만 사용한다. */
/* `n` bytes arrive. Returns how many fitted into the receive FIFO; the others are lost, as on the wire.
 * n바이트가 도착한다. 수신 FIFO에 들어간 바이트 수를 반환한다. 나머지는 실제 회선에서처럼 사라진다. */
uint32_t xuart_model_feed(void *model, const uint8_t *bytes, uint32_t n);
/* One byte arrives with flags: bit 0 framing error, 1 parity error, 2 break. Returns 1, or 0 if it was lost.
 * 플래그와 함께 한 바이트가 도착한다. 비트 0은 프레이밍 오류, 1은 패리티 오류, 2는 브레이크다. 1을 반환하며 유실됐으면 0을
 * 반환한다. */
uint32_t xuart_model_feed_err(void *model, uint8_t byte, uint32_t flags);
/* Free places in the receive FIFO.
 * 수신 FIFO의 빈자리 수 */
uint32_t xuart_model_room(const void *model);
/* Moves up to `max` bytes that have left the shift register to buf, oldest first. Returns how many.
 * 시프트 레지스터에서 나간 바이트를 오래된 순서대로 최대 max개까지 buf로 옮긴다. 옮긴 개수를 반환한다. */
uint32_t xuart_model_take(void *model, uint8_t *buf, uint32_t max);
/* The programmed rate in bits per second; 0 without a divider.
 * 설정한 초당 비트 수다. 분주값이 없으면 0이다. */
uint32_t xuart_model_baud(const void *model);
void xuart_model_hold(void *model, int on);     /* flow control: 1 the other side does not want bytes
                                                 * 흐름 제어 값이 1이면 상대편이 바이트를 받으려 하지 않는다. */
void xuart_model_freeze(void *model, int on);   /* 1: the shift register stands still, with a byte in it
                                                 * 1이면 시프트 레지스터가 바이트 하나를 담은 채 멈춘다. */
uint32_t xuart_model_reg(const void *model, uint32_t off);      /* CTRL or BAUDDIV as stored
                                                                 * 저장된 그대로의 CTRL 또는 BAUDDIV 값 */

#endif /* XUART_MODEL_H / XUART_MODEL_H 헤더 가드 */
