/* kw-rtos configuration: THE option table. Every option is one "@kwopt" block; scripts/kwconf.py
 * reads the blocks, the compiler evaluates the defaults and the rules.
 *
 * CMake build: the values of an image come from <build>/images/<image>/kw_autoconf.h, which is
 * force-included into every translation unit and includes this file last.
 * Without CMake: override with -DKW_CFG_xxx=... or -DKW_USER_CONFIG='"my_config.h"'.
 *
 * This file is read by the C compiler, the assembler and the linker script template: comments and
 * preprocessor lines only, no C declarations. */
#ifndef KW_CONFIG_H
#define KW_CONFIG_H

#ifdef KW_USER_CONFIG
#include KW_USER_CONFIG
#endif

/* ==== kernel ==== */

/* @kwopt KW_CFG_NUM_CORES int 1..32
 * CPU cores the kernel is built for. Every core costs RAM (192 + 8 x KW_CFG_PRIO_LEVELS bytes, its
 * idle stack and its handler stack), whether the chip has it or not: each board sets its number. */
#ifndef KW_CFG_NUM_CORES
#define KW_CFG_NUM_CORES 16
#endif

/* @kwopt KW_CFG_PRIO_LEVELS int 4..32
 * Thread priority levels, 0 = most urgent. 8 bytes of RAM per level and core. */
#ifndef KW_CFG_PRIO_LEVELS
#define KW_CFG_PRIO_LEVELS 32
#endif

/* @kwopt KW_CFG_TICK_HZ int 1..100000
 * Kernel tick frequency, a divisor of 1000000. KW_MS() compiles it into modules. Cortex-M:
 * KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2..16777216, the periods that SysTick can count. */
#ifndef KW_CFG_TICK_HZ
#define KW_CFG_TICK_HZ 1000
#endif

/* @kwopt KW_CFG_TICK_CORE int 0..31
 * Core whose tick interrupt advances kernel time and runs timeouts and timers. */
#ifndef KW_CFG_TICK_CORE
#define KW_CFG_TICK_CORE 0
#endif

/* @kwopt KW_CFG_TIME_SLICE_TICKS int 0..65535
 * Round-robin time slice, in ticks, of threads of equal priority. 0: no time slicing, and no code
 * for it. */
#ifndef KW_CFG_TIME_SLICE_TICKS
#define KW_CFG_TIME_SLICE_TICKS 10
#endif

/* @kwopt KW_CFG_TICKLESS bool
 * Idle cores stop their tick; time comes from a clock that all cores share, and a one-shot alarm
 * wakes the system for the next timeout. On Arm the SoC must have such a clock (KW_SOC_HAS_SHARED_COUNTER). */
#ifndef KW_CFG_TICKLESS
#define KW_CFG_TICKLESS 0
#endif

/* @kwopt KW_CFG_LOCK_STATS bool
 * Count kernel lock acquisitions in kw_lock_stat (tests, tuning). */
#ifndef KW_CFG_LOCK_STATS
#define KW_CFG_LOCK_STATS 0
#endif

/* @kwopt KW_CFG_WORKQ bool
 * Work queues (component work). */
#ifndef KW_CFG_WORKQ
#define KW_CFG_WORKQ 1
#endif

/* @kwopt KW_CFG_SYS_WORKQ_STACK_SIZE int 256..65536
 * Stack of the system work queue thread, bytes. */
#ifndef KW_CFG_SYS_WORKQ_STACK_SIZE
#define KW_CFG_SYS_WORKQ_STACK_SIZE 1024
#endif

/* @kwopt KW_CFG_SYS_WORKQ_PRIO int 0..255
 * Priority of the system work queue thread. 255: one above the lowest. */
#ifndef KW_CFG_SYS_WORKQ_PRIO
#define KW_CFG_SYS_WORKQ_PRIO 255
#endif

/* ==== arch-locks ==== */

#define KW_ATOMIC_NATIVE    1       /* LDREX/STREX, LR/SC, host compiler builtins */
#define KW_ATOMIC_UP        2       /* one core: interrupts masked, no lock */
#define KW_ATOMIC_SWLOCK    3       /* one software lock guards every operation */
#define KW_ATOMIC_SYNCLOCK  4       /* one hardware lock cell guards every operation */

