/* Behavioural model of a clock controller that is described by register fields ("kw,reg-clocks"): 64 registers of 32 bits
 * without side effects, every bit reads back. What a field means stands in the devicetree of the test, not here. */
#ifndef CLK_REG_MODEL_H
#define CLK_REG_MODEL_H

#include "kw_sim_model.h"

#define CLK_REG_MODEL_REGS  64u
#define CLK_REG_MODEL_LOG   64u

/* One write of the driver. */
struct clk_reg_write {
    uint32_t off, old, val;             /* register, its value before and after */
};
struct clk_reg_model {
    const struct kw_sim_env *env;
    uint32_t reg[CLK_REG_MODEL_REGS];
    uint32_t nread, nwrite;             /* accesses since clk_reg_model_clear() */
    struct clk_reg_write log[CLK_REG_MODEL_LOG];    /* the first writes since then, oldest first */
    uint8_t mode;                       /* 0 works, 1 dead, 2 frozen */
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops clk_reg_model_ops;
extern const struct kw_sim_model_desc clk_reg_model_desc;
/* Power-on state: all registers 0. cfg is not used. */
void clk_reg_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* Test controls and what other models ask (a device whose clock is off). model: a struct clk_reg_model; off: byte offset of
 * a register, a multiple of 4 below 0x100. */
uint32_t clk_reg_model_get(const void *model, uint32_t off);            /* value of a register */
void clk_reg_model_set(void *model, uint32_t off, uint32_t val);        /* changes it as the hardware would; not logged */
int  clk_reg_model_bit(const void *model, uint32_t off, uint32_t bit);  /* one bit of a register, 0 or 1 */
void clk_reg_model_clear(void *model);      /* empties the log and the counters */
void clk_reg_model_kill(void *model);       /* power is gone: reads give all ones, writes are ignored */
void clk_reg_model_freeze(void *model);     /* stuck: reads give the last values, writes are ignored */

#endif /* CLK_REG_MODEL_H */
