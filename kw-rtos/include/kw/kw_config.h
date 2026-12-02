/* kw-rtos default configuration.
 * Override any value with -DKW_CFG_xxx=... or by defining KW_USER_CONFIG to a
 * header name (e.g. -DKW_USER_CONFIG='"my_kw_config.h"'). */
#ifndef KW_CONFIG_H
#define KW_CONFIG_H

#ifdef KW_USER_CONFIG
#include KW_USER_CONFIG
#endif

/* Number of CPU cores managed by the kernel (1..32). */
#ifndef KW_CFG_NUM_CORES
#define KW_CFG_NUM_CORES 16
#endif

/* Number of thread priority levels (1..32). 0 is the highest priority. */
#ifndef KW_CFG_PRIO_LEVELS
#define KW_CFG_PRIO_LEVELS 32
#endif

/* Kernel tick frequency. */
#ifndef KW_CFG_TICK_HZ
#define KW_CFG_TICK_HZ 1000
#endif

/* Core whose tick interrupt advances kernel time and runs timeouts/timers. */
#ifndef KW_CFG_TICK_CORE
#define KW_CFG_TICK_CORE 0
#endif

/* Round-robin time slice in ticks for threads of equal priority. 0 disables. */
#ifndef KW_CFG_TIME_SLICE_TICKS
#define KW_CFG_TIME_SLICE_TICKS 10
#endif

/* Tickless idle. 0: every core takes a periodic tick; the tick core keeps
 * time. 1: time comes from a clock shared by all cores, idle cores stop
 * their tick, and a one-shot alarm wakes the system for the next timeout.
 * Needs kw_port_clock_ticks() and kw_port_alarm_set() from the port (on
 * ARM: kw_board_clock_cycles() and kw_board_alarm_set() from the board). */
#ifndef KW_CFG_TICKLESS
#define KW_CFG_TICKLESS 0
#endif

/* Frequency of the board's shared clock (ARM port, tickless only). */
#ifndef KW_CFG_CLOCK_HZ
#define KW_CFG_CLOCK_HZ 1000000u
#endif

/* ARM port: protect the lowest 32 bytes of every thread stack with the MPU
 * so that an overflow faults at once. Needs an MPU with a free region 0. */
#ifndef KW_CFG_MPU_STACK_GUARD
#define KW_CFG_MPU_STACK_GUARD 0
#endif

/* Count kernel lock acquisitions in kw_lock_stat (tests, tuning). */
#ifndef KW_CFG_LOCK_STATS
#define KW_CFG_LOCK_STATS 0
#endif

/* Core clock feeding SysTick (ARM port only). */
#ifndef KW_CFG_CPU_HZ
#define KW_CFG_CPU_HZ 100000000u
#endif

/* Idle thread stack size in bytes, per core (ARM port only). */
#ifndef KW_CFG_IDLE_STACK_SIZE
#define KW_CFG_IDLE_STACK_SIZE 512
#endif

/* ARM port: 0 = mask interrupts with PRIMASK (all interrupts).
 * Non-zero = mask with BASEPRI at this raw priority value; interrupts with a
 * higher urgency are never masked but must not call any kw_ API. The value
 * must be representable by the priority bits the SoC implements. */
#ifndef KW_CFG_KERNEL_IRQ_PRIO
#define KW_CFG_KERNEL_IRQ_PRIO 0
#endif

/* Framework: highest signal number + 1 usable with publish/subscribe. */
#ifndef KW_CFG_FW_MAX_SIG
#define KW_CFG_FW_MAX_SIG 64
#endif

/* Framework: maximum number of event pools. */
#ifndef KW_CFG_FW_MAX_POOLS
#define KW_CFG_FW_MAX_POOLS 3
#endif

#if KW_CFG_NUM_CORES < 1 || KW_CFG_NUM_CORES > 32
#error "KW_CFG_NUM_CORES must be 1..32"
#endif
#if KW_CFG_PRIO_LEVELS < 1 || KW_CFG_PRIO_LEVELS > 32
#error "KW_CFG_PRIO_LEVELS must be 1..32"
#endif

#endif /* KW_CONFIG_H */
