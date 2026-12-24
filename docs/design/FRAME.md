# kw-rtos restructuring: design frame (orchestrator's baseline)

> **NEWEST ORDER OF THE OWNER, 2026-12-24 11:20 and 11:24:** call paths and driver structure as in Zephyr. Kernel and class functions are called directly; a driver call is ONE jump through `dev->api->op`;
> the common callbacks open, close, read, write and ioctl of drivers are REMOVED (no `/dev` paths, no ioctl numbers); POSIX is optional and covers files and the console only. Details: `decisions/shared.md` section 21,
> entry 11:20. Every [USER] item below that says "Linux-like driver with mandatory open/close/read/write/ioctl" is replaced by this.

> **ORDER OF THE OWNER, 2026-12-24 08:30, wins over everything below:** ROM code (BL0), BL1 and firmware (kw-rtos) are three completely separate projects in
> separate folders and share NOTHING: no source, header, driver, build file, script or test. Read `SEPARATION.md` first. Every
> statement below about image kinds `bl0` / `bl1`, "kernel-less" or "boot-safe" drivers, `--model none`, a shared slot selection, `boot/common`, or about reusing
> kw-rtos code in a boot loader is VOID.

This is the common frame every design proposal starts from. Items marked **[USER]**
are the project owner's decisions and are not negotiable. Items marked **[FRAME]**
are the orchestrator's baseline: a proposal may deviate from one only with an explicit
reason and a statement of what it costs (bytes, complexity, risk). Items marked
**[OPEN]** are for the design panels to settle.

## 0. Hard facts

- [USER] Images that run on the chip: ROM code (= BL0), boot loader (= BL1), firmware,
  modules of two kinds (dynamic device driver, user executable module).
- [USER] Memory: ROM 16 KB (BL0 only). RAM: code 128-256 KB, read-write data 64-128 KB.
  Firmware is loaded from storage into code RAM and runs there. Size beats features.
  Every build measures code/rodata/data/bss and fails when a budget is exceeded.
- [USER] CPUs: Cortex-M0, M3, M4, M7 and a comparable RISC-V. Module files are built
  per CPU kind.
- [USER] Layout and architecture like Zephyr; device drivers like Linux (light);
  user executable modules like POSIX / C standard functions (very light).
- [USER] Build: CMake + Ninja. All Makefile targets move to CMake, then the Makefile goes.
  No Kconfig was asked for: CMake options and one generated config header.
- [USER] Devicetree: minimal code/rodata/data; no Zephyr-style macro machinery. No dtc.
- [USER] Driver callbacks: init, open, close, read, write, ioctl mandatory; suspend,
  resume included; probe etc. present (level left to us).
- [USER] Buses/drivers: I2C master/slave, SPI NOR flash, UART, SPMI, clock,
  DMA (PL080, DMA-250, DMA-330), Synopsys eMMC host (DW MSHC and SDHCI-compatible
  DWC_mshc, both written, the board picks ONE to build).
- [USER] Subsystems: eMMC (no SD card, no FAT), timer, watchdog, a library for easy
  access to special (function) registers, kernel library.
- [USER] Dynamic symbols: a module keeps loading after the firmware is rebuilt.
  Load-time linking; minimal rodata for the symbol table; exports listed explicitly.
- [USER] User-module isolation (MPU, system calls): present, DISABLED by default, and
  close to zero cost when disabled.
- [USER] Boot: BL0 loads either firmware directly or BL1. BL1 is a buffer stage (ROM
  bugs, clock setup, new features). Update-partition (slot) selection. Images are raw
  data, not files: no littlefs in BL0/BL1.
- [USER] Multi-core atomicity: hardware "synclock" IP, or a reinforced Peterson-style
  software lock: set my core's flag -> check whether another core also set its flag ->
  alone: acquired -> two or more: give the lock up myself, take it again and re-check
  before counting it as acquired. Cores run clock-synchronously, so simultaneous
  attempts are normal.
