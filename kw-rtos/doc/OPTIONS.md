<!-- Generated: scripts/kwconf.py doc (target doc-options). Do not edit. -->
# Configuration options

| Option | Type | Values | Default | Meaning |
|---|---|---|---|---|
| `KW_CFG_NUM_CORES` | int | 1..32 | 16 | CPU cores the kernel is built for. Every core costs RAM (192 + 8 x KW_CFG_PRIO_LEVELS bytes, its idle stack and its handler stack), whether the chip has it or not: each board sets its number. |
| `KW_CFG_PRIO_LEVELS` | int | 4..32 | 32 | Thread priority levels, 0 = most urgent. 8 bytes of RAM per level and core. |
| `KW_CFG_TICK_HZ` | int | 1..100000 | 1000 | Kernel tick frequency. KW_MS() compiles it into modules. Cortex-M: KW_CFG_CPU_HZ / KW_CFG_TICK_HZ must be 2..16777216, the periods that SysTick can count. |
| `KW_CFG_TICK_CORE` | int | 0..31 | 0 | Core whose tick interrupt advances kernel time and runs timeouts and timers. |
| `KW_CFG_TIME_SLICE_TICKS` | int | 0..65535 | 10 | Round-robin time slice, in ticks, of threads of equal priority. 0: no time slicing, and no code for it. |
| `KW_CFG_TICKLESS` | bool | 0 or 1 | 0 | Idle cores stop their tick; time comes from a clock that all cores share, and a one-shot alarm wakes the system for the next timeout. |
| `KW_CFG_CLOCK_HZ` | int | 1..4000000000 | 1000000u | Frequency of the shared clock (ARM port, tickless only). Deleted by the architecture area. |
| `KW_CFG_LOCK_STATS` | bool | 0 or 1 | 0 | Count kernel lock acquisitions in kw_lock_stat (tests, tuning). |
| `KW_CFG_WORKQ` | bool | 0 or 1 | 1 | Work queues (component work). |
| `KW_CFG_SYS_WORKQ_STACK_SIZE` | int | 256..65536 | 1024 | Stack of the system work queue thread, bytes. |
| `KW_CFG_SYS_WORKQ_PRIO` | int | 0..255 | 255 | Priority of the system work queue thread. 255: one above the lowest. |
| `KW_CFG_ATOMIC_BACKEND` | enum | KW_ATOMIC_NATIVE, KW_ATOMIC_UP, KW_ATOMIC_SWLOCK, KW_ATOMIC_SYNCLOCK | KW_ATOMIC_UP (depends on other options) | How 32-bit atomic operations are made. One core: UP. Several cores: the SoC or board must choose. NO EFFECT YET: until kw/kw_atomic.h exists, every image uses the atomics of the compiler (LDREX/STREX on ARMv7-M), whatever is chosen here. |
| `KW_CFG_HANDLER_STACK_SIZE` | int | 256..65536 | 1024 | Handler (exception) stack per core, bytes. In BL0 and BL1 it is the only stack. No u suffix: the linker script reads the value. |
| `KW_CFG_IDLE_STACK_SIZE` | int | 96..65536 | 512 | Idle thread stack per core, bytes. |
| `KW_CFG_CPU_HZ` | int | 1..4000000000 | 100000000u | Core clock: feeds SysTick and the busy wait. The highest rate the image can run at. |
| `KW_CFG_KERNEL_IRQ_PRIO` | int | 0..255 | 0 | 0: the kernel masks with PRIMASK. Else the BASEPRI value it masks with (ARMv7-M only); more urgent interrupts are never masked and must not call the kernel. The value must be representable by the priority bits the SoC implements (with 3 bits: a multiple of 0x20). |
| `KW_CFG_MPU_STACK_GUARD` | bool | 0 or 1 | 0 | An MPU region over the low end of the running thread's stack: an overflow faults at once. Needs the MPU of an ARMv7-M core. |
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
| `KW_CFG_DRIVER_MODEL` | bool | 0 or 1 | 1 | Driver objects, device table and driver core. 0 in BL0 and BL1 (pinned by the image kind). |
| `KW_CFG_SIM_BUS` | bool | 0 or 1 | 0 | 1: register accesses go to the simulated bus. Marks host builds (pinned by the image kind). |
| `KW_CFG_POSIX` | bool | 0 or 1 | 0 | POSIX-named calls for user programs. Not implemented yet: must be 0. |
