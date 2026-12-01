/* kw-rtos port: host simulation (POSIX threads).
 *
 * Every kw thread is a pthread; a "core" is a slot that lets exactly one of
 * them run. The real kernel code (scheduler, lock, sync objects) runs
 * unmodified, truly in parallel on host CPUs, so SMP races are exercised.
 *
 * Difference from hardware: a pended context switch is taken at the next
 * kernel call of the running thread, not at an arbitrary instruction. */
#ifndef KW_PORT_H
#define KW_PORT_H

#include <stdint.h>
#include "kw/kw_config.h"

struct kw_thread;
typedef int kw_key_t;

kw_key_t kw_port_irq_save(void);
void kw_port_irq_restore(kw_key_t key);
uint32_t kw_port_core_id(void);
int kw_port_in_isr(void);
void kw_port_pend_switch(void);
void kw_port_ipi(uint32_t core);
void kw_port_cpu_relax(void);
void kw_port_idle(void);
void kw_port_busy_wait(uint32_t usec);
void *kw_port_stack_init(struct kw_thread *t, void *stack_top);
void kw_port_start(struct kw_thread *idle);

/* ---- simulation control (tests only) ----------------------------------- */
/* Launch `ncores` host threads that each call kw_kernel_start(). */
void kw_sim_boot(uint32_t ncores);
/* Deliver one tick interrupt to every online core. */
void kw_sim_tick(void);
/* Start a host thread that calls kw_sim_tick() every `usec` microseconds. */
void kw_sim_start_ticker(uint32_t usec);
/* Run fn(arg) as an interrupt handler on `core`. */
void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg);

#endif /* KW_PORT_H */
