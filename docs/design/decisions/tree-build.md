# Decision record `tree-build`: source tree, CMake build, configuration, size budgets

Read `shared.md` first; it holds the tree (section 3), ownership (4), CPU kinds (6), memory layout
and sections (9), generator and export contracts (14, 15). S, F, R =
`proposals/tree-build-{small,faithful,robust}.md`; "cmp" = `briefs/compare-tree-build.md`.
**Base: S** (smallest tool set, measured flags, FRAME tree). From R: tools, kind whitelist, pins,
strict asserts, test wrapper. From F: `.S` dependency, map check, RISC-V front-end check, "same
binaries" acceptance. Stage 1's files (`cmake/component.cmake`, `module.cmake`, `nested.cmake`,
`cross.cmake`, `fixed_setting.cmake`, `python.cmake`, `littlefs.cmake`, `script/*`,
`toolchain/arm-none-eabi.cmake`) stay and are extended, never replaced.
**Design review of 2026-12-24**: the places it changed are marked "review" below; sections 3.29 and 3.30 are new. `script/*` stay only until the
step that removes their last user (`run_suite.cmake` F2, `build_id.cmake` and `file_sizes.cmake` F6).

## 1. Decisions, in the order of the comparison matrix

### 3.1 Directories
Choice: FRAME top level, tree of `shared.md` section 3. Flat `arch/<a>/` with one sub-directory
`include/`; `soc/<soc>/soc.dtsi`; `boards/<board>/board.dts`; `dts/bindings/<class>/<driver>.json`;
`drivers/core`; FRAME class names; option table in `include/kw/kw_config.h`; tests as in
`shared.md` 18; generated docs `doc/OPTIONS.md`, `doc/SIZES.md`.
Reason: 0 bytes either way; FRAME and most drafts already use these paths; three directories per
architecture would serve about ten files.
Source: tree text S:438-504, per-file map S:506-557. Changes: (1) existing fs, shell, fw, module
tests go to `tests/subsys/<x>/`, kernel tests to `tests/kernel/`; (2) add `cmake/cross.cmake`,
`fixed_setting.cmake`, `python.cmake`, `nested.cmake`, `tests/emu/review_*` (exist since stage 1);
(3) `arch/arm/cortex_m/` of stage 1 becomes `arch/arm/`; (4) no `drivers/` CMake file; (5) add
`soc/sim`, `boards/*/budgets.conf`, `scripts/kwid.py`, `scripts/kwcheck.py`, `scripts/kwtest.py`,
`scripts/kwbuild.py`, `scripts/kwlint.py` (replaces S's `kwv6m.py`), `tests/harness`, `tests/build`.

### 3.2 File, header and variable names
Choice: keep every existing name; rules of `shared.md` section 2. F's 20 renames are not done.
Reason: 0 bytes; notes, reproduction cases and nine other drafts cite `kw_kernel.c:NNN`, `KW_ROOT`,
`KW_BOARD`, `board.dts`.

### 3.3 Build primitives
Choice: S's pair "object set / image" with per-set evaluation. Source: S:1085-1143 (interface),
S:1796-1845 (algorithm). The interface after the changes, complete:

```
kw_component(<name>
    SOURCES <file>...                        # .c or .S
    [SOURCES_IF <KW_CFG_option>[=<value>] <file>...]   # may repeat; compiled only in sets where the option is not 0 or has
                                             # that value (review: an enum option needs =<value>, its value is never "0")
    [INCLUDES <dir>...]
    [ENABLE <KW_CFG_bool_option>]            # whole component only where the option is 1
    [KINDS <bl0|bl1|firmware|host>...]       # kinds that may contain it; default: all
    [THIRD_PARTY]                            # relaxed warnings (littlefs)
    [TARGET_ONLY]
    [OPTIONS <flag>...])

kw_add_objects(<set>
    KIND <bl0|bl1|firmware|host>
    COMPONENTS <component>...
    [SOURCES <file>...]
    [CONFIG <NAME=VALUE>...]                 # image layer
    [PIN <NAME=VALUE>...]                    # structural values of this image (3.6)
    [DTS <full|boot|none>]                   # default: firmware full, bl0 and bl1 boot, host none
    [DT_OVERLAYS <file>...] [DT_MODULES <driver>...] [DT_ROOTS <name>...]
    [LTO <ON|OFF>]                           # default: ON for bl0 and bl1, OFF otherwise
    [DATA_SECTIONS <ON|OFF>]                 # default ON
    [OPTIMIZE <flag>])                       # default -Os (target), -O2 (host)

kw_add_image(<name> <every argument of kw_add_objects> [EXPORTS <manifest.exp>...])
kw_add_host_test(<area> SOURCES <file>... [VARIANTS <name>...]           # 3.19; review: VARIANTS, and after COMPONENTS
                 [COMPONENTS <component>... [<arguments of kw_add_objects but KIND, SOURCES>]])   # the other set arguments
kw_get_config(<set> <KW_CFG_option> <out-var>)
kw_declare_options()      kw_forbid_static_libraries()      kw_finish()
```

Changes against S: (1) `SOURCES_IF` and `KINDS` are new; a component whose `KINDS` does not contain
the set's kind is a `FATAL_ERROR` naming both (this is what refuses littlefs, kernel, shell and
modules in `bl0` / `bl1`: components `kernel`, `littlefs`, `fs`, `shell`, `module` declare
`KINDS firmware host`). (2) `NO_LTO` and the `.nolto` library are removed. (3) kind `module` is
removed (modules are built by `kw_add_module`). (4) `BUDGET`, `MODULE_HOST`,
`KW_SET_<set>_ABI_HASH`, `DT_DRIVERS` are removed (3.17, 3.25, 3.16). (5) Order of effects in
`kw_add_objects`: devicetree step (`kw_dts_generate`), then configuration (`kw_autoconf.h`, probe),
then the OBJECT libraries `<set>.normal`, `<set>.tp`, then the handle properties
`KW_SET_<set>_{DIR,OBJECTS,TARGETS,FLAGS,INCLUDES}`. (6) The source list of a set is: `SOURCES`,
component sources that pass `ENABLE` / `SOURCES_IF`, `devicetree_generated.c`,
`${KW_ROOT}/drivers/<f>` for each f of `KW_DT_DRIVER_SOURCES` and `KW_DT_CLASS_SOURCES`.
(7) Kinds pin values by themselves: `bl0`, `bl1`: `KW_CFG_NUM_CORES=1`, `KW_CFG_DRIVER_MODEL=0`,
`KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP`, `KW_CFG_TICK_CORE=0` (review: these three are the list `KW_PINS_ONE_CORE`, which every
image or set for one core pins; `KW_CFG_IRQ_CORE=0` joins it, and `KW_CFG_FPU=0` the two boot kinds, when their blocks exist: a
legal `-DKW_CFG_TICK_CORE=1` made BL0 and BL1 illegal), `KW_CFG_HANDLER_STACK_SIZE=2048`; `host`:
`KW_CFG_SIM_BUS=1`. (8) `kw_add_image` also writes `<name>.bin` (`objcopy -O binary`; review: only after the three gates passed) and the
gate outputs of 3.17, 3.18, 3.11. (9) A target image with `DTS none` is an error.
(10, review) Every architecture declares TWO components: `arch` (needs no kernel; every kind) and `arch_kernel` (the kernel port;
`KINDS firmware host`). With one component that held the port, the BL0 image could not be compiled. (11, review) `DT_OVERLAYS`,
`DT_MODULES`, `DT_ROOTS` that the `DTS` mode would ignore are errors. (12, review) `kw_image_exports()` and the SDK are defined by the
modules area in `cmake/module.cmake` (`shared.md` 15); `kw_add_image` only calls it.
Reason for not taking F's `add_subdirectory()` per image or R's `component.cmake` files: stage 1
already has `kw_component`; `SOURCES_IF` gives the per-source condition that the arch area needs
(`kw_arm_mpu.c`, `kw_arm_cache.c`) with 20 lines of CMake.

