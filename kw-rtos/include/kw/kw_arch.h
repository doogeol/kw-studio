/* kw-rtos: the contract between the kernel and the architecture layer. For kernel code, architecture code,
 * driver core and tests; applications use kw/kw.h, drivers kw/drv_arch.h. The main() of a firmware takes one function
 * from here: kw_arch_start_secondaries().
 *
 * One half are the functions declared here. The other half are macros or inline functions of kw_arch_cpu.h, which
 * comes from arch/<arch>/include/ of the architecture in the build:
 *
 *   kw_key_t kw_arch_irq_save(void)          Masks every interrupt that may call a kw_ function, on this core only.
 *                                            Returns the former state. Nests. Any context.
 *   void kw_arch_irq_restore(kw_key_t key)   Puts the state back. If that unmasks in a thread and a switch is pended
 *                                            on this core, the switch is taken before the caller's next instruction,
 *                                            all registers preserved. No spinlock may be held. Any context.
 *   KW_ARCH_KEY_UNMASKED(key)                Non-zero if interrupts were enabled before the matching save.
 *   uint32_t kw_arch_core_id(void)           Number of the calling core, 0 .. KW_CFG_NUM_CORES - 1. Masked.
 *   int kw_arch_in_isr(void)                 Non-zero in every interrupt handler, also inside kw_sched_swap().
 *   void kw_arch_pend_switch(void)           Latches a request to switch threads on this core. Never lost, may be
 *                                            repeated, legal at boot. Masked; the kernel lock may be held.
 *   void kw_arch_ipi(uint32_t core)          `core` (online, not the caller) runs kw_ipi_isr() at some later time.
 *                                            Latched. Masked; the kernel lock may be held. Several cores only.
 *   void kw_arch_cpu_relax(void)             Body of a loop that waits for another core. Any context.
 *   void kw_arch_mb(void)                    Orders every earlier load and store of this core before every later one,
 *                                            as other cores, bus masters and device registers see them. Any context.
 *   kw_arch_load(p), kw_arch_store(p, v)     Exactly one 32-bit access, without ordering. Any context.
 *   void kw_arch_dcache_clean(const void *a, uint32_t n)
 *                                            Writes cached data of the range to memory, before a device reads it. Any
 *                                            context. `a`, `n`: multiples of KW_ARCH_CACHE_LINE, here and below.
 *   void kw_arch_dcache_invalidate(void *a, uint32_t n)
 *                                            Forgets cached data of the range, before and after a device writes it.
 *                                            Any context.
 *   void kw_arch_code_sync(const void *a, uint32_t n)
 *                                            After code was written: on return no core executes stale instructions of
 *                                            the range. Thread context.
 *   void kw_arch_reset(void)                 Asks the chip for a reset of all cores; what the calling core has written
 *                                            is in memory before, with a data cache as well. Does not
 *                                            sync storage: kw_boot_reset(). Does not return. Any context.
 *   uint32_t kw_arch_cycles_local(void)      Free-running counter of this core, or the constant 0. Masked.
 *   uint64_t kw_arch_cycles_to_us(uint64_t)  Such cycles in microseconds. Any context.
 *   KW_ARCH_POLL()                           Simulation: a point of a path that never masks where the thread may be
 *                                            preempted. Else nothing. Thread context.
 *   KW_ARCH_SWITCH_HOOK(next)                Optional. Called when a core switches to thread `next`, with the kernel
 *                                            lock held.
 *   with KW_CFG_TICKLESS:
 *   uint64_t kw_arch_clock_ticks(void)       Ticks since boot, the same on all cores, never backwards. Any context.
 *   void kw_arch_alarm_set(uint64_t tick)    One alarm for the system at that tick: its handler calls kw_alarm_isr()
 *                                            and wakes a sleeping core. All ones: none. A past tick: at once. Kernel
 *                                            lock held, any core.
 *   void kw_arch_clock_skip(uint32_t ticks)  Test hook: moves a simulated clock on. Nothing on hardware.
 *
 *   KW_ARCH_STACK_ALIGN        Alignment of a thread stack, bytes.
 *   KW_ARCH_STACK_MIN_WORDS    Smallest thread stack, in words of 4 bytes.
 *   KW_ARCH_STACK_BASE_ALIGN   Alignment of the bottom of a stack, bytes, with which the stack guard takes the least of it. A
 *                              stack with another alignment works, too. Default 8.
 *   KW_ARCH_STACK_GUARD_END    Bytes from the bottom of a stack to the end of its guard, at most. Default 64.
 *   KW_ARCH_CACHE_LINE         Line of the data cache in bytes, 0 when no data cache is in use.
 *   KW_ARCH_BUSY_CYCLES_MIN    Lower bound of the cycles of one turn of kw_arch_busy_wait().
 *
 * What a chip differs in is not here either: soc/<soc>/kw_soc.h, found as <kw_soc.h>, from assembly too, defines these
 * hooks as macros, so that a derived chip can #undef one. An architecture asks only for those it needs.
 *
 *   kw_soc_core_id()                         Number of the calling core, uint32_t. Several cores. Any context.
 *   kw_soc_ipi_send(core)                    Latches the line of the inter-processor interrupt (devicetree node "ipi") of
 *                                            another core. Several cores. Masked; the kernel lock may be held.
 *   kw_soc_ipi_ack()                         Clears the caller's line at its source. May be empty. Interrupt.
 *   kw_soc_synclock_try(cell, core)          KW_ATOMIC_SYNCLOCK: one bounded attempt to own the lock cell; non-zero only if
 *   kw_soc_synclock_release(cell, core)      this call made `core` the owner. The second one gives it back. Masked.
 *   KW_SOC_HAS_GLOBAL_MONITOR                Defined if LDREX and STREX, on RISC-V LR/SC and AMO, work between cores
 *                                            (KW_ATOMIC_NATIVE).
 *   KW_SOC_HAS_MPU                           Defined if the cores were built with an MPU (Arm, KW_CFG_MPU_STACK_GUARD).
 *   KW_SOC_HAS_SHARED_COUNTER                Defined if there is a counter that all cores share (Arm, KW_CFG_TICKLESS). Then
 *   kw_soc_clock_ticks()                     has the contract of kw_arch_clock_ticks()
 *   kw_soc_alarm_set(tick)                   and this one that of kw_arch_alarm_set().
 *   kw_soc_clock_start()                     Optional: starts a counter that does not run by itself, or a tick that is not the
 *                                            timer of the CPU. kw_kernel_start() calls it once, on core 0, before any core
 *                                            schedules, with KW_CFG_TICKLESS or KW_CFG_TICK_FROM_SYSTIMER. kw/systimer.h has
 *                                            all three on top of a timer device. Boot, masked.
 *   kw_soc_core_init()                       Optional: register writes that an erratum needs on every core. Boot, every core,
 *                                            before its first interrupt.
 *
 * arch/arm/include/kw_arch_cpu.h names two more, for chips whose core number or whose errata need them;
 * arch/riscv/include/kw_arch_cpu.h describes those of a RISC-V, which takes its core number and its inter-processor
 * interrupt from standard registers.
 *
 * soc/<soc>/kw_soc_asm.inc, found as <kw_soc_asm.inc>, defines the assembler macro
 *   kw_soc_core_id_asm rd, rtmp              rd = number of the calling core before it has a stack; changes these two
 *                                            registers only.
 *
 * "Masked" is a stretch of code between kw_arch_irq_save() and kw_arch_irq_restore(), or an interrupt handler.
 * "Boot" is the time before kw_arch_start() on that core; the kernel treats it as masked.
 *
 * Rules for every port and every caller:
 *  1. The switch handler is the least urgent handler of its core and preempts none. After kw_sched_swap() has
 *     returned it does not touch the stack or the control block of the outgoing thread.
 *  2. The tick handler and the switch handler of one core never interrupt each other.
 *  3. A handler that the kernel mask cannot block calls no kw_ function, atomic operations included.
 *  4. NMI and fault handlers take no lock before the fault has been found recoverable.
 *  5. The inter-processor interrupt is the least urgent external interrupt.
 *  6. After kw_arch_irq_disable() and kw_arch_irq_sync() no handler of that line runs on any core.
 *  7. A secondary core touches no kernel object before kw_arch_start().
 *  8. The handler of the inter-processor interrupt acknowledges the hardware, then a barrier, then looks at what was
 *     asked.
 *  9. An inter-processor interrupt has no bound on its delay. A core that needs a switch of its own pends it itself.
 * 10. No core schedules a thread before core 0 is online.
 *
 * Assembly files include this header, too: they see the constants only. */
