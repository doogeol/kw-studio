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

/**
 * \~english @brief ==== kernel ====
 * \~korean  @brief 커널
 */

/* @kwopt KW_CFG_NUM_CORES int 1..32
 * CPU cores the kernel is built for. Every core costs RAM (192 + 8 x KW_CFG_PRIO_LEVELS bytes, its
 * idle stack and its handler stack), whether the chip has it or not: each board sets its number. */
#ifndef KW_CFG_NUM_CORES
#define KW_CFG_NUM_CORES 16
#endif

/* One incoming mailbox line per core, described by the board.
 * 보드가 코어마다 메일박스 라인을 하나씩 정의한다. */
#if defined(KW_DT_IPI_IRQ_COUNT) && KW_CFG_NUM_CORES > 1
#if KW_CFG_NUM_CORES > KW_DT_IPI_IRQ_COUNT
#error "The mailbox has no IPI line for one or more configured cores"
#endif
#define KW_IPI_PACKETS 1
#else
#define KW_IPI_PACKETS 0
#endif

/* @kwopt KW_CFG_SMP_AUTO_MIGRATE bool
 * Let idle or less busy cores pull runnable threads within their affinity mask. By default,
 * choose a least-loaded allowed core at creation or explicit reassignment and stay on it. */
#ifndef KW_CFG_SMP_AUTO_MIGRATE
#define KW_CFG_SMP_AUTO_MIGRATE 0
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
#define KW_CFG_TIME_SLICE_TICKS 1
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

/* @kwopt KW_CFG_TRIG bool
 * Triggers: work in step with frames, such as the vertical sync of a display (component trig, kw/kw_trig.h). */
#ifndef KW_CFG_TRIG
#define KW_CFG_TRIG 0
#endif

/* @kwopt KW_CFG_TRIG_SOFT int 0..1
 * Soft stage of the triggers. 0: none. 1: on a spare interrupt line, the devicetree node with the label trig_soft
 * (compatible kw,trig-soft). */
#ifndef KW_CFG_TRIG_SOFT
#define KW_CFG_TRIG_SOFT 0
#endif

/* @kwopt KW_CFG_TRIG_STATS bool
 * Count and time what the triggers do (stats of kw_trig_t). The size of a trigger does not change. */
#ifndef KW_CFG_TRIG_STATS
#define KW_CFG_TRIG_STATS 0
#endif

/* @kwopt KW_CFG_TRIG_HORIZON int 1..65535
 * How many frames ahead a job may be posted, and its longest period. 2400: 10 seconds at 240 Hz. No RAM. */
#ifndef KW_CFG_TRIG_HORIZON
#define KW_CFG_TRIG_HORIZON 2400
#endif

/* @kwopt KW_CFG_HEAP_TLSF bool
 * Engine of kw_heap_...(). 0: a list of the free blocks, small, its time grows with their number. 1: TLSF, a bounded time
 * whatever the heap looks like, about 0.9 KB more code and a table at the start of every heap (doc/heap.md). */
#ifndef KW_CFG_HEAP_TLSF
#define KW_CFG_HEAP_TLSF 0
#endif

/* @kwopt KW_CFG_HEAP_TLSF_MAX_LOG2 int 10..30
 * TLSF: log2 of the bytes of the largest region and block of any heap; a larger region is cut. 36 bytes of every heap per
 * step when KW_CFG_HEAP_TLSF_SL_LOG2 is 3. */
#ifndef KW_CFG_HEAP_TLSF_MAX_LOG2
#define KW_CFG_HEAP_TLSF_MAX_LOG2 17
#endif

/* @kwopt KW_CFG_HEAP_TLSF_SL_LOG2 int 2..5
 * TLSF: log2 of the number of lists per doubling of the block size. 3 suits a heap of 16 KB, 4 one of 64 KB and more. */
#ifndef KW_CFG_HEAP_TLSF_SL_LOG2
#define KW_CFG_HEAP_TLSF_SL_LOG2 3
#endif

/* @kwopt KW_CFG_SYS_HEAP bool
 * The system heap: kw_malloc() and kw_free() on all RAM that the image leaves free, every memory node of the devicetree
 * included (doc/heap.md). */
#ifndef KW_CFG_SYS_HEAP
#define KW_CFG_SYS_HEAP 0
#endif

/**
 * \~english @brief ==== arch-locks ====
 * \~korean  @brief 아키텍처별 잠금
 */

#define KW_ATOMIC_NATIVE    1       /**<
     * \~english @brief LDREX/STREX, LR/SC, host compiler builtins
     * \~korean  @brief LDREX/STREX, LR/SC 또는 호스트 컴파일러 내장 함수
     */
#define KW_ATOMIC_UP        2       /**<
     * \~english @brief one core: interrupts masked, no lock
     * \~korean  @brief 단일 코어에서 잠금 없이 인터럽트만 막음
     */
#define KW_ATOMIC_SWLOCK    3       /**<
     * \~english @brief one software lock guards every operation
     * \~korean  @brief 소프트웨어 잠금 하나로 모든 연산을 보호한다
     */
#define KW_ATOMIC_SYNCLOCK  4       /**<
     * \~english @brief one hardware lock cell guards every operation
     * \~korean  @brief 하드웨어 잠금 셀 하나로 모든 연산을 보호한다
     */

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
 * Idle thread stack per core, bytes. With KW_CFG_LOG_LEVEL > 0 and KW_CFG_WORKQ=1 every core gets 208 more: the idle loop
 * hands the log to the work queue. */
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
 * whose cores have an MPU (KW_SOC_HAS_MPU): a Cortex-M0 never has one. Takes 32 bytes of every stack and up to 32 to
 * reach their alignment, with KW_CFG_FPU 128 bytes and up to 124: align the stacks of such an image to 128 bytes. */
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
#if KW_CFG_NUM_CORES > 1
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
 * Default core for device interrupts. If it does not answer at start, kw_arch_start_secondaries()
 * ends in kw_fatal_hook(5). Must be 0 on a board with a device that is probed before the scheduler starts:
 * console, system timer, watchdog. */
#ifndef KW_CFG_IRQ_CORE
#define KW_CFG_IRQ_CORE 0
#endif

/* @kwopt KW_CFG_IRQ_AFFINITY bool
 * Cortex-M SMP only. Use kw_board_irq_core(line) in the board's kw_irq_affinity.h for a fixed owner per
 * device line. Match the hardware routing and keep early devices on core 0. All cores must start. */
#ifndef KW_CFG_IRQ_AFFINITY
#define KW_CFG_IRQ_AFFINITY 0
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

/**
 * \~english @brief ==== event framework ====
 * \~korean  @brief 이벤트 프레임워크
 */

/* @kwopt KW_CFG_FW bool
 * Event framework: actors, events, publish/subscribe (component fw). */