- [USER] Derivatives (added 2026-12-24, the owner's words: "칩이나 보드가 파생되는걸 고려해야힘"): chips and
  boards WILL be derived from earlier ones. The design must take this into account from the start.
  What that means here is section 8a; a document that has no answer to 8a is incomplete.
- Unknown and NOT to be invented: synclock register spec, the UART / I2C / SPI / SPMI
  controller IPs, SoC register addresses / IRQ numbers / memory map (placeholders must
  be marked as such), boot medium, signature scheme. Build bus layers + host models
  for the unknown controllers; real register-level drivers only for IPs with public
  specifications (PL080, DMA-330, DMA-250, DW MSHC, SDHCI/DWC_mshc, JEDEC SPI NOR,
  Cortex-M system peripherals, RISC-V CLINT).
- Tooling on the build machine: cmake 3.30, arm-none-eabi-gcc 13.3, python 3.12
  (standard library only: no pyyaml, no pyelftools, no unicorn). NO ninja, NO RISC-V
  compiler, NO qemu, NO dtc. Nothing may be installed. Python tools must be pure
  standard library.

## 1. Tree [FRAME]

```
kw-rtos/
  CMakeLists.txt  CMakePresets.json  README.md
  cmake/        toolchain files (arm-none-eabi, riscv, host), helper functions
                (targets, generated config header, dts generation, module build,
                size-budget check)
  arch/
    arm/        Cortex-M: ARMv6-M (M0) and ARMv7-M/7E-M (M3, M4, M7) variants,
                FPU context (M4/M7), cache (M7), MPU, faults, atomics/lock backends
    riscv/      RV32 machine mode: trap entry, context switch, CLINT, PMP, faults
    sim/        host simulation "architecture" (pthreads) + simulated register bus
    common/     lock backends shared by architectures (software lock, synclock glue)
  soc/          SoC level: reset code, linker script pieces, .dtsi, placeholder
                register addresses (clearly marked TEMPORARY)
  boards/       one directory per board: board.dts, board.cmake (CPU, budgets),
                board glue C (core id, IPI, secondary start). Reference boards for
                each CPU kind and the host "sim" board used by tests
  dts/          common .dtsi files and the binding descriptions the generator reads
  kernel/       scheduler, threads, sync objects, IPC, heap, SMP, work queue,
                arch-neutral fault handling
  drivers/      <class>/ : clock, dma, mmc (the two Synopsys hosts), i2c, spi,
                flash (SPI NOR), serial, spmi, timer, watchdog, hwlock (synclock),
                block (RAM disk)
  subsys/       emmc, fs (littlefs glue), shell, module loader + symbol table,
                boot (firmware-side update API), event framework, watchdog/timer
                services where they are more than a driver class
  lib/          libc (minimal freestanding), utils (crc, hash, ring, bit ops,
                printf core), posix (fd layer and friends)
  (no boot/: ROM code and BL1 are projects of their own, see SEPARATION.md)
  include/kw/   public headers (kernel, arch interface, drivers/<class>.h, subsys)
  samples/      smp_demo, modhost, modules (driver and user-executable examples)
  tests/        host tests per area (kernel, drivers/<x>, subsys/<x>, boot, lib),
                register models, emulator-based tests
  scripts/      python tools: dts generator, module packer, export-table generator,
                boot image tool, size budget checker, (ARMv6-M instruction simulator)
  third_party/  littlefs (unchanged)
  doc/          DESIGN.md, PROGRESS.md, references
```

- The kernel <-> architecture interface is renamed from `kw_port_*` to `kw_arch_*`
  (mechanical). Tests keep the `kw_sim_*` control API.
- Existing public API (`kw/kw.h` etc.) and every existing host check are preserved.

## 2. Atomics and lock backends [FRAME]

- All `__atomic_*` uses go behind ONE layer (`kw/atomic.h` + an internal header):
  load, store, exchange, compare-and-swap, fetch-add/sub/or/and on 32-bit words, raw
  spinlock lock/unlock, full memory barrier. Kernel sources call only this layer.
- Backend chosen at build time (`KW_CFG_ATOMIC_BACKEND`):
  - NATIVE: compiler builtins (LDREX/STREX, LR/SC, host). On SMP Cortex-M this needs a
    global exclusive monitor in the SoC.
  - SYNCLOCK: one hardware lock cell guards an emulated atomic operation (interrupts
    masked around it). Only an interface + host model exist; real register access is
    a marked stub until the IP spec is known.
  - SWLOCK: one global software lock built from plain loads/stores + barrier guards
    the emulated atomic operation.
  - UP: single core: mask interrupts, no lock at all (spinlocks compile to nothing
    beyond interrupt masking).
- With SYNCLOCK/SWLOCK there is exactly one low-level "guard"; the emulated atomic
  functions are out of line (code size). Kernel spinlocks become words changed under
  the guard (test, then conditional set under the guard; release is a plain store),
  so kernel algorithms above stay unchanged.
- Software lock default = the owner's protocol made asymmetric so that it cannot
  livelock when cores are clock-synchronous: a core retreats (clears its flag, retries,
  re-checks) when a LOWER-numbered core also has its flag up; the lowest-numbered
  contender keeps its flag and re-checks until it is alone (Burns-Lynch one-bit
  algorithm). Build options: the literal "everyone retreats" protocol, staggered
  per-core back-off delays, and a fairness variant with a turn word. [OPEN]: final
  default and exact variants, after the research notes.
- Flags live in non-cached shared RAM, one word per core; a full barrier
  (`kw_arch_mb()`: DMB / fence rw,rw / host fence) sits between "write my flag" and
  "read the others". Must work for 3 and more cores.
- Verification: (a) exhaustive interleaving checker of the algorithm for 2-4 cores
  including the lockstep schedule, (b) the whole existing kernel test suite on the
  simulation port with the SWLOCK and SYNCLOCK(model) backends, (c) if the in-tree
  instruction simulator materialises, lockstep multi-core execution of the real
  Cortex-M0 machine code.

## 3. Devicetree and driver model [FRAME]

- A pure-Python generator reads `boards/<board>/board.dts` (+ soc .dtsi), keeps nodes
  with `status = "okay"` that have a binding, and writes plain C: one const config
  struct per device (base address, IRQ, references to other devices as pointers,
  class-specific integers), the device table in probe order (dependencies first, so no
  deferred probe), a small name table for `/dev/...` nodes, fixed partition tables
  (boot), memory map constants. No DTB, no parser, no property strings on the target.
- The set of enabled nodes also selects which driver sources are compiled (this is how
  a board builds exactly one of the two Synopsys eMMC hosts).
- Bindings are small data files (JSON, standard library) that map a compatible string
  to: driver symbol, config struct type + header, and how each struct field is filled
  from DT properties. Generated C must be readable by a beginner: no macro tricks.
- Linux-like, light:
  - `struct kw_driver` (const): init/exit (once per driver), probe/remove (once per
    device), file operations open/close/read/write/ioctl, suspend/resume, and a
    pointer to class-specific ops (clock, dma, mmc host, i2c, spi, uart, spmi, wdt...).
    Unused callbacks may be NULL.
  - `struct kw_device`: const part in rodata (driver, config, pointer to the small
    mutable part); mutable part in RAM (driver data pointer, state flags, open count).
  - Built-in drivers are matched at build time by the generator. Run-time matching
    exists only for driver modules: `kw_driver_register()` binds a loaded driver to
    still-unbound DT devices by a 32-bit compatible id (hash of the compatible string).
  - Out of scope: generic bus core with run-time enumeration, sysfs, deferred probe,
    devres, hotplug.
- Drivers touch hardware only through the register access library (`kw/reg.h`:
  read/write/set/clear/update, field helpers, wait-for-bits with timeout). On the host
  the same inline functions route to a simulated register bus where behavioural models
  of the IPs live, so driver code is tested unmodified. CPU special registers
  (PRIMASK/BASEPRI/CONTROL, RISC-V CSRs) get accessors in the arch layer.
- DMA-capable buffers go through `kw_dma_map()/unmap()`-style helpers (identity on
  M0/M3/M4, cache clean/invalidate on M7, address translation on the host).

## 4. Buses, drivers, subsystems [FRAME]

- Real register-level drivers (each with a host register model and tests): PL080,
  DMA-330, DMA-250, DW MSHC, DWC_mshc (SDHCI), JEDEC SPI NOR (moved out of fs/),
  Cortex-M SysTick, RISC-V CLINT timer.
- Bus layers with host models but no invented controller driver: I2C (master + slave),
  SPI, UART (serial core + console), SPMI. Clock: framework + fixed clock + generic
  register-described gate/divider/mux clocks driven by DT. Watchdog and hardware
  timer/alarm: class API + host model. Synclock: interface + host model.
- eMMC subsystem: eMMC-only protocol core (CMD0/1/2/3/9/7/8/6/13/16/17/18/23/24/25/
  35/36/38), partitions (user, boot0, boot1), exported as a block device for raw
  access and for littlefs.

## 5. Boot [FRAME]

- One image header FORMAT, specified in the boot contract; each project has its own code for it. Header: magic,
  header version, image type (BL1 / firmware), CPU kind, load address, entry, size,
  version (sequence), flags, payload CRC-32, header CRC-32, room for a signature block.
- BL0 looks for a valid BL1 first (two copies/slots); if none, loads firmware directly.
  Slot choice = highest valid version, falling back to the other slot on a bad CRC.
  Trial-boot counters / confirm / rollback live in the updatable stage (BL1) and in a
  firmware-side update API; BL0 stays read-only on storage unless a panel shows it
  fits and is safe. Integrity check is implemented; signature verification is only a
  hook. Never claim secure boot.
- Boot medium unknown: eMMC and SPI NOR readers both exist behind one "boot device
  read" interface; the board selects. Partition offsets come from the devicetree.
- Cortex-M0 has no VTOR: the ROM vector table forwards to a RAM handler table (or the
  SoC remaps RAM to 0: unknown, so the option exists).
- BL0 must fit 16 KB on the largest-code CPU (Cortex-M0, Thumb-1) and has its own
  size check.

## 6. Modules and dynamic symbols [FRAME]

- New module format (KWM2), per CPU kind, position independent, with imports:
  - internal absolute words relocated by the load address (as today),
  - an import table inside the image: one 32-bit slot per imported firmware symbol,
    holding the symbol's hash in the file; the loader replaces it with the address,
  - calls to firmware functions go through tiny per-import veneers generated by the
    packer (jump through the slot), so call sites stay PC-relative and need no
    per-site fix-ups and no `-mlong-calls`;
  - imported data symbols use explicit word fix-ups.
- Firmware export table: generated at build time from an explicit export list
  (text manifest): sorted array of {32-bit hash, address}, binary search. No names in
  the firmware. The hash covers the symbol name and an ABI/signature tag, so a symbol
  whose prototype or struct layout changed no longer resolves and the module is
  refused at load time (`KW_EVERSION`-style error) instead of crashing.
- The module build needs only the SDK (headers + export manifest), never the firmware
  ELF. The build-ID scheme and `--just-symbols` go away.
- Two kinds stay: driver module (init/exit, may register a driver or shell commands)
  and user executable (`main(argc, argv)` in its own thread, POSIX-like API).

## 7. POSIX layer and isolation [FRAME]

- `lib/posix`: fixed-size fd table; open/close/read/write/ioctl/lseek map to driver
  file operations for `/dev/<name>` and to littlefs files otherwise; fd 0/1/2 =
  console; a small stdio/time/sleep set; errno. Exported to modules under the standard
  names through the symbol table (firmware-internal names differ to avoid libc clashes).
- Isolation OFF (default): the calls are plain function calls through import slots.
  Isolation ON (`KW_CFG_USERSPACE`): user modules run unprivileged with MPU/PMP
  regions for their own memory; the same import slots point at system-call gates
  (SVC / ecall) and pointer arguments are checked. All of it compiled out when OFF.

## 8. Verification [FRAME]

- Host simulation tests remain the main proof; every new driver, subsystem, loader and
  boot loader gets host tests against register/chip models. Existing checks must keep
  passing after every stage (1/2/4/16 cores, tickless 1/4/16).
- Cross-compile everything for M0, M3, M4, M7. RISC-V cannot be compiled here: it is
  written carefully and reported as not compiled.
- No CPU emulator is installed (unicorn/qemu absent). Plan: a small pure-Python
  ARMv6-M (Cortex-M0) instruction simulator in scripts/, validated differentially
  against host-computed results, used to execute real Cortex-M0 machine code: module
  loading with imports, BL0 -> BL1 -> firmware boot chain against register models,
  lockstep multi-core software-lock runs. The existing unicorn-based test stays as an
  optional target.

## 8a. Derived chips and boards [the requirement is USER, the rules below are FRAME]

Typical derivatives: less or more code / data RAM, fewer or more cores, another CPU kind of the same family
(M3 -> M4), the same IP at another address or interrupt, an IP added, removed or replaced (PL080 -> DMA-330, DW MSHC ->
DWC_mshc), a new silicon revision with a fixed or new bug, another ROM; for boards: another chip variant, other
storage, clocks or pins, a changed revision of the same board.

1. A derivative holds ONLY its differences. `soc/<soc>/` and `boards/<board>/` may name ONE base (`KW_SOC_BASE`,
   `KW_BOARD_BASE`); a file the derivative does not have comes from its base. Single inheritance, short chain, cycles
   and unknown bases are configure errors. No copied directory, no second mechanism beside this one.
2. Devicetree: the derivative's `.dtsi` / `.dts` includes the base and changes it with the ordinary means (later text wins,
   `/delete-node/`, `/delete-property/`, `status`). A board includes the SoC it names, through one fixed name.
