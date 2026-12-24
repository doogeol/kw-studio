/* Driver for the PLACEHOLDER watchdog "kw,placeholder-wdt". No such unit exists: the registers are invented, and
 * tests/models/xwdt_model.c behaves as they say. A real watchdog gets a driver of its own; this one shows the shape. */
#ifndef DRV_XWDT_H
#define DRV_XWDT_H

#include <kw/drivers/watchdog.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* 32-bit registers, offsets from the base address. The unit counts milliseconds of a clock of its own. */
#define XWDT_CTRL       0x00u           /* RW */
#define XWDT_CTRL_EN            KW_BIT(0)   /* it counts. Goes off only by the write that directly follows KEY, and only in a
                                             * chip that lets the watchdog be stopped */
#define XWDT_LOAD       0x04u           /* RW: [11:0] time-out in units of 8 ms, 1 to 4095 */
#define XWDT_LOAD_MS            8u
#define XWDT_LOAD_MAX           4095u
#define XWDT_FEED       0x08u           /* WO: XWDT_FEED_VALUE starts the count again, any other value is a mistake */
#define XWDT_FEED_VALUE         0xA5u
#define XWDT_COUNT      0x0Cu           /* RO: milliseconds left, 0 when it does not run */
#define XWDT_CAUSE      0x10u           /* write 1 to clear */
#define XWDT_CAUSE_WDT          KW_BIT(0)   /* the last reset came from this watchdog */
#define XWDT_KEY        0x14u           /* WO */
#define XWDT_KEY_VALUE          0x57D7u

struct xwdt_data {
    kw_drv_spin_t lock;                 /* registers and all members below */
    uint16_t load;                      /* value of LOAD in force; 0: none was set yet */
    uint8_t  resume_start;              /* it ran when it was suspended */
    uint8_t  on;                        /* the clock of the registers is enabled */
};

/* Enables the clock of the registers and puts the time-out in force: the one of the devicetree, after a suspend the last
 * one. Never starts or stops the watchdog; one that runs is fed. Touches neither while kw_wdt_trial_hold() is 1 and no
 * time-out was set yet. For probe() and resume(): nobody uses the device meanwhile. KW_OK or the error of the clock. */
int xwdt_hw_init(const struct kw_device *dev);

#endif /* DRV_XWDT_H */
