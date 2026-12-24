# Foundations: contracts that cross areas (`shared.md`)

> **ORDER OF THE OWNER, 2026-12-24 08:30, wins over everything below:** ROM code (BL0), BL1 and firmware (kw-rtos) are three completely separate projects in
> separate folders and share NOTHING: no source, header, driver, build file, script or test. Read `../SEPARATION.md` first. Every
> statement below about image kinds `bl0` / `bl1`, "kernel-less" or "boot-safe" drivers, `--model none`, a shared slot selection, `boot/common`, or about reusing
> kw-rtos code in a boot loader is VOID.

Chief designer's record for the four foundation areas (tree-build, arch-locks, dt-driver-model,
modules-symbols). This file wins over the four area records where they overlap; the area records
win over the proposals. "Take from X:a-b" = copy that text or code from
`design/proposals/<area>-{small,faithful,robust}.md` (S, F, R) and apply the listed changes.
Prefixes: tb- (tree-build), a- (arch-locks), d- (dt-driver-model), m- (modules-symbols); cmp-x =
`design/briefs/compare-<area>.md`. Weighing used everywhere: correctness, then size, then simplicity
for a small team, then familiarity. Nothing below is a hardware fact unless it says so; every
address, interrupt number and register of the real SoC stays a marked placeholder.

## 1. Base of each area (one line each; details in the area records)

| Area | Base | Main additions |
|---|---|---|
| tree-build | tb-S (553-line prototype, `kw_component` / `kw_add_objects` / `kw_add_image`, option blocks in `kw_config.h`) | tb-R tools (`kwsize`, `kwlint`, `kwtest`, `kwbuild`), tb-R kind whitelist and pins, tb-F map check and `.S` dependency, own linker template `design/tmp-judge-foundations/image.ld.in` (with the one change of tree-build 3.11: build attributes kept; amended 2026-12-24, tree-build design review) |
| arch-locks | a-S (smallest in all 12 configurations, whole kernel executed on Cortex-M0) | repairs Z1 Z4 Z6 Z8 Z9, word flags, ticket lock + turn guard as default, a-R start gate, parking frame and call-site list, a-F line-latching in the simulation, d-R interrupt interface |
| dt-driver-model | d-R (working, tested generator and driver core; core owns interrupt lines) | repairs X1 X2 X7, d-F member types `u*-array` / `count` / `children`, d-F wrapper form for kernel-less images, d-S field macros, exclusive driver groups, bindings under `dts/bindings` |
| modules-symbols | m-S with the judge's life-cycle hybrid `design/tmp-judge-modules-symbols/hyb/kw_module.c` (all `H_*` on) | two ABI-text rules, alias assert, alignment byte, plain-`main` programs, shell commands moved to `subsys/module`, unload protocol of section 16 |

## 2. Names and prefixes

| Thing | Rule |
|---|---|
| C functions, types, objects | `kw_`; macros and constants `KW_`. Existing public names do not change (`kw/kw.h` API is preserved) |
| Options | `KW_CFG_<NAME>`, declared only in `include/kw/kw_config.h` (section 5) |
| Devicetree macros and CMake variables | `KW_DT_<NAME>` (generated only) |
| Kernel <-> architecture | `kw_arch_*`, `KW_ARCH_*` (mechanical rename of `kw_port_*`, a-3.1). SoC hooks `kw_soc_*`, `KW_SOC_*` in `soc/<soc>/kw_soc.h`; board hooks `kw_board_*` |
| Test control of the simulation | `kw_sim_*` (unchanged) |
| Driver model | `struct kw_driver`, `struct kw_device`, `kw_dev_*`, `kw_driver_*`, `kw_irq_dispatch`, `kw_pm_*`; driver OS helpers `kw_drv_*`; registers `kw_reg_*`; device objects `kw_dev_<label>`; driver objects `kw_drv_<driver>` |
| Modules | `kw_mod_*`, `KW_MOD_*`, source macros `KW_MODULE()`, `KW_APP()`; **module build flag `KW_MODULE_BUILD`** (defined to 1 by the module compile line; `#ifdef KW_MODULE` as a build test is forbidden because `KW_MODULE()` is a macro of `kw_module.h`) |
| Linker symbols / sections | `__kw_*` / `.kw_*` (complete lists in section 9) |
| Files | existing files keep their names (`kernel/kw_kernel.c`, `include/kw/kw_module.h` ...). New kernel, subsystem and arch sources: `kw_<name>.c`. Drivers: `drivers/<class>/<driver>.c` where `<driver>` is the binding's `driver` name, class core `drivers/<class>/<class>_core.c`. New public headers have no second prefix: `kw/reg.h`, `kw/device.h`, `kw/drv_os.h`, `kw/drv_arch.h`, `kw/dma_map.h`, `kw/partition.h`, `kw/blockdev.h`, `kw/linker.h`, `kw/boot_share.h`, `kw/cpu_kind.h`, `kw/drivers/<class>.h`. Exceptions that keep `kw_` because they are split out of existing `kw_` headers: `kw/kw_err.h`, `kw/kw_arch.h` |
| CMake | functions `kw_<verb>`, variables `KW_<NAME>`; `KW_ROOT`, `KW_BOARD`, `KW_SOC`, `KW_ARCH`, `KW_CPU` (tb-F's `KW_BASE`, `BOARD`, `<board>.dts`, `kernel/sched.c` are not used) |
| Preprocessor switches other areas may test | `KW_CFG_WORKQ`, `KW_CFG_FW`, `KW_CFG_SHELL`, `KW_CFG_FS`, `KW_CFG_MODULES`, `KW_CFG_DRIVER_MODEL`, `KW_CFG_POSIX`, `KW_CFG_USERSPACE` (all bool; `KW_CFG_MODULE`, `KW_HAS_*`, `KW_ARCH_SIM` are not used: the simulation is recognised by `KW_CFG_SIM_BUS`, section 13) |

## 3. Directory layout (final; 0 bytes on the target)

```
kw-rtos/
  CMakeLists.txt  CMakePresets.json  README.md
  cmake/        component.cmake  kw_image.cmake  kw_config.cmake  kw_dts.cmake  kw_cpu.cmake
                kw_test.cmake  module.cmake  nested.cmake  cross.cmake  fixed_setting.cmake
                python.cmake  littlefs.cmake  profile/{small,test}.cmake
                toolchain/{arm-none-eabi,riscv,host}.cmake  script/*.cmake
  arch/arm/     flat sources (kw_arm_*.c, kw_arm_*.S), include/kw_arch_cpu.h
  arch/riscv/   flat sources, include/kw_arch_cpu.h        (written, not compiled)
  arch/sim/     kw_arch_sim.c, include/kw_arch_cpu.h, simulated register bus (kw_sim_bus.c)
  arch/common/  image.ld.in, kw_atomic_emul.c, kw_swlock.c, kw_synclock.c, kw_smp_start.c
  soc/<soc>/    soc.cmake, soc.dtsi, kw_soc.h, kw_soc_asm.inc, soc.c
                <soc> = sim, emu_m0, kwref_arm, kwref_rv32 (kwref_* are placeholders, marked)
  boards/<board>/  board.cmake, board.dts, budgets.conf, optional board.c, abi/<image>.keys
                <board> = sim, emu_m0, ref_m0, ref_m3, ref_m4f, ref_m7f, ref_rv32
  dts/          common/*.dtsi, bindings/classes.json, bindings/<class>/<driver>.json
  kernel/       existing files
  drivers/core/ kw_device.c, kw_irq.c, kw_core.h, kw_drv_wait.c, kw_dma_map.c
  drivers/<class>/   clock dma mmc i2c spi flash serial spmi timer watchdog hwlock block
  subsys/       fs fw shell module emmc boot storage user ...   lib/ libc libgcc utils posix
  include/kw/   public headers; generated ones live in the build tree
  samples/      smp_demo modhost modules
  tests/        harness/ kernel/ subsys/<x>/ drivers/<class>/ lib/ models/ emu/ target/ build/
                emu/paths/ (budgets of the call paths), removed-names.txt, thin-allow.txt
  scripts/      kwconf.py kwdtgen.py kwdt/ kwid.py kwmod.py kwmod.ld kwelf.py kwsize.py kwlint.py
                kwcheck.py kwtest.py kwbuild.py kwemu/
  third_party/littlefs   doc/
```

Changes against stage 1: `arch/arm/cortex_m/*` moves up to `arch/arm/` (`KW_ARCH` = `arm`, `riscv`
or `sim`); `tests/test_*.c` are split into `tests/kernel/` and `tests/subsys/<x>/` (tb-3.19);
`soc/` and `dts/` are new; the SoC `.dtsi` lives in `soc/<soc>/soc.dtsi` (FRAME), bindings in
`dts/bindings/<class>/` (FRAME, Zephyr), the driver core in `drivers/core/`.

(Thin form, 13:25.) There is no `*.exp` file: an export is a line beside its function in the C source (section 15). `*.gates` files stand beside the
sources of their component and are read only with `KW_CFG_USERSPACE=1`. There is no `boot/` (`../SEPARATION.md`) and no `include/kw/ioctl*`.

(Amended 2026-12-24, tree-build design review.) Derived chips and boards (`FRAME.md` 8a): `soc/<soc>/soc.cmake` may name one
`KW_SOC_BASE`, `boards/<board>/board.cmake` one `KW_BOARD_BASE`; a derivative holds only the files that differ (tree-build 3.29,
dt-driver-model 3.17). `KW_EXTRA_ROOTS` names roots outside the tree with further `soc/`, `boards/`, `dts/bindings/`, `drivers/`.
Every architecture declares TWO components: `arch` (needs no kernel: reset, parking, vectors, stop; every image kind; on `sim` the
simulated bus) and `arch_kernel` (the kernel port; firmware and host). An image with the kernel lists both.

## 4. Who owns what

| Item | Owner area | Others may |
|---|---|---|
| `cmake/*`, `CMakeLists.txt`, presets, `arch/common/image.ld.in`, `include/kw/linker.h`, list of section names, `scripts/{kwconf,kwelf,kwsize,kwlint,kwcheck,kwtest,kwbuild}.py`, `boards/*/budgets.conf`, `cmake/profile/*` | tree-build | add components and tests with the functions of tb-3.3; never edit the template without the owner |
| `include/kw/kw_config.h` | tree-build owns the file and its grammar; **each area owns its own option blocks** under a banner comment `/* ==== <area> ==== */` | add blocks under their banner |
| `include/kw/kw_arch.h`, `arch/*/include/kw_arch_cpu.h`, `include/kw/kw_atomic.h`, `arch/*`, `arch/common/kw_*.c`, kernel lock layer, `soc/*/kw_soc.h` contents, vector table, reset code | arch-locks | call the contract of sections 10-12 |
| `include/kw/boot_share.h`: layout and `vectors`, `gate[]` | arch-locks (layout fixed in section 9); `struct kw_boot_info`, `struct kw_boot_req` contents | boot area fills the 32 + 12 bytes |
| `include/kw/kw_err.h`, `kw/device.h`, `kw/reg.h`, `kw/drv_os.h`, `kw/drv_arch.h`, `kw/dma_map.h`, `kw/partition.h`, `kw/blockdev.h` (moved type), `drivers/core/*`, `scripts/kwdtgen.py`, `scripts/kwdt/*`, `dts/bindings/classes.json`, `cmake/kw_dts.cmake`, every generated `devicetree_*` file, `kw/class.h`, `kw/dtcfg/<driver>.h`, `arch/sim/kw_sim_bus.c` | dt-driver-model | class areas add `dts/bindings/<class>/*.json`, `kw/drivers/<class>.h`, `drivers/<class>/*`, their line in `classes.json`, register models in `tests/models/` |
| `include/kw/kw_module.h`, `kw/kw_export.h`, `subsys/module/*`, `scripts/kwmod.py`, `scripts/kwmod.ld`, `scripts/kwid.py`, `cmake/module.cmake`, generated `kw_exports.c`, `exports.keys`, `exports.abi`, the `.kwm` format | modules-symbols | each area writes its own `*.exp` manifest beside its sources |
| `include/kw/cpu_kind.h` (section 6) | tree-build | boot (image header byte), modules (file byte) |
| `kw_thread_scan_range`, `kw_timer_purge_range`, `kw_work_purge_range`, `kw_thread_list` fix (section 16) | arch-locks (kernel work package) | modules calls them |

## 5. Configuration mechanism (details tb-3.5 to tb-3.8)

1. An option is one tagged block in `include/kw/kw_config.h` (grammar tb-S:715-736 without `abi`):
   `/* @kwopt NAME type [range] */` + help + `#ifndef NAME ... #endif`. The header stays usable
   without CMake. The `#ifndef` body may contain `#if` on other options (dependent defaults).
2. Per image the build writes `<build>/images/<image>/kw_autoconf.h`: `#include "devicetree_facts.h"`
   (when the image has a devicetree), `#define KW_IMAGE_BL0` / `_BL1` / `_FIRMWARE` (exactly one, in target sets), `#define KW_CPU_KIND ...`,
   comment lines `uses` that name the SoC and board files taken from the chain (amended 2026-12-24, tree-build design review),
   the explicitly set options with an
   origin comment each, then `#include "kw/kw_config.h"`. It is force-included (`-include`) into
   every C, assembly and linker-template translation unit of the image, and into module builds from
   the SDK copy.
3. Layers, lowest first: header default < `KW_SOC_CONFIG` (`soc/<soc>/soc.cmake`) <
   `KW_BOARD_CONFIG` (`boards/<board>/board.cmake`, normally `${KW_PROFILE_SMALL}` + own values) <
   image `CONFIG` < cache `-DKW_CFG_X=v` < cache `-D<image>_KW_CFG_X=v` < pins of the kind < image `PIN`.
   A derived SoC or board is a layer of its own above its base. An option never comes in through `CMAKE_C_FLAGS`: that is refused
   (amended 2026-12-24, tree-build design review).
4. Illegal combinations are `#error` lines in `kw_config.h` (and `_Static_assert`s, linker
   `ASSERT`s); they run at configure time through a compiler probe and again in every compile. They
   may test `KW_DT_*` facts and compiler macros (`__ARM_ARCH_6M__` ...), never CMake variables.
5. Every target image has a devicetree step BEFORE its options are resolved; the generator takes no
   option value.

## 6. CPU kinds and architecture macros

`include/kw/cpu_kind.h`, one byte, shared by the boot image header, the `.kwm` header and the build
(`KW_CPU_KIND` in `kw_autoconf.h`); exact match is required everywhere (module files are per CPU kind):

```c
#define KW_CPU_KIND_NONE     0x00u  /* never valid */
#define KW_CPU_KIND_CM0      0x01u  /* cortex-m0      -mcpu=cortex-m0 -mthumb */
#define KW_CPU_KIND_CM0P     0x02u  /* cortex-m0plus  -mcpu=cortex-m0plus -mthumb */
#define KW_CPU_KIND_CM3      0x03u  /* cortex-m3      -mcpu=cortex-m3 -mthumb */
#define KW_CPU_KIND_CM4      0x04u  /* cortex-m4      -mcpu=cortex-m4 -mthumb -mfloat-abi=soft */
#define KW_CPU_KIND_CM4F     0x05u  /* cortex-m4f     ... -mfloat-abi=hard -mfpu=fpv4-sp-d16 */
#define KW_CPU_KIND_CM7      0x06u  /* cortex-m7      -mcpu=cortex-m7 -mthumb -mfloat-abi=soft */
#define KW_CPU_KIND_CM7F     0x07u  /* cortex-m7f     ... -mfloat-abi=hard -mfpu=fpv5-sp-d16 */
#define KW_CPU_KIND_CM7FD    0x08u  /* cortex-m7fd    ... -mfloat-abi=hard -mfpu=fpv5-d16 */
#define KW_CPU_KIND_RV32IMC  0x10u  /* rv32imc        -march=rv32imc_zicsr_zifencei -mabi=ilp32 */
#define KW_CPU_KIND_HOST     0x7Fu  /* simulation */
#define KW_CPU_KIND_IS_THUMB(k) ((k) >= 0x01u && (k) <= 0x0Fu)   /* function addresses carry bit 0 */
```

Architecture feature tests in C use the compiler's macros (`__ARM_ARCH_6M__`, `__ARM_ARCH_7M__`,
`__ARM_ARCH_7EM__`, `__ARM_FP`, `__riscv`); `cmake/kw_cpu.cmake` holds the flag table (cmp-tree-build
A.1, multilib verified) and stops when `-print-multi-directory` or the predefined macros differ
from the row. `-mfloat-abi=softfp` has no kind and is refused.

