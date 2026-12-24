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
| `KW_CFG_HEAP_TLSF` | bool | 0 or 1 | 0 | Engine of kw_heap_...(). 0: a list of the free blocks, small, its time grows with their number. 1: TLSF, a bounded time whatever the heap looks like, about 0.9 KB more code and a table at the start of every heap (doc/heap.md). |
| `KW_CFG_HEAP_TLSF_MAX_LOG2` | int | 10..30 | 17 | TLSF: log2 of the bytes of the largest region and block of any heap; a larger region is cut. 36 bytes of every heap per step when KW_CFG_HEAP_TLSF_SL_LOG2 is 3. |
| `KW_CFG_HEAP_TLSF_SL_LOG2` | int | 2..5 | 3 | TLSF: log2 of the number of lists per doubling of the block size. 3 suits a heap of 16 KB, 4 one of 64 KB and more. |
| `KW_CFG_SYS_HEAP` | bool | 0 or 1 | 0 | The system heap: kw_malloc() and kw_free() on all RAM that the image leaves free, every memory node of the devicetree included (doc/heap.md). |
| `KW_CFG_ATOMIC_BACKEND` | enum | KW_ATOMIC_NATIVE, KW_ATOMIC_UP, KW_ATOMIC_SWLOCK, KW_ATOMIC_SYNCLOCK | KW_ATOMIC_UP (depends on other options) | How 32-bit atomic operations and lock words between cores are made. NATIVE: exclusive accesses of the CPU; with several cores the bus needs a global exclusive monitor. SWLOCK: one software lock made of plain accesses. SYNCLOCK: one cell of the hardware lock of the SoC. UP: one core, interrupts masked. One core: UP. Several cores: the SoC or board must choose. |
| `KW_CFG_HANDLER_STACK_SIZE` | int | 256..65536 | 1024 | Handler (exception) stack per core, bytes; start code and main() run on it, too. No u suffix: the linker script reads the value. |
| `KW_CFG_IDLE_STACK_SIZE` | int | 96..65536 | 512 | Idle thread stack per core, bytes. |
| `KW_CFG_CPU_HZ` | int | 1..4000000000 | 100000000u | Core clock: feeds SysTick and the busy wait. The highest rate the image can run at, at least 1 MHz. |
| `KW_CFG_KERNEL_IRQ_PRIO` | int | 0..255 | 0 | 0: the kernel masks with PRIMASK. Else the BASEPRI value it masks with (ARMv7-M only); more urgent interrupts are never masked and must not call the kernel. The value must be representable by the priority bits the SoC implements (with 3 bits: a multiple of 0x20). |
| `KW_CFG_MPU_STACK_GUARD` | bool | 0 or 1 | 0 | An MPU region over the low end of the running thread's stack: an overflow faults at once. Arm only. Needs a SoC whose cores have an MPU (KW_SOC_HAS_MPU): a Cortex-M0 never has one. Takes 32 bytes of every stack and up to 32 to reach their alignment, with KW_CFG_FPU 128 bytes and up to 124: align the stacks of such an image to 128 bytes. |
| `KW_CFG_SWLOCK_VARIANT` | enum | KW_SWLOCK_ASYM, KW_SWLOCK_TURN, KW_SWLOCK_LITERAL | KW_SWLOCK_TURN | Software lock. TURN: every core gets in after a bounded number of others. ASYM: without the turn word, only core 0 is safe from starvation. LITERAL: every contender gives up (livelocks in step). |
| `KW_CFG_SWLOCK_WORD_FLAGS` | bool | 0 or 1 | 1 | 1: one 32-bit flag word per core. 0: one byte per core in one word (up to 4 cores); only for RAM in which a byte store leaves the neighbouring bytes alone. |
| `KW_CFG_KLOCK_FAIR` | bool | 0 or 1 | 1 or 0 (depends on other options) | 1: the kernel lock is a ticket lock (first come, first served). 0: a test-and-set word. |
| `KW_CFG_SMP_BARRIER` | bool | 0 or 1 | 1 | 0 removes the barriers between cores. Cortex-M0, M0+, M3 and M4 only, on a bus without write buffers that the core does not see. |
| `KW_CFG_ATOMIC_SELFTEST` | bool | 0 or 1 | 1 or 0 (depends on other options) | Core 0 and each core it starts add to one word at the same time; a wrong sum calls kw_fatal_hook(5). Finds a SoC without a global exclusive monitor. |
| `KW_CFG_LOCK_DEBUG` | bool | 0 or 1 | 0 | Check lock discipline: kernel lock taken twice by one core, waiter counts changed without it, software lock entered twice. A violation calls kw_fatal_hook(2). |
| `KW_CFG_SYNCLOCK_STUB` | bool | 0 or 1 | 0 | 1 allows building a SoC whose hardware lock access is a placeholder. |
| `KW_CFG_SIM_SYNCLOCK_STYLE` | int | 1..2 | 1 | Host model of the lock cell. 1: a read claims it. 2: write the own id, read it back. |
| `KW_CFG_SMP_START_POLLS` | int | 1000..100000000 | 1000000 | How often core 0 looks for the answer of a core before it goes on without it. |
| `KW_CFG_IRQ_CORE` | int | 0..31 | 0 | The core that takes all device interrupts. If it does not answer at start, kw_arch_start_secondaries() ends in kw_fatal_hook(5). Must be 0 on a board with a device that is probed before the scheduler starts: console, system timer, watchdog. |
| `KW_CFG_VECTOR_MODE` | enum | KW_VECTOR_VTOR, KW_VECTOR_RELAY, KW_VECTOR_REMAP | KW_VECTOR_RELAY or KW_VECTOR_VTOR (depends on other options) | How an Arm image installs its vector table: VTOR register, word in the boot share block that the ROM forwards through, or SoC remap. Cortex-M0+ with VTOR: set VTOR. |
| `KW_CFG_ARM_SYSTICK` | bool | 0 or 1 | 1 | 1: SysTick is the tick of every core. 0: a SoC timer calls kw_tick_isr() on every core. |
| `KW_CFG_FPU` | bool | 0 or 1 | 1 or 0 (depends on other options) | 1: the firmware switches the FPU on and FPU registers are part of the thread context. Default: 1 when the CPU kind has an FPU. 0 on such a kind is legal: the FPU stays off, an FP instruction faults, and the build refuses an image that holds one. 1 on a kind without FPU is refused. |
| `KW_CFG_ARM_CACHE` | bool | 0 or 1 | 0 | Cortex-M7 with caches fitted. The next two options switch them on. |
| `KW_CFG_ARM_ICACHE` | bool | 0 or 1 | KW_CFG_ARM_CACHE | Switch the instruction cache on at start (needs KW_CFG_ARM_CACHE). |
| `KW_CFG_ARM_DCACHE` | bool | 0 or 1 | 1 or 0 (depends on other options) | Switch the data cache on at start (needs KW_CFG_ARM_CACHE; one core only). |
| `KW_CFG_ARM_M7_BASEPRI_ERRATUM` | bool | 0 or 1 | 0 | Cortex-M7 r0p0, r0p1 with KW_CFG_KERNEL_IRQ_PRIO: raise BASEPRI with interrupts off. |
| `KW_CFG_RISCV_SMRNMI` | bool | 0 or 1 | 0 | Set mnstatus.NMIE at the start of every core: for cores with the extension Smrnmi, which take no interrupt before. |
| `KW_CFG_RISCV_SMDBLTRP` | bool | 0 or 1 | 0 | Clear mstatush.MDT at the start of every core: for cores with the extension Smdbltrp, which cannot unmask before. |
| `KW_CFG_FW` | bool | 0 or 1 | 0 | Event framework: actors, events, publish/subscribe (component fw). |
| `KW_CFG_FW_MAX_SIG` | int | 1..1024 | 64 | Highest signal number + 1 for publish/subscribe. 4 bytes of RAM each. |
| `KW_CFG_FW_MAX_POOLS` | int | 1..8 | 3 | Event pools. 16 bytes of RAM each. |
| `KW_CFG_FW_MAX_ACTORS` | int | 1..32 | 32 | Actors; 32 is the width of the subscriber mask. 4 bytes of RAM each. |
| `KW_CFG_SHELL` | bool | 0 or 1 | 0 | Command shell (component shell), and the shell commands of other subsystems. |
| `KW_CFG_SHELL_LINE` | int | 16..255 | 80 | Line buffer of the shell, bytes: a command line has at most one character less. |
| `KW_CFG_SHELL_ARGS` | int | 1..32 | 8 | Most words of a command. |
| `KW_CFG_SHELL_HISTORY` | int | 0..16 | 4 | Lines recalled with the up arrow, KW_CFG_SHELL_LINE bytes each. 0: no history code. |
| `KW_CFG_SHELL_THREADS` | int | 1..64 | 24 | Most threads that ps can show. 64 bytes of RAM each. |
| `KW_CFG_FS` | bool | 0 or 1 | 0 | littlefs and its glue (components fs, littlefs). |
| `KW_CFG_FS_CACHE` | int | 16..4096 | 64 | Cache bytes: two caches per file system, one per open file. Must divide the block size and be a multiple of the device's read and program sizes. |
| `KW_CFG_FS_LOOKAHEAD` | int | 8..1024 | 16 | Free-block lookahead bitmap, bytes, a multiple of 8. |
| `KW_CFG_FS_BLOCK_CYCLES` | int | -1..1000000 | 500 | Erase cycles before littlefs moves metadata to another block; -1: never. 0 is not allowed. |
| `KW_CFG_FS_NAME_MAX` | int | 1..255 | 63 | Longest file name (LFS_NAME_MAX). Stored in the superblock: an existing volume keeps its value. |
| `KW_CFG_MODULES` | bool | 0 or 1 | 0 | Loadable modules: loader and registry (component module), and what kernel, drivers and shell need for an unload. |
| `KW_CFG_MOD_KILL_WAIT_MS` | int | 1..10000 | 100 | Longest time that an unload waits for threads and work handlers of the module to end, milliseconds. |
| `KW_CFG_MOD_APP_PRIO` | int | 0..255 | 255 | Priority of a program whose file names none; below KW_CFG_PRIO_LEVELS. 255: the lowest priority - 2. |
| `KW_CFG_DRIVER_MODEL` | bool | 0 or 1 | 1 | 1: driver objects, device states and tables, kw_dev_*, kw_irq_dispatch(). 0: a small firmware without devices leaves all of it out. |
| `KW_CFG_DRIVER_MODULES` | bool | 0 or 1 | 0 | kw_driver_register() and friends: drivers that arrive in a loadable module. An image whose devicetree has a device that waits for one (DT_MODULES) must set it. |
| `KW_CFG_DRIVER_DEBUG` | bool | 0 or 1 | 0 | Count class calls to devices that are not ready (kw_dev_unready_calls). |
| `KW_CFG_SIM_BUS` | bool | 0 or 1 | 0 | Register accesses, interrupt lines, delays and DMA mappings go to the simulated bus of arch/sim. Pinned to 1 in the host tree. |
| `KW_CFG_DMA_CACHE_LINE` | int | 4..128 | 32 or 4 (depends on other options) | Alignment in bytes of buffers shared with a DMA-capable device: the line of the data cache (32 on a Cortex-M7 with the data cache on), 4 without one. More than 4: kw_dma_map() cleans and invalidates the data cache. |
| `KW_CFG_SERIAL_RX_RING` | int | 0..4096 | 0 | Bytes of receive ring in every serial port (0 or a power of two). 0: no ring: reads poll the hardware FIFO once per tick. Cost when on: the value + 48 B of RAM per port, about 200 B of code once. |
| `KW_CFG_SERIAL_TX_RING` | int | 0..4096 | 0 | Bytes of transmit ring in every serial port (0 or a power of two). 0: no ring: a write fills the hardware FIFO and busy-waits for room. Cost when on: the value + 80 B of RAM per port, about 490 B of code once. |
| `KW_CFG_I2C_TARGET` | bool | 0 or 1 | 0 | Target (slave) role of the I2C class: other controllers on the bus write to and read from this system, which serves them in the interrupt handler (kw_i2c_target_register()). Cost when on, Cortex-M3: about 1.6 KB of code in the class, 0.9 KB in a driver, 96 B of RAM per bus, also where the image has the driver and no target: such an image sets 0. 0: no byte of it. |
| `KW_CFG_I2C_TARGET_SLOTS` | int | 1..8 | 2 | Most own addresses per I2C controller in the target role; a controller may have fewer. 4 B of RAM each, per bus. |
| `KW_CFG_I2C_TARGET_HOLD_MS` | int | 1..60000 | 25 | Milliseconds that a target may hold the clock line of the bus, if its struct kw_i2c_target does not say so itself. Nobody else can use the bus meanwhile. Afterwards the rest of the exchange is refused. |
| `KW_CFG_I2C_MAP` | bool | 0 or 1 | 0 | Frames for I2C targets (kw/drivers/i2c_map.h): commands with sub-address, length, parameters and data, each with a function of the application that sees and decides everything, or with fixed rules. Needs KW_CFG_I2C_TARGET=1. Cost when used, Cortex-M3: up to 3.5 KB of code and 22 to 128 B for each ready-made function that a command names; RAM: 124 B per own address and its room for the bytes of a frame, 12 B for each unit on it; a command is 28 B of constants. |
| `KW_CFG_I2C_REC_MAX` | int | 16..256 | 48 | Longest message in bytes, head included, that kw_i2c_do_msgq() puts into a queue: 16 bytes and the data. The interrupt handler builds it on its stack. |
| `KW_CFG_I2C_TIMEOUT_MS` | int | 1..60000 | 100 | Milliseconds allowed for one I2C message, on top of its time on the wire, until kw_i2c_set_timeout() changes the value of a bus. |
| `KW_CFG_SPI_NOR_READ_ONLY` | bool | 0 or 1 | 0 | The SPI NOR driver writes nothing: program, erase, protection, seals, and program and erase of the security registers answer KW_ENOTSUP. It never sets the quad enable bit of the chip, uses four lines only where the bit is set already, and does not obey kw,protect-at-start. Saves about 4 KB of code. |
| `KW_CFG_SPI_NOR_SOFT_RESET` | bool | 0 or 1 | 0 | The SPI NOR driver resets the chip (opcodes 66h and 99h, then 100 us) before it reads the ID, whatever the chip may be doing then. Without it the pair is sent once the chip is known and idle. About 36 B of code. |
| `KW_CFG_SPI_NOR_SFDP` | bool | 0 or 1 | 1 | The SPI NOR driver asks a chip that is not in its table for the size and the 4 KiB erase command (SFDP, opcode 5Ah). 0: the ID and the property size decide. About 200 B of code. |
| `KW_CFG_RAMDISK_BYTES` | int | 2048..1048576 | 8192 | Memory of each enabled kw,ramdisk device, in .bss: a multiple of 512. No such device: nothing. |
| `KW_CFG_STORAGE` | bool | 0 or 1 | 0 | Partition layer (component storage): kw_part_*(), kw_blockdev_from_partition(), and kw_storage_sync_all() before a reset. 680 to 950 B of code (Cortex-M0; 620 to 910 on Cortex-M3), by the number of storage classes in the image; on a devicetree without partitions 140 B: functions that refuse, and kw_storage_sync_all(). |
| `KW_CFG_TICK_FROM_SYSTIMER` | bool | 0 or 1 | 0 | The kernel tick comes from the device of /chosen/kw,system-timer instead of the timer of the CPU, for a chip without one: one core, not tickless. About 120 B of code. |
| `KW_CFG_WDT_NOWAYOUT` | bool | 0 or 1 | 0 | A watchdog that runs cannot be stopped: kw_wdt_stop() returns KW_EPERM, for modules, too. |
| `KW_CFG_WDT_SERVICE` | bool | 0 or 1 | 0 | A thread that starts the watchdog and feeds it (kw_wdt_service_start()). About 400 B of code, 216 B of RAM with the thread object, and the stack that the caller gives. |
| `KW_CFG_DMA_CHANNELS` | int | 1..32 | 8 | Channel slots that a DMA controller driver keeps: channels 0 .. N-1 of a controller can be claimed, a higher channel number is refused with KW_EINVAL. Set it to the highest channel number in use + 1 (a PL080 that copies memory on channel 7 needs 8). The value is part of the key that a loadable DMA controller driver imports. RAM per controller: 8 + 12 N, plus per slot (at most 8 for PL080 and DMA-330): PL080 2 (only with list items), DMA-250 4, DMA-330 68. N = 8: PL080 104, DMA-250 140, DMA-330 656. N = 2: 32, 44, 176. |
| `KW_CFG_DMA_TIMEOUT_US` | int | 80..100000 | 500 | Longest busy-wait, in microseconds, of ONE call of kw_dma_start() or kw_dma_stop() for the controller to confirm a stop or to take a debug instruction: all polls of the call together (DMA-330: a tenth of the value per poll; DMA-250: half; PL080: one poll). An interrupt handler waits at most as long per channel that needs it. The wait runs with the controller's lock held and interrupts masked, and only while the hardware does not answer; hardware that works answers within bus cycles. 500 cannot lose a tick of 1 kHz. Arm gives no value. Cost: none. |
| `KW_CFG_DMA_CYCLIC` | bool | 0 or 1 | 0 | 1: KW_DMA_F_CYCLIC (rings: the transfer restarts at its first address until it is stopped; the callback reports one or more finished rounds). PL080: needs list items, one per block of the ring. DMA-330: restarted by the interrupt handler. DMA-250: auto-restart, at most 65,280 units; the timing of its DONE flag is not verified. Cost when 1 (bytes of code, Cortex-M0 / M3): class 22 / 28, PL080 152 / 142 (54 / 28 without list items), DMA-330 82 / 86, DMA-250 72 / 54. 0: the flag is answered with KW_ENOTSUP, 0 bytes. |
| `KW_CFG_PL080_LLI` | int | 0..16 | 0 | PL080 / PL081: linked list items per controller, shared by its channels. A transfer has one block of at most 4,095 units per item + 1 (with more than one block, each is rounded down to a multiple of the burst); with 0 a longer transfer is refused with KW_ENOMEM. 64 KiB in 32-bit units needs 4. Cost when n > 0: code 354 / 352; RAM 16 n + 6 + 2 per slot, rounded up to the DMA alignment (n = 4, 8 slots: 88). 0: 0 bytes. |
| `KW_CFG_EMMC` | bool | 0 or 1 | 0 | The eMMC subsystem (subsys/emmc): protocol, kw_emmc_*(). Must be 1 in every image whose devicetree has a device of class mmc; the devicetree compiles the sources. Cost when on: about 3,100 / 2,950 B of code (Cortex-M0 / M3), 0 B of RAM beyond the host's data. No such device: 0 B, whatever the value. |
| `KW_CFG_EMMC_RETRIES` | int | 0..7 | 2 | Repeats of a failed piece of an eMMC transfer before the device is initialised again, and of a failed attach. |
| `KW_CFG_MMC_DMA` | bool | 0 or 1 | 0 | The DMA engine inside the eMMC host (IDMAC, ADMA2) for aligned buffers, on nodes with kw,internal-dma. Cost when on: DW MSHC about 410 / 360 B of code (Cortex-M0 / M3) and 136 B of RAM, DWC_mshc about 230 / 240 B and 40 B, more with a data cache. |
| `KW_CFG_EMMC_CACHE` | bool | 0 or 1 | 0 | The write cache of the eMMC device is switched on. kw_emmc_sync() flushes it (up to 30 s), suspend and kw_emmc_quiesce(), too; data that is lost all the same is reported once. About 200 B of code. |
| `KW_CFG_EMMC_ERASE` | bool | 0 or 1 | 0 | kw_emmc_erase(): trim and discard. About 260 B of code. |
| `KW_CFG_EMMC_RELIABLE` | bool | 0 or 1 | 0 | kw_emmc_write_reliable(); and kw_part_write() of a single block is a reliable write (the block holds the old or the new data after a loss of power). About 60 B of code. |
| `KW_CFG_EMMC_SLEEP` | bool | 0 or 1 | 0 | kw_pm_suspend() puts the eMMC device to sleep (CMD5). About 90 B of code. |
| `KW_CFG_EMMC_POWER_OFF_NOTIFY` | bool | 0 or 1 | 0 | The eMMC device is told before its power goes away: on suspend and in kw_emmc_quiesce(). About 170 B of code. |
| `KW_CFG_FMT_LL` | bool | 0 or 1 | 0 | 64-bit conversions (%lld %llu %llx) in kw_vfmt(), the formatter of the shell. About 240 bytes of code (Cortex-M0; 130 on Cortex-M3) and 72 bytes of stack. |
| `KW_CFG_BOOT` | bool | 0 or 1 | 0 or 1 (depends on other options) | Start from the information block that the stage before the firmware leaves at the base of data RAM (component boot, kw/boot.h): cores that wait, clock, requests between two starts. 0: for a chip without such a stage; the image then looks for every core it is built for. |
| `KW_CFG_BOOT_REQUIRE_INFO` | bool | 0 or 1 | 0 | A start without a valid information block ends in kw_fatal_hook(6). 0: the firmware runs, on core 0 alone. |
| `KW_CFG_BOARD_CLOCK_INIT` | bool | 0 or 1 | 0 | The board defines kw_board_clock_init() (kw/board_clock.h), and every start calls it. 0: the firmware runs with the clocks it finds. |
| `KW_CFG_BOOT_VERSION` | int | 0..4294967295 | 0u | Version of the firmware in the header of its image file (IMAGE.img). A later release has a higher number: loaders prefer it and the updater refuses a lower one. 0: none, the build makes no image file. |
| `KW_CFG_BOOT_MIN_BL1` | int | 0..4294967295 | 0u | Image header: lowest version of the BL1 that may load this firmware. 0: any BL1, and the ROM may start the firmware directly; a firmware that must not run without a BL1 says at least 1. |
| `KW_CFG_BOOT_MIN_ROM` | int | 0..65535 | 0 | Image header: lowest version of the ROM code that this firmware runs with. 0: any. |
| `KW_CFG_BOOT_ROLLBACK_LEVEL` | int | 0..4294967295 | 0u | Image header: anti-rollback level. A loader that keeps a floor refuses an image whose level is lower. |
| `KW_CFG_IMAGE_INFO` | bool | 0 or 1 | 0 | The image says who it is (kw/ident.h): 28 bytes with versions, commit, chip and board, and behind them the build id, 20 bytes that the linker computes over the finished image. 64 bytes of the load image. |
| `KW_CFG_LOG_LEVEL` | int | 0..4 | 0 | Highest level of the log (kw/log.h) that is compiled in: 1 errors, 2 warnings, 3 information, 4 debug. 0: no code at all. About 1200 bytes of code, 15 for a call with one argument, 4 for every further one. |
| `KW_CFG_LOG_RING` | int | 128..4096 | 512 | Bytes of RAM for log records that are not output yet; a power of two. When it is full the oldest record goes. |
| `KW_CFG_LOG_TEXT` | bool | 0 or 1 | 0 | The texts of the log are in the image, about 25 bytes per call, and a terminal shows them. 0: the image holds numbers, and the tool "kw log" finds the texts in the ELF file of the same build id. |
| `KW_CFG_LOG_DICT_BASE` | int | 0x100000..0xfff00000 | 0xFFF00000 | Address that stands for the first text of the log while KW_CFG_LOG_TEXT is 0. One megabyte from there on is used for numbers only and must hold no memory: a chip that has some there names another free one in soc.cmake. A multiple of 1 MiB. |
| `KW_CFG_LOG_KEEP` | bool | 0 or 1 | 0 | The log of the run before a reset stays readable, for the same image and if the chip keeps its RAM. |
| `KW_CFG_LOG_SYNC` | bool | 0 or 1 | 0 | A log call of a thread that may block writes its line at once, for the first steps of a port. 0: the system work queue writes it later. |
| `KW_CFG_COUNTERS` | bool | 0 or 1 | 0 | Counters with a name for drivers and applications (KW_COUNTER() in kw/counters.h). 4 bytes of RAM each. |
| `KW_CFG_MEM_STATS` | bool | 0 or 1 | 0 | Low-water marks of heaps and of the module memory and high-water marks of queues, shown by the shell command status. |
| `KW_CFG_CRASH_RECORD` | bool | 0 or 1 | 0 | Cause, registers and part of the stack of a crash are kept over the reset, at a fixed place that the next image finds, whichever it is (kw/crash.h). The main free area of data RAM ends that much and 4096 bytes earlier; the 4096 are free memory of their own, __kw_data_top_start in kw/linker.h. |
| `KW_CFG_CRASH_SIZE` | int | 128..1024 | 256 | Bytes of data RAM for the crash record, a multiple of 4; of 512 to save it on an eMMC. |
| `KW_CFG_CRASH_SAVE` | bool | 0 or 1 | 0 | The start after a crash copies the record to the partition "crash", where it survives a loss of power. |
| `KW_CFG_SUPERVISE` | bool | 0 or 1 | 0 | Threads report within a time limit, and the hardware watchdog is fed only while all of them do (kw/supervise.h). |
| `KW_CFG_SUP_CLIENTS` | int | 1..16 | 4 | Threads that can be supervised at the same time. 8 bytes of RAM each. |
| `KW_CFG_RECOVERY` | bool | 0 or 1 | 0 | A table says what follows a fault or a fatal error: halt, end the thread, unload the module, reset (kw/recovery.h). The subsystem defines kw_fault_hook() and kw_fatal_hook() then. |
| `KW_CFG_RECOVERY_SAFE_AFTER` | int | 1..255 | 3 | After so many abnormal starts in a row the system starts without its optional parts, loadable modules first. |
| `KW_CFG_RECOVERY_HALT_AFTER` | int | 2..255 | 6 | After so many abnormal starts in a row a failure stops the core instead of resetting the system. |
| `KW_CFG_DIAG_SHELL` | bool | 0 or 1 | 0 | Shell commands version, status, log, crash and reset, which "kw status", "kw log" and "kw crash" use, too. |
| `KW_CFG_XFER` | bool | 0 or 1 | 0 | Shell command xfer: binary data for another command, in blocks that are checked and asked for again (kw/xfer.h). |
| `KW_CFG_XFER_BLOCK` | int | 16..1024 | 128 | First size of such a block, bytes on the stack of the shell. After errors the blocks become smaller. |
