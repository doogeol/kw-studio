/* Behavioural model of SysTick, the timer inside a Cortex-M (Armv7-M ARM, B3.3; the same in Armv6-M): CSR, RVR, CVR and
 * CALIB at offsets 0, 4, 8 and 12. A 24-bit down-counter that reloads from RVR. It is on no bus that a driver reaches: the
 * host bus of the tests stands for the system control space. */
#ifndef SYSTICK_MODEL_H
#define SYSTICK_MODEL_H

#include "kw_regfile.h"

#define SYSTICK_MODEL_REGS 4u

struct systick_model {
    struct kw_regfile f;
    uint32_t val[SYSTICK_MODEL_REGS];
    const struct kw_sim_env *env;
    uint32_t irq, cpu_hz, ref_hz;
    uint64_t t;                         /* clocks of the selected source up to which the counter was brought */
    uint32_t pends;                     /* times that the exception was made pending */
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops systick_model_ops;
extern const struct kw_sim_model_desc systick_model_desc;

/* State after reset; CVR, whose reset value is unknown, holds 0x5A5A5A. cfg: irq[0] the line that stands for the pending bit
 * of the exception; param[0] CPU clock in Hz (0: 1 MHz); param[1] reference clock in Hz, 0: there is none, then CLKSOURCE
 * reads as 1 and NOREF is set; param[2] TENMS. */
void systick_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* The CPU has taken the exception: it is not pending any more. */
void systick_model_taken(void *model);

#endif /* SYSTICK_MODEL_H */