The devicetree names the core, not the FPU: `/cpus` says `arm,cortex-m4` or `arm,cortex-m7` for every kind of that core (the column
`COMPATIBLE` of the CPU table, tree-build 4.2); `arm,cortex-m4f` and `arm,cortex-m7f` are not used. Whether an image uses the FPU, and with
which float ABI, is said by the CPU kind of the board: one core has up to three kinds, and soft float on a core with FPU is one of them
(amended 2026-12-24, arch-locks design review).

## 7. Error codes (`include/kw/kw_err.h`, kernel-free, included by `kw/kw.h`)

Numbers -1 .. -10 as today (`kw.h:15-24`). Moved from `kw_fs.h` with their numbers: `KW_ENOENT` -11,
`KW_ENOSPC` -12, `KW_EIO` -13. New: `KW_ENODEV` **-14** (no such device, not fitted, driver or layout
id mismatch, a class call on a device that waits for a loadable driver), `KW_ENOTSUP` **-15** (operation not supported by the driver), `KW_ENOSYM` **-16**
(module imports a symbol this firmware does not export). Next free number -17; only the owner of
`kw_err.h` assigns numbers. `KW_ENOTTY` is not introduced (there is no ioctl).

## 8. The one 32-bit id function (`scripts/kwid.py`, host only)

```python
def id32(text: bytes) -> int:      # first four bytes of SHA-256, little endian
    return int.from_bytes(hashlib.sha256(text).digest()[:4], "little")
```
Export key: `id32(name + b"\0" + tag) | 1` (m-S:230-241, test vectors unchanged). Compatible id of
a loadable driver: `id32(b"kwdev\0" + id_text)` where `id_text` is d-R's signature text
(d-R:3226-3263); a result of 0 is a generator error. CRC-32 and FNV-1a are not used for ids.

## 9. Memory layout, fixed block, sections

Regions come from `/chosen` of the devicetree as facts: `KW_DT_ROM_BASE/SIZE`,
`KW_DT_CODE_RAM_BASE/SIZE`, `KW_DT_DATA_RAM_BASE/SIZE`, optional `KW_DT_SHARED_RAM_BASE/SIZE`
(uncached RAM for lock words), `KW_DT_LOADER_RAM_SIZE`. TEMPORARY map of all `ref_*` boards: ROM
0x0 / 16 K, code RAM 0x10000000 / 128 K, data RAM 0x20000000 / 64 K, loader area 16 K.
The loader area is the last `KW_DT_LOADER_RAM_SIZE` bytes of code RAM (boot contract 6); the firmware is
loaded at the base of code RAM and its load image must end below it.

**Fixed block ("boot share")**: the first bytes of data RAM, address and layout as `boot-contract.md` 5 fixes them;
never initialised or cleared by start code except as stated; frozen with the ROM. The header is the firmware's own copy
of that data format (corrected 2026-12-24, integration review OP-18, to the form of `boot-firmware.md` 3.1 as implemented).

```c
/* include/kw/boot_share.h */
#ifndef KW_BOOT_SHARE_BASE               /* a host test points it at an array */
#define KW_BOOT_SHARE_BASE   KW_DT_DATA_RAM_BASE
#endif
#ifndef KW_BOOT_NUM_CPUS                 /* gates + 1: the cores of the chip, not of the build; 1 in a set without a devicetree */
#define KW_BOOT_NUM_CPUS     KW_DT_NUM_CPUS
#endif
struct kw_boot_gate {                    /* 12 bytes */
    volatile uint32_t cmd;               /* written by core 0: KW_BOOT_STOP, KW_BOOT_GO */
    volatile uint32_t ack;               /* written by the gate's core: KW_BOOT_SEEN; cleared by core 0 */
    volatile uint32_t entry;             /* address to jump to while cmd is KW_BOOT_GO; bit 0 set on a Cortex-M */
};
struct kw_boot_share {
    volatile uint32_t vectors;           /*  0: relay word of CPUs without VTOR: 0 = the ROM handles
                                          *     exceptions itself, else address of the running
                                          *     image's vector table */
    struct kw_boot_info info;            /*  4: 32 bytes, boot-firmware.md 3.1; its first word is the version */
    struct kw_boot_req req;              /* 36: 12 bytes */
#if KW_BOOT_NUM_CPUS > 1
    struct kw_boot_gate gate[KW_BOOT_NUM_CPUS - 1];     /* 48: core c (1..) uses gate[c - 1] */
#endif
};
#define KW_BOOT_SHARE ((struct kw_boot_share *)(uintptr_t)KW_BOOT_SHARE_BASE)
/* size: 48 for one CPU, else 48 + 12 * (KW_BOOT_NUM_CPUS - 1) rounded up to 8 (2 CPUs: 64, 4: 88) */
```
Reasons: at the base the address does not depend on the RAM size (every chip has its own mask and its own chip table: boot contract 9.2);
the relay word is the word farthest from the handler stacks that start right above the block, the
gates of already started cores are the first thing an overflow of core 0's handler stack hits and
are never read again. The block is addressed by constant, it has no input section.
`KW_BOOT_SHARE_VERSION` in the same header names layout, constants and the protocol of relay word and gates; the value
that the ROM was built with is the first word of `info`, a place that never moves, and the firmware checks it (amended 2026-12-24, arch-locks design review; `FRAME.md` 8a rule 7).

**Data RAM order of every target image** (link-tested: 12 of 12 links, M0 and M3, three kinds, with
and without a separate shared region; `design/tmp-judge-foundations/run.sh`): boot share block,
`.kw_hstack`, `.data`, `.bss`, `.kw_noinit`, then free memory; `.kw_shared` in region `SHARED`
(alias of data RAM when the SoC has no uncached region).

**Input sections other code may use** (anything else is an orphan-section link error):

| Section | Who | Content, treatment |
|---|---|---|
| `.kw_vectors` | arch only, exactly one object or code block | ARM vector table / RISC-V entry and trap table; first in the image, `KEEP` |
| `.kw_hstack` | arch only: `uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE]` | first in data RAM after the block; not loaded, not cleared; size checked by a linker `ASSERT` |
| `.kw_noinit`, `.kw_noinit.*` (`KW_NOINIT`) | anybody | C objects that start code neither loads nor clears: idle and thread stacks, module arena, bounce buffers |
| `.kw_shared`, `.kw_shared.*` (`KW_ARCH_SHARED_DATA`) | arch only | guard flags, turn word, ticket words; zeroed by core 0 before another core runs; in the uncached region when one exists |
| `.text*`, `.rodata*`, `.data*`, `.bss*`, `COMMON` | compiler | as usual; constructors (`.init_array`) are a link error |

`#define KW_NOINIT __attribute__((section(".kw_noinit")))` and `KW_ARCH_SHARED_DATA` are defined in
`kw/linker.h` (empty on the host). There is no `.kw_export`, `.noinit`, `.nocache`, `.cpu_pen`,
`.kw_boot_gate`, `.vectors`, `.vectors.irq` or `.kw_stacks` section: the drafts that use them are
renamed to the table above. Linker symbols: `kw/linker.h` in tb-3.11.

## 10. Start contract (reset, parking, secondary cores, vectors)

1. Entry of every image is `kw_reset` (arch). **Every image, also the one-core images BL0 and BL1,
   reads the core id before the first stack access (`kw_soc_core_id_asm` from
   `soc/<soc>/kw_soc_asm.inc`, registers only) and parks every core but 0** in
   `kw_arch_park`, a stack-free loop on that core's gate (a-3.10). Parked cores stay in the code of
   the image that parked them (ROM for BL0) until a later image releases them through the gate.
2. In BL0 on a CPU without VTOR core 0, and only core 0, stores 0 to `KW_BOOT_SHARE->vectors` right after it has
   read its core id (amended 2026-12-24, arch-locks design review): a core that leaves reset later would wipe the
   table of the image that runs by then (the required scenario "late release" ended in BL0's fatal handler in 8 of 8
   runs). What remains is an NMI or fault on some core in the few instructions before that store. Core 0 then sets its stack
   pointer to `kw_arch_hstack[0] + KW_CFG_HANDLER_STACK_SIZE`, copies `.data`, clears `.bss` and
   `.kw_shared`, installs the vectors (rule 4), calls `kw_soc_early_init()` and `main()`.
3. `uint32_t kw_arch_start_secondaries(void)` (core 0, after `kw_kernel_init()`): for each core runs
   a-R's STOP / SEEN / GO handshake with time-out `KW_CFG_SMP_START_POLLS` (default 1000000) and
   returns the mask of cores that answered (bit 0 always set). `entry` = `kw_arch_secondary_entry`,
   which sets that core's handler stack and calls `kw_kernel_start()`.
   No core schedules a thread before core 0 is online: `kw_kernel_start()` waits for it on every other core, so
   `kw_cores_online()` is 0 during the whole boot context. If the core named by `KW_CFG_TICK_CORE` or `KW_CFG_IRQ_CORE`
   did not answer, the function ends in `kw_fatal_hook(5)` (amended 2026-12-24, arch-locks design review).
4. Vectors: `KW_CFG_VECTOR_MODE` = `KW_VECTOR_VTOR` (default on ARMv7-M: write VTOR),
   `KW_VECTOR_RELAY` (default on ARMv6-M: store the table address in `KW_BOOT_SHARE->vectors`; BL0's
   ROM table forwards through that word, a-3.12) or `KW_VECTOR_REMAP` (SoC hook
   `kw_soc_vector_remap(table)`, a marked stub). RISC-V: `mtvec`.
5. BL0's ROM table on a relay CPU has 16 + 32 entries on ARMv6-M: every line that the architecture allows, so
   that a derived chip with more lines can keep the ROM (4 B of ROM per line that the chip lacks; amended 2026-12-24, arch-locks design review);
   on another CPU `16 + KW_DT_IRQ_LINES` (`KW_DT_IRQ_LINES` = lines of
   the interrupt controller, `/chosen kw,irq-lines`, a SoC fact). A RAM image's table has
   `16 + KW_ARCH_NUM_IRQS` entries, `KW_ARCH_NUM_IRQS` = max(`KW_DT_NUM_IRQS`, `KW_DT_IPI_IRQ + 1`
   on several cores).