/* @kwopt KW_CFG_ATOMIC_BACKEND enum KW_ATOMIC_NATIVE,KW_ATOMIC_UP,KW_ATOMIC_SWLOCK,KW_ATOMIC_SYNCLOCK
 * How 32-bit atomic operations and lock words between cores are made. NATIVE: exclusive accesses of the CPU; with several
 * cores the bus needs a global exclusive monitor. SWLOCK: one software lock made of plain accesses. SYNCLOCK: one cell of the
 * hardware lock of the SoC. UP: one core, interrupts masked. One core: UP. Several cores: the SoC or board must choose. */
#ifndef KW_CFG_ATOMIC_BACKEND
#if KW_CFG_NUM_CORES == 1
#define KW_CFG_ATOMIC_BACKEND KW_ATOMIC_UP
#else
#error "KW_CFG_ATOMIC_BACKEND: choose KW_ATOMIC_SWLOCK, KW_ATOMIC_SYNCLOCK or KW_ATOMIC_NATIVE in soc.cmake or board.cmake"
#endif
#endif

/* @kwopt KW_CFG_HANDLER_STACK_SIZE int 256..65536
 * Handler (exception) stack per core, bytes; start code and main() run on it, too. No u suffix: the
 * linker script reads the value. */
#ifndef KW_CFG_HANDLER_STACK_SIZE
#define KW_CFG_HANDLER_STACK_SIZE 1024
#endif

/* @kwopt KW_CFG_IDLE_STACK_SIZE int 96..65536
 * Idle thread stack per core, bytes. */
#ifndef KW_CFG_IDLE_STACK_SIZE
#define KW_CFG_IDLE_STACK_SIZE 512
#endif

/* @kwopt KW_CFG_CPU_HZ int 1..4000000000
 * Core clock: feeds SysTick and the busy wait. The highest rate the image can run at, at least 1 MHz. */
#ifndef KW_CFG_CPU_HZ
#define KW_CFG_CPU_HZ 100000000u
#endif

/* @kwopt KW_CFG_KERNEL_IRQ_PRIO int 0..255
 * 0: the kernel masks with PRIMASK. Else the BASEPRI value it masks with (ARMv7-M only); more
 * urgent interrupts are never masked and must not call the kernel. The value must be representable
 * by the priority bits the SoC implements (with 3 bits: a multiple of 0x20). */
#ifndef KW_CFG_KERNEL_IRQ_PRIO
#define KW_CFG_KERNEL_IRQ_PRIO 0
#endif

/* @kwopt KW_CFG_MPU_STACK_GUARD bool
 * An MPU region over the low end of the running thread's stack: an overflow faults at once. Arm only. Needs a SoC
 * whose cores have an MPU (KW_SOC_HAS_MPU): a Cortex-M0 never has one. */
#ifndef KW_CFG_MPU_STACK_GUARD
#define KW_CFG_MPU_STACK_GUARD 0
#endif

#define KW_SWLOCK_ASYM      1
#define KW_SWLOCK_TURN      2
#define KW_SWLOCK_LITERAL   3
#define KW_VECTOR_VTOR      1
#define KW_VECTOR_RELAY     2
#define KW_VECTOR_REMAP     3

/* @kwopt KW_CFG_SWLOCK_VARIANT enum KW_SWLOCK_ASYM,KW_SWLOCK_TURN,KW_SWLOCK_LITERAL
 * Software lock. TURN: every core gets in after a bounded number of others. ASYM: without the turn
 * word, only core 0 is safe from starvation. LITERAL: every contender gives up (livelocks in step). */
#ifndef KW_CFG_SWLOCK_VARIANT
#define KW_CFG_SWLOCK_VARIANT KW_SWLOCK_TURN
#endif

/* @kwopt KW_CFG_SWLOCK_WORD_FLAGS bool
 * 1: one 32-bit flag word per core. 0: one byte per core in one word (up to 4 cores); only for RAM
 * in which a byte store leaves the neighbouring bytes alone. */
#ifndef KW_CFG_SWLOCK_WORD_FLAGS
#define KW_CFG_SWLOCK_WORD_FLAGS 1
#endif

/* @kwopt KW_CFG_KLOCK_FAIR bool
 * 1: the kernel lock is a ticket lock (first come, first served). 0: a test-and-set word. */
#ifndef KW_CFG_KLOCK_FAIR
#if KW_CFG_NUM_CORES > 1 && KW_CFG_ATOMIC_BACKEND >= KW_ATOMIC_SWLOCK
#define KW_CFG_KLOCK_FAIR 1
#else
#define KW_CFG_KLOCK_FAIR 0
#endif
#endif

