/* Behavioural model of a RISC-V CLINT ("riscv,clint0", "sifive,clint0"): one software interrupt and one 64-bit compare
 * register per hart, and a 64-bit time that all of them share. 32-bit accesses, as an RV32 makes them.
 * RISC-V CLINT("riscv,clint0", "sifive,clint0") 동작 모델이다. hart마다 소프트웨어 인터럽트 하나와 64비트 비교 레지스터 하나가
 * 있고 모든 hart가 64비트 시간을 공유한다. RV32처럼 32비트 단위로 접근한다. */
#ifndef CLINT_MODEL_H
#define CLINT_MODEL_H

#include "kw_sim_model.h"

#define CLINT_MODEL_SIZE        0xC000u     /* bytes of the register block / 레지스터 블록의 바이트 수 */
#define CLINT_MODEL_HARTS       8u
#define CLINT_MODEL_MSIP(h)     (4u * (h))              /* bit 0: software interrupt of hart h
                                                         * 비트 0은 hart h의 소프트웨어 인터럽트다. */
#define CLINT_MODEL_MTIMECMP(h) (0x4000u + 8u * (h))    /* low word; the high one follows
                                                         * 하위 워드이며 그 뒤에 상위 워드가 온다. */
#define CLINT_MODEL_MTIME       0xBFF8u                 /* low word; the high one follows
                                                         * 하위 워드이며 그 뒤에 상위 워드가 온다. */

struct clint_model {
    const struct kw_sim_env *env;
    uint32_t harts, hz, irq_timer, irq_soft;
    uint64_t t0, base;                  /* mtime was `base` at time t0 / t0 시점의 mtime 값이 base였다. */
    uint64_t cmp[CLINT_MODEL_HARTS];
    uint32_t soft;                      /* msip bits, bit h of hart h / msip 비트 중 비트 h가 hart h에 해당한다. */
    uint32_t high;                      /* MTIP of the harts at the last look / 마지막으로 확인한 각 hart의 MTIP */
    uint32_t rises[CLINT_MODEL_HARTS];  /* times that MTIP of the hart became pending
                                         * 해당 hart의 MTIP가 대기 상태로 바뀐 횟수 */
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops clint_model_ops;
extern const struct kw_sim_model_desc clint_model_desc;

/* State after reset: mtime 0. mtimecmp is not reset; it is 0 here, the value that shows a program which relies on another
 * one, because MTIP of every hart is then pending at once. cfg: param[0] harts, 1 to 8 (0: 1); param[1] rate of mtime in Hz
 * (0: 1 MHz); irq[0], irq[1]: lines of the timer and of the software interrupt of hart 0, those of the others follow.
 * 리셋 후 mtime은 0이다. mtimecmp는 리셋 대상이 아니지만 여기서는 0으로 둔다. 그러면 모든 hart의 MTIP가 즉시 대기 상태가 되어
 * 다른 초깃값을 가정한 프로그램을 찾아낼 수 있다. cfg의 param[0]은 hart 수로 1~8이다(0이면 1). param[1]은 mtime의
 * 주파수(Hz)다(0이면 1 MHz). irq[0]과 irq[1]은 hart 0의 타이머와 소프트웨어 인터럽트 라인이며 뒤에 다른 hart의 라인이
 * 이어진다. */
void clint_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* 1 while the timer interrupt of the hart is pending: mtime >= mtimecmp.
 * mtime >= mtimecmp로 해당 hart의 타이머 인터럽트가 대기 중이면 1이다. */
int clint_model_mtip(void *model, uint32_t hart);

#endif /* CLINT_MODEL_H / CLINT_MODEL_H 헤더 가드 */