## 11. Interrupt interface (arch <-> driver core <-> generator)

- **Table form**: the architecture owns the whole vector table; the generator emits no vector, no
  stub and no assembly. Every external entry points to one common arch entry that calls
  `void kw_irq_dispatch(uint32_t line)` of the driver core (thin-layers.md 7); the entry of the IPI line
  points to the arch's IPI handler. Cost against generated stubs: about +52 / +76 B (32 lines, 8
  connected, M0 / M3) and about 15 instructions per interrupt; gain: one contract, no generated
  code in the vector path, loadable drivers need no slot.
- **Arch side** (`kw/drv_arch.h`, d-R:1908-1935, names fixed here):
  ```c
  int  kw_arch_irq_enable(uint32_t line, uint32_t prio); /* on the interrupt core; KW_OK / KW_EINVAL */
  void kw_arch_irq_disable(uint32_t line);                /* masks; does not wait; any context */
  void kw_arch_irq_sync(uint32_t line);                   /* after disable: no handler of the line runs on any core */
  void kw_arch_busy_wait(uint32_t us);                    /* at least us microseconds (d-R's kw_arch_udelay) */
  ```
  `kw_arch_irq_sync()` = empty when the caller runs on the interrupt core in thread context or with
  one core; else a cross-call to core `KW_CFG_IRQ_CORE` whose function masks the lines that other cores have asked
  to disable (amended 2026-12-24, arch-locks design review): with an empty function the call could be answered
  while the request was still unserved, and a handler ran after the sync. This is correct only because **the IPI is
  the least urgent external line** (it cannot preempt a device handler): the generator refuses a
  board whose IPI priority value is smaller than any device priority value.
- **Dispatch** (thin form, 13:25): the generator writes `extern const struct kw_device *const kw_irq_devs[KW_DT_NUM_IRQS];` (the device of each line, NULL =
  none; 4 bytes per line). `kw_irq_dispatch()` reads that one table and calls `dev->drv->isr(dev)`: no number of a device, no search, no test of the
  driver, because a line is on only between a successful `probe()` and the unbind. `isr` is the first member of `struct kw_driver`.
- **Driver side**: `int (*isr)(const struct kw_device *dev)` in `struct kw_driver` (1 = had work,
  0 = none). The driver core alone enables and disables lines (after `probe` / `resume` succeeded,
  before `remove`, after `suspend`); a driver never touches a line. A line without a device, or
  whose handler reports "no work" `KW_IRQ_IDLE_LIMIT` (100) times in a row, is masked and counted;
  the count is kept per line (amended 2026-12-24, dt-driver-model design review).
- **All device lines are taken by one core**, `KW_CFG_IRQ_CORE` (default 0). No per-line target core.
- **Lines of code that is not a driver** (IPI, SoC timer, hooks): the node has a binding with
  `"driver": null`; the generator reserves the line (two users of one line are an error) and emits
  `KW_DT_<LABEL>_IRQ`, `KW_DT_<LABEL>_IRQ_PRIO`, `KW_DT_<LABEL>_REG_BASE`, `_REG_SIZE` into
  `devicetree_facts.h`. The arch code places its own handler for `KW_DT_IPI_IRQ` (node label `ipi`)
  and enables it itself. Every other such line arrives through `kw_irq_dispatch()`, which asks the
  SoC hook `int kw_soc_irq(uint32_t line)` (declared in `kw/drv_arch.h`, compiled into the dispatch
  only when `KW_DT_NUM_HW_IRQS > 0`) before it masks a line nobody served; the SoC code enables
  such a line itself (amended 2026-12-24, dt-driver-model design review). System exceptions (SysTick, PendSV, SVC) are never devicetree lines.
- **Simulation**: `kw_sim_irq_raise(line)` only latches; the line is delivered through
  `kw_irq_dispatch(line)` on the thread that occupies the interrupt core when that core is unmasked
  (a-Z8). Lines, latch, enables, storm limit, `kw_arch_irq_*`, `kw_arch_busy_wait()` and
  `kw_sim_irq_raise()` of the host are defined by `arch/sim/kw_sim_bus.c`; the simulation port only
  runs the delivery loop. This wins over arch-locks 3.17: the driver tests on the kernel stand-in
  have no port (amended 2026-12-24, dt-driver-model design review).
- Facts (amended 2026-12-24, dt-driver-model design review): `KW_DT_NUM_IRQS` = highest line named by an enabled node
  of THIS image other than the node `ipi`, + 1 (0 if none; `KW_ARCH_NUM_IRQS` of section 10 adds the
  IPI by itself); `KW_DT_NUM_HW_IRQS` = number of lines of `"driver": null` nodes other than `ipi`;
  `KW_DT_IRQ_PRIO_BITS` (Arm) and `KW_DT_IRQ_PRIO_LEVELS` = priority bits and levels of the CPU's
  interrupt controller, stated by `soc.dtsi` and the ONLY source of that number (there is no
  `KW_SOC_NVIC_PRIO_BITS`); `KW_DT_IRQ_DEV_LEVELS` = number of different priorities of device lines, without the IPI and the
  `kw,system-timer` device, for the handler stack rule of `drivers/core/kw_irq.c` (integration review, INT-04). Priorities in the devicetree are levels, 0 = most urgent, on every
  architecture; the architecture converts them. `KW_DT_IRQ_PRIO_MIN` = numerically smallest level
  of a line (255 if none); the rule "`KW_CFG_KERNEL_IRQ_PRIO` != 0 implies
  `(KW_DT_IRQ_PRIO_MIN << (8 - KW_DT_IRQ_PRIO_BITS)) >= KW_CFG_KERNEL_IRQ_PRIO`" is an `#error` in
  `kw_config.h` (the option is a raw BASEPRI value, the fact a level), and so is a `KW_CFG_KERNEL_IRQ_PRIO` whose low
  `8 - KW_DT_IRQ_PRIO_BITS` bits are not 0: BASEPRI keeps only the implemented bits (amended 2026-12-24, tree-build design review). `KW_CFG_IRQ_CORE` must be 0,
  the boot core, on a board with early devices.

## 12. Atomics and locks seen by other areas

- Public header stays `include/kw/kw_atomic.h` with today's names and results (add / sub / or /
  and / xor return the PREVIOUS value). Every public operation is sequentially consistent and a
  compiler barrier in every build, one-core builds included (a-Z1). Nobody outside `arch/` and
  `kw_atomic.h` writes `__atomic_*` or `__sync_*` (checked by `kwcheck.py`).
  `kw_atomic_set()` is a plain store between barriers on NATIVE and UP; on SWLOCK and SYNCLOCK it goes through the
  guard like every other operation (`kw_atomic_rmw(a, 0, v, 0)`), because a plain store that falls between the load
  and the store of an emulated operation of another core is lost (amended 2026-12-24, arch-locks design review).
- Backends `KW_CFG_ATOMIC_BACKEND`: `KW_ATOMIC_NATIVE` 1, `KW_ATOMIC_UP` 2, `KW_ATOMIC_SWLOCK` 3,
  `KW_ATOMIC_SYNCLOCK` 4 (a-S numbers). Default: `UP` when `KW_CFG_NUM_CORES == 1`, else `#error`
  (the SoC or board file must choose; all placeholder SoCs choose `SWLOCK`).