### 3.4 What switches optional code on
Choice: bool options `KW_CFG_{WORKQ,FW,SHELL,FS,MODULES,POSIX,DRIVER_MODEL,USERSPACE}` that the
preprocessor sees (header default 1 for `WORKQ` and `DRIVER_MODEL`, 0 for the others: amended
2026-12-24, integration review OP-06, because the owner wants additional features off by default), plus the image's component list, plus the `KINDS` whitelist.
Reason: the modules and dt drafts test these macros; an unreferenced subsystem costs 0 bytes with
gc; the whitelist is the only mechanism that enforces "no littlefs in BL0 / BL1" [USER].

### 3.5 Where options are declared
Choice: S's tagged blocks in `include/kw/kw_config.h`, one tool `scripts/kwconf.py`.
Source: grammar S:715-736, option table S:2001-2051. Changes:
- Grammar: remove `[" abi"]` and the `abi` paragraph. `default` becomes: "the lines from
  `#ifndef NAME` to the matching `#endif`; they may contain `#if` / `#elif` / `#else` on other
  options and `#error`, and every branch that defines NAME defines it once". Type `expr` is removed
  (dependent defaults replace it). Enum symbols are `#define`d to integers above the block.
- The tool does not parse defaults. Effective values come from the probe:
  `<cc> -E -dM <set flags> -include kw_autoconf.h -x c /dev/null`; each `KW_CFG_*` value is then
  checked against type and range (enum symbols resolved with the header's own `#define`s) and
  written to `kw_autoconf.cmake` as `CFG_<NAME>`. A `#error` of the probe is the configure error.
- Commands: `kwconf.py vars --header H -o <build>/kw_options.cmake` (one empty cache entry per
  option, so `cmake -LH` lists them); `kwconf.py resolve --header H --set <name> --kind <kind>
  --cpu-kind <name> [--facts <devicetree_facts.h>] --layer <origin>:<NAME=VALUE>[,...]...
  -o <dir>/kw_autoconf.h --cmake <dir>/kw_autoconf.cmake --cc <compiler> --cflags-file <file>`;
  `kwconf.py doc --header H -o doc/OPTIONS.md`.
- Unknown names are errors with the nearest known name: in any layer (tool), and for every cache
  variable matching `^([A-Za-z0-9_]+_)?KW_CFG_` that is not an option or `<image>_<option>`
  (CMake, in `kw_finish()`).
- `-Werror=undef` is added to the flags of every language (the tree is clean under it): a misspelt `#if KW_CFG_TYPO` fails in C and
  in assembly (review: was `-Wundef`, which is only a warning in `.S` files, where `-Werror` is not set).
- Every generated `#define` carries its origin: `#define KW_CFG_NUM_CORES 2 /* board ref_m3 */`.
- Review: integers have one spelling per option (suffix `u` exactly for an option whose range ends above 2147483647, never for the
  others, which the linker script may read). `kw_autoconf.h` defines one of `KW_IMAGE_BL0`, `_BL1`, `_FIRMWARE` in target sets and
  names, in comment lines `uses`, the SoC and board files taken from the chain. `KW_CFG_SYS_WORKQ_PRIO` is `int 0..255`, 255 = one
  above the lowest. An option given through `CMAKE_C_FLAGS` is refused; the other words of that variable join the flags of every set.
Reason: one source of truth that cannot differ from the header, works without CMake, 108-line
prototype; the three missing checks (unknown `-D`, `-Wundef`, dependent default) are added here.
Dependent default used at once (owner: arch-locks block):
```c
/* @kwopt KW_CFG_ATOMIC_BACKEND enum KW_ATOMIC_NATIVE,KW_ATOMIC_UP,KW_ATOMIC_SWLOCK,KW_ATOMIC_SYNCLOCK
 * How 32-bit atomic operations are made. One core: UP. Several cores: the SoC or board must choose. */
#ifndef KW_CFG_ATOMIC_BACKEND
#if KW_CFG_NUM_CORES == 1
#define KW_CFG_ATOMIC_BACKEND KW_ATOMIC_UP
#else
#error "KW_CFG_ATOMIC_BACKEND: choose KW_ATOMIC_SWLOCK, KW_ATOMIC_SYNCLOCK or KW_ATOMIC_NATIVE in soc.cmake or board.cmake"
#endif
#endif
```

### 3.6 Order of the layers
Choice (lowest first): header default < `KW_SOC_CONFIG` < `KW_BOARD_CONFIG` < image `CONFIG` <
`-DKW_CFG_X=v` < `-D<image>_KW_CFG_X=v` < kind pins and image `PIN`.
Rules: a pin that differs from a global `-DKW_CFG_X` wins and prints one configure `NOTICE`
("`<image>`: KW_CFG_X pinned to 1, command line value 2 not applied"); a pin that differs from
`-D<image>_KW_CFG_X` is a `FATAL_ERROR`; the host test sets pin `${KW_PROFILE_TEST}`.
Reason: `-DKW_CFG_NUM_CORES=2` must reach the firmware and not BL0 (measured fault of F and R), an
image's ordinary value must not silently beat the command line (fault of S), and one image must be
addressable (F). Source of the merge algorithm: S:1700-1723 (board resolution) and S:1725-1766 with
the order above.

### 3.7 How the header reaches a translation unit
Choice: forced include `-include <dir>/kw_autoconf.h` for C, `.S`, littlefs and the linker
template. Additions: `set_source_files_properties(<every .S of the set> PROPERTIES OBJECT_DEPENDS
<dir>/kw_autoconf.h)` (F:841-842; without it Unix Makefiles keeps stale assembly objects, reproduced);
linker `ASSERT` on the handler-stack array (3.11) as the net for an object compiled without the flag.
Invariant I2 of S (S:1761) is reworded: "every translation unit of a set is compiled with the set's
`kw_autoconf.h` and is rebuilt when it changes, assembly included". No littlefs wrapper file.

### 3.8 Where illegal combinations are refused
Choice: `#error` lines in `kw_config.h` (S), which may also test the devicetree facts because the
devicetree step runs first and `kw_autoconf.h` includes `devicetree_facts.h`; layout rules as
linker `ASSERT`s; `_Static_assert` in C where a type is involved. Rule list to take: R:2756-2775,
each rewritten as `#if ... #error "KW_CFG_X=<meaning>: <what to change>"`. Rules added here:
`#if defined(KW_DT_NUM_CPUS) && KW_CFG_NUM_CORES > KW_DT_NUM_CPUS` (every linked image);
`KW_CFG_NUM_CORES` 1..32; `KW_CFG_PRIO_LEVELS` 4..32; `KW_CFG_HANDLER_STACK_SIZE % 8`;
`KW_CFG_MPU_STACK_GUARD && KW_CFG_IDLE_STACK_SIZE < 192`; `KW_CFG_FPU && KW_CFG_IDLE_STACK_SIZE <
256`; `KW_CFG_SHELL_HISTORY` 0..16. No rule language, no TOML.
Review: two rules of R's list had been left out and are restored (stack guard only on ARMv7-M; native atomics need exclusive-access
instructions; the SoC halves of both are tested in C), and three are new: `KW_CFG_KERNEL_IRQ_PRIO` must be representable by the
priority bits (`KW_DT_IRQ_PRIO_BITS`); the device-priority rule compares with the shift of `shared.md` 11; the base of the ROM and
base and end of code RAM are multiples of 1024, like the BL1 size.

