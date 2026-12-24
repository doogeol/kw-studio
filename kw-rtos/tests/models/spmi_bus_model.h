/* Behavioural model of an SPMI bus with up to 16 slaves, at the level of whole sequences. It has no registers on the system
 * bus: it hangs on the model of a controller, which hands it one sequence after the other.
 *
 * A slave takes a write only if every frame of it had the right parity. A slave of version 2.0 acknowledges what it has
 * taken; one of version 1.0 never drives the bit. In a sequence to a group the bit has the opposite sense: a member that saw
 * an error drives it. In SHUTDOWN a slave hears nothing but WAKEUP. */
#ifndef SPMI_BUS_MODEL_H
#define SPMI_BUS_MODEL_H

#include <stdint.h>
#include "kw_sim_model.h"

#define SPMI_SLAVES 16u
#define SPMI_CELLS  96u
#define SPMI_TRACE  32u

enum spmi_power { SPMI_ACTIVE, SPMI_SLEEP, SPMI_SHUTDOWN };

struct spmi_slave {
    uint8_t  present, id;
    uint8_t  v1;                        /* version 1.0: no ACK bit */
    uint8_t  rejects;                   /* refuses every write */
    uint8_t  power;                     /* enum spmi_power */
    uint16_t groups;                    /* bit n: member of group n */
    uint32_t ncells;                    /* registers that have ever been written or given a value; the others are 0 */
    struct { uint16_t addr; uint8_t val, reset, ro; } cell[SPMI_CELLS];     /* ro: bits that a write does not change */
};

/* One sequence as the controller sends it. */
struct spmi_seq {
    uint8_t  id, group;                 /* group: id is that of a group */
    uint8_t  cmd;                       /* the command byte on the wire */
    uint16_t addr;                      /* of the extended and long forms */
    uint8_t  out[16];
};
struct spmi_answer {
    uint8_t  in[16];
    uint8_t  read_error;                /* a read whose data had wrong parity, or that nobody has answered */
    uint8_t  ack;                       /* the ACK bit of a write or a command */
};
struct spmi_trace {
    uint8_t  cmd, id, group, len;       /* len: data bytes */
    uint16_t addr;
    uint8_t  data[16];
    uint8_t  ok;                        /* data came back, or the ACK bit was set */
};

struct spmi_bus_model {
    const struct kw_sim_env *env;
    struct spmi_slave slave[SPMI_SLAVES];
    uint32_t parity_at;                 /* the next sequence has a parity error in this frame, counted from 1: command,
                                         * address (none, one or two), data. 0: none */
    uint32_t parity_after;              /* sequences that pass without it before */
    uint32_t count;                     /* sequences so far */
    struct spmi_trace trace[SPMI_TRACE];    /* the last ones: sequence n is trace[n % SPMI_TRACE] */
};
extern const struct kw_sim_model_desc spmi_bus_model_desc;  /* neither registers nor a tick */
/* A bus without slaves. cfg is not used. */
void spmi_bus_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Adds a slave: v1: version 1.0; groups: bit n = member of group n. Returns it. */
struct spmi_slave *spmi_bus_model_add(struct spmi_bus_model *b, uint8_t id, int v1, uint16_t groups);
/* Gives a register its reset value and its read-only bits. */
void spmi_slave_define(struct spmi_slave *s, uint16_t addr, uint8_t reset, uint8_t ro);
/* The value of a register. */
uint8_t spmi_slave_reg(const struct spmi_slave *s, uint16_t addr);

/* For the model of a controller: runs one sequence. */
void spmi_bus_model_run(struct spmi_bus_model *b, const struct spmi_seq *seq, struct spmi_answer *answer);
/* Frames of a sequence with this command byte, for its duration. */
uint32_t spmi_bus_model_frames(uint8_t cmd);

#endif /* SPMI_BUS_MODEL_H */
