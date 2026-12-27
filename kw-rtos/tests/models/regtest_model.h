/* Behavioural model of the synthetic test IP "kw,sim-regtest".
 * 모의 테스트 IP "kw,sim-regtest"의 동작 모델이다. */
#ifndef REGTEST_MODEL_H
#define REGTEST_MODEL_H

#include "kw_regfile.h"

struct regtest_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[9];                    /* one word per register of the table / 표의 레지스터당 한 워드 */
    uint32_t line;
    uint32_t req;                       /* request line + 1 to a DMA controller: high while the FIFO has room. 0: none
                                         * DMA 컨트롤러에 보내는 요청 라인 번호에 1을 더한 값이다. FIFO에 공간이 있으면 High다.
                                         * 0이면 라인이 없다. */
    uint32_t fifo[8], head, count;
    uint8_t busy;
    uint64_t done_at;
    uint32_t starts;                    /* a counter the tests assert on / 테스트가 값이 맞는지 검사하는 카운터 */
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops regtest_model_ops;
extern const struct kw_sim_model_desc regtest_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line; cfg->param[0]: request line + 1, 0 for none.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인이고 cfg->param[0]은 요청 라인 번호에 1을 더한 값이다. 요청 라인이 없으면
 * 0이다. */
void regtest_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Test controls. model: a struct regtest_model; also from a hook of the bus.
 * 테스트 제어 함수다. model은 struct regtest_model이다. 버스 훅에서도 호출할 수 있다. */
void regtest_model_kill(void *model);       /* power is gone: reads give all ones, writes are ignored
                                             * 전원이 끊겼다. 읽으면 모든 비트가 1이고 쓰기는 무시된다. */
void regtest_model_freeze(void *model);     /* stuck: nothing changes any more, writes are ignored
                                             * 멈춘 상태에서는 더 이상 아무것도 바뀌지 않고 쓰기가 무시된다. */
uint32_t regtest_model_reg(const void *model, uint32_t off);    /* current value of a register / 레지스터의 현재 값 */

#endif /* REGTEST_MODEL_H / REGTEST_MODEL_H 헤더 가드 */