### 3.9 Architecture macros, CPU kinds, float ABI
Choice: compiler macros in C; `cmake/kw_cpu.cmake` holds the rows of cmp A.1 and cross-checks
`-print-multi-directory` and the predefined macros after `project()` (R). Kinds: `shared.md` 6.
One flag set per build tree: BL0 and BL1 of an FPU board are compiled with the board's hard-float
flags; `kwlint.py` refuses any coprocessor instruction in a `bl0` / `bl1` image (they never enable
the FPU). Reason: a second flag set per image (F) costs a second multilib and SDK for no byte.
Source: S:1028-1083 (resolution before `project()`), S:1700-1723.

### 3.10 Flags
| Flag | Choice | Reason |
|---|---|---|
| `-fdata-sections` | ON for every image; `DATA_SECTIONS OFF` exists per image | the dt area needs gc of unused generated objects in every image; measured -8 to +96 B |
| `--sort-section=alignment` | ON | -16 B text, -4..-8 B bss |
| LTO | ON for `bl0`, `bl1` (-7 to -12 %, 16 KB ROM); OFF for firmware, where `LTO ON` is an image argument; `samples/smp_demo` is also built as `smp_demo_lto` on every board so that LTO keeps working | firmware gain is -3.5 to -3.9 % (about 3 KB of 85 KB), kept in reserve because LTO loses the per-object size table; 16 of 16 LTO kernels ran correctly on Cortex-M0 |
| `KW_USED` | on the five C functions called only from assembly and on objects only a test reads (`shell_out`) | needed for whole-image LTO. Review: not sufficient: `lib/libc` is compiled with `-fno-lto` as well, because the compiler adds `memset` / `memcpy` calls after LTO has dropped the functions |
| `-Werror=undef` (review; was `-Wundef`), `-Wl,--fatal-warnings`, `-Werror=date-time`, `-ffile-prefix-map=${KW_ROOT}=.` and `=${CMAKE_BINARY_DIR}=build` | ON | tree is clean; reproducible paths |
| `check-repro` target | not adopted | a second build tree per board for no detected fault |
Source: S:1181-1207 (`-Os -g`, per-config flags emptied, `-nostdlib ... -lgcc`, own `string.c` from
`design/tmp-tree-build-small/e17/string.c`). The final document must state LTO gains as measured by
the judge (firmware 30,356 -> 29,188 B), not S's "-0.7 %", and must not say that `NO_LTO` is needed.

