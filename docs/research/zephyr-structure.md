# Zephyr source tree, architecture layering, LLEXT symbol tables and register helpers: reference for kw-rtos

Research phase, topic "zephyr-structure". Written 2026-12-23. Read-only study; nothing in the repository was changed.

## 0. How to read these notes

Tags used on every fact that matters:

| Tag | Meaning |
|---|---|
| [V] | Read during this session in a fetched source (the source key follows, e.g. `[V F2]`). |
| [M] | From memory. NOT confirmed in a source this session. Treat as a hint only. |
| [P] | Proposal or derivation by the author of these notes. Not a Zephyr fact. |
| [L] | Verified in the local kw-rtos repository (read-only inspection). |

Important limits of [V]:

- All web content was read through a fetch tool that returns a model-made extraction of the page, not the raw bytes. Identifiers, prototypes and numbers below were taken from those extractions. Nothing was compared against a local clone (no clone, no downloads). Before copying an exact prototype or constant into code, re-read the named file.
- "main" means branch `main` of `github.com/zephyrproject-rtos/zephyr` as served on 2026-12-23. "docs" means `docs.zephyrproject.org/latest`; its version selector listed `latest`, `4.5.0`, `4.4.0`, `3.7.0 (LTS)` [V D10]. The exact development version number of `main` was not read.
- Zephyr is Apache-2.0. No code is copied here; interfaces are described in tables. No GPL source was read for this topic.
- Relocation numbers and instruction bit fields in section 2.9.6 were read in Zephyr's implementation files, not in the Arm ELF ABI or the RISC-V psABI documents (those were not fetched).

## 1. Sources actually fetched

Base URLs: docs = `https://docs.zephyrproject.org/latest/`, raw = `https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/`, api = `https://api.github.com/repos/zephyrproject-rtos/zephyr/`.

### 1.1 Documentation pages

| Key | Page (docs + path) | Used for |
|---|---|---|
| D1 | `contribute/guidelines.html`, section "Source Tree Structure" | top-level files and directories |
| D2 | `hardware/porting/arch.html` (Architecture Porting Guide) | what a port must provide, boot, switch, idle, fault |
| D3 | `hardware/porting/board_porting.html` | hardware model terms, board directory files |
| D4 | `hardware/porting/soc_porting.html` | SoC directory files, soc.yml |
| D5 | `kernel/drivers/index.html` (Device Driver Model) | struct device, API struct pattern, init levels, memory mapping |
| D6 | `kernel/services/smp/smp.html` | SMP boot, IPI, per-CPU data, switch protocol, global lock |
| D7a | `services/llext/index.html` | LLEXT overview, supported architectures |
| D7b | `services/llext/config.html` | LLEXT options, symbol groups, SLID |
| D7c | `services/llext/build.html` | add_llext_target, EDK |
| D7d | `services/llext/load.html` | loaders, load, bringup, troubleshooting |
| D7e | `doxygen/html/group__llext__apis.html` | LLEXT API names and limits |
| D8 | `develop/twister/index.html` (redirect target of `develop/test/twister.html`) | test runner, test definition files |
| D9 | `develop/test/ztest.html` | test application layout, macros |
| D10 | `develop/application/index.html` | application layout, out-of-tree roots, version selector |
| D11 | `develop/modules.html` | meaning of the in-tree `modules/` directory, module.yml |
| D12 | `build/cmake/index.html` | build phases and helper scripts |
| D13 | `kernel/iterable_sections/index.html` | iterable sections |
| D14 | `releases/migration-guide-3.7.html` | rename `arch_start_cpu` to `arch_cpu_start` |

Pages that did not contain what was expected: `develop/application/index.html` has no "Source Tree Structure" section (it is in D1); `services/llext/api.html` is only an index; `releases/release-notes-3.7.html` was read only up to character 100000 of 135641.

### 1.2 Repository listings (GitHub REST API, `contents/` and `git/trees/`)

| Key | Listing | Notes |
|---|---|---|
| L1 | repository root | 52 entries |
| L2 | `arch` (contents); `arch/arm`, `arch/riscv`, `arch/common` (recursive trees) | complete, not truncated |
| L3 | `include/zephyr` (contents); `include/zephyr/arch` (full tree); `include/zephyr/sys` (contents) | |
| L4 | `kernel` (recursive tree) | |
| L5 | `lib` on `main`, on tag `v4.5.0`, on tag `v4.2.0`; `lib/libc`, `lib/os` (trees) | |
| L6 | `subsys` (contents); `subsys/portability` (tree on main; contents on `v4.5.0`); `subsys/llext` (contents with sizes); `subsys/sd` | |
| L7 | `drivers` (contents); `drivers/watchdog`, `drivers/dma`, `drivers/sdhc` | |
| L8 | `soc` (contents); `soc/ti/lm3s6965` (tree); `boards` (contents, TRUNCATED after 130 vendor directories); `boards/qemu/cortex_m3` (tree) | |
| L9 | `dts`, `cmake`, `scripts`, `tests`, `samples` (contents); `share`, `tests/kernel/semaphore`, `samples/hello_world` (trees) | |

### 1.3 Source files (raw + path)

| Key | Files |
|---|---|
| F1 | `include/zephyr/arch/arch_interface.h` |
| F2 | `kernel/include/kernel_arch_interface.h` |
| F3 | `kernel/include/kswap.h`, `kernel/smp/smp.c`, `include/zephyr/spinlock.h`, `lib/os/atomic_c.c` |
| F4 | `arch/arm/core/cortex_m/CMakeLists.txt`, `Kconfig`, `reset.S`, `prep_c.c`, `thread.c`, `swap_helper.S`, `arm-m-switch.c`; `arch/arm/core/Kconfig` |
| F5 | `arch/arm/include/cortex_m/kernel_arch_func.h`; `include/zephyr/arch/arm/arm-m-switch.h`, `asm_inline_gcc.h`, `thread.h`; `include/zephyr/arch/arm/cortex_m/scripts/linker.ld` |
| F6 | `arch/arm/core/cortex_a_r/smp.c` |
| F7 | `arch/riscv/include/kernel_arch_func.h`; `arch/riscv/core/reset.S`, `isr.S`, `switch.S`, `smp.c`, `ipi_clint.c`; `include/zephyr/arch/riscv/arch_inlines.h`, `sys_io.h` |
| F8 | `include/zephyr/sys/sys_io.h`, `device_mmio.h`, `util.h`, `util_macro.h`, `iterable_sections.h`; `include/zephyr/arch/common/sys_io.h`, `sys_bitops.h` |
| F9 | `include/zephyr/device.h`, `init.h`, `platform/hooks.h`, `drivers/watchdog.h`, `drivers/timer/system_timer.h` |
| F10 | `include/zephyr/llext/symbol.h`, `llext.h`, `elf.h`; `subsys/llext/Kconfig`, `llext.c`, `llext_link.c`, `llext_load.c`, `llext_export.c` |
| F11 | `include/zephyr/linker/llext-sections.ld`, `include/zephyr/linker/common-rom/common-rom-misc.ld` |
| F12 | `scripts/build/llext_prepare_exptab.py`, `llext_slidlib.py`, `llext_inject_slids.py` |
| F13 | `cmake/compiler/gcc/target_arm.cmake`, `target_riscv.cmake`; `cmake/modules/extensions.cmake` (only the part from character 200000 on); top-level `CMakeLists.txt` (first 100000 characters) |
| F14 | `arch/arm/core/elf.c`, `arch/riscv/core/elf.c`, `include/zephyr/arch/riscv/elf.h` |
| F15 | `soc/ti/lm3s6965/CMakeLists.txt`, `Kconfig.soc`; `boards/qemu/cortex_m3/board.cmake`, `qemu_cortex_m3.dts`, `qemu_cortex_m3_defconfig` |

### 1.4 Local files read (read-only) for the [L] items

`kw-rtos/Makefile`, `README.md` (first 120 lines), `include/kw/kw_module.h`, `include/kw/kw_config.h`, `kernel/kw_internal.h`, `port/armv7m/kw_port.c`, `port/armv7m/kw_port.h`, `port/armv7m/kw_board.h`, `port/sim/kw_port.h`, `tools/kwmod.ld`, `examples/modhost/link.ld`; a grep for `kw_port_*`, `kw_board_*` and `__atomic_*` uses in `kernel/`, `fw/`, `mod/`, `shell/`, `fs/`. Sibling notes consulted: `design/FRAME.md` (whole), `understand/modules.md` (section 3).

### 1.5 Not fetched

Do not assume the content of: `kernel/sched.c`, `kernel/init.c`, Cortex-M `fault.c`, `vector_table.S`, `irq_manage.c`, `exc_exit.c`, `svc.S`, `cpu_idle.c`; RISC-V `fatal.c`, `pmp.c`, `thread.c`, `irq_manage.c`, `prep_c.c`; `subsys/llext/llext_mem.c`; `include/zephyr/llext/loader.h`; devicetree and Kconfig manuals; any timer driver.

## 2. Findings

### 2.1 Drift: where current Zephyr differs from what is commonly remembered

These matter because the task text and older documents use the old names.

| Topic | Current state | Evidence |
|---|---|---|
| POSIX implementation | Not in `lib/posix`. It is `subsys/portability/posix/` (subdirectories `options/`, `c_lib_ext/`, `c_lang_support_r/`, `eventfd/`, `shell/`). `lib/posix` existed on tag `v4.2.0`; it is absent on tag `v4.5.0` and on `main`; `subsys/portability/posix` exists on `v4.5.0` and `main`. Public POSIX headers stay under `include/zephyr/posix`. | [V L5, L6, L3] |
| Test definition files | Twister looks for `tests.yaml`. `testcase.yaml` and `sample.yaml` are described as deprecated. `tests/kernel/semaphore/semaphore/tests.yaml` and `samples/hello_world/tests.yaml` exist. | [V D8, D9, L9] |
| SMP CPU start | `arch_cpu_start()`; `arch_start_cpu()` was renamed in the 3.7 migration guide. | [V F1, D14] |
| SMP IPI | `arch_sched_broadcast_ipi()` and `arch_sched_directed_ipi(uint32_t cpu_bitmap)`. No `arch_sched_ipi` in F1. When the old name was removed: [M], not checked. | [V F1] |
| Cortex-M context switch | Two implementations: the PendSV based `arch_swap()` (`swap_helper.S`, `exc_exit.c`, `thread_abort.c`, built when `CONFIG_USE_SWITCH` is off) and a new `arch_switch()` implementation (`arm-m-switch.c`, built when `CONFIG_USE_SWITCH` is on). Within Cortex-M, `USE_SWITCH_SUPPORTED` is selected only by the ARMv7-M / ARMv8-M Mainline symbol (and not for non-secure TrustZone builds); the Cortex-A and Cortex-R family symbols select it too. ARMv6-M keeps PendSV. | [V F4] |
| Architecture list | `arc`, `arm`, `arm64`, `common`, `hexagon`, `mips`, `openrisc`, `posix`, `riscv`, `rx`, `sparc`, `tricore`, `x86`, `xtensa` (+ files `archs.yml`, `hardening.yaml`, `CMakeLists.txt`, `Kconfig`). No `nios2` directory. | [V L2] |
| Hardware model | `boards/<vendor>/<board>/` with `board.yml`; `soc/<vendor>/<soc>/` with `soc.yml`. | [V D3, D4] |
| Bit helper macros | `GENMASK`, `FIELD_GET`, `FIELD_PREP`, `BIT` are in `include/zephyr/sys/util_macro.h`, not in `util.h`. | [V F8] |
| Device init function | `struct device` has an `ops` member (`init`, optional `deinit`); `struct init_entry` holds `init_fn` and `dev`. | [V F9] |

### 2.2 Top-level directories

Top-level files worth knowing: `CMakeLists.txt` (top of the CMake build), `Kconfig` (refers to `Kconfig.zephyr`), `west.yml` (manifest of external repositories) [V D1]; also `VERSION`, `version.h.in`, `Kconfig.constants`, `zephyr-env.sh`, `zephyr-env.cmd`, `MAINTAINERS.yml`, `CODEOWNERS`, `LICENSE`, `LICENSES/` [V L1].

| Directory | What belongs there | Evidence |
|---|---|---|
| `arch/` | Architecture-specific kernel and SoC code. One subdirectory per architecture, each holding (a) architecture-specific kernel sources and (b) architecture-specific kernel include files for private APIs. `arch/common/` is shared by ports. | [V D1, L2] |
| `soc/` | SoC code and configuration, `soc/<vendor>/<soc or family/series>/`. 62 vendor directories + `common/` on main. | [V D1, D4, L8] |
| `boards/` | Board code and configuration, `boards/<vendor>/<board>/`; `boards/common/` holds shared runner fragments (`*.board.cmake`). | [V D1, D3, F15] |
| `drivers/` | Device drivers, one directory per driver class (103 class directories on main). | [V D1, L7] |
| `dts/` | Devicetree sources for non-discoverable hardware: per-architecture SoC `.dtsi` (`dts/<arch>/<vendor>/<soc>.dtsi`), `dts/bindings/`, `dts/common/`, `dts/vendor/`. | [V D1, D4, L9] |
| `include/` | Public API headers, everything under `include/zephyr/` (kernel.h, device.h, init.h, `arch/`, `drivers/`, `sys/`, `linker/`, `llext/`, `posix/`, `toolchain/`, ...). | [V D1, L3] |
| `kernel/` | Architecture-independent kernel. | [V D1, L4] |
| `lib/` | Library code including the minimal C library: `libc/`, `os/`, `heap/`, `utils/`, `hash/`, `mem_blocks/`, `min_heap/`, `net_buf/`, `smf/`, `cpp/`, `runtime/`, `uuid/`, ... | [V D1, L5] |
| `subsys/` | Subsystems (54 directories on main): `fs`, `shell`, `llext`, `sd`, `logging`, `pm`, `dfu`, `mgmt`, `storage`, `settings`, `portability`, `usb`, `net`, `bluetooth`, `testsuite`, ... | [V D1, L6] |
| `misc/` | Code that fits nowhere else. | [V D1] |
| `modules/` | NOT loadable modules. Build glue (`CMakeLists.txt` + `Kconfig`) for certain known external projects: `<ZEPHYR_BASE>/modules/<module_name>/`. The external sources live outside the repository. | [V D11] |
| `samples/` | Sample applications: `hello_world`, `basic`, `kernel`, `drivers`, `subsys`, `boards`, `arch`, `sysbuild`, ... | [V D1, L9] |
| `tests/` | Tests and benchmarks: `kernel`, `drivers`, `subsys`, `lib`, `arch`, `boards`, `soc`, `unit`, `ztest`, `benchmarks`, `boot`, ... | [V D1, L9] |
| `scripts/` | Build and test tools: `build/` (generators run by CMake), `dts/`, `kconfig/`, `footprint/`, `pylib/`, `west_commands/`, the `twister` launcher, ... | [V D1, L9] |
| `cmake/` | Additional build scripts: `modules/` (CMake modules incl. `extensions.cmake`), `toolchain/`, `compiler/`, `linker/`, `linker_script/`, `bintools/`, `emu/`, `flash/`, `reports/`, `sca/`, ... | [V D1, L9] |
| `share/` | Architecture-independent data; today the CMake packages (`zephyr-package/`, `sysbuild-package/`) and `sysbuild/` (multi-image build: `images/bootloader`, `image_configurations/`, ...). | [V D1, L9] |
| `doc/` | Documentation sources. | [V D1] |
| `snippets/`, `submanifests/` | Present on main. Meaning (named configuration fragments; drop-in west manifests): [M]. | [V L1] for presence |