- **Functions every module-hosting firmware exports, whatever its backend** (a module file is built
  once per CPU kind and calls only these; in module builds `kw_atomic.h` maps every public operation
  to them and shows them as plain prototypes. In the firmware itself they are functions, or, on the backend
  `KW_ATOMIC_UP`, `KW_THIN` functions with a real copy through `KW_EXPORT_THIN(kernel, ...)`: the export step
  reads the declarations in the module's view (`-DKW_MODULE_BUILD=1`), so an inline form of the firmware enters no key (thin-layers.md 7, K2a)):
  ```c
  uint32_t kw_atomic_load(const kw_atomic_t *a);
  uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add);
           /* returns the previous value; new = ((old & and_mask) ^ xor_mask) + add */
  uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired);
           /* returns the value found; stores desired only if it equals expect */
  ```
- Locks for drivers and subsystems: `kw_spin_lock()` / `kw_spin_unlock()` (`kw_spinlock_t` stays one
  word; unfair), `kw_mutex_*`, `kw_sem_*` (`kw_sem_t` grows from 28 to 32 bytes). Blocking with
  interrupts masked or with a spinlock held returns `KW_EISR`. A semaphore or event-flag object may
  live on the stack or inside a module and be destroyed right after the wait returned (defect (e)
  is closed, a-3.18).
- **Thread notification bits**: bit 31 (`KW_NOTIFY_DRV` 0x80000000) is reserved for
  `kw_drv_wait()`; bits 0-30 belong to the application; the kernel itself uses none
  (`kw_workq_flush()` waits on an on-stack semaphore).
- **One core, built-in code** (thin-layers.md 7, K1, K2): with `KW_CFG_NUM_CORES == 1` and without lock statistics or debug,
  `kw_spin_lock() _unlock()`, `kw_irq_lock() _unlock()`, `kw_thread_self()` and `kw_is_in_isr()` are `KW_THIN` functions of `kw/kw.h`; modules
  always call the real functions, whose text is the same. With several cores they are plain functions.
- **The short mutex fast path** (204 to about 88 cycles in the research model) is taken only with a proof (13:25): package TL2 examines it with
  the model checker of `arch-locks.md` 6.1; every property of the present mutex has to hold (owner known to waiters, priority inheritance,
  `KW_EISR`, abort, 1 to 4 cores, every lock backend), else it is reported why not and the present mutex stays.
- `void kw_arch_code_sync(const void *addr, uint32_t len)`: after code was written; on return no
  core executes stale instructions of the range (ALL cores; thread context; the loader calls it once).
- `kw_arch_mb()` is always inline (DMB / `fence iorw,iorw` / host fence). (amended 2026-12-24, dt-driver-model design review): it must also
  order memory against the device register that starts a DMA transfer, which `fence rw,rw` does not.

## 13. Images without a kernel (BL0, BL1) and the drivers

- `KW_CFG_DRIVER_MODEL=0` (pinned by kinds `bl0`, `bl1`): no `struct kw_driver`, no device table, no
  driver core, no interrupts (every wait polls), no mutex (helpers of `kw/drv_os.h` are empty).
- The generator (`--model none`) keeps the dependency closure of the roots (`/chosen`
  `kw,boot-device`, `stdout-path`, or `ROOTS`), requires `"boot-safe": true` in every binding of the
  closure and at most ONE driver per class (classes `flash`, `mmc` and `block` are separate, so a
  BL0 with a NOR reader and an eMMC reader is legal), and emits 8-byte device objects plus one
  bring-up function per root, `int kw_dt_init_<root label>(void)`, and `int kw_dt_init_all(void)`;
  each stops at the first error and returns its code; the device that failed is stored in
  `const struct kw_device *kw_dt_failed` (4 bytes of RAM; with LTO, the default of BL0, it is dropped
  when boot code does not read it), so boot code can report it and try the other medium's root. A
  device in the closure of several roots is brought up once (amended 2026-12-24, dt-driver-model design review).
- Class calls are bound at link time: the class header declares prototypes
  (`int kw_flash_read(const struct kw_device *, ...)`); the ONE driver of the class defines them in
  an `#if !KW_CFG_DRIVER_MODEL` branch as plain wrappers around its static functions (d-F:1695-1724).
  With the model the same names are inline calls through `dev->drv->class_ops`.
- A boot-safe driver includes only `kw/kw_err.h`, `kw/device.h`, `kw/reg.h`, `kw/drv_os.h`,
  `kw/dma_map.h`, `kw/partition.h`, its generated config header and class headers.
- `kw/reg.h` routes to the simulated bus when `KW_CFG_SIM_BUS=1` (pinned by kind `host`).
- Kinds `bl0` and `bl1` refuse the components kernel, littlefs, shell, modules at configure time.
- Stack: BL0 and BL1 pin `KW_CFG_HANDLER_STACK_SIZE=2048` (their only stack; the boot prototype's
  frame alone is 704 / 712 B).
- (Amended 2026-12-24, tree-build design review.) BL0 and BL1 also pin the one-core list `KW_PINS_ONE_CORE` = `KW_CFG_NUM_CORES=1
  KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0` (plus `KW_CFG_IRQ_CORE=0` once that option exists) and, from F4,
  `KW_CFG_FPU=0`: no option that names a core or switches the FPU on may make a boot image illegal. Every other image for one core
  pins the same list. Component lists of BL0 and BL1 hold `arch`, never `arch_kernel`.

## 14. Devicetree generator contract (owner: dt-driver-model)

- CMake: `kw_dts_generate(<set> BOARD_DTS <file> [OVERLAYS <file>...] MODEL <full|none>
  [MODULES <driver>...] [ROOTS <name>...])` in `cmake/kw_dts.cmake`, called by `kw_add_objects()`
  only. Preprocessing as d-R:1530-1541 (board and overlays as ONE input). Command line as
  d-R:716-734 with `-b ${KW_ROOT}/dts/bindings` (+ `KW_EXTRA_BINDINGS`), `-o
  <build>/images/<set>/gen`; `--irq-prio-min` is not passed.
- Outputs per image (d-R names): `devicetree_generated.h`, `.c`, `.cmake`, `.json`,
  `devicetree_report.txt`, and NEW `devicetree_facts.h` (the fact macros of sections 9-11 and the
  `"driver": null` macros; `devicetree_generated.h` includes it and defines none of them itself).
  `devicetree_generated.ld` is no longer written. Per build tree: `<build>/gen/include/kw/class.h`,
  `kw/dtcfg/<driver>.h`.
- Thin form of the generated C (13:25; dt-driver-model 3.4, 4.1.7). A device object is `{ &<driver>_api, cfg, data, &state, &kw_drv_<driver> }`; class `none`: NULL in the
  first place; a device that waits for a loadable driver: `{ kw_api_none, cfg, data, &state, NULL }` in RAM. `kw/dtcfg/<driver>.h` declares
  `extern const struct kw_<class>_ops <driver>_api;` (nothing for class `none`). Tables: `kw_devices[]`, `const uint8_t kw_dev_class[]` (one class byte per device,
  in the order of `kw_devices[]`), `kw_irq_devs[]`, `kw_storage[]`, `const uint8_t kw_storage_class[]` (one class byte per entry of `kw_storage[]`),
  `kw_partitions[]` (`struct kw_partition` has no class member), `kw_unbound[]` with the members `api_ops` (number of mandatory operations of the class) and `data_bytes` (cleared before every `probe()`; INT-06). There is no table of
  storage operations. `/aliases` gives the names of `kw_dev_find()`, not paths. `SIG_VERSION` is `kwdt2`.
- CMake variables of the fragment: `KW_DT_DRIVERS`, `KW_DT_MODULE_DRIVERS`, `KW_DT_CLASSES`,
  `KW_DT_DRIVER_SOURCES`, `KW_DT_CLASS_SOURCES` (both relative to `${KW_ROOT}/drivers`, class
  sources include `core/*.c` when the model is on and `core/kw_drv_wait.c core/kw_dma_map.c` without
  it; a source of a binding that lies in another root is an absolute path; (amended 2026-12-24, dt-driver-model design review)),
  `KW_DT_NUM_CPUS`, `KW_DT_NUM_IRQS`,
  `KW_DT_PLACEHOLDER`. `kw_add_objects()` compiles exactly these sources; `drivers/` has no
  CMake file.
- Images without a board file (host kernel tests): the generator is run with no input and writes
  empty tables; `devicetree_facts.h` then defines only `KW_DT_NUM_IRQS 0`, `KW_DT_NUM_HW_IRQS 0` and `KW_DT_IRQ_DEV_LEVELS 0` (INT-04).
- Derived SoCs and boards: search path of the devicetree preprocessor as tree-build 3.5
  (`dts/common`, the SoC directories of the chain, `soc/` and `boards/` of every root); partitions
  are numbered by their property `kw,index`, not by their place in the text (amended 2026-12-24, dt-driver-model design review).

## 15. Export step and module SDK (owner: modules-symbols; called by tree-build)

(Thin form: thin-layers.md 3 and 4, entry 13:25; it replaces the manifests, the class tokens and the automatic class sets.)

- An export is a line beside its function: `KW_EXPORT(group, name);` and its relatives of `kw/kw_export.h` (modules-symbols 3.2, 3.5), inside the same `#if`. Groups:
  `kernel ipc libc libgcc libgcc64 libgcc64s device device_drv <class> <class>_drv storage fs shell module boot diag posix app`; `app` (enumerator `KW_XG_app`) is for
  functions of a firmware application. A group is in an image exactly when its code is.
- `kw_add_image(<name> ... EXPORTS ALL | <group>... [EXPORTS_FOR <module>...])`: `ALL` = every group of the image but `libgcc64` and `libgcc64s`, which an image adds by
  name (`EXPORTS ALL libgcc64`). It writes `<dir>/cflags.txt` (the image's exact compile arguments, one per line, including
  `-include <dir>/kw_autoconf.h`) and `<dir>/sources.txt` (the C sources of the set, one per line), both with `file(GENERATE)`, and calls
  `kw_image_exports(<name> <dir> "<groups>" "<modules>" <objects-var>)` of `cmake/module.cmake`, which runs two commands, so that the build graph has no cycle:
  1. `kwmod.py exports --cpu <kind name> --json <dir>/exports.json --keys <dir>/sdk/exports.keys
     --abi-text <dir>/sdk/exports.abi --depfile <file> --cc <compiler> --cflags-file <dir>/cflags.txt
     --sdk-include <dir>/sdk/include [--sdk-skip <dir>]...
     [--baseline <abi/<name>.keys of the board or of its nearest base in KW_BOARD_DIRS> --strict] --sources <dir>/sources.txt`: every export the image has.
     `--no-digest` replaces `--cc/--cflags-file` when the compiler is not GCC (host).
  2. `kwmod.py table --json <dir>/exports.json --groups <groups> [--for <a.kwm>,...] -o <dir>/kw_exports.c`: the table of the chosen groups, with `EXPORTS_FOR` only the keys
     that those module files import (target property `KW_MODULE_FILE` of `kw_add_module()`).
  `kw_exports.c` is compiled with the image's flags but never with LTO. No hash of options exists.
- **What a module calls**: real functions only, through a literal of the caller and `BLX` on Arm (`-mlong-calls -mword-relocations`; + 1 cycle on M0, + 2 on M3), at any
  distance; the loader writes literals and patches no instruction. The declarations of the keys are taken in the module's view (`-DKW_MODULE_BUILD=1`).
  `KW_IMPORTED()` and `KW_IMPORT_DATA()` keep a slot word. The real copy of a one-jump class function (40 cycles from a module on M0) stays, because one module
  file runs with and without isolation and no program depends on a class table.
- ABI: a loadable driver registers through `kw_<class>_driver_register()`, exported with `uses=kw_driver,kw_<class>_ops,<class part>`; the class part is the
  structure a driver embeds first in its data (`kw_serial_port`, `kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus`, `kw_dma_ctlr`, `kw_mmc_host`; none for a class without
  one). A changed table, driver object or class part refuses only the driver modules of that class. A program compiles no class layout in, so there is
  no token at all (integration review, IP-2): `kw_dev_state()`, `kw_dev_is_ready()` and `kw_dev_error()` are real functions for a module, and `struct kw_device` is in the key of every function with a device parameter.
- Whose reference (IP-1): a module names itself. `kw_dev_get()` / `kw_dev_put()` are inline in a module build over the exported `kw_dev_get_from(dev, __kwm_self)` / `kw_dev_put_from()`; `__kwm_self` is image word 0, defined by `kwmod.ld`.
  Nothing uses a return address: a call that ends a function is a jump on ARMv7-M.
  There is no `const` rule on `KW_CFG_DMA_CHANNELS`: the class part covers it.
- A module finds a device with `kw_dev_find("<alias>")`, as with `device_get_binding()` in Zephyr; no path, and no POSIX call uses it.
- No thread of a module is ever inside the loader: group `module` holds `kw_mod_ref`, `kw_mod_list`, `kw_mod_free_bytes` and, without POSIX, `exit` (IP-6).
- Isolation: the gate tables hold the names that the export table holds (same groups, same `EXPORTS_FOR`; IP-5); `kw_add_image(... GATES <file>...)` adds the lines of the image's own exports. With `KW_CFG_USERSPACE=1` every exported name of the image stands in exactly one `*.gates` file, with a gate or as `deny NAME`; a name in none or in two is a
  build error of `kwgate.py` (posix-isolation 3.8).
- SDK directory `<build>/images/<name>/sdk/`: `include/` (public headers, generated `kw/class.h` and
  `kw/dtcfg/*.h`, the architecture's header directory with `kw_arch_cpu.h`, and every other header that the
  headers of the export lines (`KW_EXPORT_HEADER`) include, copied by the export step; never a header of a `soc/` or `boards/`
  directory), `kw_autoconf.h`, `devicetree_facts.h`, `exports.keys`, `exports.abi`, `cflags.txt`, `kwmod.py`,
  `kwid.py`, `kwelf.py`, `kwmod.ld`, `module.cmake` (changed by the design review, MS-4). `kw_add_module(<name> FIRMWARE <image> | SDK <dir> ...)`
  needs nothing else, never the firmware ELF.

## 16. Unload protocol (modules <-> driver core <-> kernel <-> shell <-> POSIX)

`exit()` of a module stays `void (*)(void)`. `kw_mod_unload(name)`, thread context, range
`[lo, hi)` = the module's block:

1. Registry (spinlock): entry must be live and its pin count 0, else `KW_EBUSY`; state becomes busy
   (new pins by `kw_mod_ref()` fail).
2. `#if KW_CFG_DRIVER_MODEL`: `r = kw_driver_unregister_range(lo, hi)`; on `KW_EBUSY` the entry goes
   back to live and `kw_mod_unload()` returns `KW_EBUSY`. So a driver core can refuse although
   `exit()` cannot.
3. `exit()` if the module has one (no lock held).
4. Purge, in this order, each call inside the `#if` of its option (13:25): `kw_sup_purge_range(lo, hi)` (`KW_CFG_SUPERVISE`, systems area; first, because the threads end below and a
   supervised client that is gone would reset the system; its result does not count as alive; OP-08), `kw_driver_unregister_range(lo, hi)` once more (`KW_CFG_DRIVER_MODEL`; a refusal now
   counts as "still busy"), `kw_dev_cb_purge(lo, hi)` (`KW_CFG_DRIVER_MODEL`: callbacks of the classes and timer alarms; thin-layers.md 3.4), `kw_shell_purge(lo, hi)` (`KW_CFG_SHELL`), `kw_posix_purge(lo, hi)`
   (`KW_CFG_POSIX`, POSIX area), `kw_timer_purge_range(lo, hi)`, `kw_work_purge_range(lo, hi)`
   (`KW_CFG_WORKQ`), `kw_thread_scan_range(lo, hi, 1)`.
5. Repeat step 4 every tick, at most `KW_CFG_MOD_KILL_WAIT_MS` (100), until two passes in a row found
   nothing alive: the driver core did not refuse, `kw_dev_cb_purge()` cancelled nothing, `kw_posix_purge()` returned 0, `kw_work_purge_range()` was
   not -1 and `kw_thread_scan_range()` returned 0. Otherwise the entry becomes STUCK: the block is kept,
   `kw_mod_unload()` returns `KW_ETIMEOUT`, and a later `kw_mod_unload()` or `kw_mod_reap()` repeats steps
   4-5. Steps 4-6 also release an ended program and a module whose `init()` failed.
6. No thread of the range is left: `kw_dev_purge(lo, hi)` (`KW_CFG_DRIVER_MODEL`: references the module did not give back) and `kw_fs_purge(lo, hi)`
   (`KW_CFG_FS`: file and directory objects in the block). Then `kw_sup_purge_range(lo, hi)` once more and, last, `kw_log_purge_range(lo, hi)` (`KW_CFG_LOG_LEVEL` > 0, systems area:
   records of the block lose their format string, and on return no output reads one; not earlier, because a dying thread still logs; OP-08). Then free the block, drop the entry.

Declarations owed by other areas:
```c
/* drivers/core (dt-driver-model): all-or-nothing. KW_OK: every driver object located in [lo, hi)
 * is unregistered (devices removed, lines off and synced, no reference left). KW_EBUSY: one of
 * them has a device that is referenced, suspended, or needed by a device that is still bound
 * to a driver outside the range, whatever its state (amended 2026-12-24: a FAILED consumer still
 * gets remove(), which may call its provider); nothing was changed. Thread context. */
int kw_driver_unregister_range(const void *lo, const void *hi);
#if KW_CFG_MODULES
/* Step 4, behind the call above: cancels every callback of a class (serial receive, DMA, I2C target) and every timer alarm that leads
 * into the range; returns their number, other than 0 counts as "alive" in step 5. Walks kw_devices[] with
 * kw_dev_class[]. Thread context. */
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi);
/* Step 6: drops every reference (kw_dev_get()) that the module in the range still holds; returns their number. Thread context. */
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi);
#endif
/* subsys/fs. Step 6: closes every file and directory object that lies in the range, on every mounted file system; returns
 * their number. A module reaches the file system with kw_fs_root(); kw_fs_set_root() of the firmware is the only call that
 * names it. Thread context; takes the mutex of the file system. */
uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi);
/* kernel (arch-locks work package), compiled when KW_CFG_MODULES; at most 600 B on Cortex-M0 together (576 before
 * the arch-locks design review; measured: 472 with one core, 586 with several).
 * Changed by the design review (MS-1, MS-8, open points 1 and 2); full text: modules-symbols.md section 8.
 * design/tmp-judge-modules-symbols/kern/k1.c is NOT the reference: it tests only mutexes with waiters. */
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags);
        /* number of (a) threads whose control block or stack lies in the range and that are not yet both
         * dead and off their core, plus (b) other threads inside a blocking call on an object in the range:
         * from the start of their wait to the kernel's last access to the object in that call, also when
         * they were woken or timed out and have not run yet. flags bit 0: abort the threads of (a) that hold
         * no mutex, contended or not (the kernel counts held mutexes; THIS function never aborts a thread
         * whose count is not zero; kw_thread_abort() and the removal of a thread that faulted are as
         * before). Threads of (b) are counted, never aborted. Not seen: a thread that owns a mutex or a
         * read-write lock of the range, or that calls an object of the range without waiting; such users
         * hold a pin. (Amended 2026-12-24, arch-locks design review.) */
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi);
        /* on return no timer whose object or callback lies in the range is armed and no callback of the
         * range runs on any core; returns how many timers it stopped */
int kw_work_purge_range(uintptr_t lo, uintptr_t hi);
        /* cancels queued work items whose object or handler lies in the range; takes work queues that lie
         * in the range out of the kernel's list; returns the number cancelled, or -1 from the moment an
         * item of the range leaves its queue (hand-over to a waiting worker included) until its handler
         * has returned */
void kw_shell_purge(uintptr_t lo, uintptr_t hi);   /* shell: drop command nodes of the range */
uint32_t kw_posix_purge(uintptr_t lo, uintptr_t hi);
        /* POSIX area: while a thread of the PROGRAM with this block lives (pool threads included) it closes nothing and
         * returns their number plus the file slots in use; with none left it calls kw_fs_close() on every slot of the
         * process, frees slots, synchronisation objects and directories, and returns 0. Called in every pass. May wait for
         * the file system's mutex. A driver module closes its own files in its exit(). Owner of a slot: the process of the
         * opener; owner identity of the block: kw_mod_base() of the loader. */
```
`kw_thread_list()` must copy name and fields of each thread while it holds the kernel lock and must
not touch a thread block after dropping it (cmp-modules gap 10); the same holds for `kw_core_get_info()`
and for the name in the fault record `kw_last_fault` (design review, MS-17).

## 17. Time

- `kw_arch_busy_wait(us)` waits AT LEAST `us`: turns = `us * (KW_CFG_CPU_HZ / 1000000) /
  KW_ARCH_BUSY_CYCLES_MIN + 1`, where `KW_ARCH_BUSY_CYCLES_MIN` is a lower bound of the cycles of one
  loop turn: 8 on Cortex-M0 / M0+ / M3 / M4 (measured 10 and 8-10), 3 on Cortex-M7 and RISC-V until
  measured on silicon (a too small value only lengthens the wait). `KW_CFG_CPU_HZ` of an image must be
  the HIGHEST clock rate that image can run at (BL0: the highest reset-time rate).
- Kernel clock contract keeps today's three functions under their new names
  (`kw_arch_clock_ticks`, `kw_arch_alarm_set`, `kw_arch_clock_skip`); the system-timer driver of the
  architecture supplies them (SysTick on every core, CLINT, simulation). `KW_CFG_TICK_HZ` must
  divide 1000000; `KW_CFG_CLOCK_HZ` is deleted (arch-locks 3.16). `KW_CFG_TICKLESS=1` on a
  multi-core Cortex-M is an `#error` unless the SoC header defines `KW_SOC_HAS_SHARED_COUNTER` (no
  such counter is known; the timer area owns the driver).

## 18. Tests

- CTest names `<area>.<variant>`; variants `c01 c02 c04 c16 c01t c04t c16t` (cores, `t` = tickless);
  labels `area-<area>`, `cores-01` .. `cores-16` (zero padded), `tickless`, `backend-<name>`.
  An area name is `[a-z][a-z0-9_]*` (`kernel`, `module`, `drivers_core`); an area runs with all variants or with those it names
  (`VARIANTS`) (amended 2026-12-24, tree-build design review).
  Every host test runs through `scripts/kwtest.py` (tb-3.19). `ctest` is always called with
  `--no-tests=error`.
- Host tests of drivers, loader, boot go under `tests/drivers/<class>/`, `tests/subsys/<x>/`,
  `tests/boot/`; register models are C objects in `tests/models/` usable on the host bus and, through
  `ctypes`, under `scripts/kwemu` (d-3.15).
- The static inventory (473 `CHECK` rows today) is keyed on the condition text; areas add rows, the
  module format change removes the 12 rows of `test_module_validation` with removal lines.

## 19. Order of work across the four areas

| Step | Content | Acceptance |
|---|---|---|
| F0 | kernel build-breaker fixes (tb-3.22), sample priorities (tb-G1), `KW_USED` | the 7 host suites pass (the 49 tests exist after the split of F2); the four `chk_*` configurations compile |
| F1 | scripted rename `kw_port_*` -> `kw_arch_*`, files to `arch/arm/`, `arch/sim/` | disassembly of every object unchanged (M3 and host); tests pass |
| F2 | build core (tb): `kw_image.cmake`, `kwconf.py`, template, `kwsize`, `kwlint`, test split with `kwtest.py`, boards and SoC skeletons, presets | old flags and old link scripts (temporary argument): binaries identical to F1; then template and flag changes, each with its measured delta. `modhost` and the sample modules stay on the stage-1 link until F6 (tree-build 4.12) |
| F3 | generator in the tree, `kw_err.h`, `kw/reg.h`, host bus (dt) | generator tests; BL0 sample builds; 49 of 49 host tests still pass (commits of the integrator: tree-build 4.4) |
| F4 | arch-locks: defect fixes on native atomics, then atomic layer, lock layer, IPI, start gate, vectors, simulation | suites per backend, model checker, Cortex-M0 runs in `kwemu` |
| F5 | driver core on the real kernel (needs F3, F4) | host tests on 1, 2, 4 cores |
| F6 | modules: tool and format (can start after F2, in parallel with F3-F5); loader, registry, shell commands and export step after F3 and F4, which supply `kw_err.h`, `device.h`, the kernel functions of section 16 and `kw_arch_code_sync()`; `kw_driver_unregister_range` is a stub returning `KW_OK` until F5 | loader fuzz, registry on 1, 2, 4 cores, module on `emu_m0` |

F3, F4 and the tool half of F6 run in parallel after F2. One integrator owns `kw_config.h`,
`image.ld.in` and `kw_image.cmake` throughout.

## 20. Needs confirmation (hardware owner); the default used is in brackets

Only the questions that touch more than one area; each area record lists its own.

1. One ROM for parts with different data RAM sizes? [yes: the fixed block is at the BASE of data RAM.]
2. Do all cores leave reset together and run the ROM, and which register tells a core its number
   before it has a stack? [yes; placeholder macro in `soc/kwref_*/kw_soc_asm.inc`, marked TEMPORARY.]
3. Is there RAM that all cores see uncached, and is the D-cache used at all on a multi-core M7?
   [no separate region; D-cache off on several cores.]
4. Number of lines of the interrupt controller and the IPI mechanism (line, how it is raised and
   acknowledged)? [32 lines, IPI on the last line; placeholders.]
5. May the running firmware write and execute the unused part of code RAM (module arena)? [yes.]
6. Is "one module file per CPU kind, exact match" wanted even where two kinds could share code
   (M4 and M7 without FPU; M0 and M0+)? [yes, exact match.]
7. FPU of the Cortex-M7: single or double precision? [single, `cortex-m7f`.]

## 21. Amendments

2026-12-24, design review of dt-driver-model (details: `design/dt-driver-model.md` 1.2 and 1.3). Changed in place and marked
"amended": section 11 (idle count per line; `kw_soc_irq()` for lines of non-drivers; the host's interrupt controller lives in
`kw_sim_bus.c`; facts `KW_DT_NUM_IRQS` without the IPI, `KW_DT_NUM_HW_IRQS`, `KW_DT_IRQ_PRIO_BITS` / `_LEVELS` as the only source of
the priority bits, the shifted kernel-mask rule, `KW_CFG_IRQ_CORE` = 0 with early devices), section 12 (`fence iorw,iorw`), section
13 (`kw_dt_failed`, shared devices of several roots), section 14 (core sources of kernel-less images, absolute sources of other
roots, search path, `kw,index`), section 16 (who makes an unload busy). arch-locks is affected by the points of section 11 and 12;
its record 3.13 (`KW_SOC_NVIC_PRIO_BITS`) and 3.17 (latch in the port) are overruled by them.

2026-12-24, design review of modules-symbols (details: `design/modules-symbols.md` 1.2 and 11). Changed in place: section 12
(the three atomic functions are declared extern whenever `KW_CFG_MODULES` is 1 or `KW_MODULE_BUILD` is defined), section 15
(`--sdk-include`, baseline along `KW_BOARD_DIRS`, class token for modules that use a class, contents of the SDK), section 16
(step 4 repeats the driver unregistration, step 5 needs two clean passes; contracts of `kw_thread_scan_range`,
`kw_timer_purge_range`, `kw_work_purge_range`; `kw_posix_purge` returns a count; `kern/k1.c` is no reference any more; kernel
budget 576 B on Cortex-M0; names in `kw_core_get_info()` and in the fault record), section 19 (only the tool half of F6 runs
beside F3 and F4). Affected: arch-locks (the kernel functions and the count of held mutexes, `kw_arch_cpu.h` without chip
headers in module builds, declarations of the atomic functions), dt-driver-model (class token: its document 3.12 and 3.16),
tree-build (component `crc`, stand-ins in the test harness, target `<image>.elf`), POSIX (purge contract, `kw_mod_base()`).

2026-12-24, design review of tree-build (details: `design/tree-build.md` 1.2 and 1.3). Changed in place and marked "amended":
section 1 (the template keeps the build attributes), section 3 (derived chips and boards, `KW_EXTRA_ROOTS`, two components `arch` and
`arch_kernel` per architecture), section 5 (image kind macro and `uses` lines in `kw_autoconf.h`; pins of the kind as a layer; no
option through `CMAKE_C_FLAGS`), section 11 (representable `KW_CFG_KERNEL_IRQ_PRIO`), section 13 (`KW_PINS_ONE_CORE`, `KW_CFG_FPU=0`
in the boot kinds, `arch` only in BL0 and BL1), section 18 (area names, `VARIANTS`), section 19 (acceptance of F0, F2 and F3).
Affected: arch-locks (two components and what `arch` may hold; `KW_CFG_IRQ_CORE=0` and `KW_CFG_FPU=0` as pins, and the FPU rule runs
"`KW_CFG_FPU=1` needs `__ARM_FP`"; rules on the MPU guard and on native atomics in `kw_config.h`; `kw_self()` keeps plain indexing;
the stalls of the host suite under a foreign load), dt-driver-model (component lists with `arch_kernel`; area names with `_` and
`VARIANTS`; `kw_device.c` at `-O2`; `kw_sim_bus.c` as the source of `arch` on `sim`), modules-symbols (owner of `kw_image_exports()`
and of the SDK; `KW_BUDGETS`; area `module`), boot (`arch` only; identity of an image and version of the hand-off are still to be
decided: `FRAME.md` 8a rules 6 and 7).

2026-12-24, design review of arch-locks (details: `design/arch-locks.md` 1.3). Changed in place and marked "amended": section 6 (the
devicetree names the core without the FPU), section 9 (`defined(KW_DT_NUM_CPUS)`; `KW_BOOT_SHARE_VERSION`), section 10 (rule 2: core 0 alone
clears the relay word; rule 3: no thread before core 0 is online, a missing tick or interrupt core is fatal; rule 5: 32 lines in the ROM
table of an ARMv6-M), section 11 (the cross-call of `kw_arch_irq_sync()` serves the disable requests), section 12 (`kw_atomic_set()` through
the guard on SWLOCK and SYNCLOCK), section 16 (woken waiters count; the mutex rule binds the scan only; budget 600 B). Affected:
dt-driver-model (compatible strings of `/cpus` in the placeholder `soc.dtsi` and in the derived-chip example of its 3.17; an ARMv6-M ROM no
longer needs `KW_DT_IRQ_LINES`; the first thread of its boot sequence now finds core 0 online; the storm limit of `kw_sim_bus.c` should not
count a line that is raised anew), tree-build (`kwtest.py`: CPU time with a hard limit, expected failures; stand-in facts for boards with
several cores; a board with a Cortex-M0+ kind for the stack guard test), modules-symbols (contract text and budget of section 16 in its
sections 4.5 and 8; owners of a module's mutex and callers that do not wait need the pin count), boot (the version at a frozen place of
`info[]`; `kw_arch_dcache_clean()` on the block before a requested reset; `kw_soc_core_init()` runs in images with a kernel only).

2026-12-24, cross-area corrections before design wave 2: the four area documents take over what this file already says. Places are marked "(amended
2026-12-24, cross-area)"; no contract of this file changed. dt-driver-model: `/cpus` strings without the FPU (3.4, 3.17), storm count restarts at a new
`kw_sim_irq_raise()` (3.13.2, 4.6), component lists with `arch_kernel` (8), class token in header, class core and manifest (3.2.1, 3.12, 3.16, 8), results
initialised in `kw_dev_read/write/ioctl` (4.2), no core before core 0 (3.7.2, 4.4, 6.4), `KW_CFG_IRQ_CORE` in the first commit of F3 (9), rows C3, B1, S2 of its 9.1.
tree-build, each with its step: negative controls and hard limit of `kwtest.py` (3.2.1, 3.3.6, 4.6, 6.1; F4), stand-in facts for several cores (4.4; F4),
`modhost` skipped on `emu_m0_s` and board `emu_m0p` (2.1, 3.2.3, 4.9, 6.4; F4), `arch_common` (3.2.2, 4.6; F4), ROM table with 32 lines (3.1.4; F4),
`KW_DT_NUM_HW_IRQS 0` without a devicetree (3.1.2; F3), component `crc` and `<image>.elf` (3.2.1, 3.2.2, 4.6; F6). modules-symbols: contract of
`kw_thread_scan_range()`, users that need the pin, 600 B (1.1, 1.2, 4.5, 5, 7, 8), `arch_common` (3.9), banner and pins of its options (2, 5).
arch-locks: `modhost` until F6 (2). Still undecided: list at the top of `design/briefs/foundation.md`.