#ifndef KW_CFG_FW
#define KW_CFG_FW 0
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

/**
 * \~english @brief ==== shell ====
 * \~korean  @brief 셸
 */

/* @kwopt KW_CFG_SHELL bool
 * Command shell (component shell), and the shell commands of other subsystems. */
#ifndef KW_CFG_SHELL
#define KW_CFG_SHELL 0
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
 * Most threads that ps can show. 64 bytes of RAM each. */
#ifndef KW_CFG_SHELL_THREADS
#define KW_CFG_SHELL_THREADS 24
#endif

/**
 * \~english @brief ==== file system ====
 * \~korean  @brief 파일 시스템
 */

/* @kwopt KW_CFG_FS bool
 * littlefs and its glue (components fs, littlefs). */
#ifndef KW_CFG_FS
#define KW_CFG_FS 0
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

/**
 * \~english @brief ==== storage-guards ====
 * \~korean  @brief 저장 장치 보호
 */

/* @kwopt KW_CFG_STORAGE_GUARD int 1..2
 * What the last check before a storage command does (kw/guard.h). No value takes a check away. 2: it compares with a limit that
 * is stored twice, and keeps a record of the first request that it had to stop. 1: it compares with a second plain copy and
 * keeps nothing, for a firmware the size of a ROM: about 200 B of code less. */
#ifndef KW_CFG_STORAGE_GUARD
#define KW_CFG_STORAGE_GUARD 2
#endif

/* @kwopt KW_CFG_STORAGE_GUARD_LATCH bool
 * After the last check has stopped a request, writes and erases of all storage return KW_EGUARD until the next reset; reads go
 * on. Needs KW_CFG_STORAGE_GUARD=2. */
#ifndef KW_CFG_STORAGE_GUARD_LATCH
#if KW_CFG_STORAGE_GUARD > 1
#define KW_CFG_STORAGE_GUARD_LATCH 1
#else
#define KW_CFG_STORAGE_GUARD_LATCH 0
#endif
#endif

/* @kwopt KW_CFG_STORAGE_GUARD_BUF bool
 * A storage read or a DMA transfer into the code or the constants of the running program is refused: KW_EINVAL from the
 * read; kw_dma_map() does not map such a buffer. */
#ifndef KW_CFG_STORAGE_GUARD_BUF
#define KW_CFG_STORAGE_GUARD_BUF 1
#endif

/**
 * \~english @brief ==== modules-symbols ====
 * \~korean  @brief 모듈과 심볼
 */

/* @kwopt KW_CFG_MODULES bool
 * Loadable modules: loader and registry (component module), and what kernel, drivers and shell need for an unload. */
#ifndef KW_CFG_MODULES
#define KW_CFG_MODULES 0
#endif

/* @kwopt KW_CFG_MOD_KILL_WAIT_MS int 1..10000
 * Longest time that an unload waits for threads and work handlers of the module to end, milliseconds. */
#ifndef KW_CFG_MOD_KILL_WAIT_MS
#define KW_CFG_MOD_KILL_WAIT_MS 100
#endif

/* @kwopt KW_CFG_MOD_APP_PRIO int 0..255
 * Priority of a program whose file names none; below KW_CFG_PRIO_LEVELS. 255: the lowest priority - 2. */
#ifndef KW_CFG_MOD_APP_PRIO
#define KW_CFG_MOD_APP_PRIO 255
#endif

/**
 * \~english @brief ==== dt-driver-model ====
 * \~korean  @brief devicetree 드라이버 모델
 */

/* @kwopt KW_CFG_DRIVER_MODEL bool
 * 1: driver objects, device states and tables, kw_dev_*, kw_irq_dispatch(). 0: a small
 * firmware without devices leaves all of it out. */
#ifndef KW_CFG_DRIVER_MODEL
#define KW_CFG_DRIVER_MODEL 1
#endif

/* @kwopt KW_CFG_DRIVER_MODULES bool
 * kw_driver_register() and friends: drivers that arrive in a loadable module. An image whose devicetree has a device
 * that waits for one (DT_MODULES) must set it. */
#ifndef KW_CFG_DRIVER_MODULES
#define KW_CFG_DRIVER_MODULES 0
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

/**
 * \~english @brief ==== bus-class ====
 * \~korean  @brief 버스 클래스
 */

/**
 * \~english @brief These options and those of the next two groups act through the class cores, drivers and subsystems that read
 *           them: one whose source is not in the tree yet has no effect.
 * \~korean  @brief 이 옵션들과 다음 두 그룹의 옵션은 이를 읽는 클래스 코어, 드라이버, 하위 시스템을 통해 적용된다.
 *           해당 소스가 아직 트리에 없으면 효과가 없다.
 */

/* @kwopt KW_CFG_SERIAL_RX_RING int 0..4096
 * Bytes of receive ring in every serial port (0 or a power of two). 0: no ring: reads poll the
 * hardware FIFO once per tick. Cost when on: the value + 48 B of RAM per port, about 200 B of code
 * once. */
#ifndef KW_CFG_SERIAL_RX_RING
#define KW_CFG_SERIAL_RX_RING 0
#endif

/* @kwopt KW_CFG_SERIAL_TX_RING int 0..4096
 * Bytes of transmit ring in every serial port (0 or a power of two). 0: no ring: a write fills the
 * hardware FIFO and busy-waits for room. Cost when on: the value + 80 B of RAM per port, about 490 B
 * of code once. */
#ifndef KW_CFG_SERIAL_TX_RING
#define KW_CFG_SERIAL_TX_RING 0
#endif

/* @kwopt KW_CFG_I2C_TARGET bool
 * Target (slave) role of the I2C class: other controllers on the bus write to and read from this system,
 * which serves them in the interrupt handler (kw_i2c_target_register()). Cost when on, Cortex-M3: about
 * 1.6 KB of code in the class, 0.9 KB in a driver, 96 B of RAM per bus, also where the image has the
 * driver and no target: such an image sets 0. 0: no byte of it. */
#ifndef KW_CFG_I2C_TARGET
#define KW_CFG_I2C_TARGET 0
#endif

/* @kwopt KW_CFG_I2C_TARGET_SLOTS int 1..8
 * Most own addresses per I2C controller in the target role; a controller may have fewer. 4 B of RAM each,
 * per bus. */
#ifndef KW_CFG_I2C_TARGET_SLOTS
#define KW_CFG_I2C_TARGET_SLOTS 2
#endif

/* @kwopt KW_CFG_I2C_TARGET_HOLD_MS int 1..60000
 * Milliseconds that a target may hold the clock line of the bus, if its struct kw_i2c_target does not
 * say so itself. Nobody else can use the bus meanwhile. Afterwards the rest of the exchange is refused. */
