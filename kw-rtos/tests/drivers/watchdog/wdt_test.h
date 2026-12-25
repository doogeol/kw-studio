/* What the programs of the watchdog tests share: the chip with its models, and the helper device. */
#ifndef WDT_TEST_H
#define WDT_TEST_H

#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "watchdog/xwdt.h"
#include "xwdt_model.h"
#include <kw/boot.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/watchdog.h>

#define WDT     (&kw_dev_wdt0)
#define GATE    0x10u, 2u
#define COUNT_OF_CLOCK (((const struct clk_reg_data *)kw_dev_clkc.data)->count[2])
#define REG(off) kw_regfile_get(&hw.f, off)

extern struct clk_reg_model clk;
extern struct xwdt_model hw;

/* Puts the chip after power-on on the empty bus. boot_ms: the watchdog runs already, with this time-out; 0: it does not. */
void chip_reset(int stoppable, uint32_t boot_ms);
/* No device is probed and no driver has kept anything. */
void devices_reset(void);

/* The helper device: ticks that its probe() sleeps; feeds of its handler and how many of them were refused. */
extern uint32_t help_sleep, help_feeds, help_refused;

/* The information block and the trial, as the component boot would report them. */
extern int trial;
extern struct kw_boot_info boot_info;

#endif /* WDT_TEST_H */
