/* kw-rtos port: host simulation (POSIX threads).
 *
 * Every kw thread is a pthread; a "core" is a slot that lets exactly one of
 * them run. The real kernel code (scheduler, lock, sync objects) runs
 * unmodified, truly in parallel on host CPUs, so SMP races are exercised.
 *
 * Difference from hardware: a pended context switch is taken at the next
 * kernel call of the running thread, not at an arbitrary instruction. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#include <stdint.h>
#include "kw/kw_config.h"

struct kw_thread;
typedef int kw_key_t;

kw_key_t kw_arch_irq_save(void);
void kw_arch_irq_restore(kw_key_t key);
uint32_t kw_arch_core_id(void);
int kw_arch_in_isr(void);
void kw_arch_pend_switch(void);
void kw_arch_ipi(uint32_t core);
void kw_arch_cpu_relax(void);
void kw_arch_idle(void);
void kw_arch_busy_wait(uint32_t usec);
/* The simulation takes pending interrupts only where kernel code unmasks
 * them. Kernel paths that never mask (lock-free ones) call this instead, so
 * that a simulated thread can still be preempted there. Hardware ports do
 * not define it: real interrupts need no such hint. */
#define KW_ARCH_POLL() kw_arch_irq_restore(kw_arch_irq_save())
uint32_t kw_arch_cycles_local(void);            /* host microseconds */
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles; }
uint64_t kw_arch_time_us(void);
/* Tickless: a virtual clock shared by all simulated cores. */
uint64_t kw_arch_clock_ticks(void);
void kw_arch_alarm_set(uint64_t tick);
void kw_arch_clock_skip(uint32_t ticks);
void *kw_arch_stack_init(struct kw_thread *t, void *stack_top);
void kw_arch_start(struct kw_thread *idle);

/* ---- simulation control (tests only) ----------------------------------- */
/* Launch `ncores` host threads that each call kw_kernel_start(). */
void kw_sim_boot(uint32_t ncores);
/* Deliver one tick interrupt to every online core. */
void kw_sim_tick(void);
/* Start a host thread that calls kw_sim_tick() every `usec` microseconds. */
void kw_sim_start_ticker(uint32_t usec);
/* Run fn(arg) as an interrupt handler on `core`. */
void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg);

#endif /* KW_ARCH_CPU_H */