#ifndef KW_CFG_I2C_TARGET_HOLD_MS
#define KW_CFG_I2C_TARGET_HOLD_MS 25
#endif

/* @kwopt KW_CFG_I2C_MAP bool
 * Frames for I2C targets (kw/drivers/i2c_map.h): commands with sub-address, length, parameters and data,
 * each with a function of the application that sees and decides everything, or with fixed rules. Needs
 * KW_CFG_I2C_TARGET=1. Cost when used, Cortex-M3: up to 3.6 KB of code and 22 to 128 B for each
 * ready-made function that a command names; RAM: 132 B per own address and its room for the bytes of a
 * frame, 12 B for each unit on it; a command is 28 B of constants. */
#ifndef KW_CFG_I2C_MAP
#define KW_CFG_I2C_MAP 0
#endif

/* @kwopt KW_CFG_I2C_REC_MAX int 16..256
 * Longest message in bytes, head included, that kw_i2c_do_msgq() puts into a queue: 16 bytes and the
 * data. The interrupt handler builds it on its stack. */
#ifndef KW_CFG_I2C_REC_MAX
#define KW_CFG_I2C_REC_MAX 48
#endif

/* @kwopt KW_CFG_I2C_TIMEOUT_MS int 1..60000
 * Milliseconds allowed for one I2C message, on top of its time on the wire, until
 * kw_i2c_set_timeout() changes the value of a bus. */
#ifndef KW_CFG_I2C_TIMEOUT_MS
#define KW_CFG_I2C_TIMEOUT_MS 100
#endif

/* @kwopt KW_CFG_SPI_NOR_READ_ONLY bool
 * The SPI NOR driver writes nothing: program, erase, protection, seals, and program and erase of the
 * security registers answer KW_ENOTSUP. It never sets the quad enable bit of the chip, uses four lines
 * only where the bit is set already, and does not obey kw,protect-at-start. Saves about 4 KB of code. */
#ifndef KW_CFG_SPI_NOR_READ_ONLY
#define KW_CFG_SPI_NOR_READ_ONLY 0
#endif

/* @kwopt KW_CFG_SPI_NOR_SOFT_RESET bool
 * The SPI NOR driver resets the chip (opcodes 66h and 99h, then 100 us) before it reads the ID, whatever
 * the chip may be doing then. Without it the pair is sent once the chip is known and idle. About 36 B of
 * code. */
#ifndef KW_CFG_SPI_NOR_SOFT_RESET
#define KW_CFG_SPI_NOR_SOFT_RESET 0
#endif

/* @kwopt KW_CFG_SPI_NOR_SFDP bool
 * The SPI NOR driver asks every chip for its size (SFDP, opcode 5Ah), the second source beside the ID: if the two
 * differ the device is read-only. A chip that is not in its table is also asked for the 4 KiB erase command. 0: the
 * ID and the property size decide. About 250 B of code. */
#ifndef KW_CFG_SPI_NOR_SFDP
#define KW_CFG_SPI_NOR_SFDP 1
#endif

/* @kwopt KW_CFG_RAMDISK_BYTES int 2048..1048576
 * Memory of each enabled kw,ramdisk device, in .bss: a multiple of 512. No such device: nothing. */
#ifndef KW_CFG_RAMDISK_BYTES
#define KW_CFG_RAMDISK_BYTES 8192
#endif

/* @kwopt KW_CFG_STORAGE bool
 * Partition layer (component storage): kw_part_*(), kw_blockdev_from_partition(), and kw_storage_sync_all() before a
 * reset. 1,250 to 1,530 B of code (Cortex-M0; 1,120 to 1,420 on Cortex-M3), by the number of storage classes in the image, and 4 B
 * of RAM for 32 partitions; on a devicetree without partitions 140 B: functions that refuse, and kw_storage_sync_all(). An image
 * that opens or writes areas that are closed for writing (kw/guard.h) has about 400 B more. */
#ifndef KW_CFG_STORAGE
#define KW_CFG_STORAGE 0
#endif

/* @kwopt KW_CFG_TICK_FROM_SYSTIMER bool
 * The kernel tick comes from the device of /chosen/kw,system-timer instead of the timer of the CPU,
 * for a chip without one: one core, not tickless. About 120 B of code. */
#ifndef KW_CFG_TICK_FROM_SYSTIMER
#define KW_CFG_TICK_FROM_SYSTIMER 0
#endif

/* @kwopt KW_CFG_WDT_NOWAYOUT bool
 * A watchdog that runs cannot be stopped: kw_wdt_stop() returns KW_EPERM, for modules, too. */
#ifndef KW_CFG_WDT_NOWAYOUT
#define KW_CFG_WDT_NOWAYOUT 0
#endif

/* @kwopt KW_CFG_WDT_SERVICE bool
 * A thread that starts the watchdog and feeds it (kw_wdt_service_start()). About 400 B of code, 216 B of RAM with
 * the thread object, and the stack that the caller gives. */
#ifndef KW_CFG_WDT_SERVICE
#define KW_CFG_WDT_SERVICE 0
#endif

/**
 * \~english @brief ==== dma ====
 * \~korean  @brief DMA 설정
 */

/* @kwopt KW_CFG_DMA_CHANNELS int 1..32
 * Channel slots that a DMA controller driver keeps: channels 0 .. N-1 of a controller can be
 * claimed, a higher channel number is refused with KW_EINVAL. Set it to the highest channel
 * number in use + 1 (a PL080 that copies memory on channel 7 needs 8). The value is part of
 * the key that a loadable DMA controller driver imports.
 * RAM per controller: 12 + 12 N, plus per slot (at most 8 for PL080 and DMA-330): PL080 2 (only
 * with list items), DMA-250 4, DMA-330 72. N = 8: PL080 108, DMA-250 144, DMA-330 692.
 * N = 2: 36, 48, 188. */
#ifndef KW_CFG_DMA_CHANNELS
#define KW_CFG_DMA_CHANNELS 8
#endif

/* @kwopt KW_CFG_DMA_TIMEOUT_US int 80..100000
 * Longest busy-wait, in microseconds, of ONE call of kw_dma_start() or kw_dma_stop() for the
 * controller to confirm a stop or to take a debug instruction: all polls of the call together
 * (DMA-330: a tenth of the value per poll; DMA-250: half; PL080: one poll). An interrupt handler
 * waits at most as long per channel that needs it. The wait runs with the controller's lock held
 * and interrupts masked, and only while the hardware does not answer; hardware that works
 * answers within bus cycles. 500 cannot lose a tick of 1 kHz. Arm gives no value.
 * Cost: none. */
#ifndef KW_CFG_DMA_TIMEOUT_US
#define KW_CFG_DMA_TIMEOUT_US 500
#endif

