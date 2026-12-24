<!-- Generated: scripts/kwconf.py doc (target doc-options). Do not edit. -->
# Configuration options

| Option | Type | Values | Default | Meaning |
|---|---|---|---|---|
| `KW_CFG_NUM_CORES` | int | 1..32 | 16 | CPU cores the kernel is built for. Every core costs RAM (192 + 8 x KW_CFG_PRIO_LEVELS bytes, its idle stack and its handler stack), whether the chip has it or not: each board sets its number. |
| `KW_CFG_PRIO_LEVELS` | int | 4..32 | 32 | Thread priority levels, 0 = most urgent. 8 bytes of RAM per level and core. |
| `KW_CFG_TICK_HZ` | int | 1..100000 | 1000 | Kernel tick frequency, a divisor of 1000000. KW_MS() compiles it into modules. Cortex-M: KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2..16777216, the periods that SysTick can count. |
| `KW_CFG_TICK_CORE` | int | 0..31 | 0 | Core whose tick interrupt advances kernel time and runs timeouts and timers. |
| `KW_CFG_TIME_SLICE_TICKS` | int | 0..65535 | 10 | Round-robin time slice, in ticks, of threads of equal priority. 0: no time slicing, and no code for it. |
| `KW_CFG_TICKLESS` | bool | 0 or 1 | 0 | Idle cores stop their tick; time comes from a clock that all cores share, and a one-shot alarm wakes the system for the next timeout. On Arm the SoC must have such a clock (KW_SOC_HAS_SHARED_COUNTER). |
| `KW_CFG_LOCK_STATS` | bool | 0 or 1 | 0 | Count kernel lock acquisitions in kw_lock_stat (tests, tuning). |
| `KW_CFG_WORKQ` | bool | 0 or 1 | 1 | Work queues (component work). |
| `KW_CFG_SYS_WORKQ_STACK_SIZE` | int | 256..65536 | 1024 | Stack of the system work queue thread, bytes. |
| `KW_CFG_SYS_WORKQ_PRIO` | int | 0..255 | 255 | Priority of the system work queue thread. 255: one above the lowest. |
| `KW_CFG_ATOMIC_BACKEND` | enum | KW_ATOMIC_NATIVE, KW_ATOMIC_UP, KW_ATOMIC_SWLOCK, KW_ATOMIC_SYNCLOCK | KW_ATOMIC_UP (depends on other options) | How 32-bit atomic operations and lock words between cores are made. NATIVE: exclusive accesses of the CPU; with several cores the bus needs a global exclusive monitor. SWLOCK: one software lock made of plain accesses. SYNCLOCK: one cell of the hardware lock of the SoC. UP: one core, interrupts masked. One core: UP. Several cores: the SoC or board must choose. |
| `KW_CFG_HANDLER_STACK_SIZE` | int | 256..65536 | 1024 | Handler (exception) stack per core, bytes; start code and main() run on it, too. No u suffix: the linker script reads the value. |
| `KW_CFG_IDLE_STACK_SIZE` | int | 96..65536 | 512 | Idle thread stack per core, bytes. |
| `KW_CFG_CPU_HZ` | int | 1..4000000000 | 100000000u | Core clock: feeds SysTick and the busy wait. The highest rate the image can run at, at least 1 MHz. |
| `KW_CFG_KERNEL_IRQ_PRIO` | int | 0..255 | 0 | 0: the kernel masks with PRIMASK. Else the BASEPRI value it masks with (ARMv7-M only); more urgent interrupts are never masked and must not call the kernel. The value must be representable by the priority bits the SoC implements (with 3 bits: a multiple of 0x20). |
| `KW_CFG_MPU_STACK_GUARD` | bool | 0 or 1 | 0 | An MPU region over the low end of the running thread's stack: an overflow faults at once. Arm only. Needs a SoC whose cores have an MPU (KW_SOC_HAS_MPU): a Cortex-M0 never has one. |
| `KW_CFG_SWLOCK_VARIANT` | enum | KW_SWLOCK_ASYM, KW_SWLOCK_TURN, KW_SWLOCK_LITERAL | KW_SWLOCK_TURN | Software lock. TURN: every core gets in after a bounded number of others. ASYM: without the turn word, only core 0 is safe from starvation. LITERAL: every contender gives up (livelocks in step). |
| `KW_CFG_SWLOCK_WORD_FLAGS` | bool | 0 or 1 | 1 | 1: one 32-bit flag word per core. 0: one byte per core in one word (up to 4 cores); only for RAM in which a byte store leaves the neighbouring bytes alone. |
| `KW_CFG_KLOCK_FAIR` | bool | 0 or 1 | 1 or 0 (depends on other options) | 1: the kernel lock is a ticket lock (first come, first served). 0: a test-and-set word. |
| `KW_CFG_SMP_BARRIER` | bool | 0 or 1 | 1 | 0 removes the barriers between cores. Cortex-M0, M0+, M3 and M4 only, on a bus without write buffers that the core does not see. |
| `KW_CFG_ATOMIC_SELFTEST` | bool | 0 or 1 | 1 or 0 (depends on other options) | Core 0 and each core it starts add to one word at the same time; a wrong sum calls kw_fatal_hook(5). Finds a SoC without a global exclusive monitor. |
| `KW_CFG_LOCK_DEBUG` | bool | 0 or 1 | 0 | Check lock discipline: kernel lock taken twice by one core, waiter counts changed without it, software lock entered twice. A violation calls kw_fatal_hook(2). |
| `KW_CFG_SYNCLOCK_STUB` | bool | 0 or 1 | 0 | 1 allows building a SoC whose hardware lock access is a placeholder. |
| `KW_CFG_SIM_SYNCLOCK_STYLE` | int | 1..2 | 1 | Host model of the lock cell. 1: a read claims it. 2: write the own id, read it back. |
| `KW_CFG_SMP_START_POLLS` | int | 1000..100000000 | 1000000 | How often core 0 looks for the answer of a core before it goes on without it. |
| `KW_CFG_IRQ_CORE` | int | 0..31 | 0 | The core that takes all device interrupts. If it does not answer at start, kw_arch_start_secondaries() ends in kw_fatal_hook(5). |
| `KW_CFG_VECTOR_MODE` | enum | KW_VECTOR_VTOR, KW_VECTOR_RELAY, KW_VECTOR_REMAP | KW_VECTOR_RELAY or KW_VECTOR_VTOR (depends on other options) | How an Arm image installs its vector table: VTOR register, word in the boot share block that the ROM forwards through, or SoC remap. Cortex-M0+ with VTOR: set VTOR. |
| `KW_CFG_ARM_SYSTICK` | bool | 0 or 1 | 1 | 1: SysTick is the tick of every core. 0: a SoC timer calls kw_tick_isr() on every core. |
| `KW_CFG_FPU` | bool | 0 or 1 | 1 or 0 (depends on other options) | 1: the firmware switches the FPU on and FPU registers are part of the thread context. Default: 1 when the CPU kind has an FPU. 0 on such a kind is legal: the FPU stays off, an FP instruction faults, and the build refuses an image that holds one. 1 on a kind without FPU is refused. |
| `KW_CFG_ARM_CACHE` | bool | 0 or 1 | 0 | Cortex-M7 with caches fitted. The next two options switch them on. |
| `KW_CFG_ARM_ICACHE` | bool | 0 or 1 | KW_CFG_ARM_CACHE | Switch the instruction cache on at start (needs KW_CFG_ARM_CACHE). |
| `KW_CFG_ARM_DCACHE` | bool | 0 or 1 | 1 or 0 (depends on other options) | Switch the data cache on at start (needs KW_CFG_ARM_CACHE; one core only). |
| `KW_CFG_ARM_M7_BASEPRI_ERRATUM` | bool | 0 or 1 | 0 | Cortex-M7 r0p0, r0p1 with KW_CFG_KERNEL_IRQ_PRIO: raise BASEPRI with interrupts off. |
| `KW_CFG_RISCV_SMRNMI` | bool | 0 or 1 | 0 | Set mnstatus.NMIE at the start of every core: for cores with the extension Smrnmi, which take no interrupt before. |
| `KW_CFG_RISCV_SMDBLTRP` | bool | 0 or 1 | 0 | Clear mstatush.MDT at the start of every core: for cores with the extension Smdbltrp, which cannot unmask before. |
| `KW_CFG_FW` | bool | 0 or 1 | 1 | Event framework: actors, events, publish/subscribe (component fw). |
| `KW_CFG_FW_MAX_SIG` | int | 1..1024 | 64 | Highest signal number + 1 for publish/subscribe. 4 bytes of RAM each. |
| `KW_CFG_FW_MAX_POOLS` | int | 1..8 | 3 | Event pools. 16 bytes of RAM each. |
| `KW_CFG_FW_MAX_ACTORS` | int | 1..32 | 32 | Actors; 32 is the width of the subscriber mask. 4 bytes of RAM each. |
| `KW_CFG_SHELL` | bool | 0 or 1 | 1 | Command shell (component shell), and the shell commands of other subsystems. |
| `KW_CFG_SHELL_LINE` | int | 16..255 | 80 | Line buffer of the shell, bytes: a command line has at most one character less. |
| `KW_CFG_SHELL_ARGS` | int | 1..32 | 8 | Most words of a command. |
| `KW_CFG_SHELL_HISTORY` | int | 0..16 | 4 | Lines recalled with the up arrow, KW_CFG_SHELL_LINE bytes each. 0: no history code. |
| `KW_CFG_SHELL_THREADS` | int | 1..64 | 24 | Most threads that ps can show. 56 bytes of RAM each. |
| `KW_CFG_FS` | bool | 0 or 1 | 1 | littlefs and its glue (components fs, littlefs). |
| `KW_CFG_FS_CACHE` | int | 16..4096 | 64 | Cache bytes: two caches per file system, one per open file. Must divide the block size and be a multiple of the device's read and program sizes. |
| `KW_CFG_FS_LOOKAHEAD` | int | 8..1024 | 16 | Free-block lookahead bitmap, bytes, a multiple of 8. |
| `KW_CFG_FS_BLOCK_CYCLES` | int | -1..1000000 | 500 | Erase cycles before littlefs moves metadata to another block; -1: never. 0 is not allowed. |
| `KW_CFG_FS_NAME_MAX` | int | 1..255 | 63 | Longest file name (LFS_NAME_MAX). Stored in the superblock: an existing volume keeps its value. |
| `KW_CFG_MODULES` | bool | 0 or 1 | 1 | Loader for module files (component module). |
| `KW_CFG_USERSPACE` | bool | 0 or 1 | 0 | User programs run unprivileged behind system calls. Not implemented yet: must be 0. |
| `KW_CFG_DRIVER_MODEL` | bool | 0 or 1 | 1 | 1: driver objects, device states and tables, kw_dev_*, kw_irq_dispatch(). 0: a small firmware without devices leaves all of it out. |
| `KW_CFG_DRIVER_MODULES` | bool | 0 or 1 | 1 or 0 (depends on other options) | kw_driver_register() and friends: drivers that arrive in a loadable module. |
| `KW_CFG_DRIVER_DEBUG` | bool | 0 or 1 | 0 | Count class calls to devices that are not ready (kw_dev_unready_calls). |
| `KW_CFG_SIM_BUS` | bool | 0 or 1 | 0 | Register accesses, interrupt lines, delays and DMA mappings go to the simulated bus of arch/sim. Pinned to 1 in the host tree. |
| `KW_CFG_DMA_CACHE_LINE` | int | 4..128 | 32 or 4 (depends on other options) | Alignment in bytes of buffers shared with a DMA-capable device: the line of the data cache (32 on a Cortex-M7 with the data cache on), 4 without one. More than 4: kw_dma_map() cleans and invalidates the data cache. |
| `KW_CFG_POSIX` | bool | 0 or 1 | 0 | POSIX-named calls for user programs. Not implemented yet: must be 0. |
| `KW_CFG_FMT_LL` | bool | 0 or 1 | 0 | 64-bit conversions (%lld %llu %llx) in kw_vfmt(), the formatter of the shell and of printf(). About 240 bytes of code (Cortex-M0; 130 on Cortex-M3) and 72 bytes of stack. |
| `KW_CFG_BOOT_VERSION` | int | 0..4294967295 | 0u | Version of the firmware in the header of its image file (IMAGE.img). A later release has a higher number: loaders prefer it and the updater refuses a lower one. 0: none, the build makes no image file. |
| `KW_CFG_BOOT_MIN_BL1` | int | 0..4294967295 | 0u | Image header: lowest version of the BL1 that may load this firmware. 0: any BL1, and the ROM may start the firmware directly; a firmware that must not run without a BL1 says at least 1. |
| `KW_CFG_BOOT_MIN_ROM` | int | 0..65535 | 0 | Image header: lowest version of the ROM code that this firmware runs with. 0: any. |
| `KW_CFG_BOOT_ROLLBACK_LEVEL` | int | 0..4294967295 | 0u | Image header: anti-rollback level. A loader that keeps a floor refuses an image whose level is lower. |
