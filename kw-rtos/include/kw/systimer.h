/* The time base of the kernel on a timer device: the one of /chosen/kw,system-timer (drivers/timer/timer_sys.c). It serves
 * a chip whose cores share no other clock for the tickless mode, or whose CPU has no timer for the tick.
 *
 * The chip says so in its kw_soc.h, which assembly sources include, too:
 *
 *     #ifndef __ASSEMBLER__
 *     #include <kw/systimer.h>
 *     #define kw_soc_clock_start()      kw_systimer_start()
 *     #define kw_soc_clock_ticks()      kw_systimer_ticks()
 *     #define kw_soc_alarm_set(tick)    kw_systimer_alarm_set(tick)
 *     #endif
 *     #define KW_SOC_HAS_SHARED_COUNTER 1
 *
 * The board names the device, which needs kw,always-on; the interrupt line of the device gets the least urgent level, so
 * that the time events of the kernel never interrupt its thread switch. main() calls kw_dev_init(0) before
 * kw_kernel_start(). With KW_CFG_TICKLESS = 1 the device is clock and alarm; with KW_CFG_TICK_FROM_SYSTIMER = 1 it makes the
 * tick; with neither nothing here is used. */
#ifndef KW_SYSTIMER_H
#define KW_SYSTIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the time base. kw_kernel_start() calls it, through kw_soc_clock_start(), once, on core 0, before any core
 * schedules or reads the clock. With KW_CFG_TICK_FROM_SYSTIMER it makes the device call kw_tick_isr() KW_CFG_TICK_HZ times
 * per second. No result: the boot ends in kw_fatal_hook(5, NULL) when the device is not ready (main() has not called
 * kw_dev_init(0)), when its rate is no multiple of KW_CFG_TICK_HZ or when it has not the periodic mode that the tick needs.
 * Boot, interrupts masked. */
void     kw_systimer_start(void);

/* Returns the ticks (1 / KW_CFG_TICK_HZ s) since kw_systimer_start(), 0 before it. The same on all cores; it never steps
 * back. Not with KW_CFG_TICK_FROM_SYSTIMER. Any context, takes no lock. */
uint64_t kw_systimer_ticks(void);

/* Lets kw_alarm_isr() run at `tick`, on core KW_CFG_IRQ_CORE. All ones: no alarm. A tick that has passed: at once. An alarm
 * set before kw_systimer_start() is kept and set by it. Not with KW_CFG_TICK_FROM_SYSTIMER. For the kernel, which holds its
 * lock; any core. */
void     kw_systimer_alarm_set(uint64_t tick);

#ifdef __cplusplus
}
#endif
#endif /* KW_SYSTIMER_H */