/* @kwopt KW_CFG_DMA_CYCLIC bool
 * 1: KW_DMA_F_CYCLIC (rings: the transfer restarts at its first address until it is stopped; the
 * callback reports one or more finished rounds).
 * PL080: needs list items, one per block of the ring. DMA-330: restarted by the interrupt
 * handler. DMA-250: auto-restart, at most 65,280 units; the timing of its DONE flag is not verified.
 * Cost when 1 (bytes of code, Cortex-M0 / M3): class 22 / 28, PL080 152 / 142 (54 / 28 without list
 * items), DMA-330 82 / 86, DMA-250 72 / 54. 0: the flag is answered with KW_ENOTSUP, 0 bytes. */
#ifndef KW_CFG_DMA_CYCLIC
#define KW_CFG_DMA_CYCLIC 0
#endif

/* @kwopt KW_CFG_PL080_LLI int 0..16
 * PL080 / PL081: linked list items per controller, shared by its channels. A transfer has one
 * block of at most 4,095 units per item + 1 (with more than one block, each is rounded down to
 * a multiple of the burst); with 0 a longer transfer is refused with KW_ENOMEM. 64 KiB in
 * 32-bit units needs 4.
 * Cost when n > 0: code 354 / 352; RAM 16 n + 6 + 2 per slot, rounded up to the DMA alignment
 * (n = 4, 8 slots: 88). 0: 0 bytes. */
#ifndef KW_CFG_PL080_LLI
#define KW_CFG_PL080_LLI 0
#endif

/**
 * \~english @brief ==== update ====
 * \~korean  @brief 업데이트
 */

/* @kwopt KW_CFG_UPDATE bool
 * Firmware update in the field (component boot, kw/update.h): writes images into the boot slots, starts trials, confirms.
 * An image that an updater is to install needs it, too: without it nobody confirms that image, and every trial of it comes
 * back. Needs KW_CFG_BOOT, KW_CFG_STORAGE, the partitions with kw,index 3 and 4 and the identity numbers of chip and board.
 * Cost when on: 4,460 to 4,490 B of code (Cortex-M0 and M3) and 556 B of RAM, and 660 B that the
 * caller of the writer supplies. */
#ifndef KW_CFG_UPDATE
#define KW_CFG_UPDATE 0
#endif

/* @kwopt KW_CFG_UPDATE_SHELL bool
 * Shell commands boot (how the system was started) and update (slots, upload over the console, trial, confirmation):
 * kw_update_shell_init() in kw/update.h. Needs KW_CFG_UPDATE and KW_CFG_SHELL. Cost when on: about 2,420 B of code, 900 B of
 * it texts, and 704 B of RAM. */
#ifndef KW_CFG_UPDATE_SHELL
#define KW_CFG_UPDATE_SHELL 0
#endif

/* @kwopt KW_CFG_BOOT_ROLLBACK bool
 * The updater keeps anti-rollback floors, one per image type: it refuses an image with a lower level, and a confirmation
 * raises the floor. The chip supplies kw_soc_rollback_get() and kw_soc_rollback_raise() (kw/update.h). */
#ifndef KW_CFG_BOOT_ROLLBACK
#define KW_CFG_BOOT_ROLLBACK 0
#endif

/* @kwopt KW_CFG_BOOT_NO_RETAINED_RAM bool
 * A fact of the chip: data RAM does not keep the request to the next start over a reset. An image that the ROM loads can have
 * no trial there; the updater installs it confirmed (KW_UPDATE_F_CONFIRMED), without a way back. */
#ifndef KW_CFG_BOOT_NO_RETAINED_RAM
#define KW_CFG_BOOT_NO_RETAINED_RAM 0
#endif

/**
 * \~english @brief ==== emmc ====
 * \~korean  @brief eMMC 설정
 */

/* @kwopt KW_CFG_EMMC bool
 * The eMMC subsystem (subsys/emmc): protocol, kw_emmc_*(). Must be 1 in every image
 * whose devicetree has a device of class mmc; the devicetree compiles the sources. Cost when on: about
 * 5,100 B of code (Cortex-M0 and M3), 16 B of RAM beyond the host's data. No such device: 0 B,
 * whatever the value. */
#ifndef KW_CFG_EMMC
#define KW_CFG_EMMC 0
#endif

/* @kwopt KW_CFG_EMMC_RETRIES int 0..7
 * Repeats of a failed piece of an eMMC transfer before the device is initialised again, and of a
 * failed attach. */
#ifndef KW_CFG_EMMC_RETRIES
#define KW_CFG_EMMC_RETRIES 2
#endif

/* @kwopt KW_CFG_MMC_DMA bool
 * The DMA engine inside the eMMC host (IDMAC, ADMA2) for aligned buffers, on nodes with
 * kw,internal-dma. Cost when on: DW MSHC about 700 / 670 B of code (Cortex-M0 / M3) and 136 B of RAM,
 * DWC_mshc about 550 / 520 B and 40 B, more with a data cache. */
#ifndef KW_CFG_MMC_DMA
#define KW_CFG_MMC_DMA 0
#endif

/* @kwopt KW_CFG_EMMC_CACHE bool
 * The write cache of the eMMC device is switched on. kw_emmc_sync() flushes it (up to 30 s), suspend and
 * kw_emmc_quiesce(), too; data that is lost all the same is reported once. About 350 B of code. */
#ifndef KW_CFG_EMMC_CACHE
#define KW_CFG_EMMC_CACHE 0
#endif

/* @kwopt KW_CFG_EMMC_ERASE bool
 * kw_emmc_erase(): trim and discard. About 400 B of code. */
#ifndef KW_CFG_EMMC_ERASE
#define KW_CFG_EMMC_ERASE 0
#endif

/* @kwopt KW_CFG_EMMC_RELIABLE bool
 * kw_emmc_write_reliable(); and kw_part_write() of a single block is a reliable write (the block holds
 * the old or the new data after a loss of power). About 40 B of code, 130 with kw_emmc_write_reliable(). On by
 * default with KW_CFG_UPDATE, whose state records are single blocks. */
#ifndef KW_CFG_EMMC_RELIABLE
#if KW_CFG_EMMC && KW_CFG_UPDATE
#define KW_CFG_EMMC_RELIABLE 1
#else
#define KW_CFG_EMMC_RELIABLE 0
#endif
#endif

/* @kwopt KW_CFG_EMMC_BOOT_WP bool
 * Both boot areas of the eMMC device are write-protected when it is attached, by the device itself, until its power goes or RST_n is
 * pulsed. A write then returns KW_EPERM. Not for a board whose boot slots are in the boot areas: it could not be updated. A device
 * that cannot do it is not attached (KW_ENOTSUP). About 90 B of code. */
#ifndef KW_CFG_EMMC_BOOT_WP
#define KW_CFG_EMMC_BOOT_WP 0
#endif

