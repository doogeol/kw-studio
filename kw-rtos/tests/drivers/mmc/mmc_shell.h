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
       SHELL_STUCK,                     /* every register reads what it read last, 0 if it was never read */
       SHELL_DEAD_LIVE,                 /* as SHELL_DEAD, but what masters the bus goes on, a step (one block) every 1.2 s */
       SHELL_RESET_LIVE };              /* as SHELL_STUCK, and it goes on likewise; a reset is never over: its bits read 1 */
/* In all faults writes go nowhere and the interrupt line is low; in the first two no time passes in the controller. Then
 * SHELL_OPEN again: it goes on where it was. Also from kw_sim_at_access(). */
void mmc_shell_set(int state);
/* The bits of the software resets: `mask` in the register of `width` bytes at off. At most two registers. Before the first fault,
 * and once. */
void mmc_shell_reset_bits(uint32_t off, uint32_t width, uint32_t mask);
/* In a controller that works: a reset bit that was written reads 1 for the next n reads of its register. 0: as the model says. */
void mmc_shell_slow_reset(uint32_t n);
/* on() == 0: the bus clock of the controller is off. It does not master the bus then, no time passes in it, and an access to a
 * register is a violation. NULL: it always runs. on() is called with the lock of the bus held. */
void mmc_shell_clocked(int (*on)(void));
/* Accesses of the processor to the controller so far, in every state. */
uint32_t mmc_shell_accesses(void);
/* 1: from now on every write of the processor to the controller is a violation: nothing may reach the device. 0: as before. */
void mmc_shell_quiet(int on);
/* A write to the model that the driver has not made. */
void mmc_shell_poke(uint32_t off, uint32_t width, uint32_t value);
/* The interrupt line rises n accesses to the controller later than the model says, or with the next step of time. 0: at once. */
void mmc_shell_irq_delay(uint32_t n);

#endif /* MMC_SHELL_H */
