/* A shell around the register model of a host controller: the bus reaches the model only through it. It does nothing until a test
 * says so: then the controller dies or gets stuck, or its interrupt arrives late. For test_mmc_sweep.c; <host>_suites.c puts it
 * around its model. */
#ifndef MMC_SHELL_H
#define MMC_SHELL_H

#include "kw_sim_bus.h"

/* The region to map in place of r. Once. */
struct kw_sim_region mmc_shell(const struct kw_sim_region *r);
/* The environment for the model, in place of &kw_sim_host_env. */
const struct kw_sim_env *mmc_shell_env(void);

enum { SHELL_OPEN,                      /* the controller works */
       SHELL_DEAD,                      /* every register reads 0 */
       SHELL_STUCK };                   /* every register reads what it read last, 0 if it was never read */
/* In both faults writes go nowhere, no time passes in the controller and its interrupt line is low. Then SHELL_OPEN again: it
 * goes on where it was. Also from kw_sim_at_access(). */
void mmc_shell_set(int state);
/* A write to the model that the driver has not made. */
void mmc_shell_poke(uint32_t off, uint32_t width, uint32_t value);
/* The interrupt line rises n accesses to the controller later than the model says, or with the next step of time. 0: at once. */
void mmc_shell_irq_delay(uint32_t n);

#endif /* MMC_SHELL_H */