2026-12-24 07:30, decisions of the conductor on the gaps listed in section 0 of `design/briefs/foundation.md` and on the change requests of the first
wave-2 designs. Binding for F3 to F6; the Fable integration review after wave 2 may still change what is not built by then.

1. `modhost` between F4 and F6: it is built on `ref_m3` and its derivatives only, and is skipped on every other board. It keeps its own `link.ld` and
   two-pass link; what it needs of the deleted `kw_board.h` moves into `samples/modhost/`. If it no longer links with a small adaptation once the port is
   split, it uses component `arch` like every firmware. Nobody spends time on the old format beyond that; F6 replaces it. `KW_BOARD_SKIP_IMAGES`
   stays as a permanent feature of a board description. Whether `emu_m0_s` can hold `modhost` is measured in F6.
2. `kwtest.py`: a step in which the CPU time of the test did not move is not counted against the time limit, and a second, hard limit counts every step
   (at most 2 s each, none while a signal has stopped the test). Hard limit = 4 times the limit of the test; option `--hard-limit <s>`.
3. Negative controls: `kwtest.py --expect fail|timeout`, `kw_add_host_test(... EXPECT FAIL|TIMEOUT)`. With `fail` the test must end by itself with a failed
   check; a crash, a time-out or status 0 is a failure of the control. With `timeout` it must reach the limit.