/* @kwopt KW_CFG_EMMC_SLEEP bool
 * kw_pm_suspend() puts the eMMC device to sleep (CMD5). About 60 B of code. */
#ifndef KW_CFG_EMMC_SLEEP
#define KW_CFG_EMMC_SLEEP 0
#endif

/* @kwopt KW_CFG_EMMC_POWER_OFF_NOTIFY bool
 * The eMMC device is told before its power goes away: on suspend and in kw_emmc_quiesce(). About
 * 120 B of code. */
#ifndef KW_CFG_EMMC_POWER_OFF_NOTIFY
#define KW_CFG_EMMC_POWER_OFF_NOTIFY 0
#endif

/**
 * \~english @brief ==== fmt ====
 * \~korean  @brief 출력 형식
 */

/* @kwopt KW_CFG_FMT_LL bool
 * 64-bit conversions (%lld %llu %llx) in kw_vfmt(), the formatter of the shell. About 240 bytes of
 * code (Cortex-M0; 130 on Cortex-M3) and 72 bytes of stack. */
#ifndef KW_CFG_FMT_LL
#define KW_CFG_FMT_LL 0
#endif

/**
 * \~english @brief ==== boot ====
 * \~korean  @brief 부팅
 */

/* @kwopt KW_CFG_BOOT bool
 * Start from the information block that the stage before the firmware leaves at the base of data RAM (component
 * boot, kw/boot.h): cores that wait, clock, requests between two starts. 0: for a chip without such a stage; the
 * image then looks for every core it is built for. */
#ifndef KW_CFG_BOOT
#if KW_CFG_SIM_BUS
#define KW_CFG_BOOT 0
#else
#define KW_CFG_BOOT 1
#endif
#endif

/* @kwopt KW_CFG_BOOT_REQUIRE_INFO bool
 * A start without a valid information block ends in kw_fatal_hook(6). 0: the firmware runs, on core 0 alone. */
#ifndef KW_CFG_BOOT_REQUIRE_INFO
#define KW_CFG_BOOT_REQUIRE_INFO 0
#endif

/* @kwopt KW_CFG_BOARD_CLOCK_INIT bool
 * The board defines kw_board_clock_init() (kw/board_clock.h), and every start calls it. 0: the firmware runs with
 * the clocks it finds. */
#ifndef KW_CFG_BOARD_CLOCK_INIT
#define KW_CFG_BOARD_CLOCK_INIT 0
#endif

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

/**
 * \~english @brief ==== systems ==== (kw/ident.h, log.h, counters.h, crash.h, supervise.h, recovery.h, diag.h, xfer.h: devices in
 *           use)
 * \~korean  @brief 가동 중인 장치의 시스템 기능(kw/ident.h, log.h, counters.h, crash.h, supervise.h, recovery.h, diag.h, xfer.h)
 */

/* @kwopt KW_CFG_IMAGE_INFO bool
 * The image says who it is: 28 bytes with versions, commit, chip and board, and behind them the build id, 20 bytes that the
 * linker computes over the finished image (kw/ident.h; "kw version FILE" prints them). 64 bytes of the load image. Needs
 * component diag. */
#ifndef KW_CFG_IMAGE_INFO
#define KW_CFG_IMAGE_INFO 0
#endif

/* @kwopt KW_CFG_LOG_LEVEL int 0..4
 * Highest level of the log (kw/log.h) that is compiled in: 1 errors, 2 warnings, 3 information, 4 debug. 0: no code at all.
 * About 1200 bytes of code, 15 for a call with one argument, 4 for every further one. */
#ifndef KW_CFG_LOG_LEVEL
#define KW_CFG_LOG_LEVEL 0
#endif

/* @kwopt KW_CFG_LOG_RING int 128..4096
 * Bytes of RAM for log records that are not output yet; a power of two. When it is full the oldest record goes. */
#ifndef KW_CFG_LOG_RING
#define KW_CFG_LOG_RING 512
#endif

/* @kwopt KW_CFG_LOG_TEXT bool
 * The texts of the log are in the image, about 25 bytes per call, and a terminal shows them. 0: the image holds numbers, and
 * the tool "kw log" finds the texts in the ELF file of the same build id. */
#ifndef KW_CFG_LOG_TEXT
#define KW_CFG_LOG_TEXT 0
#endif

/* @kwopt KW_CFG_LOG_DICT_BASE int 0x00100000..0xFFF00000
 * Address that stands for the first text of the log while KW_CFG_LOG_TEXT is 0. One megabyte from there on is used for
 * numbers only and must hold no memory: a chip that has some there names another free one in soc.cmake. A multiple of 1 MiB. */
#ifndef KW_CFG_LOG_DICT_BASE
#define KW_CFG_LOG_DICT_BASE 0xFFF00000
#endif

/* @kwopt KW_CFG_LOG_KEEP bool
 * The log of the run before a reset stays readable with the command log, for the same image and if the chip keeps its RAM. */
#ifndef KW_CFG_LOG_KEEP
#define KW_CFG_LOG_KEEP 0
#endif

/* @kwopt KW_CFG_LOG_SYNC bool
 * A log call of a thread that may block writes its line at once, for the first steps of a port. 0: the system work queue
 * writes it later. */
#ifndef KW_CFG_LOG_SYNC
#define KW_CFG_LOG_SYNC 0
#endif

/* @kwopt KW_CFG_COUNTERS bool
 * Counters with a name for drivers and applications (KW_COUNTER() in kw/counters.h), shown by the shell command status. 4 bytes
 * of RAM each. */
#ifndef KW_CFG_COUNTERS
#define KW_CFG_COUNTERS 0
#endif

/* @kwopt KW_CFG_MEM_STATS bool
 * Low-water marks of heaps and of the module memory and high-water marks of queues (4 bytes of RAM each). The shell command
 * status shows the system heap, the module memory and what kw_diag_watch_heap() and kw_diag_watch_queue() name. */
#ifndef KW_CFG_MEM_STATS
#define KW_CFG_MEM_STATS 0
#endif

/* @kwopt KW_CFG_CRASH_RECORD bool
 * Cause, registers and part of the stack of a crash are kept over the reset, at a fixed place that the next image finds,
 * whichever it is (kw/crash.h). The main free area of data RAM ends that much and 4096 bytes earlier; the 4096 are free
 * memory of their own, __kw_data_top_start in kw/linker.h. */
#ifndef KW_CFG_CRASH_RECORD
#define KW_CFG_CRASH_RECORD 0
#endif

/* @kwopt KW_CFG_CRASH_SIZE int 128..1024
 * Bytes of data RAM for the crash record, a multiple of 4; of 512 to save it on an eMMC; with
 * KW_CFG_EMMC_RELIABLE=1 a power cut leaves the old record or the new. */