/* @kwopt KW_CFG_SMP_BARRIER bool
 * 0 removes the barriers between cores. Cortex-M0, M0+, M3 and M4 only, on a bus without write
 * buffers that the core does not see. */
#ifndef KW_CFG_SMP_BARRIER
#define KW_CFG_SMP_BARRIER 1
#endif

/* @kwopt KW_CFG_ATOMIC_SELFTEST bool
 * Core 0 and each core it starts add to one word at the same time; a wrong sum calls
 * kw_fatal_hook(5). Finds a SoC without a global exclusive monitor. */
#ifndef KW_CFG_ATOMIC_SELFTEST
#if KW_CFG_NUM_CORES > 1 && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
#define KW_CFG_ATOMIC_SELFTEST 1
#else
#define KW_CFG_ATOMIC_SELFTEST 0
#endif
#endif

/* @kwopt KW_CFG_LOCK_DEBUG bool
 * Check lock discipline: kernel lock taken twice by one core, waiter counts changed without it,
 * software lock entered twice. A violation calls kw_fatal_hook(2). */
#ifndef KW_CFG_LOCK_DEBUG
#define KW_CFG_LOCK_DEBUG 0
#endif

/* @kwopt KW_CFG_SYNCLOCK_STUB bool
 * 1 allows building a SoC whose hardware lock access is a placeholder. */
#ifndef KW_CFG_SYNCLOCK_STUB
#define KW_CFG_SYNCLOCK_STUB 0
#endif

/* @kwopt KW_CFG_SIM_SYNCLOCK_STYLE int 1..2
 * Host model of the lock cell. 1: a read claims it. 2: write the own id, read it back. */
#ifndef KW_CFG_SIM_SYNCLOCK_STYLE
#define KW_CFG_SIM_SYNCLOCK_STYLE 1
#endif

/* @kwopt KW_CFG_SMP_START_POLLS int 1000..100000000
 * How often core 0 looks for the answer of a core before it goes on without it. */
#ifndef KW_CFG_SMP_START_POLLS
#define KW_CFG_SMP_START_POLLS 1000000
#endif

/* @kwopt KW_CFG_IRQ_CORE int 0..31
 * The core that takes all device interrupts. If it does not answer at start, kw_arch_start_secondaries()
 * ends in kw_fatal_hook(5). */
#ifndef KW_CFG_IRQ_CORE
#define KW_CFG_IRQ_CORE 0
#endif

/* @kwopt KW_CFG_VECTOR_MODE enum KW_VECTOR_VTOR,KW_VECTOR_RELAY,KW_VECTOR_REMAP
 * How an Arm image installs its vector table: VTOR register, word in the boot share block that the
 * ROM forwards through, or SoC remap. Cortex-M0+ with VTOR: set VTOR. */
#ifndef KW_CFG_VECTOR_MODE
#if defined(__ARM_ARCH_6M__)
#define KW_CFG_VECTOR_MODE KW_VECTOR_RELAY
#else
#define KW_CFG_VECTOR_MODE KW_VECTOR_VTOR
#endif
#endif

/* @kwopt KW_CFG_ARM_SYSTICK bool
 * 1: SysTick is the tick of every core. 0: a SoC timer calls kw_tick_isr() on every core. */
#ifndef KW_CFG_ARM_SYSTICK
#define KW_CFG_ARM_SYSTICK 1
#endif

/* @kwopt KW_CFG_FPU bool
 * 1: the firmware switches the FPU on and FPU registers are part of the thread context. Default: 1 when the
 * CPU kind has an FPU. 0 on such a kind is legal: the FPU stays off, an FP instruction faults, and
 * the build refuses an image that holds one. 1 on a kind without FPU is refused. */
#ifndef KW_CFG_FPU
#if defined(__arm__) && defined(__ARM_FP)
#define KW_CFG_FPU 1
#else
#define KW_CFG_FPU 0
#endif
#endif

/* @kwopt KW_CFG_ARM_CACHE bool
 * Cortex-M7 with caches fitted. The next two options switch them on. */
#ifndef KW_CFG_ARM_CACHE
#define KW_CFG_ARM_CACHE 0
#endif

/* @kwopt KW_CFG_ARM_ICACHE bool
 * Switch the instruction cache on at start (needs KW_CFG_ARM_CACHE). */