4. Manifests of a class: `<class>.exp` holds the consumer functions and the class token (images with `KW_CFG_MODULES`), `<class>_drv.exp` the functions for
   drivers (images with `KW_CFG_DRIVER_MODULES`). The class token also covers `struct kw_device`, `struct kw_devstate` and `struct kw_driver`, because the inline
   functions compile their layout into a module; the notation (`uses=`) is settled with the loader half of F6.
5. Component `crc` (`lib/utils/`) is added by the tool half of F6, with its host test, because the tool and the boot images need the same function.
6. No stand-in spelling for the facts of boards with several cores: the start code of F4 comes after the generator, and the board's devicetree supplies them.
7. `emu_m0p` uses SoC `emu_m0p`, derived from `emu_m0`, with the Cortex-M0+ kind.
8. `kw_thread_info_t`: whatever the final structure measures; the documents take over the measured value.
9. Texts of the build core that differ from `tree-build.md`, accepted as built: board directories and `<root>/boards` are on the include path and in the `uses`
   lines; `kwcheck.py chain` refuses a quoted include of a file that a chain owns, an unknown `KW_*` variable in `soc.cmake` / `board.cmake`, an erratum flag
   that the oldest chip does not define, and the same header name in a chip and its board; `kw_add_image(LINT_CPU)`; `KW_NOINIT` and `KW_ARCH_SHARED_DATA`
   make sections without contents, so an initial value is an assembler error; `KW_CFG_CPU_HZ / KW_CFG_TICK_HZ` is 2..16777216 on Arm; `kwbuild.py` refuses
   a build tree with left-over options; `kwlint.py --vectors`.
10. Change requests granted, in the step named:
   - F3 generator: `KW_DT_CLASS_<CLASS>` = number of enabled devices of a class, defined for every class of `classes.json`, 0 when there is none (dma CR-1);
     `mandatory-ops` 3 for class `dma` (CR-2); a provider binding may state `"cells": {"<name>": n}`, another `#<name>-cells` in the source is an error (CR-5);
     `dmas` has two cells, channel and request, with the fields `dma`, `dma_chan`, `dma_req` (CR-4); a compatible that begins with `kw,placeholder-` is refused
     unless the root has `kw,placeholder;`, `stdout-path` must name a device of class `serial`, `kw,system-timer` one of class `timer` (bus-class R-DT-4);
     R-DT-5 confirmed.
   - Driver rule 3: `<driver>_hw_init()` may also fill the fields of the device's data that it reads from the hardware (dma CR-3).
   - F3 headers: `int kw_drv_can_block(void)` and `void kw_drv_sleep(uint32_t us)` in `kw/drv_os.h` (bus-class R-DT-1). `kw_drv_can_block()` is true only in a
     thread, with interrupts enabled and the kernel running.
   - With the bus classes, not in F3: `kw_storage_ops[]` (R-DT-2), the clock nodes `kw,reg-clocks` (R-DT-3), the tick from a system timer (R-AL-1).

2026-12-24 08:30, ORDER OF THE OWNER: ROM code, BL1 and firmware are three separate projects that share nothing (`design/SEPARATION.md`, which wins over
this file). Void here: the image kinds `bl0` and `bl1` (sections 1, 5, 13, 18, 19), section 13 as a whole except its rules for devices that a firmware uses before
the kernel runs, "shared source" for BL0 and BL1, and in section 21 every point about BL0/BL1 images of kw-rtos. Section 9 (block at the base of data RAM) and the
start rules of section 10 stay as the firmware's side of the boot contract.

2026-12-24 10:50, decisions of the conductor on the open points of `bus-class.md`, `dma.md` (after the separation), `emmc.md` and `posix-isolation.md`.
Binding for the implementation; the Fable integration review may still change what is not built by then.

A. After the separation
1. `KW_CFG_DRIVER_MODEL=0` is a small firmware WITH a kernel: R-DT-9 granted (built in F3). `KW_CFG_TICK_FROM_SYSTIMER=1` without the driver model is an `#error`.
2. `<driver>_hw_init()` is declared in the driver's own header, not generated. The list of headers that a driver may include (old driver rule 10) stays as
   a lint rule for every driver, because it keeps them buildable on the host.
3. Clock: the firmware ALWAYS runs its board clock hook at start and at resume when the board has one, whatever the information block says; the hook begins by
   selecting a safe source, so that it works from the reset state and from any tree an earlier stage left. Why: with "skip when the CPU rate fits" a loader
   that sets the same CPU rate but other peripheral clocks would give wrong baud rates without a message, and the firmware shares nothing with the loaders.
   `clk_hz` and flag 5 of the block are used by a board WITHOUT the hook only: a rate other than `KW_CFG_CPU_HZ` is fatal there. This changes F18 of
   `boot-firmware.md` (`kw_boot_clock_ready()` is not asked before the hook) and R-BT-1 of `bus-class.md`. The hook runs twice in one test (reset state, foreign tree).
4. The drivers as Cortex-M0 machine code: package W10 adds one firmware image under `tests/emu/drv/` for board `emu_m0`, with the real kernel and the C models
   (clock, UART, SPI, NOR), run by `kwemu`; no separate form without a kernel.
5. `KW_CFG_SPI_NOR_READ_ONLY` stays, default 0.

B. Bus classes and DMA
6. Granted as written: R-DT-6 (`<DRIVER>_<MEMBER>_MAX`), R-DT-7, R-DT-8 (see 3), R-AL-3 (`KW_SIM_CLOCK_FROM_SOC`, a compile definition of the test set, no option),
   R-FS-1, R-KN-1, dma CR-6 (only while a channel is stopped or a debug instruction is given, bound `KW_CFG_DMA_TIMEOUT_US`), CR-7, CR-8.
7. R-DT-4, rest: the device of `/chosen/kw,system-timer` must have the property `kw,always-on`, else the generator refuses. A set without a board still gets a
   `devicetree_generated.h` with the empty facts, so that every header compiles.
8. R-AL-2: `kwemu` keeps its own SysTick; `systick_model` is used on the host only.
9. R-AL-4: 640 B is the rule until package W8 has measured the high-water mark in the emulator; then the measured value + 64, rounded up to 32, replaces it.
10. R-TB-2 granted, with the loader half of F6: `kw_add_image()` adds `<class>.exp` for every class of `KW_DT_CLASSES` when the image has `KW_CFG_MODULES`, and
    `<class>_drv.exp` with `KW_CFG_DRIVER_MODULES`; class manifests never stand in `EXPORTS` (`dma.md` 8 "Modules" is changed by this). A class without such a
    file is not an error. posix CR-TB-2 (`EXPORTS_IF <option>[+<option>] <manifest>...`) comes in the same step.
11. R-MS-1 is settled by section 16: `kw_thread_scan_range()` never aborts a thread that holds a mutex. Nothing else may call `kw_thread_abort()` on a thread
    of a module; the shell command `kill` refuses a thread that holds a mutex (today it does not look: to do in F6, loader half).
12. R-PX-1 and R-PX-2 are answered by `posix-isolation.md` D13, D10; R-EM-1 by `emmc.md` D10, D14; R-BT-1 (b) by `boot-contract.md` 5.2 (`reset`).

C. eMMC
13. CR-1 to CR-6 granted. CR-3 (a `clock-names` entry that no field consumes is an error) and CR-6 (`KwSim.attach(link=...)`) come with package E0.
    The subsystem is pulled in by the class line of `classes.json` (its D17). CR-5 (b) already stands in `boot-contract.md` 3.1 and 7.

D. POSIX and isolation
14. Granted: CR-AL-1 to -5, CR-MS-1 to -6, CR-BC-1, CR-BC-2, CR-FS-1, CR-SH-1, CR-TB-1, CR-TB-2, CR-SH16-1 (section 16 is amended in place).
    CR-BC-1 (`kw/ioctl.h`, `kw/ioctl/<class>.h`) is done by each bus package when it writes its class header, not afterwards; `kw/ioctl.h` comes with W0.
    CR-FS-1 (`KW_FS_O_*`, `KW_FS_SEEK_*`, `struct kw_fs_dirent`) comes with R-FS-1 in the file-system package; the existing file-system tests change the names only.
    CR-SH-1: the shell keeps every output that the check inventory pins.
15. RISC-V isolation (CR-AL-4) is written and syntax-checked only, and is marked "never compiled for a target, never run" in its documentation.
16. The build core has neither `KINDS` (`kw_component()`) nor `KIND <firmware|host>` (`kw_add_objects()`) since the separation; corrected in `briefs/foundation.md` section 4.

2026-12-24 10:55, decisions of the conductor after the boot design (`boot-contract.md`, `boot-firmware.md`; kw-rom and kw-bl1 are none of this tree's business).
1. Every change request of `boot-firmware.md` section 8 is granted, in its own step AFTER the partition layer of the bus classes exists: W1 (start from the information
   block, `boot_share.h` with `struct kw_boot_info` / `struct kw_boot_req`, `kw_boot_cores()`) and W2 (`scripts/kwimg.py`) may come earlier, as soon as F4 is merged.
   Until then the start code follows `arch-locks.md` 3.6. The fact is called `KW_DT_LOADER_RAM_SIZE` (not `KW_DT_BL1_RAM_SIZE`).
2. Clock: entry 10:50 point 3 wins over F18 of `boot-firmware.md`: a board with a clock hook always runs it; `kw_boot_clock_ready()` decides only on a board without
   the hook, where a wrong rate is `kw_fatal_hook(6, NULL)`.
3. `kw_storage_sync_all()` (syncs every storage device, quiesces an eMMC, `KW_ENODEV` of a host that is not ready is ignored) belongs to component `storage` of the bus
   area, package W6.
4. The partitions of the BL1 copies are writable on the reference boards; the places of all four slots are those of contract section 3 (`emmc.md` 3.6 has them).
   Partition labels name what lies there; that a label contains "bl1" is data, not code.
5. `emu_m0` describes the virtual chip of contract section 9.3 with the device addresses of the chain test's `chips/kwc1.json`; a difference is repaired in the board
   description, never by a shared file.
6. Defaults of `boot-firmware.md` section 10 are taken: explicit confirmation, no lower version without the flag, BL1 updated in the field, no information block = one core.

2026-12-24 11:20, ORDER OF THE OWNER: "zephyr 처럼 볌견해줘" (change it to work like Zephyr), said after an explanation of how Zephyr's call paths work (kernel functions called
directly, driver calls through `dev->api->function` with one function pointer, POSIX an optional library on top, loadable extensions with exported symbols marked beside
the function). It wins over the area documents. The conductor's reading [C]:
1. The native interface is the normal one, for built-in code and for loadable modules: kernel functions and class functions are called directly by name. Samples use it.
2. A class function is a thin function of the class header or core that ends in ONE jump through the operations table of the device, reached from the device itself
   (`dev->api->op`), as in Zephyr. No second table, no generic layer in between. Direct binding of a class with a single driver is welcome on top of that only if it
   needs no extra machinery in drivers, classes or build.
3. POSIX is an optional library ON TOP of the native interface (default off, 0 bytes when off); nothing of the native path goes through it. User programs that want
   POSIX and C library names still get them (earlier order).
4. [USER, 11:24, answer "2" to the question whether the common open, close, read, write and ioctl stay as an option (1) or go altogether as in Zephyr (2)]: THEY GO. It replaces
   the earlier order that made them mandatory callbacks. No struct kw_ofile, no kw_dev_open / _close / _read / _write / _ioctl, no KW_IOC* numbers, no include/kw/ioctl*,
   no table of /dev names for programs, no file face of a class (KW_CFG_SERIAL_FILE, KW_CFG_MMC_FILE and their like). What was an ioctl becomes a function of the class if
   somebody needs it, else it goes. A driver has its device init function (probe), suspend, resume, remove for loadable drivers, its interrupt handler and its class operations.
   POSIX open, close, read, write, lseek, fsync work on files of the file system, and descriptors 0, 1, 2 on the console through the console's own functions; a device
   cannot be opened by a path. posix CR-BC-1 and CR-BC-2 are void.
