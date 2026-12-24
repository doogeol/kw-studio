/* Behavioural model of the APB UART of Arm's CMSDK (cmsdk_apb_uart; Arm DDI 0479D, 4.3). For each direction one buffer of
 * one byte and a shift register; bytes leave with the time of a frame, in virtual time. The two requests are raised by
 * events and held until they are cleared; each has a line.
 *
 * Reported as violations: DATA written while the transmit buffer is full or while the transmitter is off, DATA read without a
 * received byte, the UART enabled with a divider below 16, an access while the clock of the block is off, and what the
 * register file reports by itself. */
#ifndef CMSDK_UART_MODEL_H
#define CMSDK_UART_MODEL_H

#include "kw_regfile.h"

#define CMSDK_UART_MODEL_OUT 65536u     /* bytes on the wire that nobody has taken yet */

struct cmsdk_uart_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[5];
    uint32_t rx_line, tx_line;
    uint32_t clock_hz;
    const uint32_t *gate;               /* bit gate_bit of this word is 1 while the clock runs. NULL: always */
    uint32_t gate_bit;
    uint32_t state, request;            /* STATE, INTSTATUS */
    uint8_t  rx_buf, tx_buf, shift, shifting, frozen;
    uint64_t shift_end;                 /* nanoseconds */
    uint8_t  out[CMSDK_UART_MODEL_OUT];
    uint32_t out_head, out_count;
    uint32_t events;                    /* requests raised */
};
extern const struct kw_sim_model_ops cmsdk_uart_model_ops;
extern const struct kw_sim_model_desc cmsdk_uart_model_desc;
/* Power-on state. cfg->irq[0], irq[1]: lines "rx" and "tx". cfg->param[0]: rate of the input clock in Hz, 0 = 25,000,000.
 * cfg->link[0]: words (uint32_t) in which bit number param[1] is 1 while the clock of the block runs, or NULL. */
void cmsdk_uart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The other end of the line and the test controls. model: a struct cmsdk_uart_model. While other threads use the bus: only
 * inside kw_sim_bus_call(). */
/* One byte arrives. Returns 1 if the receive buffer was free, 0 if the byte in it was lost or the receiver is off. */
uint32_t cmsdk_uart_model_feed(void *model, uint8_t byte);
/* Moves up to `max` bytes that have left the shift register to buf, oldest first. Returns how many. */
uint32_t cmsdk_uart_model_take(void *model, uint8_t *buf, uint32_t max);
void cmsdk_uart_model_freeze(void *model, int on);      /* 1: the shift register stands still, with a byte in it */
uint32_t cmsdk_uart_model_reg(const void *model, uint32_t off);     /* CTRL or BAUDDIV as stored */

#endif /* CMSDK_UART_MODEL_H */
