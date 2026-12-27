/* Behavioural model of the PLACEHOLDER timer "kw,placeholder-timer": the registers of drivers/timer/xtimer.h. The counter
 * follows the virtual time of the host exactly, whatever the step in which that advances.
 *
 * What a driver has to live with: MATCH is set when COUNT BECOMES equal to CMP, so a compare value that has been passed, or
 * that is written while COUNT has that value already, matches 2^32 counts later; and in the periodic mode CMP moves on only
 * when MATCH becomes set, not while it is set.
 * 가상 타이머 "kw,placeholder-timer"의 동작 모델이다. drivers/timer/xtimer.h의 레지스터를 사용한다. 가상 시간이 한 번에 얼마나
 * 진행되든 카운터는 호스트의 가상 시간을 정확히 따른다. 드라이버가 주의할 점은 COUNT가 CMP와 같아지는 순간 MATCH가 설정된다는
 * 것이다. 비교값을 이미 지났거나 COUNT가 이미 그 값일 때 쓰면 2^32카운트 뒤에 일치한다. 주기 모드에서 CMP는 MATCH가 설정되는
 * 순간에만 이동하며 이미 설정된 동안에는 이동하지 않는다. */
#ifndef XTIMER_MODEL_H
#define XTIMER_MODEL_H

#include "clk_reg_model.h"
#include "kw_regfile.h"

#define XTIMER_MODEL_REGS 7u

struct xtimer_model {
    struct kw_regfile f;
    uint32_t val[XTIMER_MODEL_REGS];
    const struct kw_sim_env *env;
    const struct clk_reg_model *clk;    /* the clock controller, or NULL: the clock always runs
                                         * 클록 컨트롤러다. NULL이면 클록이 항상 동작한다. */
    uint32_t gate_off, gate_bit;
    uint32_t irq, hz, start;
    uint64_t t0;                        /* the counter runs evenly since this time ...
                                         * 이 시점부터 카운터가 일정한 속도로 증가한다. */
    uint64_t c0;                        /* ... from this value; 64 bits, COUNT is the low half
                                         * 이 값부터 센다. 64비트 값이며 하위 절반이 COUNT다. */
    uint64_t seen;                      /* value up to which matches have been looked for / 일치 여부를 확인한 마지막 값 */
    uint32_t matches;                   /* times that MATCH became set, / MATCH가 설정된 횟수 */
    uint32_t forced;                    /* this many of them through FORCE / 그중 FORCE로 설정된 횟수 */
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops xtimer_model_ops;
extern const struct kw_sim_model_desc xtimer_model_desc;

/* Power-on state. cfg: irq[0] the interrupt line; param[0] value of COUNT; param[1] input clock in Hz (0: 1 MHz);
 * link[0] a struct clk_reg_model with the gate of the input clock, at param[2] = register offset, param[3] = bit; NULL: no
 * gate. While the gate is closed the counter stands, and an access is a violation.
 * 전원을 켠 초기 상태다. cfg의 irq[0]은 인터럽트 라인이고 param[0]은 COUNT 값, param[1]은 입력 클록 주파수(Hz, 0이면 1 MHz)다.
 * link[0]은 입력 클록 게이트를 가진 struct clk_reg_model이다. param[2]는 레지스터 오프셋, param[3]은 비트이며 NULL이면
 * 게이트가 없다. 게이트가 닫혀 있으면 카운터가 멈추고 접근하면 위반이다. */
void xtimer_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The value of COUNT now, without an access.
 * 레지스터에 접근하지 않고 현재 COUNT 값을 확인한다. */
uint32_t xtimer_model_count(void *model);
/* Test control: COUNT continues from this value; no match comes from the jump.
 * 테스트 제어용이다. COUNT가 이 값부터 계속 증가하며 값이 바뀌는 순간에는 일치가 발생하지 않는다. */
void xtimer_model_set_count(void *model, uint32_t count);

#endif /* XTIMER_MODEL_H / XTIMER_MODEL_H 헤더 가드 */