#ifndef KW_CFG_ARM_ICACHE
#define KW_CFG_ARM_ICACHE KW_CFG_ARM_CACHE
#endif

/* @kwopt KW_CFG_ARM_DCACHE bool
 * Switch the data cache on at start (needs KW_CFG_ARM_CACHE; one core only). */
#ifndef KW_CFG_ARM_DCACHE
#if KW_CFG_ARM_CACHE && KW_CFG_NUM_CORES == 1
#define KW_CFG_ARM_DCACHE 1
#else
#define KW_CFG_ARM_DCACHE 0
#endif
#endif

/* @kwopt KW_CFG_ARM_M7_BASEPRI_ERRATUM bool
 * Cortex-M7 r0p0, r0p1 with KW_CFG_KERNEL_IRQ_PRIO: raise BASEPRI with interrupts off. */
#ifndef KW_CFG_ARM_M7_BASEPRI_ERRATUM
#define KW_CFG_ARM_M7_BASEPRI_ERRATUM 0
#endif

/* @kwopt KW_CFG_RISCV_SMRNMI bool
 * Set mnstatus.NMIE at the start of every core: for cores with the extension Smrnmi, which take no interrupt before. */
#ifndef KW_CFG_RISCV_SMRNMI
#define KW_CFG_RISCV_SMRNMI 0
#endif

/* @kwopt KW_CFG_RISCV_SMDBLTRP bool
 * Clear mstatush.MDT at the start of every core: for cores with the extension Smdbltrp, which cannot unmask before. */
#ifndef KW_CFG_RISCV_SMDBLTRP
#define KW_CFG_RISCV_SMDBLTRP 0
#endif

/* ==== event framework ==== */

/* @kwopt KW_CFG_FW bool
 * Event framework: actors, events, publish/subscribe (component fw). */
#ifndef KW_CFG_FW
#define KW_CFG_FW 1
#endif

/* @kwopt KW_CFG_FW_MAX_SIG int 1..1024
 * Highest signal number + 1 for publish/subscribe. 4 bytes of RAM each. */
#ifndef KW_CFG_FW_MAX_SIG
#define KW_CFG_FW_MAX_SIG 64
#endif

/* @kwopt KW_CFG_FW_MAX_POOLS int 1..8
 * Event pools. 16 bytes of RAM each. */
#ifndef KW_CFG_FW_MAX_POOLS
#define KW_CFG_FW_MAX_POOLS 3
#endif

/* @kwopt KW_CFG_FW_MAX_ACTORS int 1..32
 * Actors; 32 is the width of the subscriber mask. 4 bytes of RAM each. */
#ifndef KW_CFG_FW_MAX_ACTORS
#define KW_CFG_FW_MAX_ACTORS 32
#endif

/* ==== shell ==== */

/* @kwopt KW_CFG_SHELL bool
 * Command shell (component shell), and the shell commands of other subsystems. */
#ifndef KW_CFG_SHELL
#define KW_CFG_SHELL 1
#endif

/* @kwopt KW_CFG_SHELL_LINE int 16..255
 * Line buffer of the shell, bytes: a command line has at most one character less. */
#ifndef KW_CFG_SHELL_LINE
#define KW_CFG_SHELL_LINE 80
#endif

/* @kwopt KW_CFG_SHELL_ARGS int 1..32
 * Most words of a command. */
#ifndef KW_CFG_SHELL_ARGS
#define KW_CFG_SHELL_ARGS 8
#endif

/* @kwopt KW_CFG_SHELL_HISTORY int 0..16
 * Lines recalled with the up arrow, KW_CFG_SHELL_LINE bytes each. 0: no history code. */
#ifndef KW_CFG_SHELL_HISTORY
#define KW_CFG_SHELL_HISTORY 4
#endif

/* @kwopt KW_CFG_SHELL_THREADS int 1..64
 * Most threads that ps can show. 56 bytes of RAM each. */
#ifndef KW_CFG_SHELL_THREADS
#define KW_CFG_SHELL_THREADS 24
#endif

/* ==== file system ==== */

/* @kwopt KW_CFG_FS bool
 * littlefs and its glue (components fs, littlefs). */
#ifndef KW_CFG_FS
#define KW_CFG_FS 1
#endif

/* @kwopt KW_CFG_FS_CACHE int 16..4096
 * Cache bytes: two caches per file system, one per open file. Must divide the block size and be a
 * multiple of the device's read and program sizes. */