#ifndef KW_CFG_CRASH_SIZE
#define KW_CFG_CRASH_SIZE 256
#endif

/* @kwopt KW_CFG_CRASH_SAVE bool
 * The start after a crash copies the record to the partition "crash", where it survives a loss of power. */
#ifndef KW_CFG_CRASH_SAVE
#define KW_CFG_CRASH_SAVE 0
#endif

/* @kwopt KW_CFG_SUPERVISE bool
 * Threads report within a time limit, and the hardware watchdog is fed only while all of them do (kw/supervise.h). */
#ifndef KW_CFG_SUPERVISE
#define KW_CFG_SUPERVISE 0
#endif

/* @kwopt KW_CFG_SUP_CLIENTS int 1..16
 * Threads that can be supervised at the same time. 8 bytes of RAM each. */
#ifndef KW_CFG_SUP_CLIENTS
#define KW_CFG_SUP_CLIENTS 4
#endif

/* @kwopt KW_CFG_RECOVERY bool
 * A table says what follows a fault or a fatal error: halt, end the thread, unload the module, reset (kw/recovery.h). The
 * subsystem defines kw_fault_hook() and kw_fatal_hook() then. */
#ifndef KW_CFG_RECOVERY
#define KW_CFG_RECOVERY 0
#endif

/* @kwopt KW_CFG_RECOVERY_SAFE_AFTER int 1..255
 * After so many abnormal starts in a row the system starts without its optional parts, loadable modules first. */
#ifndef KW_CFG_RECOVERY_SAFE_AFTER
#define KW_CFG_RECOVERY_SAFE_AFTER 3
#endif

/* @kwopt KW_CFG_RECOVERY_HALT_AFTER int 2..255
 * After so many abnormal starts in a row a failure stops the core instead of resetting the system. */
#ifndef KW_CFG_RECOVERY_HALT_AFTER
#define KW_CFG_RECOVERY_HALT_AFTER 6
#endif

/* @kwopt KW_CFG_DIAG_SHELL bool
 * Shell commands version, status, log, crash and reset, which "kw status", "kw log" and "kw crash" use, too. */
#ifndef KW_CFG_DIAG_SHELL
#define KW_CFG_DIAG_SHELL 0
#endif

/* @kwopt KW_CFG_XFER bool
 * Shell command xfer: binary data for another command, in blocks that are checked and asked for again (kw/xfer.h). */
#ifndef KW_CFG_XFER
#define KW_CFG_XFER 0
#endif

/* @kwopt KW_CFG_XFER_BLOCK int 16..1024
 * First size of such a block, bytes on the stack of the shell. After errors the blocks become smaller,
 * down to 16. */
#ifndef KW_CFG_XFER_BLOCK
#define KW_CFG_XFER_BLOCK 128
#endif

/**
 * \~english @brief ==== derived values: the littlefs options, for lfs.c and every user of kw/kw_fs.h ====
 * \~korean  @brief lfs.c와 kw/kw_fs.h를 사용하는 모든 코드에 적용할 littlefs 옵션의 파생 값
 */
#if KW_CFG_FS
#define LFS_NO_MALLOC
#define LFS_NO_ASSERT
#define LFS_NO_DEBUG
#define LFS_NO_WARN
#define LFS_NO_ERROR
#define LFS_NAME_MAX KW_CFG_FS_NAME_MAX
#endif

/**
 * \~english @brief ==== rules: run by a compiler probe at configure time and again in every compile ==== They may test options,
 *           KW_DT_* facts and the compiler's macros.
 * \~korean  @brief 구성 시 컴파일러 검사로 실행하고 컴파일할 때마다 다시 실행하는 규칙이다.
 *           옵션, KW_DT_* 정보, 컴파일러 매크로를 검사할 수 있다.
 */

/**
 * \~english @brief ranges, for builds without scripts/kwconf.py
 * \~korean  @brief scripts/kwconf.py 없이 빌드할 때의 범위 검사
 */
#if KW_CFG_NUM_CORES < 1 || KW_CFG_NUM_CORES > 32
#error "KW_CFG_NUM_CORES must be 1..32"
#endif
#if KW_CFG_PRIO_LEVELS < 4 || KW_CFG_PRIO_LEVELS > 32
#error "KW_CFG_PRIO_LEVELS must be 4..32"
#endif
#if KW_CFG_SHELL_HISTORY < 0 || KW_CFG_SHELL_HISTORY > 16
#error "KW_CFG_SHELL_HISTORY must be 0..16"
#endif

/**
 * \~english @brief cores
 * \~korean  @brief 코어
 */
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

/**
 * \~english @brief priorities and interrupt masking
 * \~korean  @brief 우선순위와 인터럽트 마스크
 */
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

/**
 * \~english @brief tick: a Cortex-M loads KW_CFG_CPU_HZ / KW_CFG_TICK_HZ - 1 into the 24-bit SysTick counter, which drops higher
 *           bits; 0 would stop it
 * \~korean  @brief Cortex-M은 24비트 SysTick 카운터에 KW_CFG_CPU_HZ / KW_CFG_TICK_HZ - 1을 넣는다.
 *           상위 비트는 잘리며 0이면 멈춘다.
 */
#if defined(__arm__) && (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ > 0x1000000 || KW_CFG_CPU_HZ / KW_CFG_TICK_HZ < 2)
#error "KW_CFG_TICK_HZ: KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2..16777216, the periods that SysTick can count"
#endif

/**
 * \~english @brief stacks
 * \~korean  @brief 스택
 */
#if KW_CFG_HANDLER_STACK_SIZE % 8 != 0 || KW_CFG_IDLE_STACK_SIZE % 8 != 0 || KW_CFG_SYS_WORKQ_STACK_SIZE % 8 != 0
#error "KW_CFG_HANDLER_STACK_SIZE, KW_CFG_IDLE_STACK_SIZE and KW_CFG_SYS_WORKQ_STACK_SIZE must be multiples of 8"
#endif
#if KW_CFG_MPU_STACK_GUARD && !defined(__arm__)
#error "KW_CFG_MPU_STACK_GUARD=1 is for Arm: there is no guard code for other CPUs"
#endif
#if KW_CFG_MPU_STACK_GUARD && defined(KW_CPU_KIND) && KW_CPU_KIND == 0x01u      /* KW_CPU_KIND_CM0 of kw/cpu_kind.h
     * kw/cpu_kind.h의 KW_CPU_KIND_CM0 */