### 3.11 Linker template
Choice: ONE template `arch/common/image.ld.in`, no fragments, tables are C arrays.
**Take the text from `design/tmp-judge-foundations/image.ld.in`** (written for this record;
12 of 12 links with `--gc-sections --orphan-handling=error --fatal-warnings` on M0 and M3 for
bl0 / bl1 / firmware, with and without a separate shared region; `.kw_hstack`, `.bss`, `.kw_noinit`,
`.kw_shared` come out as not-loaded sections; test script `run.sh` beside it). It is preprocessed
with the image's compile line plus `-DKW_IMAGE_BL0` / `_BL1` / `_FIRMWARE`, `DEPFILE` and
`LINK_DEPENDS` as in S's image rule (S:1826). The file is taken with ONE change (review; 123 lines): `.ARM.attributes` is not discarded but kept as an
output section that is not loaded, so that the lint reads the merged build attributes from the ELF and a wrong `libgcc` is seen
(24 of 24 links on M0, M3, M4F, M7, three kinds, with and without LTO; every load image identical); the same line for
`.riscv.attributes` inside `#ifdef __riscv`, not link-tested. What it
contains beyond the sections of `shared.md` 9: linker-stub and `iplt` input sections placed and
asserted empty; an output section `.kw_ctors` that `KEEP`s `.init_array`, `.preinit_array`,
`.fini_array`, `.ctors`, `.dtors` and must have size 0 (tested: an object with a constructor stops
the link with "constructors and destructors are not supported"; without `KEEP` the collector
drops it silently); inside `#ifdef __riscv` the small-data sections `.sdata`, `.srodata`, `.sbss`
(not link-tested: no RISC-V linker). `__global_pointer$` is NOT defined and start code never
loads `gp`, so the linker does no gp relaxation. BL0 on a relay CPU needs no template change (its
table is arch data in `.kw_vectors`).
`include/kw/linker.h` (replaces S:795-826):
```c
extern const uint8_t  __kw_image_start[], __kw_image_end[];   /* raw load image */
extern const uint32_t __kw_data_load[];
extern uint32_t __kw_data_start[], __kw_data_end[], __kw_bss_start[], __kw_bss_end[];
extern uint32_t __kw_shared_start[], __kw_shared_end[];       /* zeroed by core 0 at start */
extern uint8_t  __kw_hstack_start[], __kw_hstack_end[];
extern uint8_t  __kw_code_free_start[], __kw_code_free_end[]; /* firmware: rest of code RAM incl. the BL1 area */
extern uint8_t  __kw_data_free_start[], __kw_data_free_end[]; /* rest of data RAM */
extern uint8_t  __kw_boot_share[];                            /* == KW_BOOT_SHARE_BASE */
#define KW_NOINIT            __attribute__((section(".kw_noinit")))
#define KW_ARCH_SHARED_DATA  __attribute__((section(".kw_shared")))
```
Start contract: S:827-846 with these changes: rule 2 names `.kw_vectors` only and
`16 + KW_ARCH_NUM_IRQS` words; rule 3 and 5 are replaced by `shared.md` section 10; the stack of
core 0 is `kw_arch_hstack[0] + KW_CFG_HANDLER_STACK_SIZE` (no `__kw_stack0_top`, no `. +=` stacks);
there is no `__kw_export_*`, `__kw_arena_*`, `__kw_fixed_*` symbol.
Checks around the link: asserts of the template; `kwcheck.py discarded <map>` (F:1898-1901) fails
the image when the map lists a discarded input section whose name starts with `.kw_` (review: except `.kw_noinit` and `.kw_noinit.*`, which anybody may use and the collector may
drop) or that holds a
symbol marked `KW_USED`; further asserts from R:1910-1926 that still apply (image inside its
region, BL1 area). R's printed line R:1847 is not used (syntax error).

