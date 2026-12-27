/* Behavioural model of the USART of the STM32F2 as an asynchronous port (ST RM0033). For each direction one buffer of one
 * byte and a shift register; bytes leave with the time of a frame, in virtual time. One line, which is a level: SR against the
 * enable bits of CR1. Like the part and unlike QEMU: a byte that finds the buffer full is lost and sets ORE; the error bits and TC
 * go off by the two accesses that the manual names; TC comes when the last frame has left.
 *
 * Reported as violations: DR written while TXE is off or while the transmitter is off, DR read with nothing to read or to clear,
 * the USART enabled with a divider below 16, an access while the clock of the block is off, and what the register file reports by
 * itself. */
#ifndef STM32_USART_MODEL_H
#define STM32_USART_MODEL_H

#include "kw_regfile.h"

#define STM32_USART_MODEL_OUT 65536u    /* bytes on the wire that nobody has taken yet */

struct stm32_usart_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[6];
    uint32_t line, clock_hz;
    const uint32_t *gate;               /* bit gate_bit of this word is 1 while the clock runs. NULL: always */
    uint32_t gate_bit;
    uint32_t sr, sr_seen;               /* SR; the bits of it that the last read of SR has shown */
    uint16_t rx_buf;
    uint8_t  tx_buf, shift, shifting, frozen;
    uint8_t  late, late_byte;           /* stm32_usart_model_feed_late() */
    uint64_t shift_end;                 /* nanoseconds */
    uint8_t  out[STM32_USART_MODEL_OUT];
    uint32_t out_head, out_count;
};
extern const struct kw_sim_model_ops stm32_usart_model_ops;
extern const struct kw_sim_model_desc stm32_usart_model_desc;
/* Power-on state. cfg->irq[0]: the line. cfg->param[0]: rate of the input clock in Hz, 0 = 60,000,000. cfg->link[0]: words
 * (uint32_t) in which bit number param[1] is 1 while the clock of the block runs, or NULL. */
void stm32_usart_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

/* The other end of the line and the test controls. model: a struct stm32_usart_model. While other threads use the bus: only
 * inside kw_sim_bus_call(). */
#define STM32_USART_MODEL_PE 1u
#define STM32_USART_MODEL_FE 2u
/* One byte arrives, with these errors. Returns 1 if the receive buffer was free, 0 if the byte was lost or the receiver is off. */
uint32_t stm32_usart_model_feed(void *model, uint8_t byte, uint32_t errors);
/* This byte arrives between the next read of SR that shows RXNE and the read of DR: too early, so it is lost. */
void stm32_usart_model_feed_late(void *model, uint8_t byte);
/* Moves up to `max` bytes that have left the shift register to buf, oldest first. Returns how many. */
uint32_t stm32_usart_model_take(void *model, uint8_t *buf, uint32_t max);
void stm32_usart_model_freeze(void *model, int on);     /* 1: the shift register stands still, with a byte in it */
uint32_t stm32_usart_model_reg(const void *model, uint32_t off);    /* BRR, CR1, CR2, CR3 as stored; SR without side effect */

#endif /* STM32_USART_MODEL_H */
