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
 * Kernel tick frequency. KW_MS() compiles it into modules. Cortex-M: KW_CFG_CPU_HZ / KW_CFG_TICK_HZ
 * must be 2..16777216, the periods that SysTick can count. */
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
 * wakes the system for the next timeout. */
#ifndef KW_CFG_TICKLESS
#define KW_CFG_TICKLESS 0
#endif

/* @kwopt KW_CFG_CLOCK_HZ int 1..4000000000
 * Frequency of the shared clock (ARM port, tickless only). Deleted by the architecture area. */
#ifndef KW_CFG_CLOCK_HZ
#define KW_CFG_CLOCK_HZ 1000000u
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
 * How 32-bit atomic operations are made. One core: UP. Several cores: the SoC or board must choose.
 * NO EFFECT YET: until kw/kw_atomic.h exists, every image uses the atomics of the compiler (LDREX/STREX on ARMv7-M),
 * whatever is chosen here. */
#ifndef KW_CFG_ATOMIC_BACKEND
#if KW_CFG_NUM_CORES == 1
#define KW_CFG_ATOMIC_BACKEND KW_ATOMIC_UP
#else
#error "KW_CFG_ATOMIC_BACKEND: choose KW_ATOMIC_SWLOCK, KW_ATOMIC_SYNCLOCK or KW_ATOMIC_NATIVE in soc.cmake or board.cmake"
#endif
#endif

/* @kwopt KW_CFG_HANDLER_STACK_SIZE int 256..65536
 * Handler (exception) stack per core, bytes. In BL0 and BL1 it is the only stack. No u suffix: the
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
 * Core clock: feeds SysTick and the busy wait. The highest rate the image can run at. */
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
 * An MPU region over the low end of the running thread's stack: an overflow faults at once.
 * Needs the MPU of an ARMv7-M core. */
#ifndef KW_CFG_MPU_STACK_GUARD
#define KW_CFG_MPU_STACK_GUARD 0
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
 * Driver objects, device table and driver core. 0 in BL0 and BL1 (pinned by the image kind). */
#ifndef KW_CFG_DRIVER_MODEL
#define KW_CFG_DRIVER_MODEL 1
#endif

/* @kwopt KW_CFG_SIM_BUS bool
 * 1: register accesses go to the simulated bus. Marks host builds (pinned by the image kind). */
#ifndef KW_CFG_SIM_BUS
#define KW_CFG_SIM_BUS 0
#endif

/* ==== posix ==== */

/* @kwopt KW_CFG_POSIX bool
 * POSIX-named calls for user programs. Not implemented yet: must be 0. */
#ifndef KW_CFG_POSIX
#define KW_CFG_POSIX 0
#endif

/* ==== derived values: the littlefs options, for lfs.c and every user of kw/kw_fs.h ==== */
#if KW_CFG_FS
#define LFS_NO_MALLOC
#define LFS_THREADSAFE
#define LFS_NO_ASSERT
#define LFS_NO_DEBUG
#define LFS_NO_WARN
#define LFS_NO_ERROR
#define LFS_NAME_MAX KW_CFG_FS_NAME_MAX
#endif

/* ==== rules: run by a compiler probe at configure time and again in every compile ====
 * They may test options, KW_DT_* facts, KW_IMAGE_* and the compiler's macros. */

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
#if (defined(KW_IMAGE_BL0) || defined(KW_IMAGE_BL1)) && KW_CFG_NUM_CORES != 1
#error "KW_CFG_NUM_CORES: BL0 and BL1 run on one core, it must be 1"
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
#if KW_CFG_MPU_STACK_GUARD && !defined(__ARM_ARCH_7M__) && !defined(__ARM_ARCH_7EM__)
#error "KW_CFG_MPU_STACK_GUARD=1 needs the MPU of an ARMv7-M core: a Cortex-M0 has none, and there is no guard code for other CPUs yet"
#endif
#if KW_CFG_MPU_STACK_GUARD && KW_CFG_IDLE_STACK_SIZE < 192
#error "KW_CFG_MPU_STACK_GUARD=1 needs KW_CFG_IDLE_STACK_SIZE >= 192"
#endif
#if defined(__riscv) && KW_CFG_IDLE_STACK_SIZE < 192
#error "KW_CFG_IDLE_STACK_SIZE must be at least 192 on RISC-V"
#endif
#if defined(KW_IMAGE_FIRMWARE) && defined(KW_DT_DATA_RAM_SIZE)
#if KW_CFG_NUM_CORES * (KW_CFG_HANDLER_STACK_SIZE + KW_CFG_IDLE_STACK_SIZE) > KW_DT_DATA_RAM_SIZE / 2
#error "KW_CFG_NUM_CORES, KW_CFG_HANDLER_STACK_SIZE, KW_CFG_IDLE_STACK_SIZE: the per-core stacks take more than half of data RAM"
#endif
#endif

/* memory map: the base of an image is the address of its vector table */
#if defined(KW_DT_CODE_RAM_BASE)
#if KW_DT_ROM_BASE % 1024 != 0 || KW_DT_CODE_RAM_BASE % 1024 != 0 || (KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE) % 1024 != 0
#error "the base of the ROM and base and end of code RAM must be multiples of 1024 (the base of an image is the address of a vector table)"
#endif
#endif
#if defined(KW_DT_BL1_RAM_SIZE)
#if KW_DT_BL1_RAM_SIZE % 1024 != 0
#error "kw,bl1-ram-size must be a multiple of 1024 (the image base is the address of a vector table)"
#endif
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
