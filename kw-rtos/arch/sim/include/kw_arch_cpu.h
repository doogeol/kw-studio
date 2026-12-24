/* kw-rtos: host simulation (POSIX threads) half of kw/kw_arch.h, which includes it.
 *
 * Every kw thread is a host thread; a "core" is a slot that lets exactly one of them run. The kernel
 * runs unmodified and truly in parallel, so races between cores are exercised.
 * Differences from hardware: a pended switch or interrupt is taken where the running thread unmasks
 * (at its next kernel call), not at any instruction; a handler excludes the MASKED sections of the
 * thread on its core, but not its unmasked code, which goes on in parallel. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#define KW_ARCH_STACK_ALIGN      4
#define KW_ARCH_STACK_MIN_WORDS  32
#define KW_ARCH_CACHE_LINE       0
#define KW_ARCH_BUSY_CYCLES_MIN  1

#ifndef __ASSEMBLER__
#define KW_ARCH_KEY_UNMASKED(key) ((key) == 0u)

kw_key_t kw_arch_irq_save(void);
void     kw_arch_irq_restore(kw_key_t key);
uint32_t kw_sim_core(void);                     /* the core that the calling host thread acts for */
#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
#define kw_arch_core_id() kw_sim_core()
void     kw_arch_ipi(uint32_t core);
#endif
int      kw_arch_in_isr(void);
void     kw_arch_pend_switch(void);
void     kw_arch_cpu_relax(void);
uint32_t kw_arch_cycles_local(void);            /* host microseconds */
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles; }
/* The simulation takes pending interrupts only where a thread unmasks. Paths that never mask (lock-free ones) call
 * this instead, so that a simulated thread can still be preempted there. */
#define KW_ARCH_POLL() kw_arch_irq_restore(kw_arch_irq_save())

/* A plain access of the target is a relaxed one here, so a missing kw_smp_mb() can be seen on a weakly ordered
 * host. The barrier is real with one core too: a handler is another host thread. */
#define kw_arch_load(p)     __atomic_load_n((p), __ATOMIC_RELAXED)
#define kw_arch_store(p, v) __atomic_store_n((p), (v), __ATOMIC_RELAXED)
#ifdef KW_SIM_NO_BARRIER                        /* negative control of the test suite */
#define kw_arch_mb()        kw_barrier()
#else
#define kw_arch_mb()        __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif
#define KW_ARCH_MB_ALWAYS   1           /* kw_smp_mb() is kw_arch_mb() with one core, too */

static inline void kw_arch_dcache_clean(const void *addr, uint32_t len) { (void)addr; (void)len; }
static inline void kw_arch_dcache_invalidate(void *addr, uint32_t len) { (void)addr; (void)len; }
/* After code was written: no core executes stale instructions of the range. Weak and empty here; the test of a
 * loader may replace it to see the calls. Thread context. */
void     kw_arch_code_sync(const void *addr, uint32_t len);

/* Weak: no ROM starts the simulated chip again, so the program ends as a failure. The test of a caller replaces it and
 * leaves with longjmp(). */
void     kw_arch_reset(void) __attribute__((noreturn));

/* Tickless: a virtual clock shared by all simulated cores. */
uint64_t kw_arch_clock_ticks(void);
void     kw_arch_alarm_set(uint64_t tick);
void     kw_arch_clock_skip(uint32_t ticks);

#include <kw_soc.h>                     /* the lock cell and the control of the simulation (kw_sim.h) */
#endif /* !__ASSEMBLER__ */
#endif /* KW_ARCH_CPU_H */