### 3.12 Data RAM layout and handler stacks
Choice: boot share block, handler stacks (C array of the architecture in `.kw_hstack`, first
section after the block), `.data`, `.bss`, `.kw_noinit`, free; `.kw_shared` movable (`shared.md` 9).
Option name `KW_CFG_HANDLER_STACK_SIZE` (S, arch-S; `ISR_` and `IRQ_` names are not used); it must be
a multiple of 8, and a power of two when the SoC derives the core number from the stack pointer
(arch-locks 3.8). Reason: an overflow of a handler stack never reaches `.bss`; the array is owned by
C code and its size is proved by the `ASSERT`.

### 3.13 Vectors without VTOR, fixed RAM
Choice: relay word = word 0 of the boot share block at the BASE of data RAM (`shared.md` 9, 10);
block size 48 + 12 per secondary core, a function of `KW_DT_NUM_CPUS` only, no size option
(`KW_CFG_FIXED_RAM_SIZE` of S is removed). Selection by `KW_CFG_VECTOR_MODE` (arch-locks 3.12).
Number of lines: `KW_DT_NUM_IRQS` (this image) and `KW_DT_IRQ_LINES` (controller), both from the
devicetree; no `KW_CFG_NUM_IRQS`.

### 3.14 BL1 area and firmware limit
Choice: devicetree `/chosen` property `kw,bl1-ram-size` -> `KW_DT_BL1_RAM_SIZE` (0x4000 on every
reference board); template `ASSERT` on the firmware's LOAD image end; `kwsize` budget key `load`.
Reason: it is a memory-map fact frozen with the ROM, so it must not be settable per image.

### 3.15 Module arenas
Choice: no arena option and no arena section. The template exports the unused rest of code RAM and
of data RAM (`__kw_code_free_*`, `__kw_data_free_*`); the application passes one region to
`kw_mod_init()` (modules M18). `samples/modhost` uses the code-free region.

### 3.16 Devicetree step and choice of drivers
Choice: bindings name the sources, the generator prints the lists, `kw_add_objects` compiles them
(`shared.md` 14); the generator itself refuses two drivers of one exclusive group (both Synopsys
eMMC hosts) and an enabled node without binding. Until step F3 lands, target boards carry
`set(KW_BOARD_MEMORY rom=0x0:0x4000 code_ram=0x10000000:0x20000 data_ram=0x20000000:0x10000
bl1=0x4000 cpus=<n> irq_lines=32)` in `board.cmake`, from which `cmake/kw_dts.cmake` writes
`devicetree_facts.h`; the variable is deleted in F3.

### 3.17 Size check
Choice: tool `scripts/kwsize.py` + `kwelf.py` with R's formats (R:1293-1389), run for every image.
- Region capacity is always enforced and cannot be switched off: load image <= its region (firmware:
  code RAM minus BL1 area), RAM use <= data RAM minus the boot share block. `KW_BUDGET_ENFORCE` of
  S does not exist.
- Budgets: one file `boards/<board>/budgets.conf`, lines `<selector> <key>=<bytes>...`, `#`
  comments; selector = image name, `kind:<kind>` or `module:<name|*>`; keys `load` (code + rodata +
  data), `ram` (data + bss + stacks + noinit + shared), `code`, `rodata`, `data`, `bss`, `stacks`,
  `noinit`, for modules `file` and `ram`. A name line overrides the kind line per key. **Every linked
  image must match a line, else the configure step fails.** Review: a name line that names no image or module of the tree fails
  it as well; the files of a derived board and of its bases are merged base first (CMake variable `KW_BUDGETS`, which every caller
  of `kwsize.py` passes whole). First contents on every reference board:
  `kind:bl0 load=16384 ram=4096`, `kind:bl1 load=16384 ram=8192`,
  `kind:firmware load=114688 ram=65472`, `module:* file=16384 ram=16384`.
- Ratchet: `kwsize.py suggest` prints name lines with the measured size + 3 %, rounded up to 64;
  they are committed per image once its content is stable (`modhost` only after the modules area has
  fixed its manifests: the export list moves the firmware between 30.3 and 44.5 KB).
- Categories reported: code, rodata, data, bss, stacks (`.kw_hstack`), noinit, shared. Outputs
  `size.json` (gate file; absent after a failure, so the next build fails again), `doc/SIZES.md`
  through target `doc-sizes`, placeholder mark when `KW_DT_PLACEHOLDER`. Per-object table only for
  non-LTO images.

### 3.18 Instruction check
Choice: `scripts/kwlint.py` on every ARM image and module: R's tables and rule set (R:2473-2550;
0 differences against the simulator's decoder) + F's literal-pool check for register addresses the
CPU lacks (the only one that finds C code touching CFSR / VTOR on ARMv6-M) + "no coprocessor
instruction in soft-float images and in bl0 / bl1". Gate file `lint.txt`. The attribute,
weak-symbol and deny-list checks of R are specified there but not prototyped: they are written new,
with one negative test each. Review: the attributes are read from the ELF (template change of 3.11); weak references are
read from the objects with the compiler's `gcc-nm`, because the linked ELF holds no trace of them and plain `nm` cannot read LTO
objects: BL0 and BL1, which are built with LTO, are covered that way; the literal check also knows the MPU registers on Cortex-M0. A `check-clang` target, if added later, must compile (`-c`), not
`-fsyntax-only`.

