/* Behavioural model of the PLACEHOLDER timer "kw,placeholder-timer": the registers of drivers/timer/xtimer.h. The counter
 * follows the virtual time of the host exactly, whatever the step in which that advances.
 *
 * What a driver has to live with: MATCH is set when COUNT BECOMES equal to CMP, so a compare value that has been passed, or
 * that is written while COUNT has that value already, matches 2^32 counts later; and in the periodic mode CMP moves on only
 * when MATCH becomes set, not while it is set. */
#ifndef XTIMER_MODEL_H
#define XTIMER_MODEL_H

#include "clk_reg_model.h"
#include "kw_regfile.h"

#define XTIMER_MODEL_REGS 7u

struct xtimer_model {
    struct kw_regfile f;
    uint32_t val[XTIMER_MODEL_REGS];
    const struct kw_sim_env *env;
    const struct clk_reg_model *clk;    /* the clock controller, or NULL: the clock always runs */
    uint32_t gate_off, gate_bit;
    uint32_t irq, hz, start;
    uint64_t t0;                        /* the counter runs evenly since this time ... */
    uint64_t c0;                        /* ... from this value; 64 bits, COUNT is the low half */
    uint64_t seen;                      /* value up to which matches have been looked for */
    uint32_t matches;                   /* times that MATCH became set, */
    uint32_t forced;                    /* this many of them through FORCE */
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops xtimer_model_ops;
extern const struct kw_sim_model_desc xtimer_model_desc;

/* Power-on state. cfg: irq[0] the interrupt line; param[0] value of COUNT; param[1] input clock in Hz (0: 1 MHz);
 * link[0] a struct clk_reg_model with the gate of the input clock, at param[2] = register offset, param[3] = bit; NULL: no
 * gate. While the gate is closed the counter stands, and an access is a violation. */
void xtimer_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The value of COUNT now, without an access. */
uint32_t xtimer_model_count(void *model);
/* Test control: COUNT continues from this value; no match comes from the jump. */
void xtimer_model_set_count(void *model, uint32_t count);

#endif /* XTIMER_MODEL_H */