#ifndef KW_ARCH_H
#define KW_ARCH_H

#include <kw/kw_config.h>
#include <kw/cpu_kind.h>

/* Lines of the interrupt controller this image has vectors for. Needs the facts of a devicetree. */
#if defined(KW_DT_IPI_IRQ) && KW_CFG_NUM_CORES > 1 && KW_DT_IPI_IRQ >= KW_DT_NUM_IRQS
#define KW_ARCH_NUM_IRQS (KW_DT_IPI_IRQ + 1)
#else
#define KW_ARCH_NUM_IRQS KW_DT_NUM_IRQS
#endif

#ifndef __ASSEMBLER__
#include <stdint.h>
struct kw_thread;
struct kw_fault_info;

/* State of the interrupt mask as kw_arch_irq_save() returns it. Opaque: only kw_arch_irq_restore() and
 * KW_ARCH_KEY_UNMASKED() know what it means. */
typedef uint32_t kw_key_t;

/* The compiler moves no memory access across it. It costs no instruction and orders nothing for another core or a
 * device: that is kw_arch_mb(). Any context. */
#ifndef kw_barrier
#define kw_barrier() __asm__ volatile("" : : : "memory")
#endif
#endif

#include "kw_arch_cpu.h"                /* the inline half and the constants; needs kw_key_t */