### 3.19 Running the host tests
Choice: R's wrapper `scripts/kwtest.py` (R:2552-2582) under `kw_add_host_test`; test and harness
split R:2068-2163 (thread pool in a second header, so `static kw_sem_t done` of `test_sched.c:26`
still compiles). 7 areas x 7 variants = 49 tests, names and labels of `shared.md` 18;
`RESOURCE_LOCK kw_host`, `PROCESSORS` = cores + 2, never retried. Changes: the child test process
inherits the lock descriptor (a killed wrapper must not free the lock while the test runs); pass =
exit status 0 AND summary line with the expected core count AND 0 failures AND checks > 0 AND no
`FAILED` (never `PASS_REGULAR_EXPRESSION`); target `check` runs `ctest --no-tests=error`.
Backend variants (SWLOCK, SYNCLOCK model, 3 cores, UP) are extra tests with label `backend-*`,
run by target `check-backends` and by `check-all`, not by `check`.
Review: an area chooses its variants with `VARIANTS`; area names are `[a-z][a-z0-9_]*` (`module`, `drivers_core`); the harness
calls `kw_fw_init()` only where `fw` is linked; both time limits (120 s in the harness, 150 s in the wrapper) are counted in steps of
at most 2 s, so that a process stopped from outside does not use them up, and the wrapper prints the CPU time. Still never retried.

### 3.20 Check inventory
Choice: multiset of `CHECK` condition texts against a committed baseline (473 rows, 434 different
texts), keyed on the text with a rename list (F, R); an unregistered test function is a compile
error (static functions + `-Werror`, R). Tool: `kwcheck.py inventory`.

### 3.21 All boards from one place
Choice: `scripts/kwbuild.py`, called by the stage-1 targets of `cmake/nested.cmake`:
`kwbuild.py [--boards <a,b>|all] [--generator <name>] [--target <t>]... [--keep-going]
[--require-all] [-j N]`. Per board: tree `build/<board>` (`build/<board>-make` for Makefiles),
`flock` on `<tree>/.kwbuild.lock`, `cmake -S ${KW_ROOT} -B <tree> -G <generator> -DKW_BOARD=<board>`,
`cmake --build`. States PASS, FAIL (last error line kept), NOT BUILT (no toolchain), FRONT END ONLY
(3.24), SKIPPED. Prints one table, writes `build/summary.json`, exit status 1 on any FAIL, or on NOT
BUILT with `--require-all`. It unsets `CMAKE_TOOLCHAIN_FILE`, `CFLAGS`, `LDFLAGS` for the children.
No scratch-tree matrix. Targets (host tree): `check`, `check-tools`, `check-backends`, `check-emu`,
`arm` (= `--boards ${KW_CROSS_BOARD}`, default `ref_m3`), `modules`, `boards`, `size-report`,
`doc-options`, `doc-sizes`, `test-modules` (module tests on `emu_m0`), `test-modules-unicorn`
(optional), `check-all`.

### 3.22 Known build breakers
Fixes, step F0: one core-mask macro `#define KW_CORE_MASK_ALL (0xFFFFFFFFu >> (32 -
KW_CFG_NUM_CORES))` used at `kw_kernel.c:859, 1173`; an accessor for the `&kw_cpus[x]` sites of `kw_kernel.c` and
of the ports (review: not for `kw_self()`; converting it too gives 5,337 B and costs 184 B over the kernel objects) (R:670-692;
5,265 B against 5,441 for `kw_kernel.o`, one core, M3); `redraw()` under `#if
KW_CFG_SHELL_HISTORY > 0`; the `SHELL_HISTORY=1` fix found by R; `KW_USED`. Core range becomes
1..32. Compile-only sets in `tests/build/`, built on every board as part of `all`: `chk_max`
(32 cores, 32 levels), `chk_o2_up` (one core, `-O2`), `chk_min` (`SHELL_HISTORY=0`), `chk_hist1`
(`SHELL_HISTORY=1`, also on `sim` with the host compiler). The 32-core check counts only on ARM
boards (host clang accepts the old code).

### 3.23 Boards
`sim` (host), `emu_m0` (runs on `scripts/kwemu`, 2 cores), `ref_m0` 2 cores, `ref_m3` 4 cores,
`ref_m4f` 2, `ref_m7f` 2, `ref_rv32` 2; all with 128 K code RAM / 64 K data RAM and
`${KW_PROFILE_SMALL}`. Every placeholder SoC `.dtsi` carries the root property `kw,placeholder;`:
the generator defines `KW_DT_PLACEHOLDER`, configure prints a warning, `-DKW_ALLOW_PLACEHOLDER=OFF`
refuses the board (R). Images per board: `bl0`, `bl1`, `smp_demo`, `smp_demo_lto`, `modhost`, the
sample modules, `chk_*`. Rule for the driver areas: every driver is enabled on at least one
ARMv6-M and one ARMv7-M board. `emu_m0p` (M0+ with MPU) is added by the isolation area when needed.

### 3.24 RISC-V without a compiler
Choice: `cmake/toolchain/riscv.cmake` searches `riscv32-unknown-elf-`, `riscv64-unknown-elf-`,
`riscv-none-elf-`; absent: state NOT BUILT, unless the host clang accepts
`--target=riscv32-unknown-elf -march=rv32imc_zicsr_zifencei -fsyntax-only`, in which case every
source of `ref_rv32` is parsed with the real flags and the state is FRONT END ONLY (F). R's host
compile with stub CSR accessors is not adopted.

