/* Class "clock" (KW_CLASS_CLOCK): clock controllers, and the clock inputs of all other devices.
 *
 * A driver of any class calls kw_clk_enable(), kw_clk_disable(), kw_clk_get_rate() and kw_clk_set_rate() with a reference
 * from its generated configuration (&cfg->res.clk). kw_clkdev_*() are the operations of the controller behind them.
 *
 * Who switches a clock: the driver of the device that the clock feeds, one enable in probe() and resume(), one disable in
 * suspend() and remove(). Rates: a device computes its own dividers when it is configured and does not notice that its
 * input clock has changed, so the rate of a clock changes only before the devices behind it start (the clock hook of the
 * board, kw/board_clock.h), by the driver of the one device that it feeds, or while they are suspended.
 *
 * All calls may be made in any context (boot, thread, interrupt, with interrupts masked or a spinlock held). None of them
 * blocks; a controller may busy-wait for a bounded time. */
#ifndef KW_DRIVERS_CLOCK_H
#define KW_DRIVERS_CLOCK_H

#include <kw/device.h>
#include <kw/linker.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Operations of a clock controller. `id` is the number of the clock at this controller, the cell of a reference
 * clocks = <&controller id>. The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are
 * appended. */
struct kw_clock_ops {
    /* Switches the clock on, the clocks it depends on first. Counted: n enables need n disables. */
    int      (*enable)(const struct kw_device *dev, uint32_t id);
    /* Takes back one enable; the clock stops at the last one. A clock that the chip cannot run without keeps the enable
     * that the controller has made for it at start: neither it nor what it depends on ever stops. KW_EINVAL for a clock
     * that runs only because clocks behind it are on: their enables are not its own. */
    int      (*disable)(const struct kw_device *dev, uint32_t id);
    /* Present rate in Hz, read from the hardware. 0: unknown, no such clock, or the controller is not ready. */
    uint32_t (*get_rate)(const struct kw_device *dev, uint32_t id);
    /* Optional. Programs the clock's own divider to the highest rate that is not above hz; no other clock is touched. */
    int      (*set_rate)(const struct kw_device *dev, uint32_t id, uint32_t hz);
};
_Static_assert(sizeof(struct kw_clock_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/* ---- the controller: device and clock number ------------------------------------------------------ */
/* `dev`: a device of class clock; `id`: number of the clock at it. Loadable modules: kw_clkdev_get_rate() is for every
 * module (export group clock), the other three are for drivers (clock_drv), because nobody takes back the enable of a
 * program that is killed. The user of a controller that a loadable driver serves calls kw_dev_get() before its first
 * call. */

/* Switches the clock on. Every enable needs one disable.
 * KW_OK; KW_EINVAL: no such clock; KW_ENODEV: the controller is not ready; KW_EBUSY: it, or a clock it depends on, has
 * 255 enables; KW_ETIMEOUT: it did not start. On an error nothing has changed. Any context. */
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id);

/* Takes back one enable; the last one stops the clock.
 * KW_OK; KW_EINVAL: no such clock, or nobody has enabled this very clock: it is off, it runs only for clocks that depend on
 * it, or only the controller's own enable of a clock is left that the chip cannot run without; KW_ENODEV: the controller is
 * not ready. On an error nothing has changed. Any context. */
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id);

/* Returns the present rate in Hz, as the registers say; a clock that is off reports the rate it would have. 0: unknown, no
 * such clock, or the controller is not ready. Any context. */
KW_THIN uint32_t kw_clkdev_get_rate(const struct kw_device *dev, uint32_t id);

/* Sets the clock's own divider to the highest rate that is not above `hz` (0xFFFFFFFF: as fast as possible). Rules for the
 * devices behind the clock: at the top of this file.
 * KW_OK; KW_EINVAL: no such clock, hz is 0 or below the lowest rate, or the rate of its input is unknown; KW_ENOTSUP: the
 * clock has no divider, or the controller sets no rates; KW_ENODEV: the controller is not ready. Any context. */
KW_THIN int kw_clkdev_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz);

#ifndef KW_MODULE_BUILD
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->enable(dev, id);
}
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->disable(dev, id);
}
KW_THIN uint32_t kw_clkdev_get_rate(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->get_rate(dev, id);
}
KW_THIN int kw_clkdev_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz)
{
    const struct kw_clock_ops *ops = KW_API(dev, struct kw_clock_ops);

    return ops->set_rate != NULL ? ops->set_rate(dev, id, hz) : KW_ENOTSUP;
}
#endif

/* ---- the clock input of a device: a reference from the devicetree --------------------------------- */
/* clk->dev == NULL is a fixed clock: it always runs, and clk->id is its rate in Hz (0: the device has no clock). */

/* Switches the clock on (counted). KW_OK, always for a fixed clock; else as kw_clkdev_enable(). Any context. */
static inline int kw_clk_enable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_enable(clk->dev, clk->id);
}

/* Takes back one kw_clk_enable(). KW_OK, always for a fixed clock; else as kw_clkdev_disable(). Any context. */
static inline int kw_clk_disable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_disable(clk->dev, clk->id);
}

/* Returns the present rate in Hz; 0: unknown, or the device has no clock. Any context. */
static inline uint32_t kw_clk_get_rate(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? clk->id : kw_clkdev_get_rate(clk->dev, clk->id);
}

/* Sets the highest rate that is not above `hz`. A fixed clock: KW_OK if hz is its rate, else KW_ENOTSUP. Every other one:
 * as kw_clkdev_set_rate(). Any context. */
static inline int kw_clk_set_rate(const struct kw_clk_ref *clk, uint32_t hz)
{
    if (clk->dev == NULL)
        return hz == clk->id ? KW_OK : KW_ENOTSUP;
    return kw_clkdev_set_rate(clk->dev, clk->id, hz);
}

/* ---- drivers in loadable modules ------------------------------------------------------------------ */
#if KW_CFG_DRIVER_MODULES
/* What a loadable driver of a clock controller calls instead of kw_driver_register(), whose arguments, results and context
 * it has. Thread. */
int kw_clock_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_CLOCK_H */