3. Options and budgets follow the same chain: header default < SoC base < SoC < board base < board < image < command
   line. The origin of every effective value stays visible (file, not only layer).
4. Shared code never asks which chip or board it runs on: no `#ifdef` and no comparison on a SoC or board NAME in `kernel/`,
   `drivers/`, `subsys/`, `lib/`, `boot/common/`. It asks for a property: a devicetree property, data attached to the
   `compatible` string (like Linux match data), or a feature macro `KW_SOC_HAS_*`. A tool checks this.
5. Silicon revisions: errata are named flags with the revisions they apply to. Either fixed at build time or, when ONE image
   must run on several revisions, chosen once at start by a SoC hook that reads the revision. Which of the two is a choice
   of the SoC; the cost of the run-time form is stated.
6. Identity: an image names the SoC / board it was built for and the ones it may also run on; boot code and update API
   refuse a wrong one. A user module depends on CPU kind and export keys only, so it runs on every derivative that has them;
   a driver module binds by `compatible`.
7. The ROM (BL0) of a derived chip may be older, newer or different: firmware and BL1 rely on the hand-off contract and its
   version, never on a ROM of the same source state.
8. 0 bytes on the target: derivation is resolved at build time (except the run-time form of 5 and the identity of 6).
9. Proof in the tree, marked as placeholders: one derived SoC (less RAM, fewer cores, one IP moved, one removed, one
   replaced), one silicon revision with an erratum, one derived board and one board revision, plus one derivative
   OUTSIDE the tree. Acceptance: they build and pass the same tests; adding one changes no file outside its own directory;
   a change in a base rebuilds and tests all its derivatives.

## 9. To be listed under "needs confirmation" in the final design document

synclock spec and number of cells; maximum core count default; RISC-V core/extension
set; whether CPUs with atomic instructions should still use synclock; software lock
contention policy default; UART/I2C/SPI/SPMI controller IPs; boot medium; signature
scheme and hardware crypto; SoC addresses/IRQs/memory map; how BL0 chooses direct
firmware vs BL1 (header type vs strap/OTP); where slot selection lives; whether the
"special register library" means memory-mapped SFRs (assumed) or CPU special
registers (also covered); the firmware-runs-from-RAM interpretation.