### 3.25 What modules are compiled against
Choice: staged SDK directory per image (`shared.md` 15). No option hash: the ABI tags of the
modules area already cover struct layouts and the tick rate, and a hash over all tagged options
would refuse modules that use none of them.

### 3.26 Presets, generators, tree identity
Choice: configure, build presets `host emu_m0 ref_m0 ref_m3 ref_m4f ref_m7f ref_rv32` with
generator Ninja and `binaryDir build/<name>`, each with a `-make` twin (`build/<name>-make`); test
preset `check`. `cmake_minimum_required(VERSION 3.21)`; nothing generator-specific. Stage 1's
`kw_fixed_setting()` keeps refusing another board, CPU or cross prefix in a used tree.

### 3.27 Order of work
`shared.md` 19, steps F0-F2 for this area. Inside F2: (a) `kw_image.cmake`, `kwconf.py`, template,
with the OLD flags and the OLD link scripts (temporary argument; review: an image that moves to the template cannot stay
identical, so the proof comes first and each image changes over afterwards with its measured delta): binaries identical
to F1; (b) flag changes of 3.10, one commit each with its measured delta; (c) in parallel:
`kwelf` / `kwsize` / `kwlint`; test split + `kwtest.py` + inventory; boards and SoC skeletons;
(d) `kwbuild.py`, presets, docs. One integrator for (a); (c) has one owner per tool.

### 3.28 Generated files and the export step
Choice: rules of S:286-296 and R:2670-2682 (write only on change, one producer per file, one
directory `<build>/images/<name>/` per image); gates are real report files (`size.json`,
`lint.txt`, `map.ok`). Export step: `shared.md` 15: the image function itself runs it with the
image's exact compile line and a depfile. S's `kwexport.py gen --cpu-kind N` contract is dropped.

### 3.29 Derived chips and boards (review of 2026-12-24; `FRAME.md` 8a is newer than the rest of this record)
Choice: `soc.cmake` may name one `KW_SOC_BASE`, `board.cmake` one `KW_BOARD_BASE`. A derivative holds only what differs: variables,
options and budget keys value by value (layers: header < SoC base < SoC < board base < board < image < command line < pins; every
generated value names its file); `kw_soc.h`, `kw_soc_asm.inc`, `soc.dtsi`, `board.dts`, `abi/<image>.keys` as whole files (the first
directory of the chain that has one; a derived header or `.dtsi` includes its base by name); `*.c` and `*.S` per file name. A budget
line of the derivative beats every line of its bases for the same key. The CPU kind stays a property of the board. At most FOUR
names per chain (FRAME: short chain). `KW_EXTRA_ROOTS` adds roots outside the tree with `soc/`, `boards/`, `dts/bindings/`,
`drivers/`; a name that exists twice is an error. A file that appears in a chain directory of a used build tree reconfigures and
rebuilds (the directories are globbed with `CONFIGURE_DEPENDS`; the chosen files are named in `kw_autoconf.h`). Errata:
`KW_SOC_ERRATUM_<NAME>` in `kw_soc.h`, 0 or 1, tested with `if`, redefined by a derived revision; the run-time form (an expression on
a word that `kw_soc_early_init()` sets) costs 16 B per place and 4 B of RAM. Examples, all TEMPORARY: `emu_m0_s`, `kwref_arm_r1`,
`ref_m3_r2`, from F3 `kwref_arm_s` and `ref_m3_s`, and a chip and board outside the tree that the build-system test makes.
Left to other areas: image identity and ROM hand-off (boot), the hook that reads the revision (arch-locks), the devicetree rules
(dt-driver-model 3.17). Reason: owner's requirement; 0 bytes on the target; about 130 lines of CMake.

### 3.30 Small additions accepted by the review
`KW_USED` lives in `kw/linker.h`; `kwconf.py check`; `kwbuild.py -D`; `kwcheck.py sources` (rule `atomic-builtin` on from F4);
`kwsize.py unused`; `tests/tools/`; `boot/<kind>/forbidden.txt` as the place of a deny list; `KW_BOARD_SKIP_IMAGES` until step F6;
`KW_GCC_NM`; `include/kw/kw_arch.h` is created in F1 (one include line); `README.md` is rewritten in F2d; from F2 to F6 `modhost` and
the sample modules stay on the stage-1 link, fed from a set without `arch`, `soc`, `board`, `libc` (area document 4.12).

## 2. Corrections the final document must carry (wrong claims found)

- The 64 KB profile with 8 priority levels is valid only after gap G1 is fixed; do not quote S's
  7,744 / 17,404 B (measured on the broken demo).
- LTO: firmware -3.8 %; whole-image LTO needs `KW_USED` and a `lib/libc` compiled without LTO (review).
- "Export costs": 75.8 B per unneeded export, table included.
- A test passes only by the rules of 3.19 (exit status included).
- `build.cores32` is meaningful on ARM boards only. Inventory: 434 different texts.
- `KW_CFG_NUM_CORES` is not part of the module ABI; `KW_CFG_TICK_HZ` is (through `KW_MS()`), and
  it is covered by a manifest `const` line (modules M6), not by an option hash.
- The littlefs options have one source (`kw_config.h`), and `kw/kw_fs.h` checks all seven; no wrapper.

## 3. Gaps closed