#ifndef KW_CFG_FS_CACHE
#define KW_CFG_FS_CACHE 64
#endif

/* @kwopt KW_CFG_FS_LOOKAHEAD int 8..1024
 * Free-block lookahead bitmap, bytes, a multiple of 8. */
#ifndef KW_CFG_FS_LOOKAHEAD
#define KW_CFG_FS_LOOKAHEAD 16
#endif

/* @kwopt KW_CFG_FS_BLOCK_CYCLES int -1..1000000
 * Erase cycles before littlefs moves metadata to another block; -1: never. 0 is not allowed. */
#ifndef KW_CFG_FS_BLOCK_CYCLES
#define KW_CFG_FS_BLOCK_CYCLES 500
#endif

/* @kwopt KW_CFG_FS_NAME_MAX int 1..255
 * Longest file name (LFS_NAME_MAX). Stored in the superblock: an existing volume keeps its value. */
#ifndef KW_CFG_FS_NAME_MAX
#define KW_CFG_FS_NAME_MAX 63
#endif

/* ==== modules-symbols ==== */

/* @kwopt KW_CFG_MODULES bool
 * Loader for module files (component module). */
#ifndef KW_CFG_MODULES
#define KW_CFG_MODULES 1
#endif

/* @kwopt KW_CFG_USERSPACE bool
 * User programs run unprivileged behind system calls. Not implemented yet: must be 0. */
#ifndef KW_CFG_USERSPACE
#define KW_CFG_USERSPACE 0
#endif

/* ==== dt-driver-model ==== */

/* @kwopt KW_CFG_DRIVER_MODEL bool
 * 1: driver objects, device states and tables, kw_dev_*, kw_irq_dispatch(). 0: a small
 * firmware without devices leaves all of it out. */
#ifndef KW_CFG_DRIVER_MODEL
#define KW_CFG_DRIVER_MODEL 1
#endif

/* @kwopt KW_CFG_DRIVER_MODULES bool
 * kw_driver_register() and friends: drivers that arrive in a loadable module. */
#ifndef KW_CFG_DRIVER_MODULES
#if KW_CFG_DRIVER_MODEL && KW_CFG_MODULES
#define KW_CFG_DRIVER_MODULES 1
#else
#define KW_CFG_DRIVER_MODULES 0
#endif
#endif

/* @kwopt KW_CFG_DRIVER_DEBUG bool
 * Count class calls to devices that are not ready (kw_dev_unready_calls). */
#ifndef KW_CFG_DRIVER_DEBUG
#define KW_CFG_DRIVER_DEBUG 0
#endif

/* @kwopt KW_CFG_SIM_BUS bool
 * Register accesses, interrupt lines, delays and DMA mappings go to the simulated bus of
 * arch/sim. Pinned to 1 in the host tree. */
#ifndef KW_CFG_SIM_BUS
#define KW_CFG_SIM_BUS 0
#endif

/* @kwopt KW_CFG_DMA_CACHE_LINE int 4..128
 * Alignment in bytes of buffers shared with a DMA-capable device: the line of the data cache
 * (32 on a Cortex-M7 with the data cache on), 4 without one. More than 4: kw_dma_map() cleans
 * and invalidates the data cache. */
#ifndef KW_CFG_DMA_CACHE_LINE
#if KW_CFG_ARM_CACHE && KW_CFG_ARM_DCACHE
#define KW_CFG_DMA_CACHE_LINE 32
#else
#define KW_CFG_DMA_CACHE_LINE 4
#endif
#endif

/* ==== posix ==== */

/* @kwopt KW_CFG_POSIX bool
 * POSIX-named calls for user programs. Not implemented yet: must be 0. */
#ifndef KW_CFG_POSIX
#define KW_CFG_POSIX 0
#endif

/* @kwopt KW_CFG_FMT_LL bool
 * 64-bit conversions (%lld %llu %llx) in kw_vfmt(), the formatter of the shell and of printf(). About 240 bytes of
 * code (Cortex-M0; 130 on Cortex-M3) and 72 bytes of stack. */
#ifndef KW_CFG_FMT_LL
#define KW_CFG_FMT_LL 0
#endif

/* ==== boot ==== */

/* @kwopt KW_CFG_BOOT_VERSION int 0..4294967295
 * Version of the firmware in the header of its image file (IMAGE.img). A later release has a higher number: loaders
 * prefer it and the updater refuses a lower one. 0: none, the build makes no image file. */