5. Isolation as in Zephyr: the same function name, a direct call when isolation is off, a system call only for an isolated program when it is on.
6. Exported symbols as in Zephyr: a line beside the function in its source file names it and its group; tools collect the table. The check that refuses a module built
   against another declaration or structure stays, because Zephyr's hash of the name alone does not see such a change.
7. Calls of a module into the firmware: the loader connects the call instruction itself where the distance allows it, as Zephyr's extension loader does, and uses a
   small bridge only where it does not. The file format stays the small one that the PC prepares; the chip does not read ELF files.

2026-12-24 12:35, decisions of the conductor on the change requests of `systems.md` (build, porting and operating systems).
1. Granted: R-TB-1 to -6, R-KN-1, -2, -4, -5, R-AL-1, R-SH-1, -2, R-MS-1, -2, R-DT-1, -2, R-BF-2, -3. They are carried out by the packages of `systems.md` section 9, after the loader half of F6
   and after the changes of `thin-layers.md`; P1 and P14 may start earlier. Where `thin-layers.md` changes a function that `systems.md` uses, `thin-layers.md` wins.
2. R-KN-3 (least free heap, high water of queues) and R-MS-3 (high water of the module arena): done behind ONE option `KW_CFG_MEM_STATS`, default 0, 0 bytes when off.
3. R-BF-1: `kwimg.py` handles firmware images and the slots 3 and 4 only. Building a medium from files of two projects belongs to `release/kwrelease.py`.
4. R-BF-4: not needed. The firmware's highest eMMC mode is HS SDR 52 MHz (`emmc.md` D9), so no reset can leave a device in HS200 or HS400. A later faster mode has to bring the polled function with it.
5. Everything of the area stays off by default; `KW_PROFILE_FIELD` is offered, no board uses it.
6. The reading of the owner's word for "operating system" as the system that operates devices stays until the owner says otherwise.

2026-12-24 13:25, decisions of the conductor on `thin-layers.md` (its section 15 and the points its transfer into the area documents left open). `thin-layers.md` wins over every area document and over the
older entries of this section; this entry wins over `thin-layers.md`.
1. N1: accepted. A module calls the firmware through a literal and `BLX` on Arm (+1 cycle on M0), at any distance, with no patching of instructions in the loader. This settles point 7 of the 11:20 entry. TL3b goes ahead.
2. N3: accepted. `kw_dev_find("name")` over the alias table is how a module finds a device (as `device_get_binding()` in Zephyr); no path, no POSIX call uses it.
3. N4: accepted. Serial writes of two threads to one port may mix at borders of 16 bytes; a writer that needs more takes a mutex of its own. The documentation of `kw_serial_write()` says so.
4. N5: the exported real function (40 cycles from a module on M0) stays: one module file runs with and without isolation and no program depends on a class table. The owner is told; the inline form (26) stays possible later.
5. Class of a device at run time: the generator writes `const uint8_t kw_dev_class[]`, one byte per device in the order of `kw_devices[]` (the class purges walk both), and `const uint8_t kw_storage_class[]`, one byte per entry
   of `kw_storage[]` (the partition layer branches on it). `struct kw_partition` does not change.
6. Timer from a module: `kw_timer_mod_set_alarm()`, `kw_timer_mod_set_periodic()` as written by the transfer; the function of the driver core that finds and marks a hold is `int kw_dev_hold_mark(const struct kw_device *dev, const void *caller)`
   (`KW_OK`, `KW_ENOENT` without a hold; any context), declared in `drivers/core/kw_core.h`.
7. Groups: `KW_XG_APP` (group `app`) for functions of a firmware application; `libgcc64` and `libgcc64s` are groups of their own that `EXPORTS ALL` does not contain.
8. Gates: with `KW_CFG_USERSPACE=1` every exported name of the image stands in exactly one `*.gates` file, with a gate or as `deny NAME`; a name in none or in two is a build error of `kwgate.py`.
9. `struct kw_unbound.class_ops` becomes `api_ops`. The class part of SPMI (`kw_spmi_bus`) is in its registration key. The `const` rule on `KW_CFG_DMA_CHANNELS` is gone. `spi_nor` takes `kw_spi_lock()` around its detection.
   `kw_arch_busy_wait()` is in group `device_drv`, `kw_emmc_erase()` and `kw_emmc_write_reliable()` in group `mmc` inside the `#if` of their option.
