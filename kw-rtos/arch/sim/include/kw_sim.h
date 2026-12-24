/* kw-rtos host simulation: control of the simulated chip, for tests and models only. The chip has KW_CFG_NUM_CORES
 * cores; its registers, interrupt lines and time are in kw_sim_bus.h. */
#ifndef KW_SIM_H
#define KW_SIM_H

#include <stdint.h>

/* Starts the cores 0 .. `ncores` - 1: a host thread for each calls kw_kernel_start(). Returns when all are online. Once,
 * after kw_kernel_init(), from a host thread that is no kw thread. Until then that thread is core 0 at boot; it may have
 * sent the other cores ahead with kw_arch_start_secondaries(), as the main() of a firmware does. */
void kw_sim_boot(uint32_t ncores);
/* One tick interrupt on every core that takes ticks: advances the virtual time of the bus by one tick, then runs the
 * handlers one core after the other and takes the interrupt lines that are pending. Returns when all have returned. One
 * caller at a time. */
void kw_sim_tick(void);
/* Starts a host thread that calls kw_sim_tick() every `usec` microseconds of host time, for ever. */
void kw_sim_start_ticker(uint32_t usec);
/* Runs fn(arg) as an interrupt handler of `core`, on the calling host thread. Waits while that core has interrupts masked or
 * runs another handler, and keeps its thread out of masked sections while fn runs. fn has returned when this returns. Any host
 * thread, kw threads and handlers included; with interrupts masked only for the own core (else the program ends). */
void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg);

/* The lock cell behind the hooks of kw_soc.h: cell 0 is the only one. KW_CFG_SIM_SYNCLOCK_STYLE says how the hardware
 * answers. Interrupts masked, `core` = the calling core. The program ends when a core takes the cell twice (its interrupts were
 * not masked) or releases a cell that it does not own. */
/* One attempt. Returns 1 if this call made `core` the owner, else 0. */
int  kw_sim_synclock_try(uint32_t cell, uint32_t core);
/* Gives the cell back. */
void kw_sim_synclock_release(uint32_t cell, uint32_t core);

/* Prints `why` to stderr and aborts: the simulated software did what the hardware does not survive. */
void kw_sim_die(const char *why) __attribute__((noreturn));

#endif /* KW_SIM_H */
