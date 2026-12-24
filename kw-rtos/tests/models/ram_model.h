/* Behavioural model of a plain memory at a bus address that is no DMA mapping: what a bus master writes there is kept and
 * counted. Such a memory holds, for example, the channel contexts that a DMA-250 keeps outside the image. A controller that
 * reads its list or its program from such an address, not from a mapping of its driver, shows in the count of the reads. */
#ifndef RAM_MODEL_H
#define RAM_MODEL_H

#include "kw_sim_model.h"

#define RAM_MODEL_SIZE 4096u        /* bytes: the largest region it can stand behind */

struct ram_model {
    const struct kw_sim_env *env;
    uint8_t  byte[RAM_MODEL_SIZE];
    uint32_t nread, nwritten;       /* bytes since the init */
};

/* Every byte = cfg->param[0]. */
void ram_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops ram_model_ops;
extern const struct kw_sim_model_desc ram_model_desc;

#endif /* RAM_MODEL_H */
