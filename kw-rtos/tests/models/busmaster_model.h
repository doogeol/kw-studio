/* Behavioural model of a SYNTHETIC bus master, "kw,sim-busmaster": it copies words between bus
 * addresses, one per tick, paced by a request line. The smallest user of the bus-master services. */
#ifndef BUSMASTER_MODEL_H
#define BUSMASTER_MODEL_H

#include "kw_regfile.h"

#define BM_SRC      0x00u           /* RW 32: bus address */
#define BM_DST      0x04u           /* RW 32: bus address */
#define BM_COUNT    0x08u           /* RW 32: words left */
#define BM_CTRL     0x0Cu
#define BM_CTRL_START   0x01u       /* self-clearing */
#define BM_CTRL_SRC_INC 0x02u
#define BM_CTRL_DST_INC 0x04u
#define BM_CTRL_USE_REQ 0x08u       /* a word is moved only while request line REQ is high */
#define BM_CTRL_REQ     0x3F00u
#define BM_STATUS   0x10u           /* write 1 to clear; the interrupt line is high while a bit is set */
#define BM_STATUS_DONE  0x01u
#define BM_STATUS_ERR   0x02u

struct busmaster_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[5];
    uint32_t line;
    uint8_t busy;
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops busmaster_model_ops;
extern const struct kw_sim_model_desc busmaster_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line. */
void busmaster_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

#endif /* BUSMASTER_MODEL_H */
