/* Behavioural model of the APB UART of Arm's CMSDK (cmsdk_apb_uart; Arm DDI 0479D, 4.3). For each direction one buffer of
 * one byte and a shift register; bytes leave with the time of a frame, in virtual time. The two requests are raised by
 * events and held until they are cleared; each has a line.
 *
 * Reported as violations: DATA written while the transmit buffer is full or while the transmitter is off, DATA read without a
 * received byte, the UART enabled with a divider below 16, an access while the clock of the block is off, and what the
 * register file reports by itself.
 * Arm CMSDK APB UART(cmsdk_apb_uart, Arm DDI 0479D, 4.3)의 동작 모델이다. 방향마다 1바이트 버퍼 하나와 시프트 레지스터가 있다.
 * 가상 시간으로 프레임 하나가 걸리는 시간마다 한 바이트가 나간다. 두 요청은 이벤트로 발생해 지울 때까지 유지되며 각각 라인이
 * 있다. 송신 버퍼가 가득 찼거나 송신기가 꺼졌을 때 DATA 쓰기, 수신한 바이트 없이 DATA 읽기, 분주값이 16보다 작은 상태에서 UART
 * 활성화, 블록 클록이 꺼진 동안 접근한 경우와 레지스터 파일 자체가 보고한 문제를 위반으로 기록한다. */
#ifndef CMSDK_UART_MODEL_H
#define CMSDK_UART_MODEL_H

#include "kw_regfile.h"

#define CMSDK_UART_MODEL_OUT 65536u     /* bytes on the wire that nobody has taken yet
                                         * 신호선에 나갔지만 아직 아무도 가져가지 않은 바이트 */

struct cmsdk_uart_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[5];
    uint32_t rx_line, tx_line;
    uint32_t clock_hz;
    const uint32_t *gate;               /* bit gate_bit of this word is 1 while the clock runs. NULL: always
                                         * 클록이 도는 동안 이 워드의 gate_bit가 1이다. NULL이면 항상 동작한다. */
    uint32_t gate_bit;
    uint32_t state, request;            /* STATE, INTSTATUS / STATE와 INTSTATUS 레지스터 */
    uint8_t  rx_buf, tx_buf, shift, shifting, frozen;
    uint64_t shift_end;                 /* nanoseconds / 나노초 단위 */
    uint8_t  out[CMSDK_UART_MODEL_OUT];
    uint32_t out_head, out_count;
    uint32_t events;                    /* requests raised / 발생한 요청 수 */
};
extern const struct kw_sim_model_ops cmsdk_uart_model_ops;
extern const struct kw_sim_model_desc cmsdk_uart_model_desc;
/* Power-on state. cfg->irq[0], irq[1]: lines "rx" and "tx". cfg->param[0]: rate of the input clock in Hz, 0 = 25,000,000.
 * cfg->link[0]: words (uint32_t) in which bit number param[1] is 1 while the clock of the block runs, or NULL.
 * 전원을 켠 초기 상태다. cfg->irq[0]과 irq[1]은 "rx"와 "tx" 라인이다. cfg->param[0]은 입력 클록 주파수(Hz)이며 0이면
 * 25,000,000이다. cfg->link[0]은 블록 클록이 동작할 때 param[1]번 비트가 1인 워드(uint32_t)들이거나 NULL이다. */
void cmsdk_uart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The other end of the line and the test controls. model: a struct cmsdk_uart_model. While other threads use the bus: only
 * inside kw_sim_bus_call().
 * 회선 반대편과 테스트 제어 함수다. model은 struct cmsdk_uart_model이다. 다른 스레드가 버스를 쓰는 동안에는 kw_sim_bus_call()
 * 안에서만 사용한다. */
/* One byte arrives. Returns 1 if the receive buffer was free, 0 if the byte in it was lost or the receiver is off.
 * 한 바이트가 도착한다. 수신 버퍼가 비어 있었으면 1을, 버퍼의 기존 바이트를 잃었거나 수신기가 꺼져 있으면 0을 반환한다. */
uint32_t cmsdk_uart_model_feed(void *model, uint8_t byte);
/* Moves up to `max` bytes that have left the shift register to buf, oldest first. Returns how many.
 * 시프트 레지스터에서 나간 바이트를 오래된 순서대로 최대 max개까지 buf로 옮긴다. 옮긴 개수를 반환한다. */
uint32_t cmsdk_uart_model_take(void *model, uint8_t *buf, uint32_t max);
void cmsdk_uart_model_freeze(void *model, int on);      /* 1: the shift register stands still, with a byte in it
                                                         * 1이면 시프트 레지스터가 바이트 하나를 담은 채 멈춘다. */
uint32_t cmsdk_uart_model_reg(const void *model, uint32_t off);     /* CTRL or BAUDDIV as stored
     * 저장된 그대로의 CTRL 또는 BAUDDIV 값 */

#endif /* CMSDK_UART_MODEL_H / CMSDK_UART_MODEL_H 헤더 가드 */