#error "KW_CFG_MPU_STACK_GUARD=1 needs an MPU: a Cortex-M0 has none"
#endif
#if KW_CFG_MPU_STACK_GUARD && KW_CFG_IDLE_STACK_SIZE < 192
#error "KW_CFG_MPU_STACK_GUARD=1 needs KW_CFG_IDLE_STACK_SIZE >= 192"
#endif
#if defined(__riscv) && KW_CFG_IDLE_STACK_SIZE < 192
#error "KW_CFG_IDLE_STACK_SIZE must be at least 192 on RISC-V"
#endif
/**
 * \~english @brief What an idle stack has besides KW_CFG_IDLE_STACK_SIZE, which is for the loop and the frame of a switch.
 *           kw_log_kick() in the idle loop goes as deep as kw_work_submit() that wakes a thread: at most 232 bytes on a
 *           Cortex-M0, all calls added up. With 64 for the frame of a switch and 4 for the word at the bottom that is 300: 208
 *           besides the smallest KW_CFG_IDLE_STACK_SIZE, 96.
 * \~korean  @brief 유휴 스택에서 루프와 전환 프레임용 KW_CFG_IDLE_STACK_SIZE 외에 더 필요한 크기다.
 *           유휴 루프의 kw_log_kick()은 스레드를 깨우는 kw_work_submit()까지 호출한다. Cortex-M0에서 모든 호출을 합쳐 최대
 *           232바이트다. 전환 프레임 64바이트와 맨 아래 워드 4바이트를 합치면 300바이트다. 최소 KW_CFG_IDLE_STACK_SIZE인 96바이트
 *           외에 208바이트를 더 둔다.
 */
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_WORKQ
#define KW_IDLE_STACK_LOG 208
#else
#define KW_IDLE_STACK_LOG 0
#endif
#if !KW_CFG_SIM_BUS && defined(KW_DT_DATA_RAM_SIZE)
#if KW_CFG_NUM_CORES * (KW_CFG_HANDLER_STACK_SIZE + KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG) > KW_DT_DATA_RAM_SIZE / 2
#error "KW_CFG_NUM_CORES, KW_CFG_HANDLER_STACK_SIZE, KW_CFG_IDLE_STACK_SIZE: the per-core stacks take more than half of data RAM"
#endif
#endif

/**
 * \~english @brief memory map: the base of an image is the address of its vector table, that of a loader included
 * \~korean  @brief 메모리 맵에서 로더를 포함한 이미지의 기준 주소는 그 이미지의 벡터 테이블 주소다.
 */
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

/**
 * \~english @brief locks, interrupt cores, FPU, caches, time
 * \~korean  @brief 잠금, 인터럽트 담당 코어, FPU, 캐시, 시간
 */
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

/**
 * \~english @brief drivers and DMA
 * \~korean  @brief 드라이버와 DMA
 */
#if KW_CFG_DRIVER_MODULES && !KW_CFG_DRIVER_MODEL
#error "KW_CFG_DRIVER_MODULES=1: loadable drivers need the driver model: set KW_CFG_DRIVER_MODEL=1 or KW_CFG_DRIVER_MODULES=0"
#endif
#if KW_CFG_DMA_CACHE_LINE < 4 || (KW_CFG_DMA_CACHE_LINE & (KW_CFG_DMA_CACHE_LINE - 1)) != 0
#error "KW_CFG_DMA_CACHE_LINE: must be a power of two, at least 4"
#endif
#if KW_CFG_DMA_CACHE_LINE > 4 && KW_CFG_NUM_CORES > 1 && !KW_CFG_SIM_BUS
#error "KW_CFG_DMA_CACHE_LINE > 4 with several cores: every core has its own data cache and nothing keeps them coherent: switch the data cache off (KW_CFG_ARM_DCACHE=0)"
#endif

/**
 * \~english @brief buses and storage.
 *           An option that needs the driver model has no effect in a firmware without it, because the options of a board reach
 *           every image of the board; only the source of the tick must exist.
 * \~korean  @brief 버스와 저장 장치에 관한 규칙이다.
 *           보드 옵션은 그 보드의 모든 이미지에 전달되므로 드라이버 모델이 필요한 옵션은 해당 모델이 없는 펌웨어에서 효과가 없다.
 *           tick 소스만은 꼭 있어야 한다.
 */
#if (KW_CFG_SERIAL_RX_RING & (KW_CFG_SERIAL_RX_RING - 1)) != 0 || (KW_CFG_SERIAL_TX_RING & (KW_CFG_SERIAL_TX_RING - 1)) != 0
#error "KW_CFG_SERIAL_RX_RING and KW_CFG_SERIAL_TX_RING must be 0 or a power of two"
#endif
#if KW_CFG_RAMDISK_BYTES % 512 != 0
#error "KW_CFG_RAMDISK_BYTES must be a multiple of 512, the block of a RAM disk"
#endif
#if KW_CFG_TICK_FROM_SYSTIMER && (!KW_CFG_DRIVER_MODEL || KW_CFG_NUM_CORES > 1 || KW_CFG_TICKLESS)
#error "KW_CFG_TICK_FROM_SYSTIMER=1: the tick comes from a device: it needs KW_CFG_DRIVER_MODEL=1, one core and KW_CFG_TICKLESS=0"
#endif

/**
 * \~english @brief I2C
 * \~korean  @brief I2C 설정
 */
#if KW_CFG_I2C_MAP && !KW_CFG_I2C_TARGET
#error "KW_CFG_I2C_MAP=1 needs KW_CFG_I2C_TARGET=1: a port is the handler of a target"
#endif

/**
 * \~english @brief eMMC
 * \~korean  @brief eMMC 설정
 */
#if !KW_CFG_EMMC && (KW_CFG_MMC_DMA || KW_CFG_EMMC_CACHE || KW_CFG_EMMC_ERASE || KW_CFG_EMMC_RELIABLE || KW_CFG_EMMC_BOOT_WP || KW_CFG_EMMC_SLEEP || KW_CFG_EMMC_POWER_OFF_NOTIFY)
#error "KW_CFG_MMC_DMA and the features KW_CFG_EMMC_* need KW_CFG_EMMC=1"
#endif
#if (KW_CFG_EMMC_CACHE || KW_CFG_EMMC_POWER_OFF_NOTIFY) && !KW_CFG_STORAGE
#error "KW_CFG_EMMC_CACHE and KW_CFG_EMMC_POWER_OFF_NOTIFY need KW_CFG_STORAGE=1: a reset flushes the eMMC through kw_storage_sync_all()"
#endif

/**
 * \~english @brief boot
 * \~korean  @brief 부팅
 */
#if KW_CFG_BOOT_REQUIRE_INFO && !KW_CFG_BOOT
#error "KW_CFG_BOOT_REQUIRE_INFO=1 needs KW_CFG_BOOT=1, which reads the information block"
#endif
#if KW_CFG_UPDATE && (!KW_CFG_BOOT || !KW_CFG_STORAGE)
#error "KW_CFG_UPDATE=1 needs KW_CFG_BOOT=1 and KW_CFG_STORAGE=1: the updater knows its slots from the information block and writes them through the partition layer"
#endif
#if KW_CFG_UPDATE_SHELL && (!KW_CFG_UPDATE || !KW_CFG_SHELL)
#error "KW_CFG_UPDATE_SHELL=1 needs KW_CFG_UPDATE=1 and KW_CFG_SHELL=1: it adds commands of the updater to the shell"
#endif