Zephyr has no boot loader source in its tree: the multi-image build lives in `share/sysbuild/`, and the boot loader itself is an external project [V L9 for sysbuild; M for "external"].

### 2.3 Architecture layer

#### 2.3.1 The four places architecture code lives

| Place | Content | Evidence |
|---|---|---|
| `arch/<arch>/core/` | C and assembly sources of the port. `core/offsets/offsets.c` lists struct offsets that a host script turns into `offsets.h` for assembly (`GEN_ABSOLUTE_SYM()` + `gen_offset_header.py`). | [V L2, D12] |
| `arch/<arch>/include/` | Kernel-private headers: `kernel_arch_func.h` (inline bodies of the kernel-private arch functions), `kernel_arch_data.h`, `offsets_short_arch.h`. ARM splits them again by profile (`include/cortex_m/`, `include/cortex_a_r/`). | [V L2, F2] |
| `include/zephyr/arch/<arch>/` | Public arch headers: `arch.h` (entry header of the port), `thread.h` (arch part of the thread object: callee-saved registers + `struct _thread_arch`), `structs.h` (arch part of the per-CPU struct), `exception.h` (exception stack frame), `irq.h`, `error.h`, `syscall.h`, `arch_inlines.h` (`arch_curr_cpu()` and friends), `asm_inline*.h` (interrupt lock inlines), and the linker script templates (`arm/cortex_m/scripts/linker.ld`, `riscv/common/linker.ld`). | [V L3, F5, F7] |
| `include/zephyr/arch/` (top) and `arch/common/` | The contract header `arch_interface.h`, dispatch headers (`cpu.h`, `arch_inlines.h`, `structs.h`, `syscall.h`, `exception.h`), generic helpers in `include/zephyr/arch/common/` (`sys_io.h`, `sys_bitops.h`, `ffs.h`, `addr_types.h`, `init.h`, `xip.h`, `semihost.h`). `arch/common/` holds shared C: `sw_isr_common.c`, `isr_tables.c`, `dynamic_isr.c`, `multilevel_irq.c`, `shared_irq.c`, `init.c`, `xip.c`, `exception.c`, `timing.c`, `pm.c`, `semihost.c`, plus linker fragments (`ramfunc.ld`, `nocache.ld`, `rom_start_offset.ld`, ...). | [V L2, L3] |

There are two contract headers. `include/zephyr/arch/arch_interface.h` declares what public inline functions and macros need (interrupt lock, idle, CPU start, IPI ...). `kernel/include/kernel_arch_interface.h` declares what only the kernel calls (new thread, switch, in-ISR test, kernel init ...) and includes `arch/<ARCH>/include/kernel_arch_func.h` at its end for the inline bodies [V F1, F2].

#### 2.3.2 `arch/arm` (complete listing on main) [V L2]

`arch/arm/core/` (shared by all ARM profiles): `elf.c` (LLEXT relocation), `fatal.c`, `gdbstub.c`, `header.S`, `irq_offload.c`, `nmi.c`, `nmi_on_reset.S`, `stacktrace.c`, `tls.c`, `userspace.S`, `__aeabi_atexit.c`, `vector_table.ld`, `swi_tables.ld`, `zimage_header.ld`, `Kconfig`, `Kconfig.vfp`, `CMakeLists.txt`; subdirectories `cortex_m/`, `cortex_a_r/`, `arm9/` (Kconfig only), `mpu/` (`arm_core_mpu.c`, `arm_mpu.c`, `arm_mpu_regions.c`, `arm_mpu_v7_internal.h`, `arm_mpu_v8_internal.h`, `nxp_mpu.c`, per-profile `arm_mpu_internal.h`), `mmu/`, `offsets/` (`offsets.c`, `offsets_aarch32.c`).

`arch/arm/core/cortex_m/`. Role column: "(read)" = file was fetched; otherwise the role is inferred from the name and from the CMake condition.

| File | Built when [V F4 CMakeLists] | Role |
|---|---|---|
| `reset.S` | always | reset handler `z_arm_reset` = `__start` (read, see 2.3.6) |
| `prep_c.c` | always | `z_prep_c()`: vector table relocation, FPU init, bss/data, interrupt init, jump to kernel (read) |
| `vector_table.S`, `vector_table.h` | always | exception vector table |
| `thread.c` | always | `arch_new_thread()`, `arch_switch_to_main_thread()`, float enable/disable, user mode entry, stack guard helper (read) |
| `fault.c`, `fault_s.S` | always | fault decoding and assembly entry |
| `svc.S` | always | SVC handler |
| `irq_manage.c` | always | NVIC enable/disable/priority |
| `irq_init.c` | unless `CONFIG_ARM_CUSTOM_INTERRUPT_CONTROLLER` | interrupt controller init |
| `isr_wrapper.c` | `CONFIG_GEN_SW_ISR_TABLE` | common ISR wrapper that dispatches through the software ISR table |
| `scb.c`, `fpu.c`, `cpu_idle.c` | always | system control block helpers, FPU, idle |
| `swap_helper.S` | `!CONFIG_USE_SWITCH` | PendSV handler `z_arm_pendsv` (read, see 2.3.5) |
| `exc_exit.c`, `thread_abort.c` | `!CONFIG_USE_SWITCH` | exception exit reschedule check, thread abort |
| `arm-m-switch.c` | `CONFIG_USE_SWITCH` | switch-handle based context switch (read, see 2.3.5) |
| `irq_relay.S`, `relay_vector_table.ld`, `vt_pointer_section.ld` | `CONFIG_SW_VECTOR_RELAY` (+ `_CLIENT`) | software vector relay for cores without VTOR |
| `ram_vector_table.ld` | `CONFIG_SRAM_VECTOR_TABLE` with VTOR | vector table in RAM |
| `cache.c`, `coredump.c`, `debug.c`, `timing.c`, `semihost.c`, `pm_s2ram.c`, `pm_s2ram_asm.S`, `__aeabi_read_tp.S`, `perf_sys_clock_isr.S` | their options | optional features |
| `cmse/`, `tz/` | TrustZone-M | secure/non-secure support |

There is no `smp.c` under `cortex_m/`. `cortex_a_r/` has one (`smp.c`, `switch.S`, `exc.S`, `stacks.c`, ...). No statement about SMP on Cortex-M was found in `arch/arm/core/Kconfig` or the Cortex-M `Kconfig` [V L2, F4]. So Zephyr gives no in-tree reference for an SMP Cortex-M port; the references for SMP are `arch/riscv/core/smp.c` and `arch/arm/core/cortex_a_r/smp.c`.

`arch/arm/include/`: `kernel_arch_func.h`, `kernel_arch_data.h`, `offsets_short_arch.h`, `cortex_m/` (`kernel_arch_func.h`, `exception.h`, `stack.h`, `dwt.h`, `debug.h`, `cmse.h`, `tz_ns.h`), `cortex_a_r/` [V L2].

`include/zephyr/arch/arm/`: `arch.h`, `arch_inlines.h`, `arm-m-switch.h`, `asm_inline.h`, `asm_inline_gcc.h`, `barrier.h`, `bit_rev.h`, `cfi.h`, `error.h`, `exception.h`, `gdbstub.h`, `irq.h`, `misc.h`, `nmi.h`, `structs.h`, `syscall.h`, `thread.h`; `cortex_m/` (`cpu.h`, `exception.h`, `fpu.h`, `memory_map.h`, `nvic.h`, `scb.h`, `scripts/linker.ld`); `mpu/` (`arm_mpu.h`, `arm_mpu_v7m.h`, `arm_mpu_v8.h`, `arm_mpu_mem_cfg.h`, `nxp_mpu.h`); `cortex_a_r/`, `cortex_r/`, `mmu/` [V L3].

How one directory serves M0 through M85 [V F4]:

| CPU symbol | Selects |
|---|---|
| `CPU_CORTEX_M0`, `M0PLUS`, `M1` | `ARMV6_M_ARMV8_M_BASELINE` |
| `CPU_CORTEX_M3` | `ARMV7_M_ARMV8_M_MAINLINE` |
| `CPU_CORTEX_M4`, `M7` | `ARMV7_M_ARMV8_M_MAINLINE`, and `ARMV7_M_ARMV8_M_FP` if the SoC says `CPU_HAS_FPU` |
| `CPU_CORTEX_M23` / `M33` / `M52`, `M55`, `M85` | `ARMV8_M_BASELINE` / `ARMV8_M_MAINLINE` / `ARMV8_1_M_MAINLINE` (+ TrustZone, FP, caches) |

| Feature symbol | Baseline (ARMv6-M) | Mainline (ARMv7-M) |
|---|---|---|
| Atomic operations | `ATOMIC_OPERATIONS_C` (C fallback) for ARMv6-M; builtin only for ARMv8-M Baseline | `ATOMIC_OPERATIONS_BUILTIN` |
| `CPU_CORTEX_M_HAS_BASEPRI` | no | yes |
| `CPU_CORTEX_M_HAS_VTOR` | not selected by this symbol | yes |
| `CPU_CORTEX_M_HAS_PROGRAMMABLE_FAULT_PRIOS`, `CPU_CORTEX_M_HAS_SYSTICK` | not selected by this symbol | yes |
| `USE_SWITCH_SUPPORTED` | no | yes (not for non-secure TrustZone builds) |
| `ARCH_HAS_LLEXT_VENEERS`, `ISA_THUMB2` | yes | yes |

The source files then use `#if defined(CONFIG_ARMV6_M_ARMV8_M_BASELINE) ... #elif defined(CONFIG_ARMV7_M_ARMV8_M_MAINLINE)` inside one file (seen in `asm_inline_gcc.h`, `swap_helper.S`, `reset.S`) [V F4, F5].

#### 2.3.3 `arch/riscv` (complete listing on main) [V L2]

`arch/riscv/core/`: `reset.S`, `isr.S`, `switch.S`, `thread.c`, `fatal.c`, `irq_manage.c`, `irq_offload.c`, `cpu_idle.c`, `prep_c.c`, `smp.c`, `ipi.c`, `ipi_clint.c`, `ipi_sbi.c`, `pmp.c`, `pmp.S`, `pmp.ld`, `fpu.c`, `fpu.S`, `elf.c`, `tls.c`, `userspace.c`, `userspace.S`, `mmu.c`, `mmu.h`, `sbi.S`, `stacktrace.c`, `coredump.c`, `counters.c`, `reboot.c`, `semihost.c`, `pm_s2ram.c`, `pm_s2ram.S`, `image_header.S`, `asm_macros.inc`, `vector_table.ld`, `swi_tables.ld`, `offsets/offsets.c`, `CMakeLists.txt`.

`arch/riscv/custom/<vendor>/`: vendor core extensions (`andes`, `espressif`, `nuclei`, `openhwgroup/cva6`, `openisa/ri5cy`, `openisa/zero_riscy`, `thead`, `vexriscv`): extra CSR headers, context save lists, cache code.

`arch/riscv/include/`: `kernel_arch_func.h`, `kernel_arch_data.h`, `offsets_short_arch.h`, `pmp.h`, `counters.h`, `pm_s2ram_struct.h`. Top level also has `Kconfig`, `Kconfig.isa`.

`include/zephyr/arch/riscv/`: `arch.h`, `arch_inlines.h`, `atomic.h`, `bit_rev.h`, `cfi.h`, `csr.h`, `elf.h`, `error.h`, `exception.h`, `icsr.h`, `irq.h`, `pmp.h`, `sbi.h`, `structs.h`, `sys_io.h`, `syscall.h`, `thread.h`, `common/linker.ld`, `riscv-privileged/asm_inline.h`, `riscv-privileged/asm_inline_gcc.h` [V L3].

ISA selection: the GCC target file composes `-march` from `rv` + `32`/`64` + `i`/`e` + single-letter extensions (`m a f d c`) + multi-letter ones, and `-mabi` from `ilp32`/`lp64` + `e` (RV32E) + `f`/`d`, plus `-mcmodel` from `CONFIG_RISCV_CMODEL_*` [V F13].

#### 2.3.4 The kernel/arch contract

Public part (`include/zephyr/arch/arch_interface.h`) [V F1]. Only the entries a small SMP kernel needs are listed; the header also has groups for user space, MMU, GDB stub, timing functions, PCIe and stack walking.