| Gap | Decision |
|---|---|
| G1 priorities | Profile keeps `KW_CFG_PRIO_LEVELS=8` (8 B per level and core). `samples/smp_demo/main.c`: workers `KW_PRIO_LOWEST - 2`, logger `KW_PRIO_LOWEST / 2`; every `kw_thread_create()` result is checked and a failure calls `kw_fatal_hook`. `counter_app` uses the loader's default priority (modules M14); until then it gets `KW_PRIO_LOWEST / 2` in step F0 (review: its fixed 10 is refused with 8 levels). Regression: `smp_demo` on `emu_m0` must show progress counters of workers AND logger |
| G2 boot stack | kinds `bl0`, `bl1` pin `KW_CFG_HANDLER_STACK_SIZE=2048`; budget `ram=4096` / `8192`; the boot-chain test on `emu_m0` fills the stack with a pattern from outside and requires at most 75 % used |
| G3 section names | `shared.md` 9 |
| G4 secondary cores in one-core images | `shared.md` 10 rule 1 (park before the first stack access) |
| G5 stage-1 helpers | stay under `cmake/` with their names; their fixes are requirements: refused change of board / cross prefix, `KW_PYTHON` as a path, shell `CFLAGS` / `LDFLAGS` cleared, no inherited `CMAKE_TOOLCHAIN_FILE` in nested trees, board name validated before a nested directory is deleted, `.elf` suffix on every ELF |
| G6 generator contracts | `shared.md` 14, 15 |
| G7 option hash | dropped |
| G8 default backend, core count | 3.5 block, 3.8 rule; NATIVE on several ARM cores needs `KW_SOC_HAS_GLOBAL_MONITOR` in `kw_soc.h` (arch-locks 3.6) |
| G9 firmware budget | ratchet line only after the manifests are final (3.17) |
| G10 virtual boot device of `emu_m0` | owner: boot area. Requirement fixed here: the storage is a C register model in `tests/models/` (same object on the host bus and under `kwemu`), and `tests/emu` gets a runner `run_chain.py --image <elf>... --storage <file> [--fault <spec>]...` |
| G11 module size limits | `module:` lines of `budgets.conf`, measured on the `.kwm` by `kwsize.py module` (file bytes, image + bss + stack) |
| G12 Ninja and Linux | acceptance item of step F2, owner = project owner: first run of the Ninja presets and of `check` on a Linux host; until then only the `-make` presets are proven |
| G13 option ranges | `TICK_HZ` 1..100000, `FW_MAX_POOLS` 1..8, `SHELL_THREADS` 1..64, `TIME_SLICE_TICKS` 0..65535 (review: was 1..65535; 0 = no time slicing is today's documented and working value, 192 B less) |

## 4. Profile values (final)

`cmake/profile/small.cmake` = S:2065-2079 with `KW_CFG_IDLE_STACK_SIZE=128` (192 is forced by rule
when the MPU guard is on, 256 with the FPU; `ref_rv32` sets 256). `cmake/profile/test.cmake` =
S:2081-2096 plus `KW_CFG_NUM_CORES`, `KW_CFG_TICKLESS` per variant. Header defaults stay as today
(16 cores, 32 levels, 512-byte idle stack, 1024-byte handler stack); new options
`KW_CFG_HANDLER_STACK_SIZE` (1024), `KW_CFG_FW_MAX_ACTORS` (32), `KW_CFG_SYS_WORKQ_STACK_SIZE`
(1024), `KW_CFG_FS_NAME_MAX` (63), the bools of 3.4. `KW_CFG_CLOCK_HZ` is deleted by the arch area
(arch-locks 3.16); the option blocks of other areas are listed in their records.

## 5. Source map for the final document

| Design section | Take from | Apply |
|---|---|---|
| Tree and files | S:438-557 | 3.1, `shared.md` 3 |
| CMake interface | S:1085-1143, S:1796-1845 | 3.3; error list R:956-1041 for wording |
| Board, SoC, CPU resolution | S:1028-1083, S:1700-1723; SoC owns core id / IPI / early clock R:374-398 | 3.9 |
| Options | grammar S:715-736; table S:2001-2051 | 3.5-3.8, section 4 |
| Linker | `design/tmp-judge-foundations/image.ld.in`; contract S:827-846 | 3.11-3.14 |
| Tools | `kwsize` R:1293-1389; `kwlint` R:2473-2550; `kwtest` R:2552-2582; `kwconf` this record | 3.17-3.19 |
| Tests | R:2068-2163, R:2603-2617; tool tests R:2839-2857; negative build cases R:2869-2906; build-system cases S:2219-2239 | 3.19, 3.20 |
| Sizes | S:2263-2320, F:2258-2286 | corrections of section 2 |
| Work packages | F:2380-2406 (proof of the first step) | 3.27 |

## 6. Needs confirmation (default in brackets)

1. Memory map of the chip: ROM, code RAM, data RAM bases and sizes; is the BL1 area at the top of
   code RAM acceptable and how large? [placeholders; BL1 16 KB.]
2. Can the firmware write to code RAM at run time (module arena in the unused part)? [yes.]
3. Does an access below the base of data RAM fault? [unknown; nothing relies on it.]
4. Is whole-firmware LTO wanted from the start (-3.8 %, loses per-object sizes)? [no, BL0 / BL1 only.]
5. Is 8 priority levels acceptable for 64 KB parts? [yes; samples use relative priorities.]
6. Who runs the first Ninja and Linux build? [project owner, acceptance of step F2.]
7. Do 64 KB and 128 KB parts share one ROM image? [yes.]
8. Derived chips and boards: is a chain of at most four names enough, and do customer boards live in another repository? [yes;
   possible through `KW_EXTRA_ROOTS`.]
