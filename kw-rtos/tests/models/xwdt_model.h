/* Behavioural model of the PLACEHOLDER watchdog "kw,placeholder-wdt": the registers of drivers/watchdog/xwdt.h. It counts the
 * milliseconds of the virtual time, also while the clock of its registers is off. When the count reaches 0 it notes the reset
 * instead of ending the test, sets the cause and stops. */
#ifndef XWDT_MODEL_H
#define XWDT_MODEL_H

#include "clk_reg_model.h"
#include "kw_regfile.h"

#define XWDT_MODEL_REGS 6u

struct xwdt_model {
    struct kw_regfile f;
    uint32_t val[XWDT_MODEL_REGS];
    const struct kw_sim_env *env;
    const struct clk_reg_model *clk;    /* the clock controller, or NULL: the registers always have a clock */
    uint32_t gate_off, gate_bit;
    uint64_t end;                       /* time in microseconds at which the count reaches 0 */
    uint32_t key;                       /* the last access was the right write to KEY */
    uint32_t stoppable;
    uint32_t expired;                   /* resets so far */
    uint32_t feeds;                     /* right writes to FEED */
    uint32_t refused;                   /* writes that tried to stop it in vain; each is a violation, too */
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops xwdt_model_ops;
extern const struct kw_sim_model_desc xwdt_model_desc;

/* Power-on state. cfg: param[0] 1: it can be stopped; param[1] it runs already, with this time-out in ms (0: it does not
 * run); link[0] a struct clk_reg_model with the gate of the register clock, at param[2] = register offset, param[3] = bit;
 * NULL: no gate. An access while the gate is closed is a violation. */
void xwdt_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* The chip starts again: CAUSE stays, everything else is as after power-on, and it does not run. */
void xwdt_model_reboot(void *model);
/* Milliseconds left, 0 when it does not run; without an access. */
uint32_t xwdt_model_left(void *model);

#endif /* XWDT_MODEL_H */
