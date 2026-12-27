/* Behavioural model of a clock controller that is described by register fields ("kw,reg-clocks"): 64 registers of 32 bits
 * without side effects, every bit reads back. What a field means stands in the devicetree of the test, not here.
 * 레지스터 필드로 기술한 클록 컨트롤러("kw,reg-clocks")의 동작 모델이다. 부수 효과가 없는 32비트 레지스터 64개가 있고 모든
 * 비트를 쓴 대로 읽을 수 있다. 각 필드의 의미는 테스트의 devicetree에 정의한다. */
#ifndef CLK_REG_MODEL_H
#define CLK_REG_MODEL_H

#include "kw_sim_model.h"

#define CLK_REG_MODEL_REGS  64u
#define CLK_REG_MODEL_LOG   64u

/* One write of the driver.
 * 드라이버의 쓰기 한 건 */
struct clk_reg_write {
    uint32_t off, old, val;             /* register, its value before and after / 레지스터와 쓰기 전후의 값 */
};
struct clk_reg_model {
    const struct kw_sim_env *env;
    uint32_t reg[CLK_REG_MODEL_REGS];
    uint32_t nread, nwrite;             /* accesses since clk_reg_model_clear() / clk_reg_model_clear() 이후 접근 횟수 */
    struct clk_reg_write log[CLK_REG_MODEL_LOG];    /* the first writes since then, oldest first
                                                     * 그 뒤의 첫 쓰기부터 오래된 순서로 기록한다. */
    uint8_t mode;                       /* 0 works, 1 dead, 2 frozen / 0은 정상, 1은 전원 차단, 2는 멈춤이다. */
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops clk_reg_model_ops;
extern const struct kw_sim_model_desc clk_reg_model_desc;
/* Power-on state: all registers 0. cfg is not used.
 * 전원을 켜면 모든 레지스터가 0이다. cfg는 쓰지 않는다. */
void clk_reg_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* Test controls and what other models ask (a device whose clock is off). model: a struct clk_reg_model; off: byte offset of
 * a register, a multiple of 4 below 0x100.
 * 테스트 제어 함수와 다른 모델이 상태를 확인하는 함수다(클록이 꺼진 장치 등). model은 struct clk_reg_model이고 off는
 * 레지스터의 바이트 오프셋으로 0x100 미만의 4의 배수다. */
uint32_t clk_reg_model_get(const void *model, uint32_t off);            /* value of a register / 레지스터 값 */
void clk_reg_model_set(void *model, uint32_t off, uint32_t val);        /* changes it as the hardware would; not logged
     * 하드웨어처럼 값을 바꾼다. 기록은 남기지 않는다. */
int  clk_reg_model_bit(const void *model, uint32_t off, uint32_t bit);  /* one bit of a register, 0 or 1
     * 레지스터의 한 비트로 0 또는 1이다. */
void clk_reg_model_clear(void *model);      /* empties the log and the counters / 로그와 카운터를 비운다. */
void clk_reg_model_kill(void *model);       /* power is gone: reads give all ones, writes are ignored
                                             * 전원이 끊겼다. 읽으면 모든 비트가 1이고 쓰기는 무시된다. */
void clk_reg_model_freeze(void *model);     /* stuck: reads give the last values, writes are ignored
                                             * 멈춘 상태다. 읽으면 마지막 값이 나오고 쓰기는 무시된다. */

#endif /* CLK_REG_MODEL_H / CLK_REG_MODEL_H 헤더 가드 */