/**
 * \~english @brief subsystems
 * \~korean  @brief 하위 시스템
 */
#if KW_CFG_STORAGE_GUARD_LATCH && KW_CFG_STORAGE_GUARD < 2
#error "KW_CFG_STORAGE_GUARD_LATCH=1 needs KW_CFG_STORAGE_GUARD=2, which keeps the record of the trip"
#endif
#if KW_CFG_FS_LOOKAHEAD % 8 != 0
#error "KW_CFG_FS_LOOKAHEAD must be a multiple of 8"
#endif
#if KW_CFG_FS_BLOCK_CYCLES == 0
#error "KW_CFG_FS_BLOCK_CYCLES must not be 0, which littlefs does not support: -1 switches the wear levelling of metadata off"
#endif
#if KW_CFG_MOD_APP_PRIO != 255 && KW_CFG_MOD_APP_PRIO >= KW_CFG_PRIO_LEVELS
#error "KW_CFG_MOD_APP_PRIO must be below KW_CFG_PRIO_LEVELS, or 255"
#endif

/**
 * \~english @brief systems
 * \~korean  @brief 시스템
 */
#if (KW_CFG_LOG_RING & (KW_CFG_LOG_RING - 1)) != 0
#error "KW_CFG_LOG_RING must be a power of two"
#endif
#if KW_CFG_LOG_DICT_BASE % 0x100000 != 0
#error "KW_CFG_LOG_DICT_BASE must be a multiple of 1 MiB (0x100000)"
#endif
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_LOG_TEXT && !KW_CFG_IMAGE_INFO
#error "KW_CFG_LOG_LEVEL above 0 with KW_CFG_LOG_TEXT=0 needs KW_CFG_IMAGE_INFO=1: the texts are found by the build id"
#endif
#if KW_CFG_LOG_KEEP && !KW_CFG_IMAGE_INFO
#error "KW_CFG_LOG_KEEP=1 needs KW_CFG_IMAGE_INFO=1: a kept log belongs to one image, known by its build id"
#endif
#if KW_CFG_CRASH_SIZE % 4 != 0
#error "KW_CFG_CRASH_SIZE must be a multiple of 4"
#endif
#if KW_CFG_CRASH_RECORD && !KW_CFG_IMAGE_INFO
#error "KW_CFG_CRASH_RECORD=1 needs KW_CFG_IMAGE_INFO=1: the record names its image by the build id"
#endif
#if KW_CFG_CRASH_SAVE && !(KW_CFG_CRASH_RECORD && KW_CFG_STORAGE)
#error "KW_CFG_CRASH_SAVE=1 needs KW_CFG_CRASH_RECORD=1 and KW_CFG_STORAGE=1"
#endif
#if KW_CFG_RECOVERY && !KW_CFG_CRASH_RECORD
#error "KW_CFG_RECOVERY=1 needs KW_CFG_CRASH_RECORD=1, which counts the abnormal starts"
#endif
#if KW_CFG_RECOVERY_HALT_AFTER <= KW_CFG_RECOVERY_SAFE_AFTER
#error "KW_CFG_RECOVERY_HALT_AFTER must be larger than KW_CFG_RECOVERY_SAFE_AFTER"
#endif
#if KW_CFG_RECOVERY && KW_CFG_MODULES && !KW_CFG_WORKQ
#error "KW_CFG_RECOVERY=1 with KW_CFG_MODULES=1 needs KW_CFG_WORKQ=1: the system work queue unloads a module that failed"
#endif
/**
 * \~english @brief The unload of a module that crashed used 1092 bytes on a Cortex-M0 and 996 on a Cortex-M3 with a file on a RAM
 *           disk to close, and 204 and 164 without one (tests/emu/test_crash.py).
 *           The rest is for the driver of a real disk and for exit() of a module.
 * \~korean  @brief 비정상 종료한 모듈을 언로드할 때 RAM 디스크에서 닫을 파일이 있으면 Cortex-M0에서 1092바이트, Cortex-M3에서
 *           996바이트를 썼다.
 *           없으면 각각 204바이트와 164바이트를 썼다(tests/emu/test_crash.py). 나머지는 실제 디스크의 드라이버와 모듈의 exit()에
 *           쓴다.
 */
#if KW_CFG_RECOVERY && KW_CFG_MODULES && KW_CFG_SYS_WORKQ_STACK_SIZE < 1024
#error "KW_CFG_RECOVERY=1 with KW_CFG_MODULES=1 needs KW_CFG_SYS_WORKQ_STACK_SIZE of at least 1024: a module is unloaded there"
#endif
#if KW_CFG_RECOVERY && KW_CFG_MODULES && KW_CFG_FS && KW_CFG_SYS_WORKQ_STACK_SIZE < 2304
#error "KW_CFG_RECOVERY=1 with KW_CFG_MODULES=1 and KW_CFG_FS=1 needs KW_CFG_SYS_WORKQ_STACK_SIZE of at least 2304: the files of a module are closed there"
#endif
#if KW_CFG_SUPERVISE && KW_CFG_WDT_SERVICE
#error "KW_CFG_SUPERVISE=1 and KW_CFG_WDT_SERVICE=1 would both feed the watchdog: choose one"
#endif
#if (KW_CFG_DIAG_SHELL || KW_CFG_XFER) && !KW_CFG_SHELL
#error "KW_CFG_DIAG_SHELL=1 and KW_CFG_XFER=1 add shell commands: they need KW_CFG_SHELL=1"
#endif
#if KW_CFG_DIAG_SHELL && !KW_CFG_IMAGE_INFO
#error "KW_CFG_DIAG_SHELL=1 needs KW_CFG_IMAGE_INFO=1: the command version prints it"
#endif
#if KW_CFG_TRIG && KW_CFG_TRIG_SOFT && !defined(KW_DT_TRIG_SOFT_IRQ)
#error "KW_CFG_TRIG_SOFT=1 needs a spare interrupt line: a devicetree node with compatible kw,trig-soft and the label trig_soft"
#endif
#if KW_CFG_TRIG && KW_CFG_TRIG_SOFT && defined(__riscv)
#error "KW_CFG_TRIG_SOFT=1: software cannot pend a line of a RISC-V PLIC (kw_arch_irq_pend() in kw/drv_arch.h)"
#endif

#endif /* KW_CONFIG_H / KW_CONFIG_H 끝 */
