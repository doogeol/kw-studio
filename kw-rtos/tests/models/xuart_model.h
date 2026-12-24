/* Behavioural model of the invented UART "kw,placeholder-uart" (registers: drivers/serial/xuart.h).
 *
 * Two FIFOs and a shift register that sends one byte per frame (start, data, parity and stop bits) at the programmed
 * divider, in virtual time. Reported as violations: DATA read from an empty FIFO or written to a full one, a divider of 0,
 * any register access while the clock of the block is off, and what the register file reports by itself. */
#ifndef XUART_MODEL_H
#define XUART_MODEL_H

#include "kw_regfile.h"

#define XUART_MODEL_FIFO 64u            /* the deepest FIFO */
#define XUART_MODEL_OUT  65536u         /* bytes on the wire that nobody has taken yet */

struct xuart_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[4];                    /* one word per register */
    uint32_t line;
    uint32_t depth;                     /* of each FIFO */
    uint32_t clock_hz;
    const uint32_t *gate;               /* bit gate_bit of this word is 1 while the clock runs. NULL: always */
    uint32_t gate_bit;
    uint16_t rx[XUART_MODEL_FIFO];      /* as DATA is read: byte and flags */
    uint32_t rx_head, rx_count;
    uint8_t  tx[XUART_MODEL_FIFO];
    uint32_t tx_head, tx_count;
    uint8_t  out[XUART_MODEL_OUT];
    uint32_t out_head, out_count, out_lost;
    uint8_t  shift, shifting;
    uint8_t  lost;                      /* a received byte found the FIFO full: the next one gets OE */
    uint8_t  erratum;                   /* the transmitter starts only when BAUDDIV is written while EN is 1 */
    uint8_t  started;
    uint8_t  hold;                      /* the other side does not want bytes: counts while CTRL.FLOW is 1 */
    uint8_t  frozen;                    /* the shift register stands still */
    uint64_t shift_end;                 /* nanoseconds */
    uint32_t nread, nwrite;             /* accesses to DATA */
    uint32_t aborted;                   /* bytes that were waiting or on their way when EN went to 0 */
};
extern const struct kw_sim_model_ops xuart_model_ops;
extern const struct kw_sim_model_desc xuart_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line. cfg->param[0]: depth of the FIFOs, 1 to 64, 0 = 16. param[1]: 1 = the chip
 * has the erratum of "kw,erratum-tx-stall". param[3]: rate of the input clock in Hz, 0 = 8,000,000.
 * cfg->link[0]: words (uint32_t) in which bit number param[2] is 1 while the clock of the block runs, or NULL. */
void xuart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The other end of the line and the test controls. model: a struct xuart_model. While other threads use the bus: only
 * inside kw_sim_bus_call(). */
/* `n` bytes arrive. Returns how many fitted into the receive FIFO; the others are lost, as on the wire. */
uint32_t xuart_model_feed(void *model, const uint8_t *bytes, uint32_t n);
/* One byte arrives with flags: bit 0 framing error, 1 parity error, 2 break. Returns 1, or 0 if it was lost. */
uint32_t xuart_model_feed_err(void *model, uint8_t byte, uint32_t flags);
/* Free places in the receive FIFO. */
uint32_t xuart_model_room(const void *model);
/* Moves up to `max` bytes that have left the shift register to buf, oldest first. Returns how many. */
uint32_t xuart_model_take(void *model, uint8_t *buf, uint32_t max);
/* The programmed rate in bits per second; 0 without a divider. */
uint32_t xuart_model_baud(const void *model);
void xuart_model_hold(void *model, int on);     /* flow control: 1 the other side does not want bytes */
void xuart_model_freeze(void *model, int on);   /* 1: the shift register stands still, with a byte in it */
uint32_t xuart_model_reg(const void *model, uint32_t off);      /* CTRL or BAUDDIV as stored */

#endif /* XUART_MODEL_H */
