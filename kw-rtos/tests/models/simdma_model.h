/* Behavioural model of a SYNTHETIC DMA controller, "kw,sim-dma": what the common part of the DMA tests runs on when no
 * driver of a real controller is involved. It has what the class asks of a controller and nothing else. */
#ifndef SIMDMA_MODEL_H
#define SIMDMA_MODEL_H

#include "kw_sim_model.h"

#define SIMDMA_CHANNELS 8u          /* at the most */
#define SIMDMA_BURST    16u         /* units in the FIFO of a channel */

/* All registers are 32 bits wide. */
#define SIMDMA_CAPS     0x000u      /* RO: 4:0 channels; 5: 64-bit data bus; 15:8 bit of value b set = bursts of b units; 31:16 bytes per burst */
#define SIMDMA_CAPS_CHANNELS    0x1Fu
#define SIMDMA_CAPS_BUS64       0x20u
#define SIMDMA_CONF     0x004u      /* RW */
#define SIMDMA_CONF_ON          0x01u   /* channels run and the line follows DONE | ERR; off only without a running channel */
#define SIMDMA_DONE     0x008u      /* write 1 to clear; bit n: channel n has written its last unit, or a round of its ring */
#define SIMDMA_ERR      0x00Cu      /* write 1 to clear; bit n: bus error, the channel is off */
#define SIMDMA_ACTIVE   0x010u      /* RO; bit n: channel n runs */
#define SIMDMA_CH(n)    (0x100u + 0x20u * (n))
#define SIMDMA_CH_SRC   0x00u       /* RW: bus address of the first unit; write only while the channel is off */
#define SIMDMA_CH_DST   0x04u       /* RW, the same */
#define SIMDMA_CH_LEFT  0x08u       /* RW, the same; units. Read: units not written yet */
#define SIMDMA_CH_CTRL  0x0Cu       /* RW, the same */
#define SIMDMA_CTRL_DIR         0x0003u     /* 0 memory to memory, 1 memory to peripheral, 2 peripheral to memory */
#define SIMDMA_CTRL_WIDTH       0x000Cu     /* log2 of the bytes of a unit */
#define SIMDMA_CTRL_SRC_INC     0x0010u     /* the address advances */
#define SIMDMA_CTRL_DST_INC     0x0020u
#define SIMDMA_CTRL_RING        0x0040u     /* starts again at the end */
#define SIMDMA_CTRL_BURST       0x1F00u     /* units of a burst, 1 to SIMDMA_BURST */
#define SIMDMA_CTRL_REQ         0xF0000u    /* request of the peripheral: levels first + 2 r (burst), first + 2 r + 1 (unit) */
#define SIMDMA_CH_CMD   0x10u       /* WO */
#define SIMDMA_CMD_START        0x01u
#define SIMDMA_CMD_ABORT        0x02u       /* drops what is in the FIFO; ACTIVE falls when it is done */
#define SIMDMA_ID       0xFE0u      /* RO: four ID bytes, one per word */
#define SIMDMA_ID_VALUE 0x444D4153u
#define SIMDMA_SIZE     0x1000u

struct simdma_chan {
    uint32_t src, dst, left, ctrl;                  /* registers; src, dst and left advance */
    uint32_t src0, dst0, left0;                     /* what a ring starts again with */
    uint8_t  fifo[SIMDMA_BURST * 8u];
    uint32_t fill, next;                            /* units in the FIFO of this burst, written ones included; next one out */
    uint8_t  active, aborting;
};
struct simdma_model {
    const struct kw_sim_env *env;
    struct simdma_chan ch[SIMDMA_CHANNELS];
    uint32_t irq, nchan, bursts, burst_bytes, bus64, req_first;
    uint32_t conf, done, err;
    uint32_t budget;                /* units the model may still write; ~0: no limit */
    uint64_t progress;              /* grows with everything that happens in a tick */
    uint32_t overruns;              /* starts of a running channel */
    uint8_t  stuck;                 /* an abort is never confirmed */
};

/* Power-on state. cfg->irq[0]: the line; cfg->param: [0] channels, [1] bursts and [2] bytes per burst as in CAPS, [3] 1: a
 * data bus of 64 bits, else 32, [4] first request line. */
void simdma_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops simdma_model_ops;
extern const struct kw_sim_model_desc simdma_model_desc;

/* From now on the model writes at most `units` units, all channels together; ~0: no limit, as after the init. */
void simdma_budget(struct simdma_model *m, uint32_t units);
/* 1: the controller confirms no abort. 0: it does, those that wait included. */
void simdma_stuck(struct simdma_model *m, int on);
/* A number that has changed when a tick did something. */
uint64_t simdma_progress(const struct simdma_model *m);

#endif /* SIMDMA_MODEL_H */