#ifndef KW_CFG_BOOT_VERSION
#define KW_CFG_BOOT_VERSION 0u
#endif

/* @kwopt KW_CFG_BOOT_MIN_BL1 int 0..4294967295
 * Image header: lowest version of the BL1 that may load this firmware. 0: any BL1, and the ROM may start the firmware
 * directly; a firmware that must not run without a BL1 says at least 1. */
#ifndef KW_CFG_BOOT_MIN_BL1
#define KW_CFG_BOOT_MIN_BL1 0u
#endif

/* @kwopt KW_CFG_BOOT_MIN_ROM int 0..65535
 * Image header: lowest version of the ROM code that this firmware runs with. 0: any. */
#ifndef KW_CFG_BOOT_MIN_ROM
#define KW_CFG_BOOT_MIN_ROM 0
#endif

/* @kwopt KW_CFG_BOOT_ROLLBACK_LEVEL int 0..4294967295
 * Image header: anti-rollback level. A loader that keeps a floor refuses an image whose level is lower. */
#ifndef KW_CFG_BOOT_ROLLBACK_LEVEL
#define KW_CFG_BOOT_ROLLBACK_LEVEL 0u
#endif

/* ==== derived values: the littlefs options, for lfs.c and every user of kw/kw_fs.h ==== */
#if KW_CFG_FS
#define LFS_NO_MALLOC
#define LFS_NO_ASSERT
#define LFS_NO_DEBUG
#define LFS_NO_WARN
#define LFS_NO_ERROR
#define LFS_NAME_MAX KW_CFG_FS_NAME_MAX
#endif

/* ==== rules: run by a compiler probe at configure time and again in every compile ====
 * They may test options, KW_DT_* facts and the compiler's macros. */

/* ranges, for builds without scripts/kwconf.py */
#if KW_CFG_NUM_CORES < 1 || KW_CFG_NUM_CORES > 32
#error "KW_CFG_NUM_CORES must be 1..32"
#endif
#if KW_CFG_PRIO_LEVELS < 4 || KW_CFG_PRIO_LEVELS > 32
#error "KW_CFG_PRIO_LEVELS must be 4..32"
#endif
#if KW_CFG_SHELL_HISTORY < 0 || KW_CFG_SHELL_HISTORY > 16
#error "KW_CFG_SHELL_HISTORY must be 0..16"
#endif

/* cores */
#if defined(KW_DT_NUM_CPUS) && KW_CFG_NUM_CORES > KW_DT_NUM_CPUS
#error "KW_CFG_NUM_CORES is larger than the number of cpu nodes in the devicetree: set it in boards/<board>/board.cmake"
#endif
#if KW_CFG_TICK_CORE >= KW_CFG_NUM_CORES
#error "KW_CFG_TICK_CORE must name an existing core (0..KW_CFG_NUM_CORES-1)"
#endif
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP && KW_CFG_NUM_CORES != 1
#error "KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP is only correct on one core: set KW_CFG_NUM_CORES=1 or another backend"
#endif
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && (defined(__ARM_ARCH_6M__) || (defined(__riscv) && !defined(__riscv_atomic)))
#error "KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE needs exclusive-access instructions (LDREX/STREX, LR/SC), which this CPU does not have: choose KW_ATOMIC_SWLOCK or KW_ATOMIC_SYNCLOCK"
#endif

/* priorities and interrupt masking */
#if KW_CFG_SYS_WORKQ_PRIO != 255 && KW_CFG_SYS_WORKQ_PRIO >= KW_CFG_PRIO_LEVELS
#error "KW_CFG_SYS_WORKQ_PRIO must be below KW_CFG_PRIO_LEVELS, or 255"
#endif
#if KW_CFG_KERNEL_IRQ_PRIO != 0 && (defined(__ARM_ARCH_6M__) || defined(__riscv))
#error "KW_CFG_KERNEL_IRQ_PRIO needs BASEPRI, which this CPU does not have: it must be 0"
#endif
#if KW_CFG_KERNEL_IRQ_PRIO != 0 && defined(KW_DT_IRQ_PRIO_BITS)
#if (KW_CFG_KERNEL_IRQ_PRIO & ((1 << (8 - KW_DT_IRQ_PRIO_BITS)) - 1)) != 0
#error "KW_CFG_KERNEL_IRQ_PRIO: this SoC implements only the upper KW_DT_IRQ_PRIO_BITS bits of a priority; the low bits of the value would be dropped when it is written to BASEPRI (0 = no masking)"
#endif
#if (KW_DT_IRQ_PRIO_MIN << (8 - KW_DT_IRQ_PRIO_BITS)) < KW_CFG_KERNEL_IRQ_PRIO
#error "KW_CFG_KERNEL_IRQ_PRIO: a device interrupt of the devicetree is more urgent than the level the kernel masks"
#endif
#endif

