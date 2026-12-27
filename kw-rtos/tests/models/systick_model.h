/* Behavioural model of SysTick, the timer inside a Cortex-M (Armv7-M ARM, B3.3; the same in Armv6-M): CSR, RVR, CVR and
 * CALIB at offsets 0, 4, 8 and 12. A 24-bit down-counter that reloads from RVR. It is on no bus that a driver reaches: the
 * host bus of the tests stands for the system control space.
 * Cortex-M 내부 타이머 SysTick의 동작 모델이다(Armv7-M ARM B3.3, Armv6-M도 동일). 오프셋 0, 4, 8, 12에 각각 CSR, RVR, CVR,
 * CALIB가 있다. RVR에서 값을 다시 불러오는 24비트 감소 카운터다. 드라이버가 접근할 수 있는 버스에 있지 않아 테스트의 호스트
 * 버스가 시스템 제어 공간 역할을 한다. */
#ifndef SYSTICK_MODEL_H
#define SYSTICK_MODEL_H

#include "kw_regfile.h"

#define SYSTICK_MODEL_REGS 4u

struct systick_model {
    struct kw_regfile f;
    uint32_t val[SYSTICK_MODEL_REGS];
    const struct kw_sim_env *env;
    uint32_t irq, cpu_hz, ref_hz;
    uint64_t t;                         /* clocks of the selected source up to which the counter was brought
                                         * 선택한 소스의 클록 중 카운터에 반영한 마지막 클록까지의 수 */
    uint32_t pends;                     /* times that the exception was made pending / 예외가 대기 상태가 된 횟수 */
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops systick_model_ops;
extern const struct kw_sim_model_desc systick_model_desc;

/* State after reset; CVR, whose reset value is unknown, holds 0x5A5A5A. cfg: irq[0] the line that stands for the pending bit
 * of the exception; param[0] CPU clock in Hz (0: 1 MHz); param[1] reference clock in Hz, 0: there is none, then CLKSOURCE
 * reads as 1 and NOREF is set; param[2] TENMS.
 * 리셋 후 상태다. 리셋값이 정해지지 않은 CVR은 0x5A5A5A로 둔다. cfg의 irq[0]은 예외의 대기 비트를 대신하는 라인이다.
 * param[0]은 CPU 클록 주파수(Hz)이며 0이면 1 MHz다. param[1]은 기준 클록 주파수(Hz)다. 0이면 기준 클록이 없어 CLKSOURCE가 1로
 * 읽히고 NOREF가 설정된다. param[2]는 TENMS다. */
void systick_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* The CPU has taken the exception: it is not pending any more.
 * CPU가 예외를 받아들여 더 이상 대기 상태가 아니다. */
void systick_model_taken(void *model);

#endif /* SYSTICK_MODEL_H / SYSTICK_MODEL_H 헤더 가드 */
