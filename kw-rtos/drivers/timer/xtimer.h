/* Driver for the PLACEHOLDER hardware timer "kw,placeholder-timer". No such unit exists: the registers are invented, and
 * tests/models/xtimer_model.c behaves as they say. A real timer gets a driver of its own; this one shows the shape. */
#ifndef DRV_XTIMER_H
#define DRV_XTIMER_H

#include <kw/drivers/timer.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* 32-bit registers, offsets from the base address. */
#define XTIMER_CTRL     0x00u           /* RW */
#define XTIMER_CTRL_EN          KW_BIT(0)   /* the counter runs */
#define XTIMER_CTRL_IE          KW_BIT(1)   /* interrupt while MATCH is set */
#define XTIMER_CTRL_PERIODIC    KW_BIT(2)   /* whenever MATCH becomes set, also through FORCE, CMP += PERIOD */
#define XTIMER_PRESCALE 0x04u           /* RW: [15:0] count rate = input clock / (value + 1) */
#define XTIMER_COUNT    0x08u           /* RO: up-counter modulo 2^32 */
#define XTIMER_CMP      0x0Cu           /* RW: MATCH is set when COUNT becomes equal to it */
#define XTIMER_PERIOD   0x10u           /* RW */
#define XTIMER_STATUS   0x14u           /* write 1 to clear */
#define XTIMER_STATUS_MATCH     KW_BIT(0)
#define XTIMER_FORCE    0x18u           /* WO: 1 sets MATCH */

struct xtimer_data {
    kw_drv_spin_t   lock;               /* registers and all members below */
    kw_hwtimer_cb_t cb;                 /* NULL: no alarm */
    void           *arg;
    uint8_t         periodic;
    uint8_t         in_cb;              /* the handler is inside cb */
    uint8_t         cancelling;         /* a thread waits for the end of cb: nothing may be set */
    uint8_t         on;                 /* the input clock is enabled and the counter runs */
};

/* Brings the hardware from any state to a running counter without an alarm. For probe() and resume(): nobody uses the
 * device meanwhile. KW_OK or the error of the input clock. */
int xtimer_hw_init(const struct kw_device *dev);

#endif /* DRV_XTIMER_H */