#ifndef __ASSEMBLER__
#include <kw/linker.h>                  /* KW_ARCH_SHARED_DATA, KW_NOINIT, KW_USED */

#ifndef KW_ARCH_STACK_BASE_ALIGN
#define KW_ARCH_STACK_BASE_ALIGN 8
#endif
#ifndef KW_ARCH_STACK_GUARD_END
#define KW_ARCH_STACK_GUARD_END 64
#endif
#ifndef KW_ARCH_POLL
#define KW_ARCH_POLL() ((void)0)
#endif

/* ---- implemented by every architecture ---------------------------------------------------------- */

/* Waits for an interrupt; may return early. Tickless: this core's periodic tick stops meanwhile, and with
 * KW_CFG_LOG_LEVEL > 0 it calls kw_log_kick() after it has masked interrupts and before it sleeps. Idle thread only,
 * unmasked. */
void     kw_arch_idle(void);
/* Spins for at least `us` microseconds. `us` times the core clock in MHz must fit 32 bits. Any context. */
void     kw_arch_busy_wait(uint32_t us);
/* Microseconds since boot. Takes no kernel lock. Any context. */
uint64_t kw_arch_time_us(void);
/* Builds the first context of a thread: it starts in kw_thread_trampoline(t) with interrupts enabled. `stack_top`: one
 * past the last word of the stack, a multiple of KW_ARCH_STACK_ALIGN. Returns the value for t->sp. Thread or
 * interrupt. */
void    *kw_arch_stack_init(struct kw_thread *t, void *stack_top);
/* Turns the calling context into the idle thread of this core: starts the tick, sets the interrupt priorities, unmasks
 * and calls kw_idle_loop(). Boot, masked, with a switch pended and the kernel lock released. Does not return. */
void     kw_arch_start(struct kw_thread *idle) __attribute__((noreturn));
/* Takes over the other cores of the image, 1 .. KW_CFG_NUM_CORES - 1, and sends them into kw_kernel_start(), where they
 * wait for core 0. With KW_CFG_BOOT only those below kw_boot_cores() are asked: no other core waits at a gate, and without
 * an information block none does. Returns a mask of the cores that answered; bit 0, the caller, is always set. A core that
 * does not answer within KW_CFG_SMP_START_POLLS looks is left out; if KW_CFG_TICK_CORE or KW_CFG_IRQ_CORE is missing, the
 * call ends in kw_fatal_hook(5). Cores that the image is not built for stay parked. Boot, core 0, after kw_kernel_init()
 * and before kw_kernel_start(). */
