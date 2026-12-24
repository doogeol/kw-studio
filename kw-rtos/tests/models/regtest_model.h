/* Behavioural model of the synthetic test IP "kw,sim-regtest". */
#ifndef REGTEST_MODEL_H
#define REGTEST_MODEL_H

#include "kw_regfile.h"

struct regtest_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[9];                    /* one word per register of the table */
    uint32_t line;
    uint32_t req;                       /* request line + 1 to a DMA controller: high while the FIFO has room. 0: none */
    uint32_t fifo[8], head, count;
    uint8_t busy;
    uint64_t done_at;
    uint32_t starts;                    /* a counter the tests assert on */
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops regtest_model_ops;
extern const struct kw_sim_model_desc regtest_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line; cfg->param[0]: request line + 1, 0 for none. */
void regtest_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Test controls. model: a struct regtest_model; also from a hook of the bus. */
void regtest_model_kill(void *model);       /* power is gone: reads give all ones, writes are ignored */
void regtest_model_freeze(void *model);     /* stuck: nothing changes any more, writes are ignored */
uint32_t regtest_model_reg(const void *model, uint32_t off);    /* current value of a register */

#endif /* REGTEST_MODEL_H */
