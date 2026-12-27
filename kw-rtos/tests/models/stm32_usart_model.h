/* Behavioural model of the USART of the STM32F2 as an asynchronous port (ST RM0033). For each direction one buffer of one
 * byte and a shift register; bytes leave with the time of a frame, in virtual time. One line, which is a level: SR against the
 * enable bits of CR1. Like the part and unlike QEMU: a byte that finds the buffer full is lost and sets ORE; the error bits and TC
 * go off by the two accesses that the manual names; TC comes when the last frame has left.
 *
 * Reported as violations: DR written while TXE is off or while the transmitter is off, DR read with nothing to read or to clear,
 * the USART enabled with a divider below 16, an access while the clock of the block is off, and what the register file reports by
 * itself.
 * STM32F2 USART의 비동기 포트 동작 모델이다(ST RM0033). 송수신에 각각 1바이트 버퍼 하나와 시프트 레지스터가 있다. 가상
 * 시간으로 한 프레임이 지날 때마다 한 바이트씩 나간다. 인터럽트 라인은 하나이며 SR 상태와 CR1의 활성화 비트가 신호 레벨을
 * 결정한다. 다음 동작은 QEMU와 달리 실제 칩과 같다. 버퍼가 찼을 때 도착한 바이트는 유실되고 ORE가 설정된다. 오류 비트와 TC는
 * 매뉴얼에 명시된 두 번의 접근으로 지워진다. 마지막 프레임이 나가면 TC가 설정된다. TXE가 꺼져 있거나 송신기가 꺼졌을 때 DR에
 * 쓰기, 읽거나 지울 것이 없을 때 DR 읽기, 분주값이 16 미만일 때 USART 켜기, 블록 클록이 꺼진 동안 접근하기를 위반으로
 * 보고한다. 레지스터 파일 자체가 보고하는 문제도 위반에 포함한다. */
#ifndef STM32_USART_MODEL_H
#define STM32_USART_MODEL_H

#include "kw_regfile.h"

#define STM32_USART_MODEL_OUT 65536u    /* bytes on the wire that nobody has taken yet
                                         * 신호선에 나갔지만 아직 아무도 가져가지 않은 바이트 */

struct stm32_usart_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[6];
    uint32_t line, clock_hz;
    const uint32_t *gate;               /* bit gate_bit of this word is 1 while the clock runs. NULL: always
                                         * 클록이 도는 동안 이 워드의 gate_bit가 1이다. NULL이면 항상 동작한다. */
    uint32_t gate_bit;
    uint32_t sr, sr_seen;               /* SR; the bits of it that the last read of SR has shown
                                         * SR과 마지막으로 SR을 읽었을 때 설정돼 있던 비트들 */
    uint16_t rx_buf;
    uint8_t  tx_buf, shift, shifting, frozen;
    uint8_t  late, late_byte;           /* stm32_usart_model_feed_late() */
    uint64_t shift_end;                 /* nanoseconds / 나노초 단위 */
    uint8_t  out[STM32_USART_MODEL_OUT];
    uint32_t out_head, out_count;
};
extern const struct kw_sim_model_ops stm32_usart_model_ops;
extern const struct kw_sim_model_desc stm32_usart_model_desc;
/* Power-on state. cfg->irq[0]: the line. cfg->param[0]: rate of the input clock in Hz, 0 = 60,000,000. cfg->link[0]: words
 * (uint32_t) in which bit number param[1] is 1 while the clock of the block runs, or NULL.
 * 전원을 켠 직후의 상태다. cfg->irq[0]은 인터럽트 라인이다. cfg->param[0]은 입력 클록 주파수(Hz)이며 0이면 60,000,000이다.
 * cfg->link[0]은 블록 클록이 동작하는 동안 param[1]번 비트가 1인 워드(uint32_t) 배열 또는 NULL이다. */
void stm32_usart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The other end of the line and the test controls. model: a struct stm32_usart_model. While other threads use the bus: only
 * inside kw_sim_bus_call().
 * 회선 반대편과 테스트 제어 함수다. model은 struct stm32_usart_model이다. 다른 스레드가 버스를 쓰는 동안에는 kw_sim_bus_call()
 * 안에서만 사용한다. */
#define STM32_USART_MODEL_PE 1u
#define STM32_USART_MODEL_FE 2u
/* One byte arrives, with these errors. Returns 1 if the receive buffer was free, 0 if the byte was lost or the receiver is off.
 * 지정한 오류와 함께 한 바이트가 도착한다. 수신 버퍼가 비어 있었으면 1을, 바이트가 유실됐거나 수신기가 꺼져 있으면 0을
 * 반환한다. */
uint32_t stm32_usart_model_feed(void *model, uint8_t byte, uint32_t errors);
/* This byte arrives between the next read of SR that shows RXNE and the read of DR: too early, so it is lost.
 * 다음에 SR을 읽어 RXNE를 확인한 뒤 DR을 읽기 전에 이 바이트가 도착한다. 너무 일찍 도착해서 유실된다. */
void stm32_usart_model_feed_late(void *model, uint8_t byte);
/* Moves up to `max` bytes that have left the shift register to buf, oldest first. Returns how many.
 * 시프트 레지스터에서 나간 바이트를 오래된 순서대로 최대 max개까지 buf로 옮긴다. 옮긴 개수를 반환한다. */
uint32_t stm32_usart_model_take(void *model, uint8_t *buf, uint32_t max);
void stm32_usart_model_freeze(void *model, int on);     /* 1: the shift register stands still, with a byte in it
                                                         * 1이면 시프트 레지스터가 바이트 하나를 담은 채 멈춘다. */
uint32_t stm32_usart_model_reg(const void *model, uint32_t off);    /* BRR, CR1, CR2, CR3 as stored; SR without side effect
     * BRR, CR1, CR2, CR3는 저장된 그대로 읽고 SR은 부수 효과 없이 읽는다. */

#endif /* STM32_USART_MODEL_H */