/* tick: a Cortex-M loads KW_CFG_CPU_HZ / KW_CFG_TICK_HZ - 1 into the 24-bit SysTick counter, which drops higher bits;
 * 0 would stop it */
#if defined(__arm__) && (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ > 0x1000000 || KW_CFG_CPU_HZ / KW_CFG_TICK_HZ < 2)
#error "KW_CFG_TICK_HZ: KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2..16777216, the periods that SysTick can count"
#endif

/* stacks */
#if KW_CFG_HANDLER_STACK_SIZE % 8 != 0 || KW_CFG_IDLE_STACK_SIZE % 8 != 0 || KW_CFG_SYS_WORKQ_STACK_SIZE % 8 != 0
#error "KW_CFG_HANDLER_STACK_SIZE, KW_CFG_IDLE_STACK_SIZE and KW_CFG_SYS_WORKQ_STACK_SIZE must be multiples of 8"
#endif
#if KW_CFG_MPU_STACK_GUARD && !defined(__arm__)
#error "KW_CFG_MPU_STACK_GUARD=1 is for Arm: there is no guard code for other CPUs"
#endif
#if KW_CFG_MPU_STACK_GUARD && defined(KW_CPU_KIND) && KW_CPU_KIND == 0x01u      /* KW_CPU_KIND_CM0 of kw/cpu_kind.h */
#error "KW_CFG_MPU_STACK_GUARD=1 needs an MPU: a Cortex-M0 has none"
#endif
#if KW_CFG_MPU_STACK_GUARD && KW_CFG_IDLE_STACK_SIZE < 192
#error "KW_CFG_MPU_STACK_GUARD=1 needs KW_CFG_IDLE_STACK_SIZE >= 192"
#endif
#if defined(__riscv) && KW_CFG_IDLE_STACK_SIZE < 192
#error "KW_CFG_IDLE_STACK_SIZE must be at least 192 on RISC-V"
#endif
#if !KW_CFG_SIM_BUS && defined(KW_DT_DATA_RAM_SIZE)
#if KW_CFG_NUM_CORES * (KW_CFG_HANDLER_STACK_SIZE + KW_CFG_IDLE_STACK_SIZE) > KW_DT_DATA_RAM_SIZE / 2
#error "KW_CFG_NUM_CORES, KW_CFG_HANDLER_STACK_SIZE, KW_CFG_IDLE_STACK_SIZE: the per-core stacks take more than half of data RAM"
#endif
#endif

/* memory map: the base of an image is the address of its vector table, that of a loader included */
#if defined(KW_DT_CODE_RAM_BASE)
#if KW_DT_CODE_RAM_BASE % 1024 != 0 || (KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE) % 1024 != 0
#error "base and end of code RAM must be multiples of 1024 (the base of an image is the address of a vector table)"
#endif
#endif
#if defined(KW_DT_LOADER_RAM_SIZE)
#if KW_DT_LOADER_RAM_SIZE % 1024 != 0
#error "kw,loader-ram-size must be a multiple of 1024 (the base of an image is the address of a vector table)"
#endif
#endif

