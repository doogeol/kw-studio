/* The cases of class clock and driver clk_reg that need no second thread. Two programs run them: test_clock.c on the
 * stand-in of the kernel, test_clock_kernel.c on the kernel. The devices are those of clock.overlay.dts. */
#ifndef CLOCK_CASES_H
#define CLOCK_CASES_H

#include "kw_test.h"
#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include <kw/drivers/clock.h>
#include <kw/reg.h>
#include "devicetree_generated.h"
#include "kw_sim_bus.h"

extern struct clk_reg_model m0, m1, m2;         /* the registers of clk0, clk1, clk2 */

/* Registers and gates of clock.overlay.dts. */
#define BUS_DIV     0x04u
#define SPI_MUX_DIV 0x08u                       /* clock 3: divider [2:0], mux [4]; clock 8: gate [8] */
#define MUX_INPUT   0x10u                       /* the mux of clock 3 on the input */
#define DIV4        0x0Cu                       /* clock 4: divider [11:8] */
#define GATES       0x10u                       /* clocks 1, 3, 6 */
#define GATES_LOW   0x14u                       /* clock 2 */
#define GATES_32K   0x18u                       /* clock 7 */

#define COUNT(dev, id)  (((const struct clk_reg_data *)(dev)->data)->count[id])
#define ROW(dev)        ((const struct clk_reg_cfg *)(dev)->cfg)

/* Power-on state of the chip and of all devices; then the devices are probed. user_on: the test devices switch their clocks
 * on. Returns what kw_dev_init() returns. Thread; the program defines platform_reset() and platform_start(). */
int world_reset(int user_on);
void platform_reset(void);                      /* the bus is empty afterwards, or the regions are still there */
void platform_start(void);                      /* from now on interrupts are taken */
extern int regions_mapped;                      /* platform_reset() clears it when it has emptied the bus */

void test_probe(void);
void test_enable_counts(void);
void test_active_low(void);
void test_parents_first(void);
void test_shared_parent(void);
void test_critical_behind_shared_gate(void);
void test_stray_disable(void);
void test_rates(void);
void test_set_rate(void);
void test_missing_clocks(void);
void test_count_limit(void);
void test_fixed_clock(void);
void test_second_input(void);
void test_controller_behind_controller(void);
void test_resume(void);
void test_not_ready(void);
void test_masked(void);
void test_handler_everywhere(void);
void test_dead_and_frozen(void);
void test_bad_tables(void);
void test_chains(void);

/* All of them, for KW_TESTS_BEGIN. */
#define CLOCK_CASES \
    KW_TEST(test_probe) KW_TEST(test_enable_counts) KW_TEST(test_active_low) KW_TEST(test_parents_first) \
    KW_TEST(test_shared_parent) KW_TEST(test_critical_behind_shared_gate) KW_TEST(test_stray_disable) \
    KW_TEST(test_rates) KW_TEST(test_set_rate) \
    KW_TEST(test_missing_clocks) KW_TEST(test_count_limit) KW_TEST(test_fixed_clock) KW_TEST(test_second_input) \
    KW_TEST(test_controller_behind_controller) KW_TEST(test_resume) KW_TEST(test_not_ready) KW_TEST(test_masked) \
    KW_TEST(test_handler_everywhere) KW_TEST(test_dead_and_frozen) KW_TEST(test_bad_tables) KW_TEST(test_chains)

#endif /* CLOCK_CASES_H */
