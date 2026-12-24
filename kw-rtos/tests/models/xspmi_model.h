/* Behavioural model of the invented SPMI controller "kw,placeholder-spmi": the registers in front of an SPMI bus
 * (spmi_bus_model.h). A sequence takes effect when it ends; one that is ended by ABORT has none. Reported as violations: a
 * sequence or a changed register while one runs, reserved bits, a sequence while the IP is off. */
#ifndef XSPMI_MODEL_H
#define XSPMI_MODEL_H

#include "kw_regfile.h"
#include "spmi_bus_model.h"

struct xspmi_model {
    const struct kw_sim_env *env;
    struct spmi_bus_model *bus;
    struct kw_regfile regs;
    uint32_t val[12];
    uint32_t line, frame_ns;
    uint8_t  busy, ack, rderr;
    uint8_t  stall;                 /* 1: a running sequence does not end */
    struct spmi_seq seq;
    uint64_t done_ns;
    uint32_t aborts;
};
extern const struct kw_sim_model_ops xspmi_model_ops;
extern const struct kw_sim_model_desc xspmi_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line; cfg->param[0]: duration of a frame in nanoseconds, 0: 1000; cfg->link[0]: the
 * bus, a struct spmi_bus_model. */
void xspmi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
void xspmi_model_kill(void *model);     /* power is gone: reads give all ones, writes are ignored */
void xspmi_model_freeze(void *model);   /* stuck: nothing changes any more */

#endif /* XSPMI_MODEL_H */