#if KW_CFG_NUM_CORES > 1
uint32_t kw_arch_start_secondaries(void);
#else
static inline uint32_t kw_arch_start_secondaries(void) { return 1u; }
#endif

/* Sets the priority of a line of the interrupt controller, then enables it, on core KW_CFG_IRQ_CORE. `prio`: level as
 * in the devicetree, 0 is the most urgent. KW_OK, or KW_EINVAL: no such line, the line of the inter-processor
 * interrupt, a level that this chip does not have or that the kernel cannot mask, on Arm with several cores one less
 * urgent than the inter-processor interrupt, or an interrupt core that is not online (at boot: every core but 0). Thread
 * or boot. */
int      kw_arch_irq_enable(uint32_t line, uint32_t prio);
/* Masks a line. In effect on return on the interrupt core; from another core at the latest when kw_arch_irq_sync()
 * returns. Enable the line again only after that. Any context. */
void     kw_arch_irq_disable(uint32_t line);
/* After kw_arch_irq_disable(line): returns when no handler of the line runs or can start on any core. Thread or
 * boot. */
void     kw_arch_irq_sync(uint32_t line);
/* Asks for one run of the handler of a line, as if the device had raised a request; while the line is off or masked it waits.
 * Requests made before the handler has started count as one. No effect on RISC-V. Any context. */
void     kw_arch_irq_pend(uint32_t line);

/* The data address that a fault was about. Returns 1 and sets *addr, or 0 if the hardware has not reported one. Any
 * context. */
int      kw_arch_fault_data_addr(const struct kw_fault_info *f, uint32_t *addr);

#if KW_CFG_ATOMIC_SELFTEST
/* Core 0 and the core that it has just released add to one word at the same time; a wrong sum ends in kw_fatal_hook(5)
 * on core 0, the only judge. `my_bit`: 1 on core 0, 2 on the other core. Boot (arch/common/kw_smp_start.c). */
void     kw_arch_atomic_selftest(uint32_t my_bit);
#endif

/* ---- implemented by soc/<soc>/soc_*.c, one per file (the inline hooks are in kw_soc.h) ---------- */
/* First code of the chip, before main(): .data and .bss are ready, the vectors are installed, kw_boot_info() answers. The
 * place to read the silicon revision for errata that are chosen at run time. The clock hook of the board
 * (kw/board_clock.h) runs after it. Boot, core 0. Weak and empty when the chip needs none. */
void     kw_soc_early_init(void);
/* Takes a core out of reset. Boot, core 0. Weak and empty when the cores start by themselves. */
void     kw_soc_core_release(uint32_t core);
/* Makes `table` the vector table at address 0. Boot. KW_VECTOR_REMAP only. */
void     kw_soc_vector_remap(const void *table);

/* ---- used by the architecture ------------------------------------------------------------------- */
/* Picks the next thread of this core. `sp`: saved context of the running thread. Returns the context to load. Switch
 * handler only. */
void *kw_sched_swap(void *sp);
/* First function of every thread: runs its entry and ends the thread when that returns. */
void  kw_thread_trampoline(struct kw_thread *t);
/* What an idle thread runs. Does not return. */
void  kw_idle_loop(void);
/* Tick interrupt of this core. */
void  kw_tick_isr(void);
/* Inter-processor interrupt of this core, after the hardware has been acknowledged. */
void  kw_ipi_isr(void);
/* The alarm of kw_arch_alarm_set() went off. Interrupt, any one core. */
void  kw_alarm_isr(void);
/* Interrupt of a device line: calls the handler of its driver (drivers/core). Interrupt, core KW_CFG_IRQ_CORE. */
void  kw_irq_dispatch(uint32_t line);
/* Every core enters the kernel here and does not come back. Boot. */
void  kw_kernel_start(void);
/* Something from which the kernel cannot go on; the application may replace it (kw/kw.h lists the codes). */
void  kw_fatal_hook(int code, struct kw_thread *thread);
#endif /* !__ASSEMBLER__ */
#endif /* KW_ARCH_H */