/* locks, interrupt cores, FPU, caches, time */
#if KW_CFG_ATOMIC_BACKEND >= KW_ATOMIC_SWLOCK && KW_CFG_NUM_CORES == 1
#error "one core needs no lock between cores: use KW_ATOMIC_UP"
#endif
#if !KW_CFG_SWLOCK_WORD_FLAGS && KW_CFG_NUM_CORES > 4
#error "KW_CFG_SWLOCK_WORD_FLAGS=0 packs the flags of at most 4 cores: set it to 1"
#endif
#if KW_CFG_SWLOCK_WORD_FLAGS && KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
#error "KW_SWLOCK_LITERAL needs KW_CFG_SWLOCK_WORD_FLAGS=0"
#endif
#if KW_CFG_IRQ_CORE >= KW_CFG_NUM_CORES
#error "KW_CFG_IRQ_CORE must be a core of this image"
#endif
#if KW_CFG_KERNEL_IRQ_PRIO != 0 && KW_CFG_NUM_CORES > 1 && defined(KW_DT_IPI_IRQ_PRIO)
#if (KW_DT_IPI_IRQ_PRIO << (8 - KW_DT_IRQ_PRIO_BITS)) < KW_CFG_KERNEL_IRQ_PRIO
#error "KW_CFG_KERNEL_IRQ_PRIO: the IPI line is more urgent than the level the kernel masks"
#endif
#endif
#if KW_CFG_ARM_CACHE && !defined(__ARM_ARCH_7EM__)
#error "KW_CFG_ARM_CACHE is for Cortex-M7"
#endif
#if (KW_CFG_ARM_ICACHE || KW_CFG_ARM_DCACHE) && !KW_CFG_ARM_CACHE
#error "KW_CFG_ARM_ICACHE and KW_CFG_ARM_DCACHE need KW_CFG_ARM_CACHE=1"
#endif
#if KW_CFG_ARM_DCACHE && KW_CFG_NUM_CORES > 1
#error "KW_CFG_ARM_DCACHE=1 with several cores: no hardware keeps their data caches coherent"
#endif
#if KW_CFG_FPU && !(defined(__arm__) && defined(__ARM_FP))
#error "KW_CFG_FPU=1 needs a CPU kind with an FPU (cortex-m4f, cortex-m7f, cortex-m7fd)"
#endif
#if 1000000 % KW_CFG_TICK_HZ
#error "KW_CFG_TICK_HZ must divide 1000000 (the architecture layer does no 64-bit division)"
#endif
#if KW_CFG_CPU_HZ < 1000000
#error "KW_CFG_CPU_HZ below 1 MHz: kw_arch_busy_wait() counts in whole MHz"
#endif
#if defined(__riscv) && (KW_CFG_HANDLER_STACK_SIZE % 16 || KW_CFG_IDLE_STACK_SIZE % 16)
#error "RISC-V: KW_CFG_HANDLER_STACK_SIZE and KW_CFG_IDLE_STACK_SIZE must be multiples of 16"
#endif
#if KW_CFG_FPU && KW_CFG_IDLE_STACK_SIZE < 256
#error "KW_CFG_FPU=1 needs KW_CFG_IDLE_STACK_SIZE of at least 256"
#endif

/* drivers and DMA */
#if KW_CFG_DRIVER_MODULES && !KW_CFG_DRIVER_MODEL
#error "KW_CFG_DRIVER_MODULES=1: loadable drivers need the driver model: set KW_CFG_DRIVER_MODEL=1 or KW_CFG_DRIVER_MODULES=0"
#endif
#if KW_CFG_DMA_CACHE_LINE < 4 || (KW_CFG_DMA_CACHE_LINE & (KW_CFG_DMA_CACHE_LINE - 1)) != 0
#error "KW_CFG_DMA_CACHE_LINE: must be a power of two, at least 4"
#endif
#if KW_CFG_DMA_CACHE_LINE > 4 && KW_CFG_NUM_CORES > 1 && !KW_CFG_SIM_BUS
#error "KW_CFG_DMA_CACHE_LINE > 4 with several cores: every core has its own data cache and nothing keeps them coherent: switch the data cache off (KW_CFG_ARM_DCACHE=0)"
#endif

/* subsystems */
#if KW_CFG_FS_LOOKAHEAD % 8 != 0
#error "KW_CFG_FS_LOOKAHEAD must be a multiple of 8"
#endif
#if KW_CFG_FS_BLOCK_CYCLES == 0
#error "KW_CFG_FS_BLOCK_CYCLES must not be 0, which littlefs does not support: -1 switches the wear levelling of metadata off"
#endif
#if KW_CFG_USERSPACE
#error "KW_CFG_USERSPACE=1: user programs behind system calls are not implemented yet"
#endif
#if KW_CFG_POSIX
#error "KW_CFG_POSIX=1: the POSIX-named calls are not implemented yet"
#endif
#if KW_CFG_SHELL && !KW_CFG_MODULES
#error "KW_CFG_SHELL=1 needs KW_CFG_MODULES=1 until the module commands have left kw_shell.c"
#endif

#endif /* KW_CONFIG_H */