| Function / macro | Contract |
|---|---|
| `unsigned int arch_irq_lock(void)` (inline) | Mask interrupts on this CPU, return a key. |
| `void arch_irq_unlock(unsigned int key)` (inline) | Restore from key. |
| `bool arch_irq_unlocked(unsigned int key)` (inline) | Would unlocking with this key enable interrupts. |
| `bool arch_cpu_irqs_are_enabled(void)` (inline) | Current overall interrupt enable state. |
| `void arch_irq_enable(unsigned int irq)`, `arch_irq_disable`, `int arch_irq_is_enabled` | Per-line control. |
| `int arch_irq_connect_dynamic(unsigned int irq, unsigned int priority, void (*routine)(const void *parameter), const void *parameter, uint32_t flags)` | Install an ISR at run time. Static form: macro `ARCH_IRQ_CONNECT(irq, pri, isr, arg, flags)`; "direct" ISRs: `ARCH_IRQ_DIRECT_CONNECT`, `ARCH_ISR_DIRECT_HEADER/FOOTER`. |
| `void arch_cpu_idle(void)` | Enter low power until an interrupt; may return at once. |
| `void arch_cpu_atomic_idle(unsigned int key)` | Atomically re-enable interrupts and sleep, then restore the lock state of `key`. |
| `typedef void (*arch_cpustart_t)(void *data)`; `void arch_cpu_start(int cpu_num, k_thread_stack_t *stack, int sz, arch_cpustart_t fn, void *arg)` | Start CPU `cpu_num` on the given stack and run `fn(arg)` on it. |
| `bool arch_cpu_active(int cpu_num)` | Is that CPU powered and active. |
| `struct _cpu *arch_curr_cpu(void)` (inline, `CONFIG_SMP`) | Per-CPU struct of the running CPU; should be a register read. |
| `uint32_t arch_proc_id(void)`, `unsigned int arch_num_cpus(void)` (inline) | Hardware id of this CPU; number of CPUs. |
| `void arch_sched_broadcast_ipi(void)`, `void arch_sched_directed_ipi(uint32_t cpu_bitmap)` (`CONFIG_SMP`) | Interrupt all other CPUs / the CPUs in the bitmap; the handler calls the kernel's `z_sched_ipi()`. |
| `int arch_smp_init(void)` (`CONFIG_SMP`) | Set up the IPI interrupt. |
| `void arch_spin_relax(void)` | Called inside busy spin loops with interrupts masked; weak default does nothing. |
| `uint32_t arch_k_cycle_get_32(void)`, `uint64_t arch_k_cycle_get_64(void)` (inline) | Cycle counter (usually forwards to the timer driver's `sys_clock_cycle_get_32()`). |
| `ARCH_STACK_PTR_ALIGN`, `ARCH_THREAD_STACK_RESERVED`, `ARCH_THREAD_STACK_OBJ_ALIGN(size)`, `ARCH_THREAD_STACK_SIZE_ADJUST(size)`, `ARCH_KERNEL_STACK_RESERVED` | Stack object layout rules. |
| `ARCH_EXCEPT(reason)` | Raise a software fatal error with a reason code. |

Kernel-private part (`kernel/include/kernel_arch_interface.h`) [V F2]:

| Function | Contract |
|---|---|
| `void arch_new_thread(struct k_thread *thread, k_thread_stack_t *stack, char *stack_ptr, k_thread_entry_t entry, void *p1, void *p2, void *p3)` | Prepare stack and arch state so that the first switch enters the common thread entry wrapper with these arguments. `stack_ptr` is already aligned. |
| `void arch_switch(void *switch_to, void **switched_from)` (inline, `CONFIG_USE_SWITCH`) | Switch to the context named by handle `switch_to`; store the outgoing context's handle through `switched_from`. The handle format is the port's own (same as what `arch_new_thread()` stored). On SMP that store is the synchronisation point: it must happen after ALL outgoing state is saved, with the barriers needed for other CPUs to see it. Other code must not touch the `switch_handle` field. |
| `int arch_swap(unsigned int key)` (`!CONFIG_USE_SWITCH`) | Older primitive, called with interrupts locked by `key`; returns the result of the blocking operation. Documented as not usable with SMP. |
| `void arch_thread_return_value_set(struct k_thread *thread, unsigned int value)` (`!CONFIG_USE_SWITCH`) | Set what a pended thread's swap call will return. |
| `void arch_switch_to_main_thread(struct k_thread *main_thread, char *stack_ptr, k_thread_entry_t _main)` (`CONFIG_ARCH_HAS_CUSTOM_SWAP_TO_MAIN`) | First entry into the main thread when the generic "swap away from a dummy thread" does not fit. |
| `bool arch_is_in_isr(void)` (inline) | True in interrupt context. |
| `void arch_kernel_init(void)` (inline) | Called near the top of the kernel start function, before anything else. |
| `FUNC_NORETURN void arch_system_halt(unsigned int reason)` | Stop the system. |
| `void arch_busy_wait(uint32_t usec_to_wait)` (`CONFIG_ARCH_HAS_CUSTOM_BUSY_WAIT`) | Custom busy wait. |
| `int arch_float_disable(struct k_thread *thread)`, `int arch_float_enable(struct k_thread *thread, unsigned int options)` (FPU sharing) | Per-thread FP context preservation. |
| `int arch_printk_char_out(int c)` | Early console output hook (weak default does nothing). |
| `void arch_nop(void)` (inline) | One no-op. |
| `size_t arch_tls_stack_setup(struct k_thread *new_thread, char *stack_ptr)` | Thread-local storage area on the stack. |
| coredump, MMU page functions | not relevant here |

Calls in the other direction (arch or driver into kernel) seen in the fetched files: `z_prep_c()` (arch) ends in `z_cstart()` (kernel); thread entry wrapper `z_thread_entry`; `z_get_next_switch_handle()` at interrupt exit; `z_sched_ipi()` from the IPI handler; `z_fatal_error()` for unhandled exceptions, which calls the overridable `k_sys_fatal_error()`; `sys_clock_announce()` from the timer driver; the software ISR table `_sw_isr_table` [V D2, D6, F6, F7, F9].

Timer side of the contract (`include/zephyr/drivers/timer/system_timer.h`) [V F9]: kernel to driver `sys_clock_set_timeout(ticks, idle)` (next announcement wanted after `ticks`; the `idle` argument is described as deprecated), `sys_clock_elapsed()` (ticks since the last announcement), `sys_clock_idle_enter(ticks)` / `sys_clock_idle_exit()`, `sys_clock_no_timeout()`, `sys_clock_disable()`, `sys_clock_cycle_get_32()` / `_64()`; driver to kernel `sys_clock_announce(ticks)` or `sys_clock_announce_locked(ticks, key)` after `sys_clock_lock()`. On SMP the set-timeout call can come from any CPU and each tick must be announced exactly once system-wide.

#### 2.3.5 Context switch protocols

`arch_swap` (PendSV) on Cortex-M, built when `CONFIG_USE_SWITCH` is off [V F4, F5]:

1. `arch_swap(key)` stores `key` in the thread's arch `basepri` field, presets the swap return value to `-EAGAIN`, sets PENDSVSET in ICSR, unlocks interrupts with key 0, executes an ISB so the pended exception is taken there, and returns the swap return value after the thread is switched in again.
2. `z_arm_pendsv`: loads `_kernel` and the current thread; saves r4-r11 and PSP into the thread's callee-saved area (Mainline: one store-multiple; Baseline: r4-r7, then r8-r11 and PSP moved through low registers); saves s16-s31 if the thread has an FP frame; masks interrupts (Mainline: BASEPRI raised to the kernel interrupt priority; Baseline: `cpsid i`); sets `_current` to the cached next thread (`_kernel.ready_q.cache`); clears a stale PendSV pend bit; restores the thread's saved `basepri` key; reprograms MPU / TLS / stack limit if configured; restores callee-saved registers and PSP; returns from the exception.
3. The cached "next thread" is a uniprocessor optimisation; this is one reason the path is not SMP-capable.

`arch_switch` protocol (required for SMP: only one of the two primitives has to exist, but SMP platforms must implement `arch_switch`) [V D2, D6, F2]:

- The kernel's swap decides the next thread at swap time under the scheduler lock and calls `arch_switch(new_handle, &old_thread->switch_handle)` with interrupts masked.
- The port writes the outgoing handle only when the outgoing context is completely saved. Until then another CPU must not run that thread. RISC-V does it in `z_riscv_switch`: save ra, s0-s11 (s0-s1 only for RV32E) and sp into the old thread, on SMP a `fence rw,w`, then store the old thread pointer into its own `switch_handle`; the comment names the kernel's waiting loop `z_sched_switch_spin()` [V F7].
- Interrupt exit: the port calls `z_get_next_switch_handle(interrupted)`; the argument is the interrupted thread's handle, or NULL when the port will save the remaining state itself and publish the handle later. RISC-V passes NULL and then calls `z_riscv_switch(new, old)` when the result is not NULL. On a uniprocessor build without thread usage accounting, RISC-V skips the call when the cached next thread equals the current one [V D6, F7].
- Handle format: RISC-V uses the thread pointer; the new Cortex-M code uses a pointer to the saved frame on the thread's own stack [V F4, F7].
- Kernel wrappers (`kswap.h`): `z_swap(lock, key)`, `z_swap_irqlock(key)`, `z_swap_unlocked()`. With `USE_SWITCH` the swap takes the scheduler spinlock if not already held; without it spinlocks are degenerate because SMP is impossible [V F3]. The body that calls `arch_switch` and the wait loop were not in the fetched header (not verified in detail).

New Cortex-M `arch_switch` (`arm-m-switch.c`, `arm-m-switch.h`) [V F4, F5], for information; it is Mainline only:

- Cooperative switch in thread mode: push a frame {r0-r12, lr, pc(resume label), APSR flags, optional PSPLIM, optional FP block}, store SP through `switched_from`, load the new SP, write 0 to BASEPRI, pop the frame and jump. No SVC, no PendSV.
- Interrupt exit: an ISR tail helper (`arm_m_exc_tail`) replaces the saved return address so that the exit runs `arm_m_exc_exit`, which asks the scheduler (`arm_m_must_switch` -> `z_sched_next_handle`) and converts between the hardware exception frame and the switch frame.
- It needs a fix-up for interrupted IT blocks / interruptible load-store-multiple instructions (the EPSR ICI/IT bits are lost in a cooperative switch): the PC is redirected to a stub that traps, and the trap handler restores the state.
- Size and complexity are clearly higher than the PendSV handler. Nothing in it is specific to multiple CPUs.

#### 2.3.6 Cortex-M details

Interrupt lock (`asm_inline_gcc.h`) [V F5]:

| | ARMv6-M / ARMv8-M Baseline | ARMv7-M / ARMv8-M Mainline |
|---|---|---|
| lock | key = PRIMASK; disable all interrupts (NMI stays) | key = BASEPRI; raise BASEPRI to the kernel priority (`_EXC_IRQ_DEFAULT_PRIO`), faults/SVC/NMI and "zero latency" interrupts stay enabled |
| unlock | enable interrupts only if key == 0 | write key back to BASEPRI |
| "was unlocked" | key == 0 | key == 0 |
| Barriers | none after masking | none after masking, except an ISB under the Cortex-M7 erratum 440977 workaround option; unlocking uses no barrier, `arch_swap()` adds its own ISB |
| Multi-CPU | the Baseline branch is compiled only if `CONFIG_MP_MAX_NUM_CPUS == 1` or the CPU is ARMv8-M Baseline; otherwise the build stops with an error saying Cortex-M0/M0+ need SoC-specific support for cross-core synchronisation | - |

Boot sequence [V F4, F9]:

1. `reset.S`, label `z_arm_reset` = `__start`: optional reset of CONTROL and stack limit registers (`CONFIG_INIT_ARCH_HW_AT_BOOT`); `soc_early_reset_hook()` (no stack, no RAM yet); optional suspend-to-RAM resume; MSP = top of `z_main_stack`; `soc_reset_hook()`; optional MPU disable + `z_arm_init_arch_hw_at_boot()`; mask interrupts (Baseline `cpsid i`, Mainline BASEPRI); optional `z_arm_watchdog_init()` (`CONFIG_WDOG_INIT`); optional fill of the interrupt stack with 0xaa (`CONFIG_INIT_STACKS`); PSP = top of `z_interrupt_stacks`, CONTROL |= 2 (thread mode on PSP), ISB; `bl z_prep_c`.
2. `prep_c.c`, `z_prep_c()`: `soc_prep_hook()`; `relocate_vector_table()`; FPU init if the CPU has one; `arch_bss_zero()`; `arch_data_copy()`; `z_arm_interrupt_init()` (or `z_soc_irq_init()` with a custom controller); cache init; `z_cstart()` (does not return).
3. Vector table relocation: with VTOR, write the table address (masked) to SCB->VTOR, with barriers; optionally copy the table to RAM first (`CONFIG_SRAM_VECTOR_TABLE`). Without VTOR: copy the table to address 0 when the image does not already start there, or, with `CONFIG_SW_VECTOR_RELAY(_CLIENT)`, store the table address in `_vector_table_pointer` for a relay handler.
4. `arch_kernel_init()` (inline, `kernel_arch_func.h`) calls, in this order: `z_arm_interrupt_stack_setup()`, `z_arm_exc_setup()`, `z_arm_fault_init()`, `z_arm_cpu_idle_init()`, `z_arm_clear_faults()`, with `CONFIG_ARM_MPU` also `z_arm_mpu_init()` and `z_arm_configure_static_mpu_regions()`, and last `soc_per_core_init_hook()`. (The bodies of these helpers were not read.)
5. First thread: `arch_switch_to_main_thread()` sets PSP to the main stack, unlocks interrupts through an out-of-line helper, and branches to the thread entry wrapper with the main function as argument.

`arch_new_thread()` without `USE_SWITCH` builds the basic exception frame at the top of the stack: pc = entry wrapper (bit 0 cleared), a1-a4 = entry, p1, p2, p3, xPSR = 0x01000000 (Thumb bit) [V F4]; stores the frame address as the saved PSP and sets the saved `basepri` to 0. kw-rtos builds the same frame today in `kw_port_stack_init()` [L].

Arch part of the thread object (`include/zephyr/arch/arm/thread.h`) [V F5]: callee-saved block v1-v8 (r4-r11) + psp (+ lr with `USE_SWITCH`); `struct _thread_arch` with `basepri` and `swap_return_value` (PendSV path), optional FP block s16-s31, optional mode / EXC_RETURN byte, optional privileged stack bounds.

SoC and board hooks (`include/zephyr/platform/hooks.h`), all `void f(void)`, each enabled by an option of the same name and otherwise an empty macro [V F9]: `soc_early_reset_hook` (start of reset, before RAM init), `soc_reset_hook` (start of reset), `soc_prep_hook` (after the reset vector), `soc_early_init_hook` (before kernel and devices), `soc_late_init_hook` (after), `soc_per_core_init_hook` (per-core init), `soc_fatal_cpu_park_hook`, `soc_spurious_irq_hook`, `board_early_init_hook`, `board_late_init_hook`.

#### 2.3.7 RISC-V details [V F7]

- Reset (`reset.S`): `__reset` calls `__initialize`. Read `mhartid`; equal to `CONFIG_RV_BOOT_HART` -> boot hart path: FPU state init, optional stack fill, sp = `z_interrupt_stacks` + per-stack size, TLS, `z_prep_c`. Other harts (`CONFIG_MP_MAX_NUM_CPUS > 1`): wait in a loop until the shared word `riscv_cpu_wake_flag` equals their own hart id, load sp from `riscv_cpu_sp`, write 1 to `riscv_cpu_boot_flag`, jump to `arch_secondary_cpu_init`. With a single configured CPU the other harts loop on `wfi`.
- `arch_cpu_start()` (`smp.c`): store `fn`/`arg` in `riscv_cpu_init[cpu_num]`, `riscv_cpu_sp` = top of the given stack, clear `riscv_cpu_boot_flag`, then loop writing the target hart id into `riscv_cpu_wake_flag` until `riscv_cpu_boot_flag` is non-zero. One CPU is started at a time through these shared words.
- `arch_secondary_cpu_init(hartid)`: find the CPU number whose `_kernel.cpus[i].arch.hartid` matches; write the address of that per-CPU struct to `mscratch`; mark online; TLS; PMP init; enable the machine software interrupt (IPI) and, if configured, the external interrupt; `soc_per_core_init_hook()`; call the stored `fn(arg)`.
- Per-CPU pointer: `arch_curr_cpu()` reads `mscratch` (or `sscratch` in S-mode) when SMP or user space is enabled; otherwise it is `&_kernel.cpus[0]`. `arch_proc_id()` is `mhartid` masked with `CONFIG_RISCV_HART_MASK`. `arch_num_cpus()` is `CONFIG_MP_MAX_NUM_CPUS`.
- `arch_kernel_init()`: zero `tp` (thread-local storage builds); set `mscratch` to `&_kernel.cpus[0]` (SMP or user space); record the boot hart id and mark it online (SMP); fill the other CPUs' hart ids from the devicetree CPU nodes (more than one CPU configured); PMP init (if PMP is configured); always `soc_per_core_init_hook()`.
- `arch_is_in_isr()`: on SMP it masks interrupts around reading `arch_curr_cpu()->nested` (the thread could migrate between the two steps); on UP it reads `_kernel.cpus[0].nested`.
- Trap entry `_isr_wrapper` (`isr.S`): allocate the exception frame on the current stack and save caller-saved registers (t0-t6, a0-a7, ra), `mepc`, `mstatus`; `mcause` sign bit separates interrupts from exceptions; `ecall` from machine mode is the kernel's own trap (run-time exception, IRQ offload, optionally "switch through ecall"); other exceptions go to `z_riscv_fault`. Interrupt path: increment the per-CPU `nested` counter; on the first level switch to the per-CPU interrupt stack; dispatch through `_sw_isr_table` (two words per entry: argument, function); decrement `nested`; when back at zero return to the thread stack and run the reschedule check described in 2.3.5; restore and `mret`.
- IPI with a CLINT (`ipi_clint.c`): one 32-bit MSIP word per hart at the CLINT base taken from the devicetree (the numeric base is not in the file); a per-CPU atomic bitmask of pending IPI reasons (bit 0 schedule, bit 1 FPU flush); sending = set the bit, write 1 to the target's MSIP; the handler clears its own MSIP, atomically fetches and clears its mask and calls `z_sched_ipi()`; `arch_smp_init()` connects and enables the machine software interrupt.

#### 2.3.8 SMP in the kernel [V D6, F3]

- Boot: all standard initialisation runs on one CPU. Just before `main`, `z_smp_init()` loops over CPUs 1..n-1 and calls `arch_cpu_start(i, z_interrupt_stacks[i], CONFIG_ISR_STACK_SIZE, smp_init_top, ...)`, waiting for a "ready" flag from each; a common start flag then releases all of them together. `smp_init_top()` sets the ready flag, waits for the start flag, initialises a dummy thread object (only to give the first switch a place to save into), initialises the per-CPU timer, and swaps into the scheduler.
- Per-CPU state (`_cpu`: current thread, interrupt stack, nesting count, per-CPU idle thread) lives in `_kernel.cpus[]`.
- `irq_lock()` on SMP is emulated by one global spinlock with a per-thread nesting count; the lock is dropped at a context switch and taken again when the thread resumes (`z_smp_global_lock`, `z_smp_global_unlock`, `z_smp_release_global_lock`).
- `k_spin_lock()`: `arch_irq_lock()`, then on SMP a compare-and-swap loop on the lock word calling `arch_spin_relax()` while waiting (or a ticket lock with `CONFIG_TICKET_SPINLOCKS`). On UP a spinlock is only the interrupt lock. Holding a spinlock across a context switch is illegal.
- Generic C atomics (`lib/os/atomic_c.c`, used when the architecture has no atomic instructions): every operation takes ONE global spinlock around a plain read-modify-write. Its compare-and-swap contains a build assertion that SMP is off, because on SMP the spinlock itself is built on compare-and-swap. So Zephyr has no ready answer for "SMP without atomic instructions"; the layering has to be turned around there (lowest primitive = a lock provided by hardware or a software algorithm, atomics built on top) [V F3, F5].
- IPIs: after a scheduling change the kernel calls `arch_sched_broadcast_ipi()` or, when the port has directed IPIs, `arch_sched_directed_ipi(bitmap)`. Without any IPI, idle CPUs must spin instead of sleeping (test use only).
- Options named on the page: `CONFIG_SMP`, `CONFIG_MP_MAX_NUM_CPUS`, `CONFIG_SCHED_CPU_MASK` (+ `_PIN_ONLY`, which gives one run queue per CPU), `CONFIG_IPI_OPTIMIZE`, `CONFIG_SCHED_IPI_CASCADE`, `CONFIG_KERNEL_COHERENCE`. `CONFIG_USE_SWITCH` is required by SMP.
- Cortex-A/R reference for secondary start (`cortex_a_r/smp.c`) [V F6]: one shared boot parameter block (stack pointers, `fn`, `arg`, `cpu_num`, target CPU id); the starter fills it, writes the target id last as the synchronisation point (with barriers and a data cache flush), optionally powers the core on, and waits with WFE until the secondary clears `fn`; the secondary sets its per-CPU pointer register, initialises MPU/MMU and its interrupt controller interface, enables the scheduler IPI (software generated interrupt 0), clears `fn`, signals with SEV and calls `fn(arg)`.

#### 2.3.9 Linker script template (Cortex-M) [V F5, F15]

- One preprocessed template per architecture family lives under the public include tree. The SoC picks it: `set(SOC_LINKER_SCRIPT ${ZEPHYR_BASE}/include/zephyr/arch/arm/cortex_m/scripts/linker.ld CACHE INTERNAL "")` in `soc/<vendor>/<soc>/CMakeLists.txt`.
- Memory regions: `FLASH` (rx), `RAM` (wx), devicetree-defined extra regions, and a fake `IDT_LIST` region used by the ISR table generator. `ROMABLE_REGION` is `FLASH` with `CONFIG_XIP`, else `RAM` (image runs from RAM). ROM address/size come from flash base + load offset (or a "code partition" devicetree node); RAM address/size from the devicetree "chosen" SRAM node.
- Section order: discarded PLT sections; `rel-sections.ld`; `llext-sections.ld`; then in the ROM-able region: `rom_start` (vector table, via `snippets-rom-start.ld`), text, `.ARM.exidx`, `common-rom.ld` (iterable ROM sections such as the LLEXT export table [V F11]; that it also holds the init entries and device objects is [M]), `snippets-rom-sections.ld`, thread-local storage, rodata (+ `snippets-rodata.ld`); in the RAM-able region: `snippets-ram-sections.ld`, data (+ `snippets-rwdata.ld`), `common-ram.ld`, `snippets-data-sections.ld`, `snippets-sections.ld`, debug sections, bss (+ `snippets-bss.ld`), noinit, end-of-RAM marker.
- Boundary symbols: `__rom_region_start/end/size`, `__text_region_start/end`, `__rodata_region_start/end`, `_image_ram_start`, `__data_region_start/end`, `__data_region_load_start`, `__bss_start/end`, `__kernel_ram_start/end/size`, `_flash_used`.
- Other parts of the tree add fragments at named places with the CMake function `zephyr_linker_sources(<location> file.ld)` (locations seen: `ROM_START`, `RAM_SECTIONS`, with an optional `SORT_KEY`).

### 2.4 Boards and SoCs

Terms [V D3]: a board has one or more SoCs; a SoC has CPU clusters, a cluster has cores, a core implements an architecture; SoC series and families are optional groupings. A build target is `board[@revision][/soc[/cluster][/variant]]`; in file names `/` becomes `_`.

| File in `boards/<vendor>/<board>/` | Required | Purpose |
|---|---|---|
| `board.yml` | yes | Metadata: board name, full name, vendor, SoC list, variants, revisions. |
| `<board>_<qualifiers>.dts` (or `<board>.dts`) | yes | Hardware description; includes the SoC `.dtsi`, sets `chosen` nodes (console, flash, sram), enables devices. |
| `Kconfig.<board>` | yes | Selects the SoC. Must not select anything outside the board and SoC trees. |
| `Kconfig`, `Kconfig.defconfig` | no | Board options; board defaults for existing options. |
| `<board>_<qualifiers>_defconfig` | no | Fragment merged into the build configuration (console, UART ...). |
| `board.cmake` | no | Flash/debug runner or emulator setup (`board_runner_args(...)`, `include(${ZEPHYR_BASE}/boards/common/<x>.board.cmake)`). |
| `CMakeLists.txt` | no | Extra board source files. |
| `<board>_<qualifiers>.yaml` | no | Test runner metadata (type, arch, toolchain, RAM/flash size, supported features). |
| `doc/index.rst`, revision files | no | Documentation; per-revision overlays and defconfigs. |

Example `boards/qemu/cortex_m3/` [V L8, F15]: `board.yml`, `board.cmake` (QEMU CPU type and machine flags + include of the common QEMU fragment), `Kconfig`, `Kconfig.defconfig`, `Kconfig.qemu_cortex_m3`, `qemu_cortex_m3.dts` (includes `<ti/lm3s6965.dtsi>`, chooses sram/flash/console, enables UARTs and GPIOs), `qemu_cortex_m3.yaml`, `qemu_cortex_m3_defconfig` (4 option lines), `doc/index.rst`. No C code.

| File in `soc/<vendor>/<soc>/` | Required | Purpose |
|---|---|---|
| `soc.yml` | yes | SoC name, optional family / series, CPU clusters. |
| `soc.h` | yes | SoC description / configuration macros, included by drivers and other code. |
| `Kconfig.soc` | yes | Defines the `SOC_<name>` symbol and the `SOC` string. |
| `CMakeLists.txt` | yes | Include paths and sources; MUST define the base linker script. |
| `Kconfig`, `Kconfig.defconfig` | no | SoC options (`select ARM`, `HAS_...`), SoC defaults. |
| SoC `.dtsi` | - | Lives in `dts/<arch>/<vendor>/<soc>.dtsi`, not in the SoC directory. |

Example `soc/ti/lm3s6965/` [V L8, F15]: `CMakeLists.txt` (one source `soc_config.c`, include directories, `SOC_LINKER_SCRIPT` pointing at the Cortex-M template), `Kconfig`, `Kconfig.defconfig`, `Kconfig.soc`, `soc.h`, `soc.yml`, `soc_config.c`.

Division of work that follows: the architecture owns reset code, vector table shape, switch, faults and the linker template; the SoC owns memory sizes, interrupt count, clock/early init hooks and anything about how cores are wired; the board owns which SoC, which devices are enabled, and pins. Out-of-tree boards/SoCs use the same shapes under roots named by `BOARD_ROOT`, `SOC_ROOT`, `DTS_ROOT` [V D10].

### 2.5 Drivers

- Grouping: `drivers/<class>/`, with a class API header `include/zephyr/drivers/<class>.h`. Classes relevant to kw-rtos that exist on main: `clock_control`, `dma`, `sdhc`, `disk`, `i2c`, `spi`, `flash`, `serial`, `timer`, `watchdog`, `interrupt_controller`, `counter`, `hwspinlock`, `pinctrl`, `reset`, `gpio`, `console`. There is no `spmi` class [V L7].
- File naming inside a class: `<class-prefix>_<vendor or ip>.c` plus one `Kconfig.<ip>` per driver, e.g. `wdt_dw.c`, `wdt_cmsdk_apb.c`, `dma_pl330.c` + `dma_pl330.h`, `dma_dw.c`, `dma_dw_axi.c`, `dma_dw_common.c`, `sdhc_dwcmshc.c` (+ `_alif.c`, `_rockchip.c` glue), `sdhc_cdns.c`, `sdhc_standard_core.c`, `sdhc_spi.c`. Shared helpers and optional shell/handler files sit beside them (`wdt_shell.c`, `wdt_handlers.c`, `sdhc_common.c`) [V L7]. No PL080/PL081 driver file name was seen in `drivers/dma` [V L7 by absence].
- SD/MMC split: host controller drivers in `drivers/sdhc/`, protocol stack in `subsys/sd/` (`sd.c`, `sdmmc.c`, `mmc.c`, `sdio.c`, `sd_ops.c`) [V L6, L7].
- Device object [V D5, F9]: `struct device` = `name`, `config` (const, build time: addresses, IRQ numbers), `api` (const table of class functions), `state` (pointer to a small RAM struct: init result byte + initialised flag), `data` (RAM instance data), `ops` (`init`, optional `deinit`), `flags` (one bit: deferred init); optional dependency handles, power management pointer, devicetree metadata. On a 32-bit target the mandatory part is 6 pointers + 1 byte [P: 28 bytes with padding].
- Class API pattern [V F9, watchdog]: typedefs for each operation; one `__subsystem struct <class>_driver_api` holding the function pointers (watchdog: `setup`, `disable`, `install_timeout`, `feed`); public functions are static inlines that call through `DEVICE_API_GET(<class>, dev)->op(dev, ...)`. Drivers define `DEVICE_API(<class>, name) = {...}` and pass it to the device definition macro. Device-specific extensions are extra functions in a driver-specific header.
- Several instances of one driver: one config + data pair per instance; instance-specific interrupt hookup through a per-instance config function, because interrupt numbers must be build-time constants [V D5].
- Initialisation order [V D5, F9]: levels `EARLY` (0), `PRE_KERNEL_1` (1), `PRE_KERNEL_2` (2), `POST_KERNEL` (3), `APPLICATION` (4), `SMP` (5); priority 0-999 within a level (decimal literal or macro name, no expressions). `SYS_INIT(fn, level, prio)` defines a const `struct init_entry { init_fn; dev; }` (2 pointers) in a section whose NAME encodes level, priority and sub-priority (`.z_init_<level>_P_<prio>_SUB_<sub>_`); the linker sorts by name; no run-time registration. Devices get an entry with `dev` set and are also placed in an iterable section.
- Error handling rule: assertions for programming errors, negative errno values for expected run-time failures, 0 on success [V D5].
- Driver memory mapping: see 2.10.

### 2.6 Subsystems and libraries

- `subsys/<name>/` holds services above drivers; each has its own `CMakeLists.txt` and `Kconfig` and its public headers under `include/zephyr/<name>/` (e.g. `subsys/llext` + `include/zephyr/llext/`, `subsys/sd` + `include/zephyr/sd/`, `subsys/fs` + `include/zephyr/fs/`) [V L3, L6].
- `lib/libc/`: `minimal/` (headers + `string.c`, `strtol.c`, `atoi.c`, `qsort.c`, `bsearch.c`, `sprintf.c`, `fprintf.c`, `stdout_console.c`, `strerror.c`, `gmtime.c`, ...), `common/` (malloc, abort, time, C11 threads), and glue for external C libraries (`picolibc/`, `newlib/`, `armstdc/`, `arcmwdt/`, `iar/`, `xclib/`) [V L5].
- `lib/os/`: `printk.c`, `cbprintf*.c` (printf core in complete and nano variants), `atomic_c.c`, `div64.c`, `reboot.c`, `poweroff.c`, `clock.c`, `time_units.c`, `mpsc_pbuf.c`, `spsc_pbuf.c`, `p4wq.c`, `boot_banner.c`, `cpu_load/`, `zvfs/` (file descriptor table, poll, select, eventfd) [V L5].
- Other `lib/` directories: `heap`, `utils`, `hash`, `mem_blocks`, `min_heap`, `net_buf`, `smf`, `cpp`, `runtime`, `uuid`, `memref`, `midi2`, `word_granular_access` [V L5].
- POSIX: implementation in `subsys/portability/posix/options/` (one file per POSIX option group: `pthread.c`, `mutex.c`, `cond.c`, `semaphore.c`, `clock.c`, `timer.c`, `fs.c`, `device_io.c`, `fd_mgmt.c`, `mqueue.c`, `signal.c`, `sleep.c`, `sysconf.c`, ...), beside the CMSIS-RTOS v1/v2 layers in `subsys/portability/` [V L6]. The file descriptor table itself is in `lib/os/zvfs/` [V L5].
- `kernel/`: one source file per kernel object or service (`sem.c`, `mutex.c`, `condvar.c`, `msg_q.c`, `pipe.c`, `queue.c`, `stack.c`, `mailbox.c`, `events.c`, `poll.c`, `timer.c`, `timeout.c`, `work.c`, `thread.c`, `sched.c`, `scheduler.c`, `idle.c`, `init.c`, `fatal.c`, `kheap.c`, `mem_slab.c`, `device.c`, `busy_wait.c`, ...), subdirectories `smp/` (`smp.c`, `ipi.c`, `sched_smp.c`, `cpu_mask.c`, `fatal_smp.c`), `userspace/`, `paging/`, `sys/`, `timeout/`, and `include/` for kernel-private headers (`kernel_arch_interface.h`, `kernel_internal.h`, `ksched.h`, `kswap.h`, `kthread.h`, `timeout_q.h`, `wait_q.h`, `priority_q.h`, `run_q.h`, ...) [V L4].

### 2.7 Build system

- Phases [V D12]: configuration (devicetree: preprocess `.dts` + overlays, `gen_defines.py` writes `devicetree_generated.h` full of macros; Kconfig: merge fragments, write `autoconf.h` and `.config`), pre-build (generated headers: `offsets.h` via `gen_offset_header.py`, system call stubs), intermediate link(s), post-processing of the intermediate ELF (`gen_isr_tables.py` -> `isr_tables.c`, kernel object hash, device dependency handles), final link (`zephyr.elf`), conversion to bin/hex.
- The top-level `CMakeLists.txt` adds the subdirectories in the order `arch`, `lib`, `misc/generated`, `soc`, `boards`, `subsys`, `drivers`, external modules, `kernel`, and names the link passes `zephyr_pre0`, `zephyr_pre1`, `zephyr_final` [V F13].
- Per-directory idiom [V F4, F15]: `zephyr_library()`, `zephyr_library_sources(a.c b.S)`, `zephyr_library_sources_ifdef(CONFIG_X c.c)`, `zephyr_library_sources_ifndef(...)`, `zephyr_include_directories(.)`, `zephyr_compile_options(...)`, `zephyr_linker_sources(<location> x.ld)`.
- An application is a directory with `CMakeLists.txt` (`find_package(Zephyr)`, `project(...)`, `target_sources(app PRIVATE src/main.c)`), `prj.conf`, optional `app.overlay`, `VERSION`, and `src/` [V D10].
- What the generated-configuration layer costs: the listed generators (system calls, kernel object hash, ISR tables, device dependencies) and up to three link passes exist for user mode, devicetree and generated ISR tables [V D12]. None of them is needed by a kernel that has a static vector table and no user-mode object validation [P].

### 2.8 Tests, samples, Twister

- A test is an application: `tests/<area>/<name>/` with `CMakeLists.txt`, `prj.conf`, `tests.yaml`, `src/main.c` (optional `Kconfig`, `boards/` overlays). Example: `tests/kernel/semaphore/semaphore/` [V D9, L9].
- Samples have the same shape plus `README.rst`: `samples/hello_world/` = `CMakeLists.txt`, `README.rst`, `prj.conf`, `src/main.c`, `tests.yaml` [V L9].
- Test code [V D9]: `ZTEST_SUITE(name, predicate, setup, before, after, teardown)`, `ZTEST(suite, test_name)`, fixtures `ZTEST_F`, user-mode `ZTEST_USER`, parameterised `ZTEST_P`; assertion families `zassert_*` (fail now), `zassume_*` (skip), `zexpect_*` (fail at end). Unit tests (`type: unit`) build host executables for a `unit_testing` board.
- `tests.yaml` [V D8]: optional `common:` block and a `tests:` dictionary keyed by scenario id (dot-separated, unique, e.g. `kernel.semaphore`). Common keys: `tags`, `filter`, `platform_allow` / `platform_exclude`, `arch_allow` / `arch_exclude`, `integration_platforms`, `extra_args`, `extra_configs`, `extra_conf_files`, `extra_dtc_overlay_files`, `build_only`, `skip`, `slow`, `timeout` (default 60 s), `min_ram`, `min_flash`, `depends_on`, `harness` (`ztest`, `console`, `pytest`, `gtest`, `robot`, `ctest`, `shell`, `power`, `bsim`, ...; default `test`), `harness_config`, `type`, `levels`.
- Runner [V D8]: `west twister` (or `scripts/twister`), `-T <dir>`, `-p <platform>`, `--device-testing`, `--integration`, `--level`, `--quarantine-list`; output directory `twister-out/` with `twister.json`, `testplan.json`, `twister.xml`, `twister_report.xml`, `twister.log`, per-test `build.log` / `handler.log`; optional footprint report.
- Board metadata for the runner: `<board>.yaml` with `identifier`, `name`, `type` (`mcu`, `qemu`, `sim`, `native`, `unit`), `arch`, `toolchain`, `ram` (default 128 KB), `flash` (default 512 KB), `supported`, `testing:` (`default`, `ignore_tags`, `only_tags`, `timeout_multiplier`) [V D8].

### 2.9 LLEXT (linkable loadable extensions)

#### 2.9.1 What it is

- An extension is a precompiled ELF file that is verified, loaded and linked against the main image at run time, can be inspected, and can be unloaded. Architecture support is needed; available on RISC-V, ARM, ARM64, ARC, x86, Xtensa [V D7a].
- Code: `subsys/llext/` + `include/zephyr/llext/`; relocation code per architecture in `arch/<arch>/core/elf.c`. Source file sizes in bytes on main: `llext_load.c` 33388, `llext_mem.c` 22634, `llext_link.c` 21101, `llext.c` 8893, `llext_export.c` 7743, `shell.c` 8564, `llext_experimental.c` 5413, `llext_memblk.c` 4065, `llext_handlers.c` 2464, `fs_loader.c` 1855, `semihost_loader.c` 1644, `buf_loader.c` 1158 [V L6]. (Source sizes, not object sizes; object sizes were not measured.)
- Limits and defaults: extension name at most 15 characters (`LLEXT_MAX_NAME_LEN`), at most 8 dependencies on other extensions (`LLEXT_MAX_DEPENDENCIES`), default heap 8 KB (`CONFIG_LLEXT_HEAP_SIZE`, larger defaults only with MMU), shell load buffer 8192 bytes [V D7e, F10].

#### 2.9.2 How symbols are exported

Data types (`include/zephyr/llext/symbol.h`) [V F10]:

| Type | Layout | Use |
|---|---|---|
| `struct llext_const_symbol` | a union of `const char *name` and `uintptr_t slid`, then `const void *addr`; a build assertion fixes the size at two pointers | one entry of the built-in export table (ROM) |
| `struct llext_symbol` | `const char *name; void *addr;` | entry of an extension's run-time tables |
| `struct llext_symtable` | `size_t sym_cnt; struct llext_symbol *syms;` | an extension's table |

Macros [V F10, D7b]:

| Macro | Effect |
|---|---|
| `EXPORT_SYMBOL(x)` | `EXPORT_SYMBOL_NAMED(x, x)`, group `UNASSIGNED`. |
| `EXPORT_SYMBOL_NAMED(ident, name)` | Export `ident` under another name. |
| `EXPORT_GROUP_SYMBOL(group, x)`, `EXPORT_GROUP_SYMBOL_NAMED(group, ident, name)` | Export in a named group. A group is compiled in only if `CONFIG_LLEXT_EXPORT_SYMBOL_GROUP_<GROUP>` is set. Built-in groups: `UNASSIGNED`, `SYSCALL`, `LIBC`, `DEVICE` (+ `DEVICE_API`). |
| `LL_EXTENSION_SYMBOL(x)`, `LL_EXTENSION_SYMBOL_NAMED` | Inside an extension: export a symbol of the extension. |

What the macro becomes depends on the build [V F10, F11]:

| Build | Result |
|---|---|
| Main image, `CONFIG_LLEXT` off | Nothing. Zero cost. |
| Main image, `CONFIG_LLEXT` on, by name | An iterable-section entry `{ .name = "<name>", .addr = &ident }` named `__llext_sym_<name>`. The linker fragment `common-rom-misc.ld` places all of them in ROM with `ITERABLE_SECTION_ROM(llext_const_symbol, ...)`; the output section is called `llext_const_symbol_area`. The name string is ordinary rodata. |
| Main image, group disabled | No table entry and no reference to the symbol (so the linker may still discard the function); the name and group are recorded in two sections that are not loaded (`llext_discarded_exports_table`, `llext_discarded_exports_strtab`) and a build step reports them. |
| Main image, SLID option on | Same entry, but the name string is placed in a separate section `llext_exports_strtab` (see 2.9.3). |
| Extension build (`LL_EXTENSION_BUILD` defined) | A static const entry in section `.exported_sym`; the loader turns that section into the extension's export table. |

Further facts:

- Iterable sections [V F8, D13]: an entry is a variable placed in a section named after the struct type and the variable; the linker script collects them between `_<type>_list_start` and `_<type>_list_end`, sorted by section name; code walks them with `STRUCT_SECTION_FOREACH(type, it)` or counts them with `STRUCT_SECTION_COUNT`.
- Besides in-source macros Zephyr also generates export files: `syscall_exports_llext.c` (from `gen_syscalls.py --syscall-exports-llext`) and `device_api_exports_llext.c` (from `gen_iter_sections.py --llext-output`) [V F13]. `llext_export.c` exports the C library group by hand: `strcpy strncpy strlen strcmp strncmp memcmp memcpy memset memmove strtoul sprintf`, and on 32-bit ARM (not Cortex-R) the EABI helpers `__aeabi_memcpy/memmove/memset/memclr` with their `4` and `8` variants, because compilers emit calls to them [V F10].
- `CONFIG_LLEXT` selects `KERNEL_WHOLE_ARCHIVE` (the kernel library is linked whole) [V F10].
- Lookup by name at run time: `llext_find_sym(NULL, name)` checks once whether the table is ordered by `strcmp`; if yes it uses binary search, otherwise a linear scan with `strcmp` [V F10].

#### 2.9.3 SLID: hashes in place of names [V D7b, F10, F11, F12, F13]

- Option `CONFIG_LLEXT_EXPORT_BUILTINS_BY_SLID` (bool, default off). SLID = Symbol Link Identifier.
- Definition: SLID = the first N bytes of SHA-256(symbol name as UTF-8), read as a big-endian unsigned integer, N = pointer size (4 or 8). The 32-bit SLID equals the top 32 bits of the 64-bit SLID of the same name. Computed only on the build host (`scripts/build/llext_slidlib.py`, `generate_slid(name, size)`).
- Main image:
  1. Compile: the name string goes to section `llext_exports_strtab`; the table entry's first field points at it.
  2. Link: `llext-sections.ld` declares `llext_exports_strtab` as an `INFO` (not loaded) output section at address 0, so a string's address equals its offset in the section. The strings never reach the binary.
  3. First post-link command: `llext_prepare_exptab.py --elf-file <zephyr.elf> --slid-listing slid_listing.txt`. It reads `llext_const_symbol_area` (entries of two pointers: 8 bytes on ELF32, 16 on ELF64) and the string section; computes each SLID; identical duplicates (same name and address) only warn; a COLLISION (same SLID, different name or address) is an error and the build fails after all collisions are reported; then it overwrites the name field of every entry with the SLID, sorts the entries by ascending SLID, and marks the section as prepared (a second run changes nothing).
- Extension: last packaging step `llext_inject_slids.py --elf-file <ext>`. For every imported symbol (global binding, no type, undefined section) in `.symtab` (relocatable file) or `.dynsym` (shared object) it writes the SLID into the symbol's `st_value` field (ELF32: symbol entry 0x10 bytes, `st_value` at offset 4, 4 bytes; ELF64: 0x18, 8, 8). A non-zero `st_value` before the write is an error. Names stay in the extension's string table.
- Run time: when resolving an undefined symbol, the linker code passes `st_value` (the SLID) in place of the name; the built-in table is searched by binary search comparing integers. A symbol not found there is then looked up by NAME among the exports of already loaded extensions.
- Stated benefits: much smaller table (no names), faster linking, names are not in the binary. Stated costs and limits: harder debugging; `llext_find_sym()` cannot find built-in symbols by name; every extension needs the post-processing step; the main image and all extensions must be built with the same setting (an extension built without it cannot be loaded into an image built with it); currently not compatible with the EDK.
- Size per export on a 32-bit target: 8 bytes with SLID; 8 bytes + name length + 1 without [P from the struct layout].
- Both scripts use the `pyelftools` package (`ELFFile`) [V F12].

#### 2.9.4 How extensions are built [V D7c, F13, F10]

- CMake API: `add_llext_target(<target> OUTPUT <file.llext> SOURCES <src...>)`; per-target `llext_compile_definitions/features/options`, `llext_include_directories`, `llext_link_options`; `add_llext_command(TARGET <t> PRE_BUILD|POST_BUILD|POST_PKG COMMAND ...)`.
- Flags = the main build's interface compile options, minus the architecture's `LLEXT_REMOVE_FLAGS` (regular expressions, whole-word), plus `LLEXT_APPEND_FLAGS`; the definition `LL_EXTENSION_BUILD` is added.

| | Removed | Appended | Reason given |
|---|---|---|---|
| ARM, GCC | `-fno-pic -fno-pie -ffunction-sections -fdata-sections -Os` | `-mlong-calls -mthumb` | (flags not supported by the extension linker) |
| RISC-V, GCC | `-fno-pic -fno-pie -ffunction-sections -fdata-sections -g.* -Os` | `-mabi=... -march=... -mcmodel=... -mno-relax`, and `-msmall-data-limit=0` (not with clang + PIC) | `-mno-relax`: avoid `R_RISCV_ALIGN`, which the loader rejects; small-data limit 0: no `.sbss`/`.sdata`, because only one no-bits section is supported |

- Three file kinds, chosen by option [V F10]: single object (`CONFIG_LLEXT_TYPE_ELF_OBJECT`, one compiler run, one source file only; default on ARM and ARM64; not available on RISC-V), relocatable (`..._ELF_RELOCATABLE`, partial link of several objects; default on RISC-V), shared library (`..._ELF_SHAREDLIB`, `-shared -nostdlib -nodefaultlibs -nostartfiles`, position independent; default on Xtensa; elsewhere needs architecture + toolchain support and no user mode; the configuration page says Thumb-1 is not supported for it).
- Packaging: strip unneeded symbols and remove `.xt.*`, `.xtensa.info`, `.ARM.exidx*`, `.rel.ARM.exidx*`, `.ARM.extab*`, `.rel.ARM.extab*`; then the SLID injection if enabled (must be last).
- EDK (`west build -t llext-edk`): an archive with headers and flag files (`cmake.cflags`, `Makefile.cflags`, variables `LLEXT_CFLAGS`, `LLEXT_BASE_CFLAGS`, ...) so that extensions can be built without the Zephyr tree.

#### 2.9.5 How an extension is loaded [V D7d, D7e, F10]

- Input through a loader object: memory buffer (temporary, persistent or writable storage), file, or semihosting. `llext_load(loader, name, &ext, params)`; then `llext_bringup(ext)` (runs `.preinit_array`, `.init_array`), `llext_call_fn(ext, "fn")` or `llext_find_sym(&ext->exp_tab, "name")`, `llext_teardown(ext)` (`.fini_array`), `llext_unload(&ext)`. Loading the same name again only increments a use count.
- Pipeline in `do_llext_load()`: check the ELF header (magic, byte order, 32/64-bit class, machine, type relocatable or shared); read section headers; find symbol table, its string table and the section name table; copy strings; map sections to regions; reserve veneers; copy regions; (some configurations) build a table of all global symbols; link; build the export table from `.exported_sym`; finalise memory; free temporary data.
- Regions (`enum llext_mem`): TEXT, DATA, RODATA, (VENEER), BSS, EXPORT, SYMTAB, STRTAB, SHSTRTAB, PREINIT, INIT, FINI, (RODATA_NO_RELOC). Sections are classified by type and flags (no-bits -> BSS; program bits + executable -> TEXT; + writable -> DATA; other program bits -> RODATA) and merged per kind into one bounding region. Errors: a second no-bits section (`-ENOTSUP`), overlapping regions, mixed flags, bad alignment (`-ENOEXEC`).
- Memory savers: `CONFIG_LLEXT_STORAGE_WRITABLE` (use the sections in place inside a writable ELF buffer; linking modifies the buffer), `CONFIG_LLEXT_RODATA_NO_RELOC` (read-only data without relocations stays in flash), load parameter `pre_located` (the application has placed the file at its link addresses; no allocation or copy).
- Linking (`llext_link.c`): walk every relocation section; `SHT_RELA` on ARM is refused (`-ENOTSUP`); for each entry call `arch_elf_relocate(ldr, ext, rel, shdr)` (the weak default returns `-ENOTSUP`). Undefined symbol resolution order: built-in table (by name or SLID), then exports of loaded extensions (adds a dependency and increments that extension's use count); not found -> `-ENODATA`, except weak symbols in shared objects (stay NULL).
- The documentation's troubleshooting section lists wrong symbol addresses, wrong constants and hard faults as typical symptoms and notes that results of a failed link are hard to predict because linking modifies code [V D7d].

#### 2.9.6 Relocation per architecture

Source for every number in this subsection: Zephyr `arch/arm/core/elf.c`, `arch/riscv/core/elf.c`, `include/zephyr/arch/riscv/elf.h`, `include/zephyr/llext/elf.h` on main [V F14, F10]. The defining documents (Arm ELF ABI, RISC-V psABI, ELF specification) were not fetched.

ARM: the addend is read from the place being patched (REL style).

| Relocation (number) | Handling in Zephyr |
|---|---|
| `R_ARM_NONE` (0) | nothing |
| `R_ARM_ABS32` (2), `R_ARM_TARGET1` (38), `R_ARM_TLS_LE32` (108) | word += symbol address |
| `R_ARM_REL32` (3) | word += symbol address - place |
| `R_ARM_PREL31` (42) | 31-bit place-relative; range +/-0x40000000 |
| `R_ARM_PC24` (1), `R_ARM_CALL` (28), `R_ARM_JUMP24` (29) | ARM-state branches; range +/-32 MiB |
| `R_ARM_V4BX` (40) | mask fix |
| `R_ARM_MOVW_ABS_NC` (43), `R_ARM_MOVT_ABS` (44), `R_ARM_MOVW_PREL_NC` (45), `R_ARM_MOVT_PREL` (46) | ARM-state 16-bit immediate pairs |
| `R_ARM_THM_CALL` (10), `R_ARM_THM_JUMP24` (30) | Thumb BL / B.W; offset must be strictly inside (-0x01000000, +0x01000000), i.e. +/-16 MiB; otherwise error or veneer |
| `R_ARM_THM_MOVW_ABS_NC` (47), `R_ARM_THM_MOVT_ABS` (48), `R_ARM_THM_MOVW_PREL_NC` (49), `R_ARM_THM_MOVT_PREL` (50) | Thumb-2 16-bit immediate pairs |
| `R_ARM_RELATIVE` (23) | word += load bias (shared objects) |
| `R_ARM_GLOB_DAT` (21), `R_ARM_JUMP_SLOT` (22) | word = symbol address |
| `R_ARM_COPY` (20), `R_ARM_ALU_PC_G0_NC` (57), `R_ARM_ALU_PC_G1_NC` (59), `R_ARM_LDR_PC_G2` (63) | defined but not handled (error "unknown relocation") |

Thumb BL / B.W fields as implemented: first halfword S = bit 10, imm10 = bits 9:0; second halfword J1 = bit 13, J2 = bit 11, imm11 = bits 10:0; I1 = NOT(J1 XOR S), I2 = NOT(J2 XOR S); offset = sign-extended S:I1:I2:imm10:imm11:0. Thumb-2 MOVW/MOVT immediate = imm4 (first halfword bits 3:0) : i (first halfword bit 10) : imm3 (second halfword bits 14:12) : imm8 (second halfword bits 7:0).

Veneers (`CONFIG_LLEXT_VENEERS`, available on both Cortex-M variants): one slot is reserved per `R_ARM_THM_CALL` / `R_ARM_THM_JUMP24` relocation when loading starts; a slot is reused for the same target. Slot = 8 bytes on ARMv7-M / ARMv8-M Mainline (halfwords 0xF8DF 0xF000 = load PC from the following word, then the 32-bit target) and 16 bytes on ARMv6-M / ARMv8-M Baseline (halfwords 0xB410 push r4, 0x4C02 load r4 from the literal, 0x46A4 move to ip, 0xBC10 pop r4, 0x4760 branch to ip, 0xBF00 no-op, then the target). A comment in the file says external symbols are always outside the Thumb-2 branch range when the extension sits in SRAM, so every such relocation needs a stub.

RISC-V: explicit addends (RELA).

| Relocation (number) | Handling in Zephyr |
|---|---|
| `R_RISCV_NONE` (0), `R_RISCV_RELAX` (51) | nothing |
| `R_RISCV_32` (1), `R_RISCV_64` (2) | absolute S + A |
| `R_RISCV_RELATIVE` (3), `R_RISCV_JUMP_SLOT` (5) | load bias + A; symbol address |
| `R_RISCV_BRANCH` (16), `R_RISCV_JAL` (17) | B-type / J-type immediate, range checked |
| `R_RISCV_CALL` (18), `R_RISCV_CALL_PLT` (19) | `auipc` + `jalr` pair, range checked |
| `R_RISCV_PCREL_HI20` (23) | U-type part of S + A - P |
| `R_RISCV_PCREL_LO12_I` (24), `R_RISCV_PCREL_LO12_S` (25) | low part; the loader must FIND the matching `PCREL_HI20` relocation (search wraps around); none found -> error |
| `R_RISCV_HI20` (26), `R_RISCV_LO12_I` (27), `R_RISCV_LO12_S` (28) | absolute high/low parts |
| `R_RISCV_ADD8/16/32/64` (33-36), `R_RISCV_SUB8/16/32/64` (37-40), `R_RISCV_SUB6` (52), `R_RISCV_SET6/8/16/32` (53-56) | arithmetic on the stored value |
| `R_RISCV_32_PCREL` (57), `R_RISCV_PLT32` (59) | 32-bit place-relative |
| `R_RISCV_RVC_BRANCH` (44), `R_RISCV_RVC_JUMP` (45) | compressed branch / jump, range checked |
| `R_RISCV_ALIGN` (43) | NOT supported: error |
| `R_RISCV_GOT_HI20` (20), TLS types (6-12, 21, 22, 29-32, 62-65) | not handled |

ELF constants from Zephyr's `llext/elf.h`: file types relocatable 1, executable 2, shared 3; section types program bits 1, symbol table 2, string table 3, RELA 4, no-bits 8, REL 9, dynamic symbols 0xB, init array 0xE, fini array 0xF, preinit array 0x10; section flags write 1, alloc 2, exec 4, TLS 0x400; symbol types none 0, object 1, function 2, section 3; bindings local 0, global 1, weak 2; section indices undefined 0, absolute 0xfff1, common 0xfff2; machines ARM 40, RISC-V 243; ELF32 relocation info: symbol = info >> 8, type = info & 0xff.

#### 2.9.7 What this means for a 16 KB ROM / 128 KB code RAM target [P, based on the facts above]

- LLEXT keeps the whole ELF machinery on the target (section headers, symbol and string tables, relocation decoding per type, region allocator). kw-rtos already does that work on the build host and ships a compact file (`tools/kwmod.py`, format in `include/kw/kw_module.h`) [L]. Keeping host-side conversion is the right choice for size; LLEXT is the reference for the export table and for the relocation rules, not for the loader.
- The SLID table is exactly the "hash + address, sorted, binary search, names never in the image, collisions fail the build" design. Zephyr's own two limits show what must be decided explicitly: (1) image and modules must agree on the scheme forever, (2) a hash of the name says nothing about a changed prototype.

### 2.10 Register access helpers

`include/zephyr/sys/sys_io.h` only documents the API; the bodies come from the architecture. The generic bodies are in `include/zephyr/arch/common/sys_io.h` and `sys_bitops.h` [V F8]. RISC-V includes the generic `sys_io.h` unless a SoC override option is set [V F7]. For Cortex-M the use of the generic files is inferred from the absence of an own `sys_io.h` under `include/zephyr/arch/arm/` outside `cortex_a_r/` [V L3 for the absence]; `arm/arch.h` was not read.

| Item | Definition | Evidence |
|---|---|---|
| Address types | `mm_reg_t` and `mem_addr_t` are `uintptr_t`; `io_port_t` is `uint32_t` (x86-style port I/O: `sys_in8/16/32`, `sys_out8/16/32`). | [V F8] |
| Read | `sys_read8/16/32/64(addr)`: one load through a volatile pointer of that width. Always-inline. | [V F8] |
| Write | `sys_write8/16/32/64(data, addr)`: one volatile store. NOTE the argument order: data first, address second. | [V F8] |
| Bit set / clear / test | `sys_set_bit(addr, bit)`, `sys_clear_bit(addr, bit)`, `sys_test_bit(addr, bit)`: 32-bit volatile read, OR / AND-NOT / AND with `1U << bit`, write back (test returns the masked value, not 0/1). Bit 0-31 only. | [V F8] |
| Mask set / clear | `sys_set_bits(addr, mask)`, `sys_clear_bits(addr, mask)`: 32-bit read-modify-write. | [V F8] |
| Test-and-set / clear | `sys_test_and_set_bit`, `sys_test_and_clear_bit`: a test followed by a separate set/clear. | [V F8] |
| Bit arrays | `sys_bitfield_set_bit/clear_bit/test_bit(addr, bit)`: word address = `addr + ((bit >> 5) << 2)`, bit = `bit & 0x1F` (32-bit steps to avoid alignment problems). | [V F8] |
| Atomicity | None of the bit helpers is atomic; they are plain read-modify-write sequences with no lock and no interrupt masking. | [V F8] |
| Override hook | RISC-V: with `CONFIG_RISCV_SOC_HAS_CUSTOM_SYS_IO` the accessors forward to SoC functions `z_soc_sys_read8..64` / `z_soc_sys_write8..64` and the generic header is not used. Cortex-A/R, ARM64, x86, Xtensa, ARC have their own `sys_io.h`. | [V F7, L3] |

Bit and field macros (`include/zephyr/sys/util_macro.h`) [V F8]:

| Macro | Meaning |
|---|---|
| `BIT(n)` | `1UL << n` (plain `1 << n` in assembly) |
| `BIT64(n)` | `1ULL << n` |
| `BIT_MASK(n)`, `BIT64_MASK(n)` | n low bits set |
| `GENMASK(h, l)`, `GENMASK64(h, l)` | bits l..h set, computed as `((1 << h) << 1) - (1 << l)` in unsigned long / unsigned long long |
| `LSB_GET(v)` | lowest set bit: `v & -v` |
| `FIELD_GET(mask, value)` | `(value & mask) / LSB_GET(mask)` |
| `FIELD_PREP(mask, value)` | `(value * LSB_GET(mask)) & mask` |
| `WRITE_BIT(var, bit, set)` | set or clear one bit of a variable |
| `IS_BIT_SET(value, bit)`, `IS_POWER_OF_TWO(x)`, `IS_BIT_MASK(m)`, `IS_SHIFTED_BIT_MASK(m, s)` | tests |
| `IS_ENABLED(x)`, `COND_CODE_1`, `COND_CODE_0`, `IF_ENABLED`, `LISTIFY`, `FOR_EACH` | configuration and list macros (the machinery behind the devicetree and Kconfig macro layers) |

`util.h` adds `BITS_PER_BYTE`, `BITS_PER_LONG`, `ARRAY_SIZE`, `CONTAINER_OF`, `ROUND_UP`, `ROUND_DOWN`, `DIV_ROUND_UP`, `MIN`, `MAX`, `CLAMP`, `KB`, `MB`, `GB`, `IS_ALIGNED`, `LOG2`, `NHPOT`, `WAIT_FOR` [V F8]. With a constant mask, `FIELD_GET` / `FIELD_PREP` reduce to a shift and a mask at compile time; with a mask that is not a compile-time constant they cost a multiply or a DIVIDE, which on Cortex-M0 is a library call [P].

Device MMIO (`include/zephyr/sys/device_mmio.h`) [V D5, F8]:

- Purpose: let one driver source work both when the register address is a link-time constant and when it must be mapped at run time (MMU, PCIe, external address translation). The run-time case stores the mapped address in RAM.
- The switch is `DEVICE_MMIO_IS_IN_RAM`, defined when `CONFIG_MMU`, `CONFIG_PCIE` or `CONFIG_EXTERNAL_ADDRESS_TRANSLATION` is set. Otherwise the ROM struct holds one `mm_reg_t addr`, `DEVICE_MMIO_RAM` and `DEVICE_MMIO_MAP()` expand to nothing, and `DEVICE_MMIO_GET(dev)` reads the address from the const config struct.
- Shapes: single region (`DEVICE_MMIO_ROM` first member of the config struct, `DEVICE_MMIO_RAM` first member of the data struct, `DEVICE_MMIO_ROM_INIT(node)`, `DEVICE_MMIO_MAP(dev, flags)`, `DEVICE_MMIO_GET(dev)`), named regions (`DEVICE_MMIO_NAMED_*`), and "top level" variables for code outside the device model such as timers and interrupt controllers (`DEVICE_MMIO_TOPLEVEL*`).
- For an MCU without MMU this whole layer is equal to "the base address is a const member of the config struct" [P].

CPU special registers are not part of `sys_io`: RISC-V CSRs are accessed with helper macros (calls `csr_read(mhartid)` and `csr_set(mseccfg, ...)` appear in the fetched code; the header `include/zephyr/arch/riscv/csr.h` exists but was not read, so the full macro set is [M]: read, write, set, clear), Cortex-M core registers with CMSIS-style intrinsics (`__get_BASEPRI()`, `__set_BASEPRI_MAX()`, `__get_PRIMASK()`, `__disable_irq()`, `__ISB()` appear in `asm_inline_gcc.h`) [V F5, F7, L3].

## 3. Recommendations for kw-rtos

Everything in this section is [P]. The orchestrator's design frame (`design/FRAME.md`, section 1) already proposes a tree; the recommendations below confirm it against the Zephyr evidence and name the places where the evidence suggests a change.

### 3.1 What to mirror and what not

Mirror (cheap, and it is what "like Zephyr" means to a reader who knows Zephyr):

1. The top-level skeleton `arch/ soc/ boards/ dts/ drivers/ subsys/ lib/ kernel/ include/ cmake/ scripts/ samples/ tests/ doc/`.
2. The architecture split of 2.3.1: `arch/<arch>/core/` (sources), `arch/<arch>/include/` (kernel-private headers), `include/kw/arch/<arch>/` (public inline headers), and ONE documented contract header.
3. One Cortex-M directory for ARMv6-M and ARMv7-M with two feature macros chosen from the CPU name (2.3.2), and the RISC-V file set `reset.S`, `isr.S`, `switch.S`, `thread.c`, `fatal.c`, `irq`, `pmp.c`, `smp.c` (2.3.3).
4. SoC picks the architecture's linker template and supplies the memory map; boards are mostly data (hardware description + configuration), board C code is optional (2.4).
5. `drivers/<class>/<prefix>_<ip>.c` + `include/kw/drivers/<class>.h` (2.5); host controller driver vs protocol subsystem split as in `drivers/sdhc` + `subsys/sd` (kw-rtos: `drivers/mmc` + `subsys/emmc`).
6. Export table as a sorted array of {hash, address} with names kept out of the image and collisions failing the build (2.9.3).
7. `sys_io`-style inline accessors and the `BIT` / `GENMASK` / `FIELD_*` helpers, with an override point for a simulated register bus (2.10).
8. Tests and samples as small directories with `CMakeLists.txt` + `src/main.c` (2.8).

Do not mirror (each exists in Zephyr for a need kw-rtos does not have, and each costs build complexity or bytes):

| Zephyr mechanism | Why not |
|---|---|
| Kconfig tree, `*_defconfig`, `Kconfig.soc`, `board.yml`, `soc.yml`, board qualifiers and revisions | CMake cache options + one generated config header replace them (the frame already says so). |
| Devicetree macro layer (`devicetree_generated.h`, `DT_*`, `LISTIFY` / `FOR_EACH` families) | Replaced by generated plain const structs. Avoid `COND_CODE_*` style macros entirely. |
| west, external `modules/`, `module.yml`, sysbuild, snippets | Single repository. |
| Generated ISR tables, system call generators, kernel object hash, three link passes | Static vector table per SoC; one link. |
| `struct device` run-time state, class API validation sections, init levels with 0-999 priorities | The frame's generated device table in probe order makes link-time sorting unnecessary. If a link-sorted init table is ever wanted, give priorities a fixed width so that sorting by section name is numeric. |
| Device MMIO RAM variant | No MMU, no PCIe. |
| On-target ELF loader | Host-side packer + compact module file (already the kw-rtos way). |
| Twister YAML | CTest (or a small runner script). |
| The new Cortex-M `arch_switch` implementation | Large, Mainline only, needs the ICI/IT fix-up. The PendSV handler that calls the scheduler (today's `PendSV_Handler` -> `kw_sched_swap(sp)`) already has the property SMP needs, provided the handle rule in 3.3 is kept. |

### 3.2 Directory tree (one line per directory)

```
kw-rtos/
  CMakeLists.txt          top of the build: board -> SoC -> CPU -> arch, then add the directories below
  cmake/                  build helpers only, no sources
    toolchain/            one toolchain file per compiler/arch (arm-none-eabi, riscv, host)
    modules/              kw_* CMake functions: library helpers, config header, linker script, size budget, module build
  arch/                   everything that knows CPU registers or assembly
    common/               code shared by ports: software lock, synclock glue, generic ISR table
    arm/
      core/               ARM files not tied to one profile: module relocation rules, fatal error glue
      core/cortex_m/      reset.S, vector_table.S, switch (PendSV) for v6-M and v7-M, thread.c, fault.c, irq.c, cpu_idle.c, mpu.c, fpu.c, cache.c, prep_c.c
      include/            kernel-private headers (kernel_arch_func.h, offsets)
      linker/             linker script templates: firmware, bl0, bl1, module
    riscv/
      core/               reset.S, isr.S, switch.S, thread.c, fatal.c, irq.c, cpu_idle.c, pmp.c, smp.c, ipi_clint.c, module relocation rules
      include/            kernel-private headers
      linker/             linker script templates
    sim/                  host "architecture" (pthreads) and the simulated register bus
  soc/<vendor>/<soc>/     soc.h (placeholder addresses marked TEMPORARY), soc.cmake (CPU kind, memory map), early hooks, core id / IPI / secondary start, lock backend choice, vector list
  boards/<vendor>/<board>/ board.cmake (which SoC, memory sizes, budgets), board.dts, optional board.c for pins; boards/native/sim for host tests
  dts/                    shared .dtsi files and binding descriptions read by the generator
    bindings/             one small data file per compatible
  include/kw/             all public headers, included as <kw/...>
    arch/                 arch_interface.h (the contract) and per-arch public inlines: arch/arm/, arch/riscv/, arch/sim/
    drivers/              one API header per driver class: clock.h, dma.h, mmc_host.h, i2c.h, spi.h, uart.h, spmi.h, timer.h, wdt.h, flash.h
    sys/                  util.h (BIT, GENMASK, FIELD_*), reg.h (register access), atomic.h, list, ring, crc, export.h
    posix/                the small POSIX header set seen by user modules
  kernel/                 arch-independent kernel: scheduler, threads, timeouts, sync objects, IPC, SMP, work queue, fault policy
    include/              kernel-private headers (today's kw_internal.h)
  lib/
    libc/                 minimal freestanding C library pieces
    utils/                crc, hash, ring buffer, printf core, heap
    posix/                fd table and POSIX-named wrappers
  drivers/<class>/        clock/ dma/ mmc/ i2c/ spi/ flash/ serial/ spmi/ timer/ watchdog/ hwlock/ block/ interrupt_controller/
  subsys/
    emmc/                 eMMC protocol core and partitions
    module/               module loader, export table lookup
    fs/                   littlefs glue
    shell/                micro shell
    fw/                   event framework (actors, publish/subscribe)
    boot/                 firmware-side update API
  boot/
    common/               image header and slot selection, the same source for BL0 and BL1
    bl0/                  ROM code, 16 KB budget, own linker script and size check
    bl1/                  second stage
  samples/                smp_demo, modhost, modules/ (driver and user-executable examples)
  tests/                  kernel/ drivers/<class>/ subsys/<name>/ lib/ boot/ modules/, register models, emulator tests
  scripts/                python tools: dts generator, module packer, export table generator, image tool, size check
  third_party/            littlefs (vendored, unchanged)
  doc/                    design and progress documents
```

Notes on choices:

- `third_party/`, not `modules/`: in Zephyr `modules/` means glue for external projects [V D11]; in kw-rtos "module" means a loadable image. Using the Zephyr name here would mislead.
- `boot/` has no Zephyr counterpart in the tree (2.2). It is a justified addition; in Zephyr terms BL0 and BL1 are separate applications built from the same tree.
- `lib/posix` matches Zephyr up to 4.2; current Zephyr uses `subsys/portability/posix` (2.1). Either is defensible; `lib/posix` is shorter and the layer is a library. Do not "correct" it later on the basis of one of the two layouts.
- `arch/sim` corresponds to Zephyr's `arch/posix` + `soc/native` + `boards/native` [V L2, L8]. The name `sim` avoids confusion with the POSIX library.
- `arch/arm/core/cortex_m/` keeps the Zephyr depth. A flatter `arch/arm/cortex_m/` saves one level and loses nothing technically; the deeper form is recommended only because it is what Zephyr readers expect and it leaves `core/` for profile-neutral files.
- The user requirement "the kernel has a directory per CPU architecture" is met by top-level `arch/<arch>/`, which Zephyr itself describes as the architecture-specific kernel code [V D1]. If the owner meant `kernel/arch/<arch>/` literally, that is a rename only.

Suggested change to the frame: the frame puts "core id, IPI, secondary start" into board glue C. In Zephyr's model the CPU clusters and cores belong to the SoC description and boards inherit SoC support (2.4). How cores are wired (core id register, IPI, release from reset, lock IP) is a property of the chip, the same for every board with that chip. Recommended home: `soc/<vendor>/<soc>/`, reached from the arch layer through a few hook functions (3.3). Cost of following the frame as written: duplicated code as soon as two boards share one SoC.

### 3.3 Architecture contract for kw-rtos

Current interface (`port/<arch>/kw_port.h`, `kw_board.h`, list in `kernel/kw_internal.h`) [L] against the Zephyr names [V F1, F2, F9]:

| kw-rtos today | Zephyr counterpart | Remark for the rename to `kw_arch_*` |
|---|---|---|
| `kw_port_irq_save()` / `kw_port_irq_restore(key)` | `arch_irq_lock()` / `arch_irq_unlock(key)` | Public inline header. Key semantics per variant as in 2.3.6. Today's ARM port adds an ISB after raising BASEPRI and after restoring; Zephyr uses none except for one erratum. |
| `kw_port_core_id()` -> `kw_board_core_id()` | `arch_curr_cpu()` / `arch_proc_id()` | Arch inline calling a SoC hook; RISC-V can read a CSR. Valid only with interrupts masked (thread migration), same rule as Zephyr's RISC-V `arch_is_in_isr()`. |
| `kw_port_in_isr()` | `arch_is_in_isr()` | Cortex-M: IPSR != 0. RISC-V: per-CPU nesting counter read with interrupts masked. |
| `kw_port_pend_switch()` + `PendSV_Handler` -> `kw_sched_swap(sp)` | PendSV path of `arch_swap`; `z_get_next_switch_handle()` at interrupt exit | Keep `kw_sched_swap(sp)` as the single kernel entry of the switch code. RISC-V: request flag checked at trap exit (and an `ecall` or software interrupt to force a trap from thread context). |
| `kw_port_stack_init(t, top)` | `arch_new_thread()` | Same frame as Zephyr's non-switch variant on Cortex-M. |
| `kw_port_start(idle)` | `arch_switch_to_main_thread()` | |
| `kw_port_ipi(core)` -> `kw_board_ipi_send(core)` | `arch_sched_directed_ipi(bitmap)`, `arch_sched_broadcast_ipi()` | A bitmap argument lets one call interrupt several cores. Reasons stay in a per-core memory word, as today and as in Zephyr's CLINT code. |
| (reset code in the example board) | `arch_cpu_start(cpu, stack, size, fn, arg)` | Give it a named function; SoC hook underneath. Zephyr starts one CPU at a time and uses a "ready" handshake plus a common "go" flag. |
| `kw_port_cpu_relax()` | `arch_spin_relax()` | |
| `kw_port_idle()` | `arch_cpu_idle()` / `arch_cpu_atomic_idle(key)` | The atomic form closes the race between "nothing to run" and "sleep". |
| `kw_port_busy_wait(usec)` | `arch_busy_wait()` | |
| `kw_port_cycles_local()` | `arch_k_cycle_get_32()` -> timer driver | Belongs to the timer driver class. |
| `kw_port_clock_ticks()`, `kw_port_alarm_set()` -> `kw_board_clock_cycles()`, `kw_board_alarm_set()` | `sys_clock_elapsed()`, `sys_clock_set_timeout()`, `sys_clock_announce()` | Same idea: a small system timer contract implemented in `drivers/timer/`. |
| `KW_PORT_SWITCH_HOOK(next)` (MPU guard) | MPU reprogramming inside the switch path | |
| `kw_port_fault()` -> `kw_fault_handle()` | arch fault handler -> `z_fatal_error()` -> `k_sys_fatal_error()` | |
| `SysTick_Handler` -> `kw_tick_isr()` | timer driver ISR -> `sys_clock_announce()` | Move to `drivers/timer/`. |
| `__atomic_*` builtins used directly in kernel, fw, sync, smp sources | `atomic_*` API with builtin / arch / C back ends | See the rule below. |

Rules taken from the Zephyr evidence:

1. The handle rule: a thread that is being switched out must not become runnable on another core until its context is completely saved, and the "saved" indication needs a barrier before it is published (2.3.5). Whatever replaces `kw_port_pend_switch` on each architecture has to state where that point is. Today's ARM port has the right order: `PendSV_Handler` stores r4-r11 on the thread stack first, then calls `kw_sched_swap(sp)`, and afterwards pushes only on the handler stack [L, `port/armv7m/kw_port.c`]. What `kw_sched_swap()` does with locks and memory ordering was not analysed in this research; a RISC-V port must be written to the same order.
2. Zephyr's generic C atomics cannot be combined with SMP (2.3.8). For Cortex-M0 multi-core and for RISC-V without the A extension, the lowest primitive must be the lock from the SoC or the software algorithm; atomics and spinlocks are built on that. The frame's section 2 already takes this direction; the Zephyr finding confirms it is necessary, not optional.
3. Zephyr refuses to build its PRIMASK interrupt lock for multi-CPU Cortex-M0/M0+ without SoC support (2.3.6). Keep an explicit build-time error for "more than one core, no lock back end".
4. Feature macros instead of CPU names in sources: `KW_ARCH_ARM_V6M` / `KW_ARCH_ARM_V7M`, `KW_ARCH_HAS_BASEPRI`, `KW_ARCH_HAS_VTOR`, `KW_ARCH_HAS_FPU`, set in one place from the CPU kind (Zephyr pattern, 2.3.2).
5. SoC hook set worth copying by name and call point: early reset (no stack), reset, per-core init, late init (2.3.6). Each is an empty inline when the SoC does not define it.
6. Cortex-M0 has no VTOR [M]. Zephyr handles cores without VTOR with a table copy to address 0 or a software relay [V, 2.3.6]. With ROM at the vector base a copy is impossible, so only the relay (or a SoC remap) works; the relay stubs are part of the BL0 size budget.

### 3.4 Exported symbols and modules

Facts to build on: Zephyr SLID (2.9.3), Zephyr's per-architecture module flags and relocation handling (2.9.4, 2.9.6), and the measurements in `understand/modules.md`.

1. Table format: sorted array of {32-bit id, address}, 8 bytes per export, binary search. Names only in build artefacts (a listing file like Zephyr's `slid_listing.txt` is useful for debugging).
2. How to produce it. Two Zephyr-style options:
   - in-source macro + non-loaded string section + post-link script that patches and sorts the ELF section (SLID way). Needs ELF section rewriting in a Python tool; Zephyr uses `pyelftools`, which the build machine does not have (frame, section 0), so it would have to be written with `struct`.
   - generated C file from an explicit export list (Zephyr does this for system calls and device APIs). The generator computes ids, checks collisions, and writes the entries already sorted, because an id depends only on the name and tag, not on addresses. No post-link step, no ELF patching.
   The second is simpler and matches the frame's "explicit export list". A marker macro in the source can still exist for documentation, checked by the generator against the list.
3. Id function: host-only (the target never hashes), so a strong hash is free: SHA-256 truncated to 32 bits as in Zephyr, or CRC-32. If any target code must look a symbol up by a run-time string, the function must be cheap on the target (CRC-32 is already in the loader). Decide this once; changing it later invalidates every existing module (Zephyr: image and extensions must use the same setting).
4. Collisions: fail the firmware build (Zephyr behaviour). Additionally the module packer should check every import against the export list it was built against: a misspelled import is otherwise detected only on the device, and a 32-bit id of an unknown name matches some other export with probability about N / 2^32 per symbol (N = number of exports; about 7e-8 for N = 300) [P arithmetic].
5. Signature changes: Zephyr's SLID covers the name only. The frame's "name + ABI tag" closes that gap; it is a deliberate difference from Zephyr.
6. Groups: Zephyr's export groups (2.9.2) are a cheap way to keep the table small: per-group build options (kernel core, sync objects, libc subset, POSIX, each driver class).
7. Garbage collection: with a `KEEP` on the export section, exported functions survive `--gc-sections` and everything else unused can go. Zephyr instead links the kernel library whole when LLEXT is on (2.9.2), which costs size; do not copy that.
8. Compiler helpers: Zephyr exports the EABI memory helpers because compilers call them implicitly (2.9.2). The export list needs the same care (`memcpy`, `memset`, `__aeabi_*` division and memory helpers).
9. Relocation scope for the packer, per CPU kind:
   - Cortex-M with literal-pool addressing: `R_ARM_ABS32` is the main case. Zephyr also handles `R_ARM_TARGET1` and `R_ARM_REL32` as simple word patches and `R_ARM_PREL31`; in which sections a compiler emits them (init/fini arrays, unwind index tables) is [M], so the packer should reject, not ignore, any type it does not implement. Direct `R_ARM_THM_CALL` / `R_ARM_THM_JUMP24` to a firmware symbol reach only +/-16 MiB; Zephyr answers with `-mlong-calls` by default and veneers as an option (8 bytes per target on v7-M, 16 on v6-M). The frame's per-import veneers are the same idea done by the packer.
   - Thumb-2 `MOVW`/`MOVT` relocations (47-50) appear if literal pools are not forced; they need two patches per reference. Whether ARMv6-M code can contain them at all: [M] no (not available in ARMv6-M); not verified here.
   - RISC-V: build modules with `-mno-relax` and `-msmall-data-limit=0` (Zephyr's reasons apply to any simple loader: no `R_RISCV_ALIGN`, one zero-initialised section). Relocations carry explicit addends; `PCREL_LO12` refers to the `PCREL_HI20` at the address it names, which the packer must pair. Resolving all of this on the host and shipping only "add base" and "import" fix-ups keeps the target loader architecture-neutral.
10. Module build flags differ from firmware flags (Zephyr removes `-ffunction-sections -fdata-sections -Os` and PIC-disabling flags and appends architecture flags). Keep one CMake function for module builds (`kw_add_module(...)`), not ad-hoc flags per sample.

### 3.5 Register access library

1. Keep Zephyr's shape: always-inline, one volatile access per call, address type `uintptr_t`. Decide the argument order once and document it at the top of the header; Zephyr uses (data, address).
2. Zephyr's bit helpers are not atomic and are 32-bit only (2.10). On SMP, a read-modify-write of a register shared between cores or with an ISR needs a lock or interrupt masking; say so in the header and offer one `update(addr, mask, value)` primitive so that the pattern is visible and can be audited.
3. Provide `BIT`, `GENMASK`, `FIELD_GET`, `FIELD_PREP` with Zephyr's meaning (2.10); require constant masks (a non-constant mask costs a multiply or a divide; on Cortex-M0 a divide is a library call).
4. Override point: Zephyr's RISC-V header shows the pattern for routing every access through SoC functions. The same switch (a build option that replaces the inline bodies with calls into a register bus) gives the host simulation without touching driver sources. Cost on real targets: none when the option is off.
5. No `DEVICE_MMIO`-like layer: the base address is a const member of the generated config struct.
6. CPU special registers (PRIMASK, BASEPRI, CONTROL, CSRs) get their own accessors in `include/kw/arch/<arch>/`, as in Zephyr (CMSIS-style intrinsics for Cortex-M, `csr_read` / `csr_write` / `csr_set` / `csr_clear` for RISC-V).

### 3.6 Build layout hints

- One library target per directory with "add this source if the option is on" helpers (Zephyr idiom, 2.7); the option set is CMake cache variables that are written to one generated header (Zephyr's `autoconf.h` idea without Kconfig).
- Directory order as in Zephyr's top-level file: arch, lib, soc, boards, subsys, drivers, kernel.
- The SoC states which linker template to use (Zephyr `SOC_LINKER_SCRIPT`); other directories contribute fragments at named places (vector table, export table, init table) through one helper, so that no directory edits another directory's script.
- Struct offsets for assembly: Zephyr generates a header from an `offsets.c` (2.3.1). A hand-written header with build-time assertions is smaller tooling for the few offsets a context switch needs.

### 3.7 Mapping of today's files to the tree

| Today [L] | Proposed place |
|---|---|
| `include/kw/*.h` | `include/kw/` (kernel API unchanged), new subdirectories `arch/`, `drivers/`, `sys/`, `posix/` |
| `kernel/*.c`, `kernel/kw_internal.h` | `kernel/`, `kernel/include/` |
| `port/armv7m/kw_port.c`, `kw_port.h` | `arch/arm/core/cortex_m/` (switch, thread frame, faults, idle, MPU guard), `include/kw/arch/arm/` (interrupt lock inlines), `drivers/timer/` (SysTick) |
| `port/armv7m/kw_board.h` | SoC hook declarations in `include/kw/arch/` + implementation in `soc/` |
| `port/sim/` | `arch/sim/`, `boards/native/sim/` |
| `mod/kw_module.c`, `include/kw/kw_module.h` | `subsys/module/` |
| `tools/kwmod.py`, `tools/kwmod.ld` | `scripts/`, `arch/<arch>/linker/` |
| `fw/kw_fw.c`, `fw/kw_work.c` | `subsys/fw/`, `kernel/` (work queue) |
| `fs/kw_fs.c`, `fs/kw_fs_shell.c` (incl. SPI NOR code) | `subsys/fs/`, `drivers/flash/` |
| `shell/kw_shell.c` | `subsys/shell/` |
| `examples/smp_demo`, `examples/modhost`, `examples/modules` | `samples/`; `board_stub.c` and `link.ld` split into `soc/` and `arch/<arch>/linker/` |
| `tests/*.c`, `tests/emu_modules.py` | `tests/<area>/` |
| `third_party/littlefs` | unchanged |
| `Makefile` | `CMakeLists.txt` + `cmake/` |

## 4. Open questions / unverified items

Unverified facts (do not rely on them without checking):

1. Every [V] item came through an extraction tool, not raw file bytes; long files may have been summarised imperfectly. Re-read the named file before copying a prototype, constant or section name.
2. Roles of files that were not fetched (marked "inferred" in 2.3.2, all of 2.3.3 except `reset.S`, `isr.S`, `switch.S`, `smp.c`, `ipi_clint.c`, `elf.c`) are inferred from their names.
3. The kernel-side body of the `USE_SWITCH` swap and the wait loop for an incoming thread's handle were not read (`kernel/sched.c`, `kswap.h` body). The name `z_sched_switch_spin()` comes from a comment in RISC-V `switch.S`.
4. In `arch/riscv/core/reset.S` the extraction says a waiting secondary hart first writes -1 to `riscv_cpu_wake_flag` and 0 to `riscv_cpu_boot_flag`; this detail was not cross-checked.
5. When `arch_sched_ipi()` was replaced by the broadcast/directed pair: [M] (around 3.7 / 4.0), not checked.
6. Meaning of the top-level `snippets/` and `submanifests/` directories: [M].
7. The `boards/` listing was truncated after 130 vendor directories; the total is unknown.
8. Whether any out-of-tree or planned Zephyr port supports SMP on Cortex-M: unknown. In-tree absence is concluded from the file listing and the two Kconfig files only.
9. Path of Zephyr's SysTick driver (`drivers/timer/cortex_m_systick.c`): [M]. RISC-V atomic header content (`include/zephyr/arch/riscv/atomic.h` exists; that it uses A-extension instructions is [M]).
10. How Zephyr's linker script orders init entries with 1-, 2- and 3-digit priorities (separate patterns per digit count): [M].
11. ARMv6-M facts not read in a primary source: VTOR absent on Cortex-M0 and optional on M0+; `MOVW`/`MOVT` not available. [M]. Zephyr only shows that it treats Baseline cores as possibly lacking VTOR.
12. Relocation numbers and Thumb / RISC-V instruction fields in 2.9.6 come from Zephyr's implementation, not from the Arm ELF ABI or RISC-V psABI.
13. Object-code size of LLEXT was not measured; only source file sizes are given.
14. In non-SLID mode the export-table script is not run by the top-level build (it is added only under the SLID option) and the run-time code checks ordering itself; whether the linker's name-sorted order equals `strcmp` order in practice was not examined.
15. The exact development version of Zephyr `main` and the release date of 4.5.0 were not read.
16. LLEXT pages not read: "Debugging extensions"; `loader.h`; `llext_mem.c` (so the allocation strategy and cache flushing are not described).
17. Linux's register accessor argument order (for comparison with Zephyr's) was not checked here.

Questions for the design phase:

1. `kernel/arch/<arch>/` or top-level `arch/<arch>/` for the owner's "per-architecture kernel directory" requirement (3.2).
2. Core wiring code (core id, IPI, secondary start, lock IP) in `soc/` (recommended) or in board glue (frame).
3. Export id function: SHA-256 truncated (Zephyr) or CRC-32 (already on the target); whether any target-side lookup by string is required.
4. Export table production: generated C from a list (recommended) or in-source macro with a post-link patch step.
5. Whether RISC-V modules are resolved fully on the host (recommended) so that the target loader has no per-architecture relocation code.
6. Context switch on RISC-V: trap-exit switch through one kernel entry (as today's PendSV model) or a Zephyr-like `arch_switch` with handles; in both cases where the "context saved" point is published.
7. Whether an init table sorted by the linker is wanted at all, given the generated device table.
