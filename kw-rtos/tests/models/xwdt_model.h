/* Behavioural model of the PLACEHOLDER watchdog "kw,placeholder-wdt": the registers of drivers/watchdog/xwdt.h. It counts the
 * milliseconds of the virtual time, also while the clock of its registers is off. When the count reaches 0 it notes the reset
 * instead of ending the test, sets the cause and stops.
 * 가상 watchdog "kw,placeholder-wdt"의 동작 모델이다. drivers/watchdog/xwdt.h의 레지스터를 사용한다. 레지스터 클록이 꺼져
 * 있어도 가상 시간을 밀리초 단위로 센다. 카운트가 0이 되면 테스트를 끝내지 않고 리셋을 기록한 뒤 원인을 설정하고 멈춘다. */
#ifndef XWDT_MODEL_H
#define XWDT_MODEL_H

#include "clk_reg_model.h"
#include "kw_regfile.h"

#define XWDT_MODEL_REGS 6u

struct xwdt_model {
    struct kw_regfile f;
    uint32_t val[XWDT_MODEL_REGS];
    const struct kw_sim_env *env;
    const struct clk_reg_model *clk;    /* the clock controller, or NULL: the registers always have a clock
                                         * 클록 컨트롤러다. NULL이면 레지스터에 항상 클록이 공급된다. */
    uint32_t gate_off, gate_bit;
    uint64_t end;                       /* time in microseconds at which the count reaches 0
                                         * 카운트가 0에 도달하는 시각(마이크로초) */
    uint32_t key;                       /* the last access was the right write to KEY / 마지막 접근에서 KEY에 올바른 값을 썼다. */
    uint32_t stoppable;
    uint32_t expired;                   /* resets so far / 지금까지의 리셋 횟수 */
    uint32_t feeds;                     /* right writes to FEED / FEED에 올바른 값을 쓴 횟수 */
    uint32_t refused;                   /* writes that tried to stop it in vain; each is a violation, too
                                         * 정지를 시도했다가 실패한 쓰기 횟수다. 각각 위반으로도 기록한다. */
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops xwdt_model_ops;
extern const struct kw_sim_model_desc xwdt_model_desc;

/* Power-on state. cfg: param[0] 1: it can be stopped; param[1] it runs already, with this time-out in ms (0: it does not
 * run); link[0] a struct clk_reg_model with the gate of the register clock, at param[2] = register offset, param[3] = bit;
 * NULL: no gate. An access while the gate is closed is a violation.
 * 전원을 켠 초기 상태다. cfg의 param[0]이 1이면 정지시킬 수 있다. param[1]은 이미 실행 중인 watchdog의 타임아웃(ms)이며 0이면
 * 실행되지 않는다. link[0]은 레지스터 클록 게이트를 가진 struct clk_reg_model이다. param[2]는 레지스터 오프셋, param[3]은
 * 비트이며 NULL이면 게이트가 없다. 게이트가 닫힌 동안 접근하면 위반이다. */
void xwdt_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* The chip starts again: CAUSE stays, everything else is as after power-on, and it does not run.
 * 칩이 다시 시작된다. CAUSE는 유지되고 나머지는 전원을 켠 직후와 같으며 watchdog은 실행되지 않는다. */
void xwdt_model_reboot(void *model);
/* Milliseconds left, 0 when it does not run; without an access.
 * 레지스터에 접근하지 않고 남은 밀리초를 확인한다. 동작하지 않으면 0이다. */
uint32_t xwdt_model_left(void *model);

#endif /* XWDT_MODEL_H / XWDT_MODEL_H 헤더 가드 */
