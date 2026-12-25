/* Driver "clk_reg": clocks that are described by register fields (dts/bindings/clock/clk_reg.json). */
#ifndef CLK_REG_H
#define CLK_REG_H

#include <kw/drv_os.h>
#include <kw/dtcfg/clk_reg.h>

/* Values of the row members of struct clk_reg_clocks_row, as the binding describes them. */
#define CLK_REG_NO_REG      0xFFFFu     /* *_reg: the clock has no such part */
#define CLK_REG_PARENT_IN0  255u        /* parent*: input clock 0 of the controller; other values: number of a clock */
#define CLK_REG_PARENT_IN1  254u        /* parent*: input clock 1 */
#define CLK_REG_NO_SELECT   255u        /* mux_sel: the mux stays as it is */

/* Clocks of the largest controller of this image. The header of the image says how many; a driver that is built as a
 * module serves images with other tables, so probe() refuses a larger one. */
#ifndef CLK_REG_CLOCKS_MAX
#define CLK_REG_CLOCKS_MAX  64u
#endif
_Static_assert(CLK_REG_CLOCKS_MAX <= CLK_REG_PARENT_IN1, "kw,reg-clocks: the clocks of a controller have the numbers 0 to 253");

struct clk_reg_data {
    kw_drv_spin_t lock;                 /* the registers and the counts */
    uint8_t count[CLK_REG_CLOCKS_MAX];  /* enables of the clock and of all clocks behind it */
    uint8_t own[CLK_REG_CLOCKS_MAX];    /* those that callers have made for this very clock: only they can be taken back */
};

/* Brings the hardware up for probe() and resume(): sets the muxes that the devicetree selects, opens the gates of every
 * clock with a count, and enables the critical clocks that have none yet. Can be repeated.
 * KW_OK, or the error of the enable of a critical clock: the critical clocks before it stay on. Boot or thread, while
 * nobody else uses the controller. */
int clk_reg_hw_init(const struct kw_device *dev);

#endif /* CLK_REG_H */