10. POSIX: `open()` without a free slot is `ENFILE` (the pool is one for the system); `fsync()` on 0, 1, 2 is `EINVAL`, console or null device; `kw_posix_mount()` goes, `kw_fs_set_root()` is the only call that names the root file system;
    `struct kw_px_proc` gets `uint8_t threads_made`; `kw_px_file_at(fd)` as written. errno of a thread is `int px_errno`; only with `KW_CFG_USERSPACE=1` there is a second word `uintptr_t px_uerr` (address of the user's errno). No union, no cast.
11. `KW_IMPORTED()` and `KW_IMPORT_DATA()` keep a slot word, as the transfer wrote. `<dir>/sources.txt` and the target property `KW_MODULE_FILE` are accepted names. Purge calls stand inside `#if` of their option.
12. The short mutex fast path (204 to about 88 cycles in the research model) is wanted, but only with a proof: package TL2 examines it with the model checker of `arch-locks.md` 6.1 and takes it only if every property of the present mutex
    (owner known to waiters, priority inheritance, `KW_EISR`, abort, 1 to 4 cores, every lock backend) holds; else it reports why not.
13. A guard below the kernel stack of a user thread is part of the isolation package, with a test that overflows it.
14. Order: TL1, TL3a, TL3b, TL5 and the memory functions of TL2 now; the kernel part of TL2 and TL4 after the last package of F4 and before the review of F3/F4, which then reviews the thin form.

2026-12-24 15:05, ORDER OF THE OWNER: "상위 유저에서 spiflash를 파일시스템없이 물리주소 그대로 접근이 가능해야하고 프로텍션 설정 및 quad 기능 및 시큐리티 레지스터 필수 포함이야" (an upper-level user must be able to
access the SPI flash without a file system, by its physical address as it is; setting of the protection, quad mode and the security registers are mandatory). It replaces the
rejections in `bus-class.md` ("status register writes (protection)", quad, SFDP as far as needed). The conductor's reading [C]:
1. User programs, driver modules and built-in code read, program and erase the SPI NOR flash by its physical address (0 .. size - 1, no partition, no translation, no file system) with class functions
   of `flash`, exported to modules. Partitions and the file system stay as other ways to the same chip. With isolation on, the same calls exist through gates; which programs may use them is a rule
   of the board, not a missing function.
2. Protection: set, clear, read and lock write protection for a range of addresses, and the state of the status registers; block protection bits and, where the chip has them, individual block locks. An
   irreversible or power-cycle lock needs a call or flag of its own that cannot be hit by mistake.
3. Quad: quad output and quad I/O read, quad page program, the quad-enable bit of the different makers; the SPI class carries transfers whose phases use 1, 2 or 4 lines; a controller or board without four
   lines works as before.
4. Security registers: read, program, erase, and the permanent lock with the same care as in 2.
5. These parts are built in for every board with an `spi_nor` device ("mandatory" is the owner's word), not options that are off. A chip that lacks one answers `KW_ENOTSUP`.
Design: `nor-user.md` (being written). It wins over `bus-class.md` 3.7, 3.8, 4.5, 4.6, 6.4, 6.5. Whoever implements SPI or flash reads it first; as long as the file does not exist, do the parts that do not
depend on it (clock divider, model controller with one line, move of the chip model) and look again.
6. [USER, 15:06] "puya도 들어감 업체마다 지원기능해야됨": Puya is one of the makers; the functions of each maker have to be supported. [C] Mandatory makers: Winbond, GigaDevice, Macronix, Puya. Each one's own form of protection, quad mode
   and security registers (or OTP area) works behind the same calls; a program can ask what the fitted chip has. Others by a table entry.
7. [USER, 15:06] "기본적으로 대부분 32mbit 64mbit 128mbit사용해": the parts in use are mostly 32, 64 and 128 Mbit (4, 8 and 16 MiB). [C] These three sizes of the four mandatory makers are the main case: each stands in the chip table, in the
   protection range rules and in the test matrix (4 makers x 3 sizes); the reference boards take 128, 64 and 32 Mbit in turn. All three need 3 address bytes only: no 4-byte address mode in the first version; a larger
   chip is refused with a clear message, not cut.
8. [USER, 15:07] "그리고 spi controller가 dma pl080 dma250 dma330을 연결해서 사용하기도해": the SPI controller is also used with a DMA controller: PL080, DMA-250 or DMA-330. [C] Every SPI controller driver can take a `dmas` pair (names "tx" and "rx") to
   any of the three controllers from the devicetree; nothing in the SPI class, in the controller driver or in the NOR driver knows which one it is (class `dma`, consumer pattern of `dma.md` 4.5, declarations of `dma.md` 3.1: the designer of
   `nor-user.md` reads both). Without `dmas` the driver moves the data itself. Below a length that the driver states, for a buffer that `kw_dma_map()` refuses, before the scheduler runs and after a DMA failure the transfer goes without DMA,
   with the same result. Both directions at once (full duplex: the receive channel is started first), one direction with a fixed dummy, quad data phases; the command and address phases are never moved by DMA. The model controller `xspi` gets
   request lines and thresholds. Tests: the same SPI and NOR suites on each of the three controllers and without one, 1-line and quad, odd lengths and addresses, an error in the middle of either channel, a time-out, suspend during a transfer,
   two devices on one bus, two cores; cycles and bytes of a 4 KiB read with and without DMA. A derived board changes the controller by its devicetree only.
9. [USER, 15:08] "커스탐 칸트롤러라 예시 2개 해줘" (it is a custom controller, so make two examples): the real SPI controller is an IP of the owner. [C] Two complete example drivers, each with a model IP, binding, tests and a page in doc/ that explains how
   to turn it into the driver of a real controller, for the two usual kinds:
   (a) `xspi`: a shift register with transmit and receive FIFO, chip select under software control, line count and direction per phase, thresholds, request lines for DMA: the driver walks through the phases of a transfer;
   (b) `xqspi`: a flash controller that takes a whole command (opcode, address, mode and dummy cycles, data length, lines per phase) in registers and runs it alone, chip select by hardware, data through a FIFO or DMA.
   The SPI class serves both: besides the free transfer there is one operation for a whole memory command (as spi-mem in Linux); a controller that lacks it is served by the class core through the free transfer, a controller that has only
   the memory command answers `KW_ENOTSUP` to a free transfer. The NOR driver uses the memory command only and does not know the kind. The designer of `nor-user.md` settles the declarations. Both examples run on each of the three DMA
   controllers and without one (point 8), and pass the same NOR suites. Register names and bits are invented for the examples and marked so.

2026-12-24 15:50, ORDER OF THE OWNER: "cortexm3가 주 사용이야" (the Cortex-M3 is the main one in use). The conductor's reading [C]:
1. The Cortex-M3 is the first CPU of every decision: where M0 and M3 pull apart, the M3 wins as long as the M0 still works and keeps its limits. Sizes, cycles and budgets are stated for the M3 first; `ref_m3` is the default board of presets,
   examples and documents.
2. Until now no Cortex-M3 machine code has been executed anywhere. That ends: `scripts/kwemu` gets an ARMv7-M core (Cortex-M3), there are boards `emu_m3` (two cores, software lock) and `emu_m3_s` (one core), and every suite that runs on `emu_m0`
   runs on them, too. The path budgets of `thin-layers.md` 10 get columns for the M3. kw-rom, kw-bl1 and the chain test get the same, each with its own copy.
3. Locks between cores on the M3 stay the software lock (or synclock) until the owner says that the bus has a global exclusive monitor; then the NATIVE backend (LDREX / STREX) is one line in `soc.cmake`. Both are tested on the simulated M3.
4. Work that starts from now on measures on the M3 as soon as the simulator has it; before that it counts instructions as `research/call-cost.md` does.

2026-12-24 16:05, after the integration review of all designs (Fable, 52 findings over three groups of areas, result `integration-result.json`; the area documents carry the corrections). Decisions of the conductor on what was left; they win over older entries.
1. Withdrawn: 10:50 A.3 "and at resume" and B.6 (R-DT-8). The board clock hook runs at every start and never from `kw_pm_resume()`.
2. Defaults: `KW_CFG_DRIVER_MODULES`, `KW_CFG_MODULES`, `KW_CFG_SHELL`, `KW_CFG_FS`, `KW_CFG_FW` and `KW_CFG_UPDATE` are 0 (order of the owner: additional features are off). An image that wants one says so in its `CONFIG`.
3. The owner of a device reference is the address the module passes (`__kwm_self`; `kw_dev_get_from()` / `kw_dev_put_from()` behind the names a module uses), never the return address. `-fno-optimize-sibling-calls` is not used. Built-in code uses the plain pair.
   An isolated program may call `kw_dev_get()` and `kw_dev_put()`, too: a gate with a service that takes the owner from the process, not from the argument.
4. Handler stack: 184 B per priority level of device lines, one `#error` in `kw_irq.c`; the numbers stay estimates until they are measured on the simulated Cortex-M3 and M0.
5. Unregister and quick reload of a driver while a thread still waits for the mutex of its class: after `remove()` the class core waits until its mutex has neither an owner nor a waiter, at most `KW_CFG_MOD_KILL_WAIT_MS`; else the unregister answers
   `KW_EBUSY` and the module stays loaded. `probe()` never re-initialises a mutex somebody may still use. A test with the waiting thread held back.
6. `*.gates`: `deny` stays by name; no `deny group`.
7. Isolation: `systems.md` R-MS-1 and R-MS-2 stand as `kw_mod_unload_base()` and the two purge calls in the order the review gave.
8. SPI NOR: `kw_flash_seal()` with a lock until power-off or for ever refuses with `KW_EPERM` while its range overlaps a partition with `kw,index` 1 to 4 (the boot slots), unless a flag of its own says that this is meant; the updater never changes protection, the
   application opens and closes the range before `kw_update_begin()` and before `kw_update_confirm()`. (For `nor-user.md`.)
9. The array of threads in the shell is decided with package P11 of the systems.

2026-12-24 16:20, decisions of the conductor on `nor-user.md` (final after its check). It wins over `bus-class.md` for SPI and flash.
1. `KW_EPROT` (-17) and `KW_ERANGE` (-18) join `include/kw/kw_err.h` with the flash package.
2. All four makers are in every image with an SPI NOR (about 8.2 KB in all); no option to choose makers in the first version. The option `KW_CFG_SPI_NOR_READ_ONLY` stays.
3. The bus is released between pieces (4 KiB) of a long erase or program: accepted, changes the line of `thin-layers.md` 6.2 for this driver.
4. Reference boards: `kw,user-access` with everything but permanent locks, so that the owner's order holds with isolation on, too; no `kw,protect-at-start` (a board whose BL1 records trials must be able to write the state records); 128, 64 and 32 Mbit parts of
   different makers on the reference boards, Winbond first.
5. A program may not use permanent locks when isolated; modules and built-in code may, with the key and the node property `kw,permanent-locks`.
6. DMA and the second example controller (points 8 and 9 of entry 15:05) are not in `nor-user.md`: `spi-dma.md` designs them.
7. [USER, 16:05] "flash가 2개달려있으면?" (what if two flash chips are fitted). [C] Two chips are two devices, on one bus with two chip selects or on two controllers, of any makers; an erase of one must not stop the other: `nor-user.md` 7 (first block). The boot
   slots lie on ONE chip (`boot-contract.md` 3). One reference board gets two chips (nor0 Winbond 128 Mbit on chip select 0, nor1 Puya 64 Mbit on chip select 1). Not in the first version: two chips in parallel as one device with eight
   data lines, two chips joined to one address range.
8. [USER, 16:07] "칸트럴러기 2개인경우도 있고 cs 사용하는 경우도 있어" (there are products with two controllers and products that use chip selects): both forms of point 7 are real. [C] Both are reference boards and rows of every NOR and DMA suite: (a) one controller,
   chip selects 0 and 1; (b) two controllers, each with its own chip, interrupt and DMA channels, working at the same time (a read on one while the other erases, programs and reads; two threads, two cores). Two controllers of the same IP are two instances of one
   driver: no static state in a controller driver, no name of an instance in code. Which chip boots is stated in the devicetree of kw-rom and kw-bl1 (controller and chip select).

**Entry 17:35 (order of the owner about applications; wins over older lines).**
1. [USER, 17:26] "앱도 posix 사용안하고 경랸화된 구조 그대로 사용가능하게해냐돼" (applications too must be usable without POSIX, on the light structure as it is).
2. [C] The native way is the FIRST way for every application, built into the firmware or loaded: the same direct calls `kw_*` as kernel, subsystems and drivers use, no descriptor, no `errno`, no table in between. POSIX stays an option on top (default 0) for portable C.
3. [C] Whatever an application can do through POSIX it can do without it: threads, time, files, console, FORMATTED text (missing until now: `kw_vfmt()` is not exported and has no print function over it), memory, arguments and exit. Checked by a table in `native-apps.md`.
4. [C] One source of an application builds as part of the firmware and as a loadable module without `#if`; isolated (option) it needs no change either (`kw_dev_get()`/`kw_dev_put()` were `deny` there: to be settled in `native-apps.md`).
5. [C] Tests with `KW_CFG_POSIX=0`: no POSIX name in image, export table, SDK or module; samples and guides show the native way first.

**Entry 17:45 (form of an include; question of the owner 17:40: "include는 "" 사용하네? <>사용안하나?").**
0. [USER, 17:47] "아냐 <>권장해": `<>` is confirmed.
1. [C] As in Zephyr: a PUBLIC header (everything below `include/`, so every `kw/...`) and a header found by the include path of a chip or board (`kw_soc.h`, `kw_soc_asm.inc`) is included with `<>`: `#include <kw/kw.h>`, `#include <kw/drivers/serial.h>`. A header beside its source or private to its folder keeps quotes: `#include "kw_internal.h"`.
   Standard headers: `<stdint.h>`. This replaces the quoted `"kw/..."` of all older examples in the designs.
2. [C] New files are written this way from now on. The existing lines (350 in 278 files of kw-rtos) are changed by the conductor with one script in one step when the running packages are merged, together with the generators (`kwdt/emit.py`, `kwmod.py`, `kwgate.py`, `kwconf.py`), the SDK, samples and guides, and a check in `kwcheck.py`
   (`include-form`). Proof: every image is byte-identical before and after. kw-rom and kw-bl1 follow the same rule for their own headers.

**Entry 19:45 (I2C slave with sub-addresses that control the system).**
1. [USER, 19:40] "그런데 i2c는 슬레이브가 스페셜 서브 어드레스 및 데이터를 보내고 그것들이 스레드나 로직을 제어하거나 인터럽트 루틴 내에서 동작하거나 아주 다양하게 처리하는데 kw는 이런 구조가 가능한가?" (over I2C slave mode special sub-addresses and data arrive; they control threads or logic, or act inside the interrupt routine, handled in many ways: is such a structure possible?)
2. [C] State of the code (`kw/drivers/i2c.h`): slave mode exists as ONE callback per controller with five byte events in the interrupt handler (KW_CFG_I2C_TARGET, default 0). Everything can be built on it by hand, but there is no sub-address layer, one own address only, no way to answer a read later from a thread (clock stretching), no block transfer (FIFO, DMA),
   and STOP cannot be told from a repeated START, so "write of a sub-address before a read" and "command without data" look the same.
3. [C] To be designed (Fable, `i2c-target.md`) and implemented as an OPTION above the present callback, cost 0 when unused: a constant table of the application, one line per sub-address or range: length, access, and HOW it acts, chosen per line: (a) plain memory (variable or buffer, with a consistent copy of multi-byte values), (b) function inside the interrupt handler,
   (c) function in a work queue, (d) message or event to a thread (queue, semaphore, notification), with data. Reads: from memory, from a function in the handler, or prepared by a thread with the clock held where the IP can do it. Sub-addresses of 1 or 2 bytes, auto-increment, action at the byte or at STOP, NACK for unknown or forbidden ones, several own addresses if the IP can.
   Overrun of the queue is visible (NACK or a counter), never silent. Loadable modules can own a table; unload cancels it. No POSIX. Cycles per byte in the handler measured on the Cortex-M3. Shared by both cores without a lock held during the callback where possible.
4. [?] Asked the owner: width of the sub-address, whether the IP may hold the clock, one or several slave addresses. Defaults until then: 1 and 2 bytes, clock hold optional, several addresses optional.
5. [USER, 19:50] Answers: "1. 1~n개 / 2. 가능함 / 3. 여러개 / 말했자나 아주 커스텀하고 다양한 스펙이라고..그래서 엄청 유연해야돼 / 그리고 슬레이브 지원해야하고, i2c slave로 인터럽트로 처리할" (sub-address of 1 to n bytes; the IP can hold the clock; several slave addresses; very custom and diverse specifications, so it must be extremely flexible; slave mode is mandatory and is handled by interrupt).
6. [C] Therefore: slave mode is a mandatory feature of the class and of the example driver, no longer an extra (an image that does not use it still pays nothing). Two layers, both public: (A) the RAW layer, first class: the application gets every event in the interrupt handler (which own address, direction, byte or FIFO block, repeated START, STOP, errors) and may implement ANY protocol,
   answer at once, or hold the clock and answer later from another handler or a thread; (B) a protocol helper on top for the common case, whose every part can be replaced: sub-address of 1 to n bytes per own address, byte order, fixed or variable length, length field, checksum or PEC as hooks, action per line in the handler, work queue or thread. Nothing in (A) assumes that a sub-address exists.
   Point 4 is answered.
7. [USER, 19:53] "때 이벤트로 스레드 깨우거나 콜백 등록등 가능하지? 급한건 in irq에서 해야하고.." (an event can wake a thread, callbacks can be registered, urgent things must be done in the interrupt handler): all three are required; callbacks per sub-address can also be registered and removed at run time, not only in a constant table.

**Entry 19:50 (TLSF).**
1. [USER, 19:45] "그리고 동적 메모리는 tlsf지원하나?" (does the dynamic memory support TLSF?). State: no. `kernel/kw_heap.c` is an address-ordered first-fit list: small (8 B per block, 5-word control block), but allocating and freeing take a time proportional to fragmentation with interrupts masked. `kw_pool_*` (fixed blocks) is constant-time already.
2. [C] TLSF is added as a second engine behind the SAME calls (`kw_heap_init/alloc/free`), chosen at build time by an option; default stays the small list (features are off by default), only one engine is linked, no function pointer between them. Bounded time for allocate and free; size of the control structure follows the largest heap of the image. Same use from firmware, native applications, loadable modules and `malloc()` of programs where it makes sense.
   Written from the published paper, no GPL/LGPL code. Several heaps, SMP and blocking with time-out as today. Cortex-M3 first (CLZ), Cortex-M0 has none.
3. [USER, 19:55] "임베디드에서 사용하는 tlsf mem중에 github에 있지 않아?" (is there not a TLSF used in embedded systems on GitHub?). [C] Yes: the engine is BASED ON github.com/mattconte/tlsf (BSD 3-clause text in the file, written to the document and so free of the GPL as its head says; version 3.2; Espressif keeps a fork for ESP-IDF). It replaces "written from the paper" in point 2.
   It goes to `third_party/tlsf` like littlefs, with its licence, the commit and a list of our changes. As it is, on 32 bit: 4 B per block, payload aligned to 4 B (ours: 8 B), control structure 3,188 B for heaps up to 1 GB [M]; so the number of lists has to follow the largest heap of the image (about 0.3 to 0.8 KB for 16 to 128 KB). No lock of its own: ours stays around it.
   Version 3.2 is of 2026-12-18 (six days old): test it like own code; the copy lies in `research/tlsf-mattconte/`. Any code of another licence than BSD/MIT stays out.
4. [USER, 20:00] "https://github.com/mattconte/tlsf 이거 맞아..추가해줘. 그리고 실제 sram이 파편화 되어있으니 체인으로 잘 등록하게 사용 가능하게 해주고 kw_malloc kw_free로 접근 가능하게 해줘" (this one is right, add it; the real SRAM is in separate pieces, so make it possible to register them as a chain; access by kw_malloc and kw_free).
5. [C] One heap may consist of SEVERAL separate memory regions of different sizes at different addresses: `kw_heap_add()` at run time and regions named in the devicetree for the system heap, so that a derived chip or board with other pieces changes only its .dts. A block never spans two regions. `kw_malloc()` and `kw_free()` work on that one system heap and are exported to loadable modules;
   an image that does not use them pays nothing. What the linker leaves over of the main RAM can be one of the regions. Both engines (list and TLSF) take several regions. The kernel itself still allocates nothing.
   Regions may differ (not reachable by DMA, belonging to one core, lost in sleep): the design says how such a region is kept out of the system heap or asked for on purpose.
6. [USER, 20:08] "남는 짜투리 모두 모아서 힙으로 사용할거야." (all scraps that are left over are gathered and used as the heap). [C] So the system heap is, by default when it is switched on, EVERYTHING that the image leaves free, found automatically: the rest of every memory region of the devicetree (data RAM behind .bss, rest of the code RAM, every further SRAM piece),
   nothing has to be written down by hand; a region or a part is kept out only on purpose by a property. Memory that is free only after the start (boot-only code and data, the area of the BL1, the stub of another core, start stacks if they are not used again) is added when it is surely free, or named as not possible with the reason. Also small scraps count: the least useful size follows from the engine.
   The build prints the pieces and the sum. Globals, stacks and module code need not be spread over pieces (the question of the conductor is answered by this: not asked for).

**Entry 20:25 (after the rework of the driver core; the tree is right where an older line differs).**
1. `kw_drv_mutex_init_once()` is GONE. The init function of a class core that every `probe()` calls uses `if (kw_drv_class_part(dev, sizeof *part, &part->lock)) { create the other kernel objects }`, then sets the rest; the part of the class is the first member of the driver's data; `lock` may be NULL.
2. An unregister that waits for the class mutex and ends with `KW_EBUSY` HAS run `remove()`: the devices are `KW_DEV_FAILED` and stay bound, the next unregister goes on without a second `remove()`. This replaces "KW_EBUSY: nothing was changed" in section 16 and in dt-driver-model 3.7.2 and 4.2.

