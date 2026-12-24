/* What the two suites of class spmi share: the simulated bus with its slaves, and the cases that hold on the kernel
 * stand-in (test_spmi.c) and on the real kernel (test_spmi_kernel.c). */
#ifndef SPMI_WORLD_H
#define SPMI_WORLD_H

#include <stdio.h>
#include <string.h>
#include <kw/drivers/spmi.h>
#include "devicetree_generated.h"
#include "../i2c/simclk.h"
#include "spmi/xspmi.h"
#include "xspmi_model.h"
#include "kw_sim_bus.h"

#ifdef SPMI_ON_KERNEL
#include "kw_test_pool.h"
#else
extern int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#endif

#define BUS     ((const struct kw_device *)&kw_dev_spmi0)

extern struct xspmi_model hw;
extern struct spmi_bus_model wires;
extern struct spmi_slave *s3, *s5, *s6, *s7;    /* numbers 3 and 7: version 2.0, in group 9; 5 and 6: version 1.0 */
extern uint32_t clockless;                      /* register accesses of spmi0 while its clock was off */

static inline struct xspmi_data *spmi0_data(void) { return kw_dev_spmi0.data; }

/* Power-on state of the bus and its slaves. Nothing else runs. */
void world_power_on(void);
/* The sequences since the last call as text: per sequence the command byte, "/" and the number of the slave, "g" for a
 * group, "@" and the address if it has one. */
const char *world_trace(void);

/* Runs the cases that both suites have. Device spmi0 is ready. */
void spmi_cases(void);

#endif /* SPMI_WORLD_H */
