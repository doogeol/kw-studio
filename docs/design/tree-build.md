# Design: source tree, CMake build, configuration, size budgets

> **ORDER OF THE OWNER, 2026-12-24 08:30, wins over everything below:** ROM code (BL0), BL1 and firmware (kw-rtos) are three completely separate projects in
> separate folders and share NOTHING: no source, header, driver, build file, script or test. Read `SEPARATION.md` first. Every
> statement below about image kinds `bl0` / `bl1`, "kernel-less" or "boot-safe" drivers, `--model none`, a shared slot selection, `boot/common`, or about reusing
> kw-rtos code in a boot loader is VOID.

> "(INT-n)" marks the corrections of the integration review of 2026-12-24 (drivers and storage), "(OP-n)" those for start, update, build front end and operation; they win over older text.

Area `tree-build`. It turns the decision records `decisions/shared.md` and `decisions/tree-build.md` into something that
can be implemented without reading the proposals, and it answers the owner's requirement of 2026-12-24 that chips and boards
will be derived from earlier ones (`FRAME.md` 8a; D30, 4.11). Paths are relative to `kw-rtos/` unless they start with `/`.
Step names F0 to F6 are those of `shared.md` 19.

**EXP** = `design/tmp-judge-tree-build/final/`: `overlay/` holds every
file that this document prints and the complete Python tools with their tests; `mkproto.py` builds the whole new tree
(`proto/`) from a snapshot of today's (moves, renames, the fixes of step F0, the test split); `cases.sh`, `deps.sh`,
`chain.sh` run the build-system cases of section 6; `f3join.sh` joins it with the reference implementation of the devicetree
area. Copy from there and keep the directory until step F3 is done; where a file and this text differ, the text wins.

**State: reviewed by the chief designer on 2026-12-24.** The open points are settled in 1.2, the 21 findings of the check in 1.3. The decision
records were changed where 1.2 and 1.3 say so. EXP is older than the review: 1.3 lists the texts that differ from it. Those parts are
specified here and tried only as far as a tag [C] or [K] says, so the first job of work package C (section 9) is to bring EXP's files to this
text and to run its `cases.sh`, `chain.sh` and `deps.sh` again.

Tags: **[M]** run for this document (cmake 3.30.1 with Unix Makefiles, arm-none-eabi-gcc 13.3.1, binutils 2.42, Apple clang
21, Python 3.12.4). **[J]** measured by the judge of the proposals. **[N]** from the notes under `understand/`. **[R]**
reasoned. **[K]** measured by the check of this document (`design/tmp-judge-tree-build/check/repro.sh`).
**[C]** run by the chief designer for the review (`expA.sh`, `expB.sh`, `expC.sh`, `expD.cmake` in `design/tmp-judge-tree-build/chief/`).
**OPEN POINT n**: section 1.2; **TB-Cnn**: a finding of the check, section 1.3. Sizes are bytes.

Places marked "(thin-layers)" carry `thin-layers.md` 4, 7, 8 and 10 (order of the owner of 2026-12-24, 11:20: short call paths, exports as lines beside the functions), places marked
"(13:25)" the decisions of `decisions/shared.md` 21, entry 13:25. EXP holds the form before them; the marked place is what gets built.

## 1. Decisions

### 1.1 List

**D1. Tree.** Choice: the tree of section 2.1. One flat directory per architecture with one sub-directory `include/`; SoC and
board split; one directory per driver class; tests mirror the source tree. Core id, inter-processor interrupt and early clock
are SoC code; a board is data plus an optional `board.c`. Reason: other areas and most notes already use these paths; six
boards share two placeholder SoCs. Rejected: three directories per architecture and `<vendor>/<board>` levels (they
would hold about ten files); a separate `config/` directory. Cost: 0 bytes.

**D2. Names.** Choice: every existing file keeps its name; rules for new names in 2.4. Reason: notes, reproduction cases and
the other areas cite `kw_kernel.c:NNN`, `KW_ROOT`, `board.dts`. Rejected: renaming 20 files. Cost: 0 bytes.

**D3. Two primitives: object set and image.** Choice: `kw_component()` only records sources. `kw_add_objects()` compiles the
components of one *set* with the set's own configuration; `kw_add_image()` links, measures and checks one set. Reason: one
build tree makes images with different configurations (BL0 with one core, a firmware with several, 15 host variants), and
`KW_CFG_NUM_CORES` changes struct layouts, so objects cannot be shared. Rejected: static archives (`ld` silently drops members
that nobody refers to: 22 symbols of today's module host were lost [N]); `add_subdirectory()` once per image; interface
libraries that carry sources (stage 1: third-party flags and per-image options do not fit in). Cost: 0 bytes; the kernel is
compiled once per set. A static library anywhere in the tree stops the configure step.

**D4. What switches optional code on.** Choice: bool options that the preprocessor sees (`KW_CFG_WORKQ`, `_FW`, `_SHELL`, `_FS`,
`_MODULES`, `_POSIX`, `_DRIVER_MODEL`, `_USERSPACE`), the component list of the image, and a whitelist of image kinds per
component (`KINDS`). Reason: an unreferenced subsystem costs 0 bytes with section garbage collection; the whitelist is what
enforces the owner's rule "no littlefs in BL0 and BL1". Rejected: `KW_HAS_*` macros made from the component list. Cost: 0.
(OP-06) Additional features are off by default, as the owner ordered: `KW_CFG_FW`, `KW_CFG_SHELL`, `KW_CFG_FS`, `KW_CFG_MODULES`, `KW_CFG_POSIX` and `KW_CFG_USERSPACE` are 0 in the header, `KW_CFG_WORKQ` and
`KW_CFG_DRIVER_MODEL` 1. The component list alone no longer protects an image: an application outside the tree gets EVERY component (`KW_FIRMWARE_COMPONENTS`, systems D3), and `KW_CFG_MODULES=1` puts the driver core
into its module form (holds, purges: up to about 850 B and 64 B of RAM). An image says in its `CONFIG` what it uses.

**D5. One option table: `include/kw/kw_config.h`.** Choice: every option is one tagged block in the header (3.1.1). The tool
`scripts/kwconf.py` reads the tags; the compiler evaluates defaults and rules. Header defaults stay as today (16 cores, 32
levels, 512-byte idle stack), but for the four switches of D4 (OP-06); each board gets a configuration that fits it (D23). Reason: the header cannot differ from the
table because it is the table, it works without CMake, and a default may depend on another option. Rejected: Kconfig (owner);
TOML or CMake tables from which the header is generated; `-DKW_CFG_...` flags on command lines. Cost: 0 bytes; one Python run
and one preprocessor run per set at configure time (0.04 s [M]).

**D6. Order of the layers.** Choice, lowest first: header default < SoC < board (each with its bases first, D30) < image
`CONFIG` < `-DKW_CFG_X=v` < `-D<image>_KW_CFG_X=v` < pins (of the image kind, then image `PIN`). A pin that beats `-DKW_CFG_X` prints one notice; a pin that
contradicts `-D<image>_KW_CFG_X`, the image's own `CONFIG` or another pin is an error. Reason: `-DKW_CFG_NUM_CORES=2` must reach
the firmware and must not reach BL0; no value may lose silently. Rejected: "image beats command line" and "command line beats
everything". Cost: 0. An image for one core pins the list `KW_PINS_ONE_CORE` (core count 1, backend `UP`, tick core 0;
3.2.1, OPEN POINT 8); the kinds `bl0` and `bl1` do so by themselves.

**D7. The configuration reaches a file by a forced include.** Choice: `-include <build>/images/<set>/kw_autoconf.h` for C,
assembly, littlefs and the linker script template. Every `.S` file also gets `OBJECT_DEPENDS` on `kw_autoconf.h`,
`devicetree_facts.h` and `kw_config.h`. Reason: no file can be compiled with the defaults by accident. Unix Makefiles does not
see a forced include in assembly: without the property an object stays stale; with `kw_autoconf.h` alone it still stays stale
after a change of the memory map [M]. Rejected: `#include` in every file plus a marker macro. Cost: 0. Safety net: the
template asserts the size of the handler stack array, which an object compiled with another configuration breaks. `kw_autoconf.h` also names the
files that the set takes from the chain of its SoC and board, so a file that a derivative gets later rebuilds the set (4.11).

**D8. Illegal combinations** are `#error` lines in `kw_config.h`, evaluated by a preprocessor run at configure time and again
in every compile; they may test options, `KW_DT_*` facts, `KW_IMAGE_*` and compiler macros. Layout rules are `ASSERT`s of the
template; type rules are `_Static_assert`. Type and range are checked by the tool. `-Werror=undef` makes a misspelt `#if KW_CFG_TYPO`
an error in C and in assembly (`-Wundef` alone only warns in assembly [K]); a misspelt `-DKW_CFG_TYPO` is an error with the nearest name. Rejected: a rule language in the tool or in CMake (two
languages for one rule). Cost: 0.

**D9. One CPU table** (`cmake/kw_cpu.cmake`): one row per CPU kind of `kw/cpu_kind.h` with flags, architecture, toolchain,
multilib directory, instruction set for the lint, build attributes, expected macros. After `project()` the compiler must select
that multilib and define those macros. Architecture tests in C use compiler macros. One flag set per build tree: BL0 and BL1 of
an FPU board use the hard-float ABI, and the lint refuses any coprocessor instruction in them. Reason: a toolchain without a
multilib falls back silently. Rejected: flags in board or toolchain files; feature macros from the build; a second flag set for
the boot stages (second multilib and SDK for no byte). Cost: 0; two compiler runs per configure.

**D10. Flags.** Choice: `-Os -g -ffreestanding -ffunction-sections -fdata-sections -fno-common`, warnings of the project plus
`-Werror=undef -Werror=date-time`, `-ffile-prefix-map` for source and build directory; link `-nostdlib -nostartfiles --gc-sections
--sort-section=alignment --orphan-handling=error --fatal-warnings`. LTO on for BL0 and BL1, off for firmware;
`samples/smp_demo` is also built as `smp_demo_lto` so that LTO keeps working. Reason and numbers: garbage collection removes
half of a small image (16,780 -> 7,812 [J]); data sections -8 to +96 [J] but needed to drop unused generated tables; LTO saves
7 to 12 % of boot code [J] and 3.8 % of a module host with 7 exports (30,356 -> 29,188 [J]); with the 27 exports of today's
sample it is 4.9 % (32,544 -> 30,952 [M]), and 16.5 % for the demo (7,876 -> 6,580 [M]).
Firmware LTO stays a reserve because the per-object size table is lost with it. Rejected: `-O2` (+32 to 37 % [N]), `-Oz` (equal),
a reproducibility target (second tree per board). For LTO, C functions that only assembly calls and objects that only a test
reads carry `KW_USED`, and `lib/libc` is compiled with `-fno-lto` (OPEN POINT 3). Flags given by hand: the words of `CMAKE_C_FLAGS` join the flags of
every set, so that the probe, the linker script, `cflags.txt`, the export step and the SDK see them as well; a `KW_CFG_` among them stops the configure
step (4.1).

**D11. One linker script template**, `arch/common/image.ld.in`, 123 lines, for every image kind and architecture, preprocessed
per image (3.4). No fragments, no linker sets: tables are C arrays. Reason: every line that the simulator board exercises is
the line the other boards use; an unknown section name is a link error. Rejected: one script per kind and architecture,
fragments in many directories. Cost: 0; at most 3 bytes of padding per section.

**D12. Data RAM layout.** Choice, from the base: boot share block, handler stacks (`kw_arch_hstack`, a C array of the
architecture), `.data`, `.bss`, `.kw_noinit`, free; `.kw_shared` in an uncached region when the SoC has one. Reason: an overflow
of a handler stack never reaches kernel data; the array size is proved by an `ASSERT`; the size tool sees the stacks. BL0 and
BL1 have only this stack and pin it to 2,048 bytes (the boot core's frame alone is 704 to 712 [J]). Rejected: stacks behind
`.bss` with the literal `16 *` (today). Cost: 0.

**D13. Vectors without VTOR.** Choice: BL0's ROM table forwards through word 0 of the boot share block at the base of data RAM
(`shared.md` 9, 10). The block has no size option: 48 bytes, plus 12 per secondary core, rounded up to 8. Reason: at the base
the address does not depend on the RAM size, so one ROM serves 64 and 128 KB parts. Rejected: the end of RAM; copying the table
to RAM (192 bytes). Cost: 48 bytes of RAM (64 with two CPUs, 88 with four), 32 bytes of ROM (arch-locks 3.12).

**D14. BL1 area.** Choice: devicetree fact `KW_DT_BL1_RAM_SIZE` (16 KB on every reference board), the last bytes of code RAM. The
firmware's *load image* must end below it (template `ASSERT`, size tool). Reason: BL1 runs there while it loads the firmware;
the number is frozen with the ROM, so no image may set it. Afterwards the firmware may use the area. Rejected: an option. Cost: 0.

**D15. Module arena.** Choice: no size option and no section. The template exports the unused rest of code RAM and data RAM; the
application gives one region to `kw_mod_init()`. Rejected: arenas reserved in the script. Cost: 0.

**D16. Devicetree step.** Choice: at configure time, per set, before the options; the generator prints the driver sources and
`kw_add_objects()` compiles exactly those; `drivers/` has no CMake file. Reason: the source list must be known when the build
graph is made; a new driver touches no shared file. Rejected: compiling every driver and letting the linker drop them. Until
step F3 a board gives its memory map in `KW_BOARD_MEMORY` (4.4). Cost: 0.

**D17. Size check on every image.** Choice: `scripts/kwsize.py` with an own ELF reader. The capacity of the memory regions is
always enforced. Budgets are lines of `boards/<board>/budgets.conf`; an image that matches no line does not configure, and neither does a line that
names no image or module of the tree. A failed
check leaves no `size.json`, so the next build fails again. Reason: owner's rule "every build measures and fails"; `size` hides
handler stacks and merges rodata into text. Rejected: a switch that turns the check off; budgets in CMake or the devicetree.
Cost: 0; under 0.1 s per image [M].

**D18. Instruction check on every ARM image and module.** Choice: `scripts/kwlint.py` (4.7). Reason: the assembler accepts
`msr basepri`, `cpsid f`, `mrs msplim` for Cortex-M0 without a word [J]; a wrong multilib shows as foreign instructions; C code
that reads CFSR on ARMv6-M shows as a literal. The ARMv6-M rule set is compared with the decoder of the in-tree simulator over
all 16-bit and 2.4 million 32-bit encodings: 0 differences [M]. The linker keeps the merged build attributes in the ELF, so a wrong `libgcc` shows there as well; weak
references are read from the objects with the compiler's `gcc-nm`, which also reads objects built with LTO (OPEN POINTS 1, 4). Rejected: trusting `-mcpu`;
parsing `objdump`. Cost: 0;
under 0.1 s per image [M].

**D19. Host tests.** Choice: 7 areas x 7 variants = 49 CTest tests, each run by `scripts/kwtest.py` under one lock per user and
machine, never repeated. Reason: every suite passes alone, 77 of 84 runs failed or hung with 28 processes at once [N]. A test passes only
with exit status 0 and a summary line with the expected core count, checks > 0 and no failure. Rejected: `RUN_SERIAL` alone (two
`ctest` processes overlap), `PASS_REGULAR_EXPRESSION` (CTest then ignores the exit status), retries. Cost: about 50 s [M]. Limit:
the lock keeps out other kw-rtos tests, not other programs. With a foreign load of 10 to 17 the 4-core suite hung until its 120 s
limit in 2 of 4 runs, today's binary as well as the new one [M]. The verdict stays FAIL, without a retry; the line that `kwtest.py` prints gives run
time, CPU time and load, so that a starved run can be told from a spinning one. Both time limits count only time in which the process could run: a
job that is stopped from outside, or a sleeping laptop, does not use them up (3.1.5, 4.6; OPEN POINT 19).

**D20. No check is lost.** Choice: the multiset of `CHECK()` condition texts (473 rows, 434 different) must contain the committed
baseline after a rename list and a removal list with reasons. Test functions are `static`: one that is not in the table does not
compile. Reason: the executed total depends on timing. Rejected: comparing executed totals; keys with function names. Cost: 0.

**D21. All boards from one place.** Choice: `scripts/kwbuild.py`: one tree per board, one after another, one table with PASS, FAIL,
NOT BUILT, FRONT END ONLY, SKIPPED. The targets `arm`, `modules`, `boards` ... of the host tree call it. Reason: CMake has one
toolchain per tree; a missing compiler must be visible, not skipped. Rejected: nested trees inside the host build directory,
`ExternalProject`, a scratch-tree matrix. Cost: 0.

**D22. Known build breakers** are fixed in step F0 (4.10) and pinned by compile-only sets on every board (`chk_max`, `chk_o2_up`,
`chk_min`, `chk_hist1`). The 32-core and `-O2` errors show with ARM GCC only, the `SHELL_HISTORY=1` error with host clang only [J].
Cost: with the accessor at the `&kw_cpus[x]` sites of `kw_kernel.c` and of the ports, `kw_kernel.o` gets 176 bytes smaller with one core (5,441 -> 5,265)
and 8 smaller with several [J]. `kw_self()` keeps plain indexing: converting it as well would cost 184 bytes on Cortex-M3 and 160 on Cortex-M0 over the
kernel objects of a one-core image [K] (4.10).

**D23. Boards.** `sim`, `emu_m0` (2 cores, runs on `scripts/kwemu`), `ref_m0` (2), `ref_m3` (4), `ref_m4f` (2), `ref_m7f` (2),
`ref_rv32` (2); 128 KB code RAM and 64 KB data RAM, the smallest chip of the owner's range, with the profile
`KW_PROFILE_SMALL`. The five `ref_*` boards are TEMPORARY placeholders, marked for tools (`KW_DT_PLACEHOLDER`), with a warning at
configure time and `-DKW_ALLOW_PLACEHOLDER=OFF` to refuse them. Every driver is enabled on at least one ARMv6-M and one ARMv7-M
board. Rejected: larger memories on the FPU boards (a second profile). Cost: 0.

**D24. RISC-V without a compiler.** Choice: a real toolchain file; without a GCC the state is NOT BUILT, or, when the host clang
accepts the target, every C source is parsed with the real flags: FRONT END ONLY. Reason: finds type errors and wrong CSR
syntax. It finds no assembler, linker or size problem. Rejected: a host compile with stub CSR functions. Cost: 0.

**D25. Modules are built against a staged SDK directory** of one image, never against its ELF. No option hash: the export keys
already cover struct layouts and the tick rate. Rejected: a hash over tagged options (refuses modules that use none). Cost: 0.

**D26. Presets and tree identity.** Choice: one Ninja preset per board, each with a `-make` twin in its own directory; CMake 3.21;
nothing generator-specific. A used tree refuses another board, CPU or cross prefix and stays usable. Cost: 0.

**D27. Generated files.** Choice: everything of a set is in `<build>/images/<set>/`, one producer per file, written only when the
text changes; gates are reports (`size.json`, `lint.txt`, `map.ok`), not stamps. The image function calls the export step (two commands: keys
and SDK, then the table; thin-layers) with the image's exact compile line, the list of its C sources and a dependency file. Reason: a changed struct must change the export keys. Cost: 0.

**D28. No C library.** Choice: 13 string routines in `lib/libc/string.c`, 300 bytes on Cortex-M0 and 338 on Cortex-M3 [M], and
`-lgcc`. Reason: newlib's are 2,232 [N]. Rejected: newlib-nano (430 [N]). Cost: no `printf` family from a library.

**D29. Priorities in samples** are relative: workers `KW_PRIO_LOWEST - 2`, logger `KW_PRIO_LOWEST / 2`; every result of
`kw_thread_create()` is checked and a failure calls `kw_fatal_hook()`. Reason: with 8 levels the fixed priority 20 was refused
and the demo ran without its 20 workers, unnoticed. `samples/modules/counter_app.c` gets `KW_PRIO_LOWEST / 2` in the
same step: with 8 levels the loader refuses its fixed 10 [K]. Rejected: 32 levels on boards (192 bytes per core more). Cost: 0.

**D30. Derived chips and boards.** Choice: `soc.cmake` may name one `KW_SOC_BASE`, `board.cmake` one `KW_BOARD_BASE`; everything a
derivative does not have comes from its base: variables, options and budgets value by value, other files as a whole; SoC and
board sources file by file. Directories outside the tree are added with `KW_EXTRA_ROOTS`; such a root may also bring bindings and drivers. A chain has
at most four names. A file that appears in a directory of a chain later is noticed by the next build. Details 4.11. Reason: owner's
requirement; a derivative holds only its differences, and adding one changes no file outside its directory. Rejected: copied
directories; overlays or fragments as a second mechanism; several bases. Cost: 0 bytes on the target [M: `ref_m3` is unchanged];
100 lines of CMake. A run-time erratum test costs 16 bytes of code per place and 4 of RAM [M: M0 and M3], the build-time form 0.

### 1.2 Open points (settled by the design review of 2026-12-24)

The records conflicted here, could not be carried out literally, or left a gap. Each point now ends with its decision. "Record changed" = the decision
record says something else now (`decisions/tree-build.md`, `decisions/shared.md`). The numbers are kept, because the text refers to them; 18 and 19
were requirements and limits without a number before.

1. **Build attributes.** The template was to be taken unchanged, but its `/DISCARD/` dropped `.ARM.attributes`, which the attribute check of the lint
   needs [M]. Settled, record changed: the template keeps them as a section that is not loaded, `.ARM.attributes 0 : { KEEP(*(.ARM.attributes)) }`
   (3.4). The linker merges the attributes of every input, so the lint reads them from the ELF and a wrong `libgcc` is seen as well. [C: 24 of 24
   links on M0, M3, M4F, M7, three kinds, with and without LTO; every load image identical to the one of the unchanged template; Cortex-M0 objects
   linked with the `libgcc` of ARMv7-M give `Tag_CPU_arch: v7` in the ELF and no message of the linker]
2. **Map check and `.kw_noinit`.** "Any discarded section `.kw_*` fails the image" contradicted "`.kw_noinit` is for anybody" and "an unreferenced
   subsystem costs nothing": the stack of an unused work queue would stop the build. Settled as read, record reworded: the sections `.kw_noinit` and
   `.kw_noinit.<x>` are exempt, every other `.kw_*` name is not (a misspelt `.kw_noinitt` is still found).
3. **LTO needs more than `KW_USED`.** The compiler adds calls of `memset()` and `memcpy()` after LTO has thrown the functions away: the module host
   does not link [M]. Settled as read, record corrected: component `libc` carries the option `-fno-lto`; there is still no `NO_LTO` flavour.
4. **Undefined weak symbols** are not in the linked ELF: `ld` 2.42 drops the symbol and replaces the call by a branch over it [M]. The first reading
   ("the lint looks at the objects; an LTO image is covered by its twin without LTO") left BL0 and BL1 unchecked, which are built with LTO and have no
   twin (TB-C09). Settled, record changed: the lint reads the symbols of the image's objects with the compiler's `gcc-nm`, which goes through the LTO
   plugin; a symbol that is an undefined weak reference in one object and defined in none is a finding (4.7). [C: `arm-none-eabi-gcc-nm` prints
   `w absent` and `T present` for objects with and without `-flto`; plain `nm` sees only `__gnu_lto_slim` in the LTO objects]
5. **`KW_CFG_SYS_WORKQ_PRIO`.** Its default is an expression, and the type `expr` is removed. Settled as read: `int 0..255`, default 255 = "one above
   the lowest", computed in C, as decided for `KW_CFG_MOD_APP_PRIO`.
6. **`KW_CFG_TIME_SLICE_TICKS`.** The record (gap G13) ordered 1..65535, which refuses 0, today's documented "no time slicing" (192 bytes less [N]).
   Settled, record changed: `int 0..65535`. The kernel tests `#if KW_CFG_TIME_SLICE_TICKS > 0` at both places that use the slice, so 0 is a working
   value, and the record gave no reason to take it away.
7. **"Binaries identical to F1" cannot hold for an image that moves to the template** (its addresses change). Settled as read, `shared.md` 19 and
   record 3.27 reworded: step F2a proves identity with the old link script through a temporary argument, then each image changes over with its
   measured delta (section 9).
8. **One-core images of a multi-core SoC.** The SoC layer chooses `KW_ATOMIC_SWLOCK`, which beats the dependent default `UP`; and an option that names
   a core (`KW_CFG_TICK_CORE=1` in the board layer) made every one-core image illegal (TB-C11). Settled: `cmake/kw_config.cmake` defines the list
   `KW_PINS_ONE_CORE` = `KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0` (from the first commit of F3 also
   `KW_CFG_IRQ_CORE=0`). The kinds `bl0` and `bl1` pin it; every other image or set for one core writes `PIN ${KW_PINS_ONE_CORE}` (`modhost`, the
   `chk_*` sets).
9. **Image kind in C.** Reset code and vector table differ in BL0 (`shared.md` 10), but the list of what `kw_autoconf.h` contains named no macro for
   the kind. Settled as read, `shared.md` 5 amended: it defines exactly one of `KW_IMAGE_BL0`, `KW_IMAGE_BL1`, `KW_IMAGE_FIRMWARE` in target sets.
10. **Arguments of `kw_add_host_test()`.** Driver tests need a devicetree and options. Settled as read: after `COMPONENTS` it takes every argument
    of `kw_add_objects()` and passes it on; an area without `kernel` in its list brings its own `main()`. New with TB-C12: `VARIANTS`.
11. **Stage-1 scripts.** "`script/*` stay", but `run_suite.cmake` loses its only user in F2, `build_id.cmake` and `file_sizes.cmake` in F6. Settled as
    read, record reworded: each is deleted by the step that removes its last use.
12. **Units of the interrupt priority rule**: devicetree levels against a raw BASEPRI value. Settled as the devicetree document reads it, `shared.md`
    11 amended: the level is shifted by `8 - KW_DT_IRQ_PRIO_BITS`; the rule is active when that fact exists. A second rule is new (TB-C10): a
    `KW_CFG_KERNEL_IRQ_PRIO` whose low `8 - KW_DT_IRQ_PRIO_BITS` bits are not 0 is an error.
13. **Compile-only sets and facts.** The rule "not more cores than cpu nodes" forbids 32 cores on a two-CPU board. Settled as read: `chk_*` sets have
    no devicetree and contain portable components only; architecture and SoC code is not compiled for 32 cores.
14. **Small additions** that the records did not name. Settled, all accepted (record 3.30): `KW_USED` lives in `kw/linker.h`; `kwconf.py check`;
    `kwbuild.py -D`; `kwcheck.py sources`; `tests/tools/`; `boot/<kind>/forbidden.txt` as the place of a deny list; `KW_BOARD_SKIP_IMAGES` until
    step F6.
15. **Derivation is newer than the decision records.** `FRAME.md` 8a is carried out as 4.11. Settled (record 3.29, `shared.md` 3 and 5): `KW_EXTRA_ROOTS`
    names roots outside the tree, which may hold `soc/`, `boards/`, `dts/bindings/` and `drivers/`; a name that exists twice, in the tree or in a
    root, is an error; a derivative includes the header or `.dtsi` of its base by name (`<kwref_arm/soc.dtsi>`); budgets follow the chain like
    options, so for one key a line of the derivative beats every line of its bases, also a kind line against a name line (the capacity of the regions
    is enforced in any case; a derivative that wants a ratchet writes its own name lines); the CPU kind stays a property of the board; the example
    derivatives are `emu_m0_s`, `kwref_arm_r1`, `kwref_arm_s`, `ref_m3_r2`, `ref_m3_s`, TEMPORARY like their bases. One change against the first
    reading: FRAME orders a short chain, so a chain has at most FOUR names (a derivative and three bases); a fifth stops the configure step.
16. **Derivation in the devicetree** (owner: dt-driver-model). Answered by the devicetree document, 3.17 and 3.6: (a) the search path of 3.5 is part of
    its `kw_dts_generate()` (its reference implementation does not have it yet); (b) `&label` of a node that does not exist stays an error, as in dtc:
    a derived SoC deletes an IP only if no board of the family names it, otherwise the derived board disables it after it has included its base;
    (c) references are resolved after the merge, so a property that is overridden may have named a deleted label; (d) a moved IP is deleted and
    written again under its label, because a node is named after its address. 4.11 repeats these as rules for the author of a derivative.
17. **Identity and errata** (8a, rules 5 to 7). Still open, and not in this area: the boot area decides the header field for SoC and board identity,
    the list of boards an image may also run on and the version of the ROM hand-off. arch-locks has decided the hook that reads the silicon revision (amended 2026-12-24, cross-area): `kw_soc_early_init()` on core 0, and
    `kw_soc_core_init()` for register writes that every core needs, in images with a kernel (arch-locks 3.5).
    What this area supplies is fixed: the CMake variables `KW_BOARD`, `KW_BOARD_CHAIN`, `KW_SOC_CHAIN` for packer and header generator, the `uses`
    lines of `kw_autoconf.h` (3.1.2) and the form of an erratum flag (4.11).
18. **`drivers/core/kw_device.c` and `chk_o2_up`.** From F3 on the generator returns `drivers/core/*.c` for every set, so the `chk_*` sets compile
    the driver core. The file of the devicetree area's reference implementation failed there: `err` could be used uninitialized in three of the file
    calls (GCC 13, `-O2`, no devices) [M]. Settled: the set is not weakened. The file calls are gone (thin-layers), so nothing is left to repair; that
    `kw_device.c` passes the set stays an acceptance item (4.4). In images the file is compiled at `-Os` like every other (thin-layers.md 8).
19. **Host tests on a busy or stopped machine.** The lock keeps out other kw-rtos tests, not other programs (D19). Settled in three parts. (a) The
    verdict stays FAIL without a retry, as the record orders. (b) The devicetree area asks that `kwtest.py` limit CPU time instead of wall-clock
    time, because this machine stops background jobs from outside and healthy runs then looked like deadlocks. Not taken literally: a deadlocked
    suite uses almost no CPU time and would hold the lock until CTest gives up. Instead the harness's 120 s and the wrapper's 150 s are counted in
    steps, at most 2 s per step, so that time in which the whole process did not run is not counted (3.1.5, 4.6), and the wrapper prints the CPU
    time. (c) Why a run under a real foreign load stalls is not established; the simulation already yields in its wait loops (`sched_yield()`,
    `usleep()`). It is a task of step F4 for arch-locks, the owner of `arch/sim` (section 8). Answered (amended 2026-12-24, cross-area; arch-locks 1.2 point 9): the
    build machine stops busy processes; the simulation is not the cause.

### 1.3 Findings of the check, and what was done

The check ran the prototypes of this area, of the devicetree area and of the modules area together. All 21 findings are accepted; none is rejected.

| Finding | Done | Where |
|---|---|---|
| TB-C01 component `arch` holds kernel code, so the BL0 image of 3.2.2 cannot be built | two components per architecture: `arch` (needs no kernel, every kind) and `arch_kernel` (the port; firmware and host). `kw_arm_start.c` of F2 serves all three kinds. `SOURCES_IF <option>=<value>`; an enum option without a value is an error [C: the selection, `expD.cmake`] | 2.1, 3.2.1, 3.2.2, 4.5, 4.9, 8 |
| TB-C02 step F3 as described breaks every host test | the commits that the integrator makes with F3 are listed; `kw_sim_bus.c` is the source of `arch` on `sim`; acceptance "49 of 49" | 4.4, 9 |
| TB-C03 `modhost` and the sample modules between F2 and F6 were never built and break | the F2 state is specified: the stage-1 link on a set without `arch`, `soc`, `board`, `libc`; relative priority of `counter_app`; target `test-modules-unicorn` | 2.2, 3.2.5, 4.10, 4.12, 9 |
| TB-C04 the export step is specified twice, and this document's version cannot build a module | `kw_image_exports()` and the SDK belong to `cmake/module.cmake` of the modules area; only the call is specified here | 3.5, 4.5 |
| TB-C05 the budgets of a board chain do not reach the modules | `KW_BUDGETS` is interface | 3.2.3, 8 |
| TB-C06 a file that a derivative gets later is ignored by a used build tree | the directories of both chains are watched; `uses` lines in `kw_autoconf.h` rebuild the sets [C] | 3.1.2, 4.11 |
| TB-C07 a chip outside the tree cannot bring a driver | `drivers/` in an extra root; a source with an absolute path is compiled as it is | 3.2.4, 3.5, 4.5 |
| TB-C08 options given through `CMAKE_C_FLAGS` bypass the configuration | `KW_CFG_` in it is an error; its other words join the flags of every set [C] | 3.2.4, 4.1, 4.5 |
| TB-C09 the weak-symbol check finds nothing in BL0 and BL1 | `gcc-nm` on the objects, with and without LTO [C] | 3.3.4, 4.7 |
| TB-C10 three ordered rules are missing | rules for the MPU guard, native atomics and a representable BASEPRI value; help text restored; MPU registers in the literal check [C] | 3.1.1, 4.7 |
| TB-C11 the pins of the boot kinds are incomplete | `KW_PINS_ONE_CORE` with `KW_CFG_TICK_CORE=0`; `KW_CFG_IRQ_CORE=0` and `KW_CFG_FPU=0` join with their blocks | 3.2.1, 4.3, 8 |
| TB-C12 an area cannot choose its variants | `VARIANTS` [C: the selection, `expD.cmake`]; area names without a dot; the modules area is `module` | 3.2.1, 3.2.7, 4.6, 8 |
| TB-C13 the work packages cannot be done as cut | C converts the test build and creates the placeholders; owners and the reference of C are named | 9 |
| TB-C14 `-Wundef` is only a warning in assembly | `-Werror=undef` for every language [C] | 4.5 |
| TB-C15 only the BL1 area is checked as the address of a vector table | rules for the base of the ROM and for base and end of code RAM [C] | 3.1.1 |
| TB-C16 `tool.sources` cannot be clean before F4 | rule `atomic-builtin` is switched on by F4 | 2.4, 6.1 |
| TB-C17 two files are missing from the plan | `include/kw/kw_arch.h` (F1), `README.md` (F2d) | 2.2, 2.3, 9 |
| TB-C18 the size claim of the accessor belongs to another change | accessor only at the `&kw_cpus[x]` sites of `kw_kernel.c` and the ports; record 3.22 reworded | D22, 4.10 |
| TB-C19 the harness needs `fw` | `KW_TEST_FW` | 3.1.5, 4.6 |
| TB-C20 inputs are ignored without a message | `DT_*` arguments against the `DTS` mode; budget lines that name nothing | 3.2.1, 3.3.3, 4.5 |
| TB-C21 integer suffix, blanks in paths, `.bin` of a refused image | one spelling of integers per option; the object list is split at line ends only; `.bin` only after the gates | 3.1.1, 3.3.1, 3.3.4, 4.5 |

**The decision records** carry these changes. `decisions/tree-build.md`, marked "review": its first paragraph, 3.3, 3.5, 3.8, 3.10, 3.11, 3.17, 3.18, 3.19, 3.22, 3.27, the
corrections of its section 2, gaps G1 and G13, question 8, and the new 3.29 (derivation) and 3.30 (small additions). `decisions/shared.md`, marked "amended 2026-12-24, tree-build
design review": sections 1, 3, 5, 11, 13, 18, 19 and the entry in its section 21, which also names what the other areas have to take over.

**Texts that differ from EXP** (EXP is the state before the review; this text wins). In the CMake texts of section 4 the changed places carry a
comment `# review`.

| File | Difference |
|---|---|
| `CMakeLists.txt` | `CMAKE_C_FLAGS` taken over, `KW_CFG_` in it refused; `kw_chain_watch()` |
| `cmake/kw_config.cmake` | `KW_PINS_ONE_CORE`, pins of `bl0` and `bl1`; `--uses` |
| `cmake/kw_image.cmake` | `-Werror=undef`; `KW_USER_FLAGS`; `SOURCES_IF` with a value; checks of the `DT_*` arguments; absolute driver paths; `--nm`; `.bin` after the gates; no `kw_image_exports()`; unused budget lines in `kw_finish()` |
| `cmake/kw_test.cmake` | `VARIANTS`, `KW_TEST_FW`, `arch_kernel` in `KW_TEST_COMPONENTS`, area names |
| `cmake/kw_chain.cmake` | at most four names; `kw_chain_watch()` |
| `cmake/toolchain/*.cmake` | `KW_GCC_NM` |
| `arch/*/CMakeLists.txt`, the samples' and tests' component lists | `arch` and `arch_kernel` |
| `arch/common/image.ld.in` | build attributes kept |
| `arch/arm/kw_arm_start.c` | serves `bl0` and `bl1` as well |
| `include/kw/kw_config.h` | range and help of two options, five rules |
| `scripts/kwconf.py` | `--uses`; one spelling of integers |
| `scripts/kwsize.py` | `unused` |
| `scripts/kwlint.py` | attributes of the ELF only; weak references through `--nm`; list split at line ends; MPU literals |
| `scripts/kwtest.py`, `tests/harness/kw_test.c` | counted time limits, CPU time in the verdict line; `KW_TEST_FW` |
| `mkproto.py` | accessor not in `kw_self()`; `counter_app` priority; `include/kw/kw_arch.h` listed |
| `tests/build/CMakeLists.txt`, `samples/modhost/CMakeLists.txt` | `${KW_PINS_ONE_CORE}`; `modhost` of F2 as in 4.12 |

## 2. Files

### 2.1 The tree

```
kw-rtos/
  CMakeLists.txt  CMakePresets.json  README.md
  cmake/                 build logic, no image sources
    toolchain/           arm-none-eabi.cmake, riscv.cmake, host.cmake
    profile/             small.cmake (KW_PROFILE_SMALL), test.cmake (KW_PROFILE_TEST)
    script/              helper scripts of stage 1 (OPEN POINT 11)
  arch/                  everything that knows CPU registers or assembly; per architecture the components "arch" (needs no kernel:
                         every image kind) and "arch_kernel" (the kernel port: firmware and host), 3.2.2
    common/              image.ld.in; code that architectures share (component arch_common: atomic emulation, locks, start of cores)
    arm/                 Cortex-M: kw_arm_*.c, kw_arm_*.S; include/kw_arch_cpu.h
    riscv/               RV32 machine mode: kw_rv_*.c, kw_rv_*.S; include/kw_arch_cpu.h (written, not compiled here)
    sim/                 host simulation: kw_arch_sim.c, kw_sim_bus.c; include/kw_arch_cpu.h
  soc/                   one directory per SoC: soc.cmake, soc.dtsi, kw_soc.h, kw_soc_asm.inc, soc.c. A derived SoC
                         names its base and has only the files that differ
    sim/                 the host
    emu_m0/              the chip that scripts/kwemu simulates
    emu_m0_s/            example of a derived chip: emu_m0 with one core and less RAM
    kwref_arm/           TEMPORARY placeholder SoC of the four ref_* ARM boards
    kwref_arm_r1/        TEMPORARY example of a silicon revision with an erratum
    kwref_arm_s/         TEMPORARY example of a derived chip: less RAM, an IP moved (from F3 on)
    kwref_rv32/          TEMPORARY placeholder SoC of ref_rv32
  boards/                one directory per board: board.cmake, board.dts, budgets.conf, optional board.c, abi/<image>.keys.
                         A derived board names its base and has only the files that differ
    sim/                 host tests
    emu_m0/  emu_m0_s/   Cortex-M0 on the simulator; its derived board
    emu_m0p/             derived from emu_m0: Cortex-M0+ with MPU and VTOR, for the stack guard test [step F4; amended 2026-12-24, cross-area]
    ref_m0/ ref_m3/ ref_m4f/ ref_m7f/ ref_rv32/     reference boards, every number TEMPORARY
    ref_m3_r2/           TEMPORARY example of a board revision: ref_m3 with chip revision r1
    ref_m3_s/            TEMPORARY example of a derived board on kwref_arm_s: an IP replaced, one removed (from F3 on)
  dts/
    common/              .dtsi files shared by SoCs
    bindings/            classes.json; <class>/<driver>.json, one binding per driver, names its sources
  kernel/                scheduler, threads, sync objects, IPC, heap, SMP, work queue, faults, kw_internal.h
  drivers/               no CMake file: the devicetree step names the sources
    core/                driver core
    <class>/             clock dma mmc i2c spi flash serial spmi timer watchdog hwlock block: <driver>.c, <class>_core.c
  subsys/                one directory per subsystem, each with its CMakeLists.txt: fs fw shell module emmc boot storage user
  lib/
    libc/                string.c and include/ (string.h, inttypes.h): target images only
    libgcc/              C files with the export lines of compiler helpers (thin-layers): group libgcc; kw_libgcc64.c, kw_libgcc64s.c (13:25)
    utils/  posix/       kernel library (CRC, ring, ...); POSIX layer
  boot/
    bl0/  bl1/           the two boot images; forbidden.txt = deny list of the lint
    common/              image header, slot selection: the same source in both
  include/kw/            public headers; drivers/<class>.h = class interfaces
  samples/               smp_demo/  modhost/  modules/  product/ (everything a product has, for the size gate: bus-class W11; INT-15)
  scripts/               kwconf.py kwelf.py kwsize.py kwlint.py kwcheck.py kwtest.py kwbuild.py (this area)
                         kwdtgen.py kwdt/ (devicetree)  kwid.py kwmod.py kwmod.ld (modules)  kwemu/ (simulator)
  tests/
    harness/             kw_test.*, kw_test_pool.*: the one host harness
    kernel/              areas kernel, ipc, sched
    subsys/<x>/          areas fs, fw, module, shell, later emmc, boot
    drivers/<class>/  boot/  lib/     host tests of those directories
    models/              register and chip models, usable on the host bus and under kwemu
    target/              test firmware for emu_m0 and the boards derived from it
    build/               compile-only sets
    emu/                 the simulator's own suite; paths/ (cycles, jumps and locks of the call paths, budgets.tsv; thin-layers);
                         run_layout.py, run_chain.py; emu_modules.py (optional, needs unicorn)
    tools/               unit tests of scripts/ and of the build system
    thin-allow.txt  removed-names.txt     lists for kwlint.py --thin and kwcheck.py --rule removed-names (thin-layers)
  third_party/littlefs/  unmodified
  doc/                   DESIGN.md PROGRESS.md BUILD.md; OPTIONS.md, SIZES.md, generated/{paths,exports}.md (generated, committed)
  build/                 build trees, not in git: host, <board>, <board>-make; summary.json
```

A build tree: `images/<set>/` (table 3.2.6), `gen/include/` (headers made from the bindings, once per tree),
`kw_options.cmake`, and in the host tree the test executables.

### 2.2 Where every existing file ends up

"F1", "F2" ...: the step that moves or changes it. Files not listed keep path and content.

| Today | Final | Step |
|---|---|---|
| `CMakeLists.txt`, `CMakePresets.json` | same path, new content (4.1, 3.2.8) | F2 |
| `README.md` | same path; its build chapter is rewritten: trees `build/<board>`, the targets of 3.2.5, options with `-DKW_CFG_X=v` (today it recommends `CMAKE_C_FLAGS`), module builds | F2d |
| `cmake/component.cmake`, `cross.cmake`, `fixed_setting.cmake`, `littlefs.cmake`, `nested.cmake` | same path, new content (section 4) | F2 |
| `cmake/python.cmake` | unchanged | - |
| `cmake/module.cmake` | same path; F2 only feeds it from the set handle, F6 rewrites it | F2, F6 |
| `cmake/script/run_suite.cmake` | deleted when `scripts/kwtest.py` runs the suites | F2 |
| `cmake/script/build_id.cmake`, `file_sizes.cmake` | deleted with the two-pass link | F6 |
| `cmake/toolchain/arm-none-eabi.cmake` | same path; adds the ASM compiler, `KW_GCC_NM` and the `KW_NOT_BUILT:` line | F2 |
| `arch/arm/cortex_m/kw_port.h`, `kw_board.h` | `arch/arm/include/kw_arch_cpu.h`; `kw_board.h` stays beside it until F4 turns it into `soc/<soc>/kw_soc.h`. `kernel/kw_internal.h` and the tests include `"kw/kw_arch.h"` (new, 2.3) instead of `"kw_port.h"` | F1, F4 |
| `arch/arm/cortex_m/kw_port.c`, `CMakeLists.txt` | `arch/arm/kw_arm_port.c`, split by F4 into the `kw_arm_*` files; `arch/arm/CMakeLists.txt` | F1, F4 |
| `arch/sim/kw_port.c`, `kw_port.h` | `arch/sim/kw_arch_sim.c`, `arch/sim/include/kw_arch_cpu.h` | F1 |
| `boards/ref_m3/board.cmake`, `boards/sim/board.cmake` | same path, new content (4.9) | F2 |
| `include/kw/kw_config.h` | becomes the option table (3.1.1) | F2 |
| `include/kw/kw_shell.h`, `kw_fs.h`, `kernel/kw_work.c`, `subsys/fw/kw_fw.c` | lose their option defaults; `kw_fs.h` checks all seven littlefs options | F2 |
| `kernel/kw_kernel.c`, `kw_internal.h`, `subsys/shell/kw_shell.c` | fixes of 4.10 | F0 |
| `kernel/CMakeLists.txt`, `subsys/CMakeLists.txt`, `samples/CMakeLists.txt`, `tests/CMakeLists.txt` | same path, new content; `tests/CMakeLists.txt` twice: in F2a for the unsplit suites, in F2c for the areas (section 9) | F2 |
| `samples/smp_demo/main.c` | priorities and result checks (D29) | F0 |
| `samples/smp_demo/board_stub.c` | deleted: reset code and vector table -> `arch/arm/kw_arm_start.c`; core id, IPI, core release -> `soc/kwref_arm/soc.c`, `kw_soc.h`; `memcpy`, `memset` -> `lib/libc/string.c` | F2 |
| `samples/smp_demo/link.ld` | deleted: `arch/common/image.ld.in` | F2 |
| `samples/modhost/link.ld` | deleted: the image needs the export table to survive garbage collection | F6 |
| `samples/modhost/main.c`, `modhost.h`, `CMakeLists.txt`, `samples/modules/*` | same path; F0 gives `counter_app.c` a relative priority (D29); F2 keeps the two-pass link of stage 1 on the objects of a set (4.12); F6 makes it an ordinary image with `EXPORTS ALL` (thin-layers) | F0, F2, F6 |
| `scripts/kwmod.py`, `scripts/kwmod.ld` | same path, rewritten by the modules area | F6 |
| `scripts/kwemu/*`, `tests/emu/*` (with `review_exc`, `review_insn`, `review_sys`) | unchanged; new `tests/emu/CMakeLists.txt` | F2 |
| `tests/test_main.c` | split: `tests/harness/kw_test.*`, `kw_test_pool.*`, `tests/kernel/test_kernel.c`, `test_ipc.c`, `tests/subsys/{fw,module,shell}/test_<x>.c` | F2 |
| `tests/test_sched.c`, `tests/test_fs.c` | `tests/kernel/test_sched.c`, `tests/subsys/fs/test_fs.c` | F2 |
| `tests/emu_modules.py` | `tests/emu/emu_modules.py` | F2 |

### 2.3 Files this area creates

| File | Content |
|---|---|
| `cmake/kw_cpu.cmake`, `kw_config.cmake`, `kw_image.cmake`, `kw_test.cmake` | 4.2, 4.3, 4.5, 4.6 |
| `cmake/kw_chain.cmake` | derived SoCs and boards, 4.11 |
| `cmake/kw_dts.cmake` | stand-in of 4.4; replaced by the devicetree area in F3 |
| `cmake/subdirs.cmake` | `kw_add_subdirectories([SKIP <dir>...])`: adds every direct sub-directory with a `CMakeLists.txt`, sorted (`file(GLOB ... CONFIGURE_DEPENDS)`). Used by `subsys lib samples boot tests tests/subsys tests/drivers tests/target`: a new directory needs no edit of a shared file |
| `cmake/profile/small.cmake`, `test.cmake`; `cmake/toolchain/riscv.cmake`, `host.cmake` | 5.2; 4.2 |
| `arch/common/image.ld.in`; `arch/arm/kw_arm_start.c` | 3.4; start code of ARMv7-M images of every kind until F4 (4.9) |
| `include/kw/cpu_kind.h`, `include/kw/linker.h` | 3.1.3, 3.1.4 |
| `include/kw/kw_arch.h` | step F1: one line, `#include "kw_arch_cpu.h"`, so that kernel and tests no longer name `kw_port.h`. Its content is the kernel's contract with the architecture: arch-locks (F4); the first commit of F3 adds what `kw/dma_map.h` needs (4.4) |
| `soc/{sim,emu_m0,kwref_arm,kwref_rv32}/soc.cmake`, `kw_soc.h`, `soc.c` | 4.9. The devicetree area adds `soc.dtsi`, the architecture area the hooks |
| `soc/emu_m0_s/soc.cmake`, `boards/emu_m0_s/{board.cmake,budgets.conf}`, `soc/kwref_arm_r1/{soc.cmake,kw_soc.h}`, `boards/ref_m3_r2/board.cmake` | the example derivatives, 4.11; nothing else is needed for them |
| `soc/kwref_arm_s/{soc.cmake,soc.dtsi}`, `boards/ref_m3_s/{board.cmake,board.dts}` | in F3; tested text in `EXP/f3/files` |
| `boards/{emu_m0,ref_m0,ref_m4f,ref_m7f,ref_rv32}/board.cmake`, `boards/*/budgets.conf` | 4.9, 3.3.3 |
| `lib/CMakeLists.txt`, `lib/libc/{CMakeLists.txt,string.c}`, `lib/libc/include/{string.h,inttypes.h}` | component `libc` (3.1.6) |
| `lib/libgcc/CMakeLists.txt`, `kw_libgcc.c`, `kw_libgcc64.c`, `kw_libgcc64s.c` | component `libgcc`; the two files that `kw_add_image()` adds for the groups `libgcc64`, `libgcc64s` (3.5; 13:25); the lines are text of modules-symbols 3.6 |
| `subsys/{fs,fw,module,shell}/CMakeLists.txt`, `boot/CMakeLists.txt`, `arch/common/CMakeLists.txt`, `arch/riscv/CMakeLists.txt` | component declarations (3.2.2) |
| `scripts/kwconf.py kwelf.py kwsize.py kwlint.py kwcheck.py kwtest.py kwbuild.py` | 3.3; complete in EXP |
| `tests/harness/*`, `tests/kernel/CMakeLists.txt`, `tests/subsys/*/CMakeLists.txt` | 3.1.5, 4.6 |
| `tests/check-inventory.tsv`, `.renames`, `.removed` | baseline = `understand/tests-check-inventory.tsv`; empty lists |
| `tests/build/CMakeLists.txt` | the `chk_*` sets (4.10) |
| `tests/target/CMakeLists.txt`, `tests/target/layout/*`, `tests/emu/run_layout.py`, `tests/emu/CMakeLists.txt` | 6.4 |
| `tests/tools/CMakeLists.txt`, `tooltest.py`, `elfbuild.py`, `test_*.py` | 6.1, 6.2; complete in EXP except `test_build_system.py` |
| `boot/bl0/forbidden.txt`, `boot/bl1/forbidden.txt` | `lfs_*`, `kw_thread_*`, `kw_kernel_*`, `kw_shell_*`, `kw_mod_*`, `kw_heap_*`, `*printf*`, `malloc`, `free`, one per line |
| `doc/BUILD.md`, `doc/OPTIONS.md`, `doc/SIZES.md` | how to build and read the reports (`BUILD.md` says that `EXPORTS ALL` is for development images on a chip with 128 KB of code RAM and a product names its modules with `EXPORTS_FOR`: 7.1, INT-15); generated tables |

### 2.4 Naming rules for new files

- C functions, types, objects `kw_`; macros `KW_`; options `KW_CFG_`, declared only in `kw/kw_config.h`; generated devicetree macros `KW_DT_`;
  linker symbols `__kw_*`, sections `.kw_*`, only the names of 3.4.
- New public headers have no second prefix: `kw/reg.h`, `kw/device.h`, `kw/linker.h`, `kw/drivers/<class>.h`. Exceptions, because they are split
  out of `kw_` headers: `kw/kw_err.h`, `kw/kw_arch.h`. Existing public headers keep their names and are not forwarded.
- Internal headers sit beside their sources and are included with quotes. `arch/<arch>/include/` and `soc/<soc>/` are on the include path of
  every set. `kw_soc.h` and `kw_soc_asm.inc` are included with `<>`: a quoted include in `soc/<base>/soc.c` would find the file of the base
  beside it before the one of the derived SoC [M]. Their include guard contains the SoC name.
- New sources: `kw_<name>.c` in `kernel`, `subsys`, `arch`, `lib` (except `string.c`); drivers `drivers/<class>/<driver>.c` with the driver name of
  the binding, class core `<class>_core.c`.
- CMake functions `kw_<verb>`, variables `KW_<NAME>`; a set or image name is a C identifier.
- `KW_USED` stands first in a definition (`KW_USED void *kw_sched_swap(void *sp)`, `KW_USED char shell_out[4096];`): `kwcheck.py` reads it there.
- A module build is recognised by `KW_MODULE_BUILD`, the simulation by `KW_CFG_SIM_BUS`; `#ifdef KW_CFG_...` is refused (always write `#if`).
- `kernel/`, `drivers/`, `subsys/`, `lib/`, `boot/common/` and `include/kw/` never name a SoC or board and use no `KW_SOC_*` or `KW_BOARD_*` macro but
  `KW_SOC_HAS_*`.
- `kwcheck.py sources` refuses, one rule each: `atomic-builtin` compiler atomics outside `arch/` and `kw/kw_atomic.h`; `module-flag` `#ifdef KW_MODULE`; `option-form`
  `#ifdef KW_CFG_...`; `option-place` an option declared elsewhere; `chip-name` a SoC or board name in shared code; `soc-include` a quoted include of `kw_soc.h`. The test
  `tool.sources` runs the last five from F2 on and `atomic-builtin` from F4 on: until the atomic layer exists, `kernel/` and `subsys/` hold 59 such sites [K].
- A host test area is named `[a-z][a-z0-9_]*` after its directory: `kernel`, `fs`, `module` (not `modules`), `drivers_core`. No dot: the CTest name is `<area>.<variant>`.

## 3. Interfaces

### 3.1 C interfaces

This area has no run-time functions. Its C surface is the option table, the generated header, three small headers, the start
contract and the test harness. Everything here compiles for Cortex-M0, M3, M4, M4F, M7, M7F and the host with the project's flags [M].

#### 3.1.1 `include/kw/kw_config.h`, the option table

State after step F2. Other areas append their blocks under their banner (`arch-locks`: 5.1 lists the names; `dt-driver-model`,
`modules-symbols`, `posix`) and their rules at the end; `KW_CFG_CLOCK_HZ` leaves with F4.

Grammar that `scripts/kwconf.py` accepts; anything else in a comment that starts with `/* @kwopt` is an error with file and line:

```
tag     := "/* @kwopt " NAME " " TYPE            the whole line; NAME = KW_CFG_[A-Z0-9_]+
TYPE    := "bool"                                 value 0 or 1
         | "int " LO ".." HI                      C integer literals, both required
         | "enum " SYM ("," SYM)+                 each SYM is #defined to an integer above the block
help    := the following lines up to the one that ends with "*/"
default := the lines from "#ifndef NAME", directly after the comment, to its matching "#endif". Inside only #if, #ifdef,
           #ifndef, #elif, #else, #endif, #error and "#define NAME VALUE"
VALUE   := integer literal | SYM | the name of a macro that this header or the compiler defines and that leads to one of the two
```

A name is declared once. A `KW_CFG_*` macro without a block is an error. A default cannot name a macro of another header.

Integers have ONE spelling per option. An option whose range ends above 2147483647 is unsigned in C (`KW_CFG_CPU_HZ`, `KW_CFG_CLOCK_HZ`): its default
carries the suffix `u`, and the tool writes its value with it. Every other option has no suffix anywhere, so that the assembler and the linker script can
read it. A layer may write decimal or `0x`, with or without `u`; `kwconf.py` writes decimal in the spelling of the option, and a default in the other
spelling is an error of the table. (Before the review a layer's `KW_CFG_HANDLER_STACK_SIZE=1024u` was written as given and ended as a syntax error in
`image.ld` [K].)

```c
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
 * Kernel tick frequency. KW_MS() compiles it into modules. */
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
 * How 32-bit atomic operations are made. One core: UP. Several cores: the SoC or board must choose. */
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
#define KW_CFG_FW 0            /* (OP-06) off by default */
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
#define KW_CFG_SHELL 0            /* (OP-06) off by default */
#endif

/* @kwopt KW_CFG_SHELL_LINE int 16..255
 * Longest command line, characters. */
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
#define KW_CFG_FS 0            /* (OP-06) off by default */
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
 * Erase cycles before littlefs moves metadata to another block; -1: never. */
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
 * Loader for module files (component module). (IP-9, OP-06: off by default like the other additional features; the images
 * that host modules set it. All four defaults change in one commit, which gives the images their CONFIG.) */
#ifndef KW_CFG_MODULES
#define KW_CFG_MODULES 0            /* (OP-06) off by default */
#endif

/* @kwopt KW_CFG_USERSPACE bool
 * User programs run unprivileged behind system calls. */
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
 * POSIX-named calls for user programs. */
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
#if KW_CFG_SHELL && !KW_CFG_MODULES
#error "KW_CFG_SHELL=1 needs KW_CFG_MODULES=1 until the module commands have left kw_shell.c"
#endif

#endif /* KW_CONFIG_H */
```

Rules added by the review, each tried with the compiler [C: `expA.sh`]:

| Rule | Why |
|---|---|
| `KW_ATOMIC_NATIVE` not on ARMv6-M and not on RISC-V without the A extension | the record orders "native atomics need exclusive-access instructions"; it was accepted for a Cortex-M0 [K]. The second half, a global monitor on several cores, is tested in C by arch-locks, because the table does not see `kw_soc.h` |
| `KW_CFG_MPU_STACK_GUARD` only on ARMv7-M | the record orders "the stack guard needs an ARMv7-M MPU"; it was accepted for a Cortex-M0, which has no MPU [K]. arch-locks widens the rule when it delivers the guard for the ARMv6-M MPU, and tests in C whether the SoC's core has an MPU at all |
| `KW_CFG_KERNEL_IRQ_PRIO` representable | with 3 priority bits the value 0x10 was accepted; BASEPRI keeps only the implemented bits, so 0 would be written, which masks nothing: every critical section of the kernel open, and all gates passed [K] |
| base of the ROM, base and end of code RAM multiples of 1024 | only the size of the BL1 area was checked. Code RAM at 0x10000040 built and passed every gate [K]. VTOR takes a table only at a multiple of the table size rounded up to a power of two; 1,024 bytes hold 16 + 240 entries |

The rule on `KW_CFG_TICK_CORE` is as it was; an image for one core meets it through `KW_PINS_ONE_CORE` (3.2.1).

#### 3.1.2 `<build>/images/<set>/kw_autoconf.h`

Written by `kwconf.py resolve`. Real output for `smp_demo` on the derived board `ref_m3_r2`, shortened; the four `uses` lines are new with the review and
show the state from F3 on, when the devicetree files exist:

```c
/* Generated by scripts/kwconf.py for set smp_demo (firmware, cortex-m3). Do not edit. */
/* uses kw_soc.h: soc/kwref_arm_r1/kw_soc.h */
/* uses kw_soc_asm.inc: soc/kwref_arm/kw_soc_asm.inc */
/* uses soc.dtsi: soc/kwref_arm/soc.dtsi */
/* uses board.dts: boards/ref_m3/board.dts */
#ifndef KW_AUTOCONF_H
#define KW_AUTOCONF_H
#include "devicetree_facts.h"
#define KW_IMAGE_FIRMWARE 1
#define KW_CPU_KIND 0x03u /* cortex-m3 */
#define KW_BOOT_CHIP_ID 19312 /* soc kwref_arm in soc/kwref_arm/soc.cmake */
#define KW_BOOT_BOARD_ID 18 /* board ref_m3_r2 in boards/ref_m3_r2/board.cmake */
#define KW_BOOT_CPU_ACCEPT 8 /* the kind of the build */
#define KW_CFG_NUM_CORES 4 /* board ref_m3 in boards/ref_m3/board.cmake */
#define KW_CFG_ATOMIC_BACKEND KW_ATOMIC_SWLOCK /* soc kwref_arm in soc/kwref_arm/soc.cmake */
#include "kw/kw_config.h"
#endif
```

| Line | Rule |
|---|---|
| `KW_IMAGE_BL0`, `KW_IMAGE_BL1`, `KW_IMAGE_FIRMWARE` | exactly one, `1`, in target sets; none in host sets |
| `/* uses <name>: <file> */` | one line per file name that the set takes from the directories of the SoC chain (every file there but `*.c`, `*.S`, `*.cmake`; the first directory, derivative first, that has the name) and one for `board.dts` of the board chain. They mean nothing to the compiler. They make the text of this header change, and so every object of the set rebuild, when the choice changes: a derivative gets a `kw_soc.h` that only its base had (4.11) |
| `KW_CPU_KIND` | number of the row in `kw/cpu_kind.h` |
| `KW_BOOT_CHIP_ID`, `KW_BOOT_BOARD_ID`, `KW_BOOT_CPU_ACCEPT` | (OP-04) the identity of the build for C code (updater, identity block): `KW_BOARD_BOOT_CHIP_ID` of the SoC chain, `KW_BOARD_BOOT_BOARD_ID` of the board chain, and the mask of the kinds in `KW_BOARD_BOOT_CPU_ACCEPT` (bit k = kind k; without the variable the kind of the build). Numbers without suffix, with an origin comment. All three when the chain sets chip and board id, else none; none in host sets |
| `KW_CFG_X v /* origin */` | only options that a layer sets, in table order. Origin: `soc <soc> in <file>`, `board <board> in <file>`, `image <set> in <file>`, `cache`, `image-cache`, `pin <kind or set> in <file>`; the SoC or board is the one of the chain that wrote the value |

Only preprocessor lines: the assembler and the linker script template read it too. `devicetree_facts.h` (devicetree area) defines, as
numbers without suffix, what this area uses: `KW_DT_ROM_BASE/SIZE`, `KW_DT_CODE_RAM_BASE/SIZE`, `KW_DT_DATA_RAM_BASE/SIZE`,
`KW_DT_BL1_RAM_SIZE`, `KW_DT_NUM_CPUS`, `KW_DT_IRQ_LINES`, `KW_DT_NUM_IRQS`, optional `KW_DT_SHARED_RAM_BASE/SIZE`,
`KW_DT_PLACEHOLDER`, `KW_DT_IRQ_PRIO_BITS`, `KW_DT_IRQ_PRIO_MIN`. In a set without devicetree it defines only `KW_DT_NUM_IRQS 0` and, from the generator on,
`KW_DT_NUM_HW_IRQS 0` and `KW_DT_IRQ_DEV_LEVELS 0` [step F3; amended 2026-12-24, cross-area; the last by the integration review, INT-04]; the generator's further facts (`KW_DT_IRQ_PRIO_LEVELS`, `KW_DT_IPI_*` and the like): devicetree document, 3.3.

#### 3.1.3 `include/kw/cpu_kind.h`

```c
/* CPU kinds: one byte, shared by the boot image header, the .kwm header and the build
 * (KW_CPU_KIND in kw_autoconf.h). An image or a module runs only on exactly its kind.
 * scripts/kwconf.py and scripts/kwmod.py read the rows: the first word of each comment is the
 * name that KW_CPU and --cpu take. cmake/kw_cpu.cmake holds the compiler flags of every row. */
#ifndef KW_CPU_KIND_H
#define KW_CPU_KIND_H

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
#define KW_CPU_KIND_HOST     0x7Fu  /* host           simulation */

/* Function addresses of this kind carry bit 0. */
#define KW_CPU_KIND_IS_THUMB(k) ((k) >= 0x01u && (k) <= 0x0Fu)

#endif /* KW_CPU_KIND_H */
```

#### 3.1.4 `include/kw/linker.h` and the start contract

```c
/* What arch/common/image.ld.in defines, and the attributes that place an object in one of its
 * sections. Only the addresses of the symbols mean something. */
#ifndef KW_LINKER_H
#define KW_LINKER_H

#include <stdint.h>
#include "kw/kw_config.h"

/* Keep although no C code refers to it: a function that only assembly calls, an object that only
 * a test or a debugger reads. Without it link-time optimisation removes the object. */
#define KW_USED __attribute__((used))

/* (thin-layers) A function whose body stands in a header and disappears in the caller. Write the prototype with it,
 * and the body, with it again, inside #ifndef KW_MODULE_BUILD. A module gets the plain prototype and calls the real function,
 * which one source file holds with KW_EXPORT_THIN() of kw/kw_export.h. The body uses no static function or object (C11 6.7.4p3). */
#ifdef KW_MODULE_BUILD
#define KW_THIN
#else
#define KW_THIN inline __attribute__((always_inline))
#endif

#if KW_CFG_SIM_BUS                      /* host: the object format has its own section rules */
#define KW_NOINIT
#define KW_ARCH_SHARED_DATA
#else
/* Start code neither loads nor clears it: stacks, module arena, bounce buffers. */
#define KW_NOINIT            __attribute__((section(".kw_noinit")))
/* Architecture code only: words that all cores see uncached. Zeroed by core 0 before another
 * core runs. */
#define KW_ARCH_SHARED_DATA  __attribute__((section(".kw_shared")))

extern const uint8_t  __kw_image_start[], __kw_image_end[];   /* raw load image */
extern const uint32_t __kw_data_load[];                       /* initial values of .data */
extern uint32_t __kw_data_start[], __kw_data_end[], __kw_bss_start[], __kw_bss_end[];
extern uint32_t __kw_shared_start[], __kw_shared_end[];       /* zeroed by core 0 at start */
extern uint8_t  __kw_hstack_start[], __kw_hstack_end[];
extern uint8_t  __kw_code_free_start[], __kw_code_free_end[]; /* firmware: rest of code RAM incl. the BL1 area */
extern uint8_t  __kw_data_free_start[], __kw_data_free_end[]; /* rest of data RAM */
extern uint8_t  __kw_boot_share[];                            /* == KW_BOOT_SHARE_BASE */
#endif

#endif /* KW_LINKER_H */
```

Start contract between the template and the architecture code (context: reset, no C environment):

1. The entry of every image is `kw_reset`, defined in `arch/<arch>/`. `.kw_vectors` holds exactly one object, first in the image. ARM: the
   vector table; word 0 = `kw_arch_hstack[0] + KW_CFG_HANDLER_STACK_SIZE`, word 1 = `kw_reset`, `16 + KW_ARCH_NUM_IRQS` words (BL0 with the relay:
   `16 + 32` on ARMv6-M whatever the chip's number of lines, `16 + KW_DT_IRQ_LINES` on another CPU [step F4; amended 2026-12-24, cross-area]). RISC-V: entry and trap table (code).
2. The architecture defines `uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE]`, 8-byte aligned, in `.kw_hstack`, with
   `KW_USED`. Nothing else goes there. The size is a power of two when the SoC derives the core number from the stack pointer.
3. In every image, also with one core, each core reads its number before its first stack access and parks unless it is core 0
   (`shared.md` 10). Core 0 sets its stack, copies `[__kw_data_load, +size)` to `[__kw_data_start, __kw_data_end)`, clears
   `[__kw_bss_start, __kw_bss_end)` and `[__kw_shared_start, __kw_shared_end)`, installs the vectors, calls `kw_soc_early_init()` and `main()`.
   All bounds are multiples of 4.
4. Start code touches nothing else: not the boot share block (except its word 0, when it installs vectors through the relay; core 0 of BL0 stores 0 there first, `shared.md` 10 rule 2), not
   `.kw_hstack`, not `.kw_noinit`.
5. There is no `__kw_stack0_top`, `__kw_export_*`, `__kw_arena_*` or `__kw_fixed_*` symbol. `gp` is not used on RISC-V.

#### 3.1.5 Test harness, `tests/harness/`

```c
/* The one test harness of the host suites. It keeps the names that the existing tests use, so the text of
 * no check changes. */
#ifndef KW_TEST_H
#define KW_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kw/kw.h"

#define NCORES KW_CFG_NUM_CORES

extern int kw_test_checks, kw_test_failures;     /* changed only with atomic adds */

/* Counts a failed check, prints "  FAIL <file>:<line>: <condition>" and flushes. Any kw thread or ISR. */
void kw_test_fail(const char *file, int line, const char *condition);

#define CHECK(cond) do { \
        (void)__atomic_add_fetch(&kw_test_checks, 1, __ATOMIC_RELAXED); \
        if (!(cond)) \
            kw_test_fail(__FILE__, __LINE__, #cond); \
    } while (0)

/* The tests of one executable, in run order. Each area defines the table once:
 *     KW_TESTS_BEGIN
 *         KW_TEST(test_sem_timeout)
 *         KW_TEST_NAMED("test_sched_guarantee", test_guarantee)
 *     KW_TESTS_END
 * Test functions are static void f(void): one that is missing from the table is an unused function,
 * which -Werror refuses. */
struct kw_test {
    const char *name;
    void (*fn)(void);
};
extern const struct kw_test kw_tests[];
extern const unsigned kw_ntests;
#define KW_TESTS_BEGIN           const struct kw_test kw_tests[] = {
#define KW_TEST(fn)              { #fn, fn },
#define KW_TEST_NAMED(name, fn)  { name, fn },
#define KW_TESTS_END             }; const unsigned kw_ntests = sizeof(kw_tests) / sizeof(kw_tests[0]);

/* Called once in the runner thread before the first test. Weak default: nothing. */
void kw_test_area_init(void);

extern kw_thread_t runner_thread;                /* thread "runner": priority 10, any core */

#endif /* KW_TEST_H */
```
```c
/* Thread pool and completion semaphore shared by the tests of one executable. A header of its own, because
 * tests/kernel/test_sched.c has a static object called done. Link kw_test_pool.c when you include it. */
#ifndef KW_TEST_POOL_H
#define KW_TEST_POOL_H

#include "kw_test.h"

#define STACK_WORDS 256
#define MAX_THREADS 200

extern kw_thread_t threads[MAX_THREADS];
extern uint32_t stacks[MAX_THREADS][STACK_WORDS];
extern uint32_t nthreads;
extern kw_sem_t done;

/* Creates the next pool thread. Prints a message and ends the program with status 2 when the pool is used up
 * or the creation fails. Runner thread. */
kw_thread_t *spawn(const char *name, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity);

/* n times CHECK(kw_sem_take(&done, 20000) == KW_OK). Runner thread. */
void wait_done(int n);

#endif /* KW_TEST_POOL_H */
```

`kw_test.c` holds `main()` and `runner()` with today's behaviour but for two things: `kw_kernel_init()`; `kw_fw_init()` only `#if KW_TEST_FW` (0 or 1, defined by
`kw_add_host_test()`: 1 when the component list holds `fw`, so that an area with the kernel and without the event framework links); thread `"runner"` (1,024-word stack,
priority 10, any core), `kw_sim_boot(NCORES)`, `kw_sim_start_ticker(300)`; then, in place of `alarm(120)` and `for (;;) pause();`, the main thread sleeps one second at a
time, adds the time that has passed, but at most 2 s per turn, and when the sum reaches 120 s prints `TIMEOUT: no end after 120 s` and ends the program with status 1. A
hang still ends; time in which the whole process was stopped from outside is not counted (OPEN POINT 19). The runner calls
`kw_test_area_init()`, then per table row prints `%-28s` name, runs it, prints `ok` or `FAILED`; then
`CHECK(kw_thread_stack_unused(&runner_thread) > 0);`, `"\n%d cores, %d checks, %d failures\n"`, exit status 0 or 1 (2 = harness error).
`kw_test_pool.c` defines the pool and a strong `kw_test_area_init()` with `kw_sem_init(&done, 0, 0)`.

#### 3.1.6 `lib/libc`

`lib/libc/include/string.h` declares, with the standard prototypes, `memcpy memmove memset memcmp memchr strlen strcmp strncmp strcpy strncpy strchr
strspn strcspn`; `string.c` implements them with byte loops, but `memcpy`, `memmove` and `memset` move words when the pointers are aligned to 4 (thin-layers.md 7, K3: 512 bytes in 1,314
instead of 6,156 cycles on M0, 18 -> 58 B [T]). `inttypes.h` only includes `<stdint.h>` (littlefs includes it; a bare-metal clang has
none). First-party target code uses no other C library header than these and the compiler's own (`stdint.h stddef.h stdarg.h stdbool.h`).

### 3.2 CMake interface

#### 3.2.1 Functions

```
kw_component(<name>
    SOURCES <file>...                        # .c or .S, relative to the calling directory
    [SOURCES_IF <KW_CFG_option>[=<value>] <file>...]   # may repeat; compiled only in sets where the option is not 0 or, with
                                             # =<value>, has exactly that value. An enum option needs the second form
    [INCLUDES <dir>...]                      # for every source of a set that contains the component
    [ENABLE <KW_CFG_bool_option>]            # whole component only where the option is 1
    [KINDS <bl0|bl1|firmware|host>...]       # kinds that may contain it; default: all
    [THIRD_PARTY]                            # C99, no warnings
    [TARGET_ONLY]                            # skipped in host sets
    [OPTIONS <flag>...])                     # extra flags for exactly these sources, after the flags of the set

kw_add_objects(<set>
    KIND <bl0|bl1|firmware|host>
    COMPONENTS <component>...
    [SOURCES <file>...]
    [CONFIG <NAME=VALUE>...]                 # image layer
    [PIN <NAME=VALUE>...]                    # structural values
    [DTS <full|boot|none>]                   # default: firmware full, bl0 and bl1 boot, host none
    [DT_OVERLAYS <file>...] [DT_MODULES <driver>...] [DT_ROOTS <name>...]
    [LTO <ON|OFF>]                           # default: ON for bl0 and bl1
    [DATA_SECTIONS <ON|OFF>]                 # default ON
    [OPTIMIZE <flag>])                       # default -Os (target), -O2 (host)

kw_add_image(<name> <every argument of kw_add_objects>
    [EXPORTS ALL | <group>... [EXPORTS_FOR <module>...]]      # (thin-layers) groups: modules-symbols 3.5; 3.5 below
    [GATES <file>...])                       # (IP-5) *.gates files for the image's own exports (group app); used with KW_CFG_USERSPACE=1

kw_add_host_test(<area> SOURCES <file>... [VARIANTS <name>...]
                 [COMPONENTS <component>... [<arguments of kw_add_objects but KIND, SOURCES>]])

kw_get_config(<set> <KW_CFG_option> <out-var>)       # resolved value; the symbol for an enum option
kw_declare_options()   kw_forbid_static_libraries()   kw_finish()     # called once, by the top-level file
kw_add_subdirectories([SKIP <dir>...])
```

Kinds pin values: `bl0`, `bl1`: the list `KW_PINS_ONE_CORE` (`KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0`), `KW_CFG_DRIVER_MODEL=0`,
`KW_CFG_HANDLER_STACK_SIZE=2048`; `host`: `KW_CFG_SIM_BUS=1`; every host test set: `KW_PROFILE_TEST` plus cores, tickless and backend of the variant. Any other image
or set for one core writes `PIN ${KW_PINS_ONE_CORE}` (OPEN POINT 8). An option that names a core, or that a boot image cannot honour, joins these pins in the commit that
adds its block: `KW_CFG_IRQ_CORE=0` joins `KW_PINS_ONE_CORE` (first commit of F3, 4.4), `KW_CFG_FPU=0` the pins of `bl0` and `bl1` (F4). Without this a legal value of the
board layer or of the command line, `-DKW_CFG_TICK_CORE=1`, made BL0 and BL1 illegal and stopped the whole tree [K].

`VARIANTS` chooses among the names of `KW_TEST_VARIANTS` and `KW_TEST_BACKEND_VARIANTS` (4.6). Without it an area runs with all of the first list, and an area without
`COMPONENTS` also with all of the second. A host test can be registered as a negative control, which passes only when the program fails or reaches its time limit (4.6) [step F4; amended 2026-12-24, cross-area]. A `DT_OVERLAYS`, `DT_MODULES` or `DT_ROOTS` that the `DTS` mode of the set would ignore is an error.

After `kw_add_objects(<set>)`: OBJECT libraries `<set>.normal` and `<set>.tp` (third party), and the handle, global properties
`KW_SET_<set>_DIR`, `_OBJECTS` (generator expressions, in link order: `SOURCES`, then components as listed), `_TARGETS`, `_SOURCES`, `_FLAGS`
(the exact C flags, `-include` included), `_INCLUDES`. After `kw_add_image(<name>)`: executable target `<name>.elf`, custom target `<name>` in `all`
that needs the three gates and the binary, and with `EXPORTS` the target `<name>.sdk`. The name `<name>.elf` is interface: other areas write
`$<TARGET_FILE:<name>.elf>`. `modhost` has this target only when it becomes an ordinary image; until then its target property `KW_ELF` names the file (4.12) [step F6; amended 2026-12-24, cross-area]. Global lists: `KW_COMPONENTS`, `KW_SETS`, `KW_IMAGES`.

Errors of the configure step (each names the set; all are cases of 6.2):

| Cause | Text contains |
|---|---|
| unknown component / kind not allowed | `no component '<c>'` / `component '<c>' may not be part of a <kind> image` |
| unknown option, wrong value, broken rule | the message of `kwconf.py` (3.3.1) |
| kind that the board does not build | `board <b> builds the kinds ...` |
| image with `DTS none`; no budget line | `an image needs the memory map of the board`; `every linked image needs a budget` |
| `-D<name>_KW_CFG_X` for a set that does not exist | `this build tree has no image or set '<name>'` |
| static library | `target '<t>' is a static library: use kw_component()` |
| set with the component `arch` and `KW_CFG_BOOT=1`, without `boot` or `crc` (OP-03) | `set <s>: component arch with KW_CFG_BOOT=1 needs the components boot and crc` |
| `KW_BOARD_BOOT_ALSO` with another chip id (OP-12) | `an image is linked for the memory map and the cores of one chip: <entry> names another chip id` |
| placeholder board with `KW_ALLOW_PLACEHOLDER=OFF` | `describes TEMPORARY placeholder hardware` |
| other board or CPU in a used tree | `was configured with KW_BOARD=<old>, which cannot change any more` |
| board, SoC or base that does not exist; exists twice; cycle | `KW_BOARD_BASE in <file>: no board '<b>'`; `exists more than once`; `is derived from itself` |
| file listed twice; `EXPORTS` on a boot image; component declared twice | `is compiled twice`; `only a firmware image has EXPORTS`; `declared twice` |
| `EXPORTS_FOR` without `EXPORTS` (thin-layers) | `EXPORTS_FOR needs EXPORTS` |
| `DT_OVERLAYS`, `DT_MODULES` or `DT_ROOTS` with `DTS none`; `DT_ROOTS` with `full`; `DT_MODULES` with `boot` | `need DTS full or DTS boot`; `DT_ROOTS belongs to DTS boot`; `DT_MODULES belongs to DTS full` |
| `SOURCES_IF` with an enum option and no value | `an enum option needs the form` |
| budget line that names no image or module of the tree | `no image or module '<name>'` |
| `KW_CFG_` in `CMAKE_C_FLAGS`; `CMAKE_ASM_FLAGS` given | `sets a KW_CFG_ option`; `CMAKE_ASM_FLAGS is not used` |
| chain of more than four names; `VARIANTS` with an unknown name | `is too long`; `no variant '<v>'` |

#### 3.2.2 Components after step F2

| Component | Declared in | Sources | Properties |
|---|---|---|---|
| `arch` | `arch/<arch>/CMakeLists.txt` | what needs no kernel. arm: `kw_arm_start.c` until F4, then the reset, parking, vector and stop code of arch-locks; sim: nothing in F2, `kw_sim_bus.c` from F3 (4.4); riscv: none yet | every kind |
| `arch_kernel` | same file | the kernel port. arm: `kw_arm_port.c`, split by F4 (context switch, tick, IPI, thread faults, MPU guard, FPU context); sim: `kw_arch_sim.c`; riscv: none yet | `KINDS firmware host`; sim: `INCLUDES .` |
| `soc`, `board` | `CMakeLists.txt` | every `*.c` and `*.S` of `soc/<soc>/`, `boards/<board>/` and of their bases; of files with one name the derivative's | every kind |
| `kernel` | `kernel/CMakeLists.txt` | `kw_kernel.c kw_sync.c kw_smp.c kw_ipc.c kw_heap.c kw_fault.c` | `INCLUDES . KINDS firmware host` |
| `work` | same | `kw_work.c` | `ENABLE KW_CFG_WORKQ KINDS firmware host` |
| `fw`, `module`, `shell` | `subsys/<x>/CMakeLists.txt` | `kw_fw.c`, `kw_module.c`, `kw_shell.c` | `ENABLE KW_CFG_FW` / `_MODULES` / `_SHELL`, `KINDS firmware host` |
| `fs` | `subsys/fs/CMakeLists.txt` | `kw_fs.c`; `SOURCES_IF KW_CFG_SHELL kw_fs_shell.c` | `ENABLE KW_CFG_FS KINDS firmware host` |
| `littlefs` | `cmake/littlefs.cmake` | `third_party/littlefs/lfs.c lfs_util.c` | `INCLUDES`, `ENABLE KW_CFG_FS`, `KINDS firmware host`, `THIRD_PARTY` |
| `libc` | `lib/libc/CMakeLists.txt` | `string.c` | `INCLUDES include TARGET_ONLY OPTIONS -fno-tree-loop-distribute-patterns -fno-lto` |
| `boot` (OP-03; boot-firmware F1) | `subsys/boot/CMakeLists.txt` | `kw_boot.c`; `SOURCES_IF KW_CFG_UPDATE kw_update.c`, `KW_CFG_UPDATE_SHELL kw_update_shell.c` | `ENABLE KW_CFG_BOOT`; the reset code of `arch` calls it: every firmware image lists `boot crc` |
| `libgcc` (thin-layers, step F6) | `lib/libgcc/CMakeLists.txt` | `kw_libgcc.c`: export lines only, no code | `TARGET_ONLY ENABLE KW_CFG_MODULES` |

`arch`, `soc`, `board` and `libc` never call the kernel and never include `kernel/kw_internal.h`: an image `KIND bl0 COMPONENTS arch soc board libc` links on every board
that has start code (6.2). A firmware or host set with the kernel lists `arch` and `arch_kernel`. A component may be empty (`arch` on `sim` until F3, both on `riscv`). Before the review there was one component `arch` with the port in it,
and the BL0 image below could not be compiled (`kw_internal.h: No such file or directory`, then six undefined kernel functions) [K].

Later steps add `arch_common` (F4; a file per backend is chosen with `SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK ...`; every firmware and host set with the
kernel then lists `arch arch_kernel arch_common`), `boot_common`, `crc` (`lib/utils/kw_crc.c`, every kind; there is no component `utils`) [step F6; amended 2026-12-24, cross-area] and so on the same
way. Image definitions:

```cmake
# samples/smp_demo/CMakeLists.txt
set(components kernel work fw arch arch_kernel soc board libc)       # F4 adds arch_common (amended 2026-12-24, cross-area); then boot crc (OP-03)
kw_add_image(smp_demo     KIND firmware COMPONENTS ${components} SOURCES main.c CONFIG KW_CFG_FW=1)          # off by default (OP-06)
kw_add_image(smp_demo_lto KIND firmware COMPONENTS ${components} SOURCES main.c CONFIG KW_CFG_FW=1 LTO ON)

# samples/modhost/CMakeLists.txt from step F6 on: the text of the modules document (its 3.9) with the two things that
# this area asks of it (section 8): arch_kernel in the list, the whole one-core list as pin. From F2 to F6: 4.12.
kw_add_image(modhost KIND firmware
  COMPONENTS modhost_api kernel work fw fs littlefs module shell boot crc arch arch_kernel arch_common soc board libc   # amended 2026-12-24, cross-area; OP-03
  PIN        ${KW_PINS_ONE_CORE}
  CONFIG     KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1            # default 0 (IP-9, OP-06)
  EXPORTS    ALL)                                               # (thin-layers) every group the image has

# boot/bl0/CMakeLists.txt (boot area)
kw_add_image(bl0 KIND bl0 COMPONENTS boot_common crc arch soc board libc SOURCES main.c)
```

#### 3.2.3 Board and SoC files (read before `project()`; they only set variables)

| Variable | File | Meaning |
|---|---|---|
| `KW_BOARD_BASE`, `KW_SOC_BASE` | board; SoC | name of the one base; absent: not derived |
| `KW_SOC` | `boards/<board>/board.cmake` | directory under `soc/` |
| `KW_CPU_DEFAULT`, `KW_CPU_CHOICES` | board | CPU kind; further kinds that `-DKW_CPU=` may select |
| `KW_BOARD_CONFIG` | board | list `NAME=VALUE`: board layer; a later entry of a name wins |
| `KW_BOARD_MEMORY`, `KW_BOARD_PLACEHOLDER` | board, until F3 | `rom=<base>:<size> code_ram=<base>:<size> data_ram=<base>:<size> bl1=<size> cpus=<n> irq_lines=<n>`, in this order, optional `shared_ram=<base>:<size>`; `ON` for placeholder hardware. Facts for several cores: 4.4 |
| `KW_BOARD_SKIP_IMAGES` | board, until F6 | images that this board cannot build yet. `emu_m0_s` sets `modhost` itself when `emu_m0` loses its list: 48 KB of data RAM are too few for it [step F4; amended 2026-12-24, cross-area] |
| `KW_SOC_CONFIG` | `soc/<soc>/soc.cmake` | list `NAME=VALUE`: SoC layer; must choose `KW_CFG_ATOMIC_BACKEND` |
| `KW_BOARD_BOOT_CHIP_ID`, `KW_BOARD_BOOT_CPU_ACCEPT` | SoC | chip id of the image header; list of CPU kind names that the chip executes (default: the kind of the build; OP-04, allowed by the chain check) |
| `KW_BOARD_BOOT_BOARD_ID`, `KW_BOARD_BOOT_ALSO` | board | board id; further `<chip>:<board>` of the SAME chip id (boot-firmware 5) |

In a derivative each variable is optional: a missing one has the value of the base; `KW_BOARD_CONFIG` and `KW_SOC_CONFIG` hold only the options
that differ. The files are read twice, so they contain nothing but `set()`.

What the top-level file and `cmake/kw_*.cmake` set for the CMake files of other areas (interface; nothing else in these files is):

| Variable | Meaning |
|---|---|
| `KW_ROOT`, `KW_BOARD`, `KW_SOC`, `KW_CPU`, `KW_ARCH` | tree, board, its SoC, CPU kind, `arm` / `riscv` / `sim` |
| `KW_BOARD_CHAIN`, `KW_SOC_CHAIN` | names, base first |
| `KW_BOARD_DIRS`, `KW_SOC_DIRS`, `KW_ROOTS` | their directories, absolute, derivative first; this tree, then `KW_EXTRA_ROOTS` |
| `KW_BUDGETS` | the `budgets.conf` files of the board chain, base first. Every call of `kwsize.py` passes ALL of them after `--budgets` and depends on all of them. `boards/${KW_BOARD}/budgets.conf` alone is wrong for a derived board, which may have no such file or one without the line: every module of `ref_m3_r2` failed to build that way [K] |
| `KW_PINS_ONE_CORE` | 3.2.1 |
| `KW_CPU_ISA`, `KW_CPU_ATTRS`, `KW_CPU_FLAGS`, `KW_CPU_COMPATIBLE` | row of the CPU table (4.2) |
| `KW_USER_FLAGS` | the words of `CMAKE_C_FLAGS` (4.1); already part of `KW_SET_<set>_FLAGS` |
| `KW_GCC_NM` | `<prefix>gcc-nm` of the cross toolchain, for the lint |
| global properties `KW_SET_<set>_*`, `KW_SETS`, `KW_IMAGES`, `KW_COMPONENTS` | 3.2.1; `KW_MODULES` is set by `kw_add_module()` of the modules area |

#### 3.2.4 Cache variables

| Variable | Default | Meaning |
|---|---|---|
| `KW_BOARD` | `sim` | board; fixed after the first configure |
| `KW_CPU` | empty | CPU kind; empty = `KW_CPU_DEFAULT`; fixed after the first configure |
| `KW_EXTRA_ROOTS` | empty | absolute directories with further `soc/<soc>/`, `boards/<board>/`, `dts/bindings/<class>/<driver>.json` and `drivers/<class>/<driver>.c`: a chip outside the tree brings the driver of its own IP. A class cannot be added outside (devicetree document, 3.17) |
| `KW_CROSS_COMPILE` | per toolchain file | tool prefix, with directory if not in `PATH`; fixed (host tree: for `KW_CROSS_BOARD`) |
| `KW_PYTHON` | `python3` | program name or absolute path; Python 3.12 |
| `KW_ALLOW_PLACEHOLDER` | `ON` | `OFF` refuses placeholder boards |
| `KW_CFG_<X>`, `<image>_KW_CFG_<X>` | empty | option of the tree / of one image; `cmake -LH` lists the first with help |
| `KW_CROSS_BOARD` | `ref_m3` | host tree: board of `arm`, `modules` |
| `KW_TEST_LOCK` | empty | host tree: lock file; empty = `/tmp/kw-rtos-host-test-<uid>.lock` |
| `KW_FRONT_END_ONLY` | `OFF` | RISC-V: set by `kwbuild.py` only |
| `CMAKE_C_FLAGS` | empty | extra compiler flags by hand (a sanitizer for the host tests, `-fstack-usage`); they join the flags of every set. Never an option: `KW_CFG_` in it is an error (4.1) |

#### 3.2.5 Targets

Host tree (`KW_BOARD=sim`):

| Target | Does |
|---|---|
| `all` | every host test executable, `chk_hist1` |
| `check` | builds, then `ctest -L ^area- -LE ^backend-`: 49 tests |
| `check-backends` | the variants with a label `backend-*` (exists from F4 on) |
| `check-tools` | `ctest -L ^tool$`: tool tests, source rules, check inventory |
| `check-emu` | the simulator's own suite; then `check-emu` of every board whose SoC is `emu_m0` or derived from it |
| `arm` / `modules` | tree of `KW_CROSS_BOARD`: everything and its size table / the sample modules |
| `boards` | every board but `sim`, derived ones included, going on after a failure |
| `test-modules` / `test-modules-unicorn` | module tests on the same boards as `check-emu` (exists from F6 on) / the target of that name in the tree of `KW_CROSS_BOARD`: `tests/emu/emu_modules.py`, needs the package unicorn (exists from F2 on: it is stage 1's `test-modules` under its final name) |
| `size-report`, `doc-sizes`, `doc-options` | all boards and the size table; `doc/SIZES.md`; `doc/OPTIONS.md` |
| `path-report`, `doc-paths` (thin-layers) | the table of `tests/emu/paths` (cycles, indirect jumps, locks, masked stretch per call path) on the terminal; the same as `doc/generated/paths.md` |
| `export-report` (thin-layers) | `kwsize.py exports` for every image with `EXPORTS`; `doc-sizes` writes it to `doc/generated/exports.md` |
| `check-all` | all CTest tests, all boards, the emulator tests (`check-emu`; from F6 also `test-modules`), the size table; stops at the first step that fails |

Target tree: `all` (images with gates, modules, compile-only sets), one target per image, `size-report`, `modules`, `test-modules-unicorn` (both defined in
`samples/modules/CMakeLists.txt`, on boards that build `modhost`), `check-emu` and, from F6, `test-modules` (`emu_m0` and derivatives).

#### 3.2.6 Files of a set, `<build>/images/<set>/`

| File | Made at | By | Depends on |
|---|---|---|---|
| `gen/devicetree_*` | configure | `kw_dts_generate()` | board, SoC, overlays, bindings, generator (`CMAKE_CONFIGURE_DEPENDS`) |
| `kw_autoconf.h`, `kw_autoconf.cmake`, `probe_flags.txt` | configure | `kwconf.py resolve` | `kw_config.h`, `cpu_kind.h`, the tool, CMake files, every `soc.cmake` and `board.cmake` of the chains, the list of the files in the directories of both chains (4.11) |
| `cflags.txt`, `objects.txt`, `sources.txt` | generate | `file(GENERATE)` | one entry per line, never used as `@file` |
| `image.ld` | build | C preprocessor | template, every included header (`DEPFILE`) |
| `exports.json`, `sdk/` (thin-layers) | build (`sdk/cflags.txt`: configure) | `kw_image_exports()` of the modules area (3.5), command `kwmod.py exports` | the C sources of the set, `cflags.txt`, `sources.txt`, tool, every header that the probe and the scan read (`DEPFILE`) |
| `kw_exports.c` | build | the same function, command `kwmod.py table` | `exports.json`, the module files of `EXPORTS_FOR` |
| `<name>.elf`, `<name>.map` | build | link | objects, `image.ld` |
| `<name>.bin` | build | `objcopy -O binary` | the ELF and the three reports of the next row: an image that a gate refuses has no `.bin` |
| `size.json`, `lint.txt`, `map.ok` | build | `kwsize.py`, `kwlint.py`, `kwcheck.py` | ELF, tool, every `budgets.conf` of the board chain / deny list |

`kw_autoconf.cmake`: one line `set(CFG_<NAME> "<value>")` per option; integers in decimal without suffix, enum options as symbol.

#### 3.2.7 CTest

| Item | Rule |
|---|---|
| names | `<area>.<variant>`, `emu.<name>`, `tool.<name>`; an area is `[a-z][a-z0-9_]*`: `kernel ipc sched fs fw module shell`, later `drivers_core`, `drivers_boot` and so on |
| variants | `c01 c02 c04 c16 c01t c04t c16t` (cores; `t` = tickless), backend `NATIVE`. From F4 also `c01-up`, `c02-swlock`, `c03-swlock`, `c04-swlock`, `c16-swlock`, `c04t-swlock`, `c02-synclock`, `c04-synclock`. An area runs with all of them (an area with `COMPONENTS`: with the first seven), or with those that its `VARIANTS` names |
| labels | `area-<area>`; `cores-01` ... `cores-16`; `tickless`; `backend-<name>`; `tool`; `emu`; `emu-self` |
| host test properties | `RESOURCE_LOCK kw_host`, `PROCESSORS` cores + 2, `TIMEOUT` 1800 (waiting for the lock counts) |
| other tests | plain `add_test()` with a label: a tool test is `tests/tools/test_<x>.py` (picked up by itself, exit status 77 = skipped); an emulator test calls a script of `tests/emu/` with the ELF files of the tree, `LABELS emu` |
| call | always `--no-tests=error` |

#### 3.2.8 `CMakePresets.json` (version 3)

Configure presets `host emu_m0 ref_m0 ref_m3 ref_m4f ref_m7f ref_rv32`: `{"generator": "Ninja", "binaryDir": "${sourceDir}/build/<name>",
"cacheVariables": {"KW_BOARD": "<name>"}}` (`host`: `sim`); for each a twin `<name>-make` with `"Unix Makefiles"` and `build/<name>-make`. A build preset of
the same name for each, plus `check` and `check-make` (`"targets": "check"`). Test presets `check`, `check-make`: `outputOnFailure`, `filter.include.label ^area-`,
`filter.exclude.label ^backend-`, `execution.noTestsAction error`. [M: listed, configured, built with the `-make` twins] A derived board gets no
preset: `cmake -S . -B build/<board> -G Ninja -DKW_BOARD=<board>`, or `kwbuild.py`.

### 3.3 Python tools

Python 3.12, standard library, run as `${KW_PYTHON} -B scripts/<tool>`. Messages: `<tool>: error: <text>` on standard error. Exit status 0 = good, 1 = the
checked thing is wrong, 2 = bad input or usage (`kwconf.py`: 1 for every error). Output is deterministic. A report is deleted first and written last,
through a temporary file and `os.replace()`; a configure-time output is written only when its text changes.

#### 3.3.1 `kwconf.py`

```
kwconf.py vars    --header H -o OUT.cmake         one empty cache entry per option, KW_OPTION_NAMES
kwconf.py resolve --header H --set NAME --kind bl0|bl1|firmware|host --cpu-kind NAME [--facts FILE]
                  [--layer 'ORIGIN:NAME=VALUE[,NAME=VALUE]...']... [--uses NAME=FILE]... [--boot-id 'ORIGIN:chip|board=N']... [--cpu-accept 'ORIGIN:KIND[,KIND]...'] -o OUT.h --cmake OUT.cmake --cc COMPILER --cflags-file FILE
kwconf.py check   --header H NAME...              status 1 and the nearest name for every unknown one
kwconf.py doc     --header H -o OUT.md            doc/OPTIONS.md
```

`--layer` lowest first, one per SoC and board of the chains; the first word of ORIGIN is `soc board image cache image-cache pin`, its end is the last colon.
`--cflags-file`: one argument per line. `--uses`: the `uses` lines of 3.1.2, in the order given. `--boot-id`, `--cpu-accept` (OP-04): the three identity lines of 3.1.2; an unknown kind name is an error with the nearest name. Integers are written in the one spelling of their option (3.1.1).
Messages (texts are tested):

```
board b: no option KW_CFG_NUM_CORE (did you mean KW_CFG_NUM_CORES?)
KW_CFG_NUM_CORES=64 (cache): must be 1..32
KW_CFG_NUM_CORES is pinned to 1 in bl0, but set on the command line to 2 for the same image
illegal configuration:
  KW_CFG_KERNEL_IRQ_PRIO needs BASEPRI, which this CPU does not have: it must be 0
bl0: KW_CFG_NUM_CORES pinned to 1, command line value 2 not applied           (notice on standard output, status 0)
```

#### 3.3.2 `kwelf.py` (library)

`Elf(path)`: `path type machine entry flags`, `segments` (tuples of the 8 header words), `sections` (`index name type flags addr offset size link info align
entsize lma stored`), `symbols` (`name value size type bind other shndx`), `contents(section)`, `symbol(name)`, `load_range()`, `attributes()`; `ElfError` for
anything that is not a complete 32-bit little-endian ELF file or whose load addresses overlap. `lma` = `p_paddr + sh_offset - p_offset` of the `PT_LOAD`
segment that contains the section's file bytes, else `sh_addr`. Fields read, little endian:

| Structure | Offset: field (width) |
|---|---|
| file header, 52 | 0 magic (4), 4 class = 1 (1), 5 data = 1 (1), 16 `e_type` (2), 18 `e_machine` (2; 40 ARM, 243 RISC-V), 24 `e_entry` (4), 28 `e_phoff` (4), 32 `e_shoff` (4), 36 `e_flags` (4), 42 `e_phentsize`, 44 `e_phnum`, 46 `e_shentsize`, 48 `e_shnum`, 50 `e_shstrndx` (2 each) |
| program header, 32 | `p_type p_offset p_vaddr p_paddr p_filesz p_memsz p_flags p_align` (4 each) |
| section header, 40 | `sh_name sh_type sh_flags sh_addr sh_offset sh_size sh_link sh_info sh_addralign sh_entsize` (4 each); types 1 PROGBITS, 2 SYMTAB, 8 NOBITS; flags 1 WRITE, 2 ALLOC, 4 EXEC |
| symbol, 16 | 0 `st_name` (4), 4 `st_value` (4), 8 `st_size` (4), 12 `st_info` (1: type = low 4 bits, bind = high 4), 13 `st_other` (1), 14 `st_shndx` (2) |
| `.ARM.attributes` | `'A'`; per vendor: length (4), name with NUL; per scope: tag (1; 1 = file), size (4), pairs of ULEB128 tag and value; tags 4, 5, 32, 65, 67 have a NUL-terminated string |

The modules area adds to this file, together with its owner (modules document 3.10): `Elf(path, data=None)`, the method `relocations()`, the function `read_archive(path)` and the
constants `SHT_RELA`, `SHT_REL`, `SHN_UNDEF`, `SHN_ABS`.

#### 3.3.3 `kwsize.py`

```
kwsize.py check   ELF --image NAME --kind bl0|bl1|firmware --board NAME --cpu NAME --facts devicetree_facts.h [--map FILE] --budgets FILE... -o size.json
kwsize.py module  FILE.kwm --name NAME --board NAME --budgets FILE... -o size.json
kwsize.py limits  NAME SELECTOR FILE...           merged limits; not 0 when no line matches (SELECTOR: kind:<kind> or module)
kwsize.py unused  --names NAME[,NAME]... FILE...  not 0, and one line "<file>:<line>: no image or module '<name>'", for every name line whose
                                                  selector (<image> or module:<name>) is not among the names
kwsize.py suggest SIZE.json...                    lines with measured + 3 %, rounded up to 64
kwsize.py report  [--md] [-o FILE] FILE.json...   size.json files, or build/summary.json
kwsize.py exports ELF --exports exports.json [--md] [-o FILE]     (thin-layers) per export group: names, table bytes, bytes of the functions,
                                                  bytes kept only for modules (a second link with an empty table)
```

`boards/<board>/budgets.conf`: `#` comments; lines `<selector> <key>=<bytes>...`; selector = image name, `kind:<bl0|bl1|firmware>`, `module:<name>` or
`module:*`; keys `load ram code rodata data bss stacks noinit`, for modules `file ram`; decimal or `0x`. A name line overrides the kind line key by key. A pair
(selector, key) may appear once per file. FILE...: the files of the board and its bases, base first; for each key the last file that has a limit for
the image wins (so a kind line of a derived board beats a name line of its base: OPEN POINT 15). A name line must name something: `kw_finish()` calls `unused` with the
images of the tree, the names in `KW_BOARD_SKIP_IMAGES` and, once `kw_add_module()` fills the global property `KW_MODULES`, `module:<name>` for every module; a line for
anything else stops the configure step (`smp_demos load=100` was accepted before and never applied, hidden by the kind line [K]). First contents on every reference board:

```
kind:bl0       load=16384  ram=4096
kind:bl1       load=16384  ram=8192
kind:firmware  load=114688 ram=65472
module:*       file=16384  ram=16384
```

(`ref_m3` has four CPUs: its capacity, 65,448, is below the 65,472 of the line and stops the build first.)

| Name | Meaning |
|---|---|
| `code` | executable sections: `.text` with the vector table and literal pools |
| `rodata`, `data`, `bss` | not writable; writable and stored; NOBITS |
| `stacks`, `noinit`, `shared` | sections `.kw_hstack`, `.kw_noinit`, `.kw_shared`. `.kw_boot_share` is reported apart |
| `load` | highest load address + 1 minus lowest = size of `<name>.bin`; code + rodata + data + at most 7 bytes of padding |
| `ram` | data + bss + stacks + noinit + shared |
| module `file`, `ram` | bytes of the `.kwm`; 4 x (image words at offset 4 + bss words at 8 + stack words at 16) |

`size.json` (one line per field here; `where` is `<file as given>:<line>`):

```
{"format": 1, "image": "smp_demo", "kind": "firmware", "board": "ref_m3", "cpu": "cortex-m3", "placeholder": true,
 "room": {"load": 114688, "ram": 65448}, "load_range": [268435456, 268443332],
 "sections": [{"name": ".text", "category": "code", "vma": 268435456, "lma": 268435456, "size": 7840}, ...],
 "objects": [{"object": "kw_kernel.c.obj", "code": 3718, "rodata": 5, "data": 0, "bss": 1060, "stacks": 0, "noinit": 0, "shared": 0}, ...],
 "sizes": {"code": 7840, "rodata": 36, "data": 0, "bss": 17832, "stacks": 2048, "noinit": 0, "shared": 0, "boot_share": 88, "load": 7876, "ram": 19880},
 "limits": [{"key": "load", "limit": 114688, "used": 7876, "where": "boards/ref_m3/budgets.conf:5"}, ...]}
```

`objects` is a text with the reason when there is no table (LTO, no map, map does not add up). A module report has `module`, `cpu_kind` and
`sizes {file ram image bss stack}` instead. Text report and `doc/SIZES.md`: one row per image: board (with `(placeholder)`), CPU, image, kind, the seven
categories, `load / room`, `ram / room`, tightest limit; then one line per board that was not built, with its state.

#### 3.3.4 `kwlint.py`

```
kwlint.py ELF --isa v6m|v7m|v7m-fp|none --cpu NAME [--attrs TAG=VALUE,!TAG,...] [--objects LIST --nm PROGRAM] [--deny FILE]... [--thin ALLOW] [--max N] [-o lint.txt]
```

LIST: the object files of the image, one per line; only the line ends separate them, a path may hold blanks [K]. PROGRAM: the compiler's `gcc-nm` (`KW_GCC_NM`),
which also reads objects built with LTO. Deny file: one shell pattern per line, `#` comments; an image with `KW_CFG_USERSPACE=0` is checked with `kw_gate* kw_user* kw_arm_svc*` (thin-layers).
`--thin ALLOW` (thin-layers): a function of at most 12 bytes that contains a call, a layer that only passes its arguments on, is a finding unless `tests/thin-allow.txt` names it (the real copies of one-jump functions). A finding is
`kwlint: <elf>: 0x<address> <function+0xoffset>: <encoding>: <reason>`; at most `--max` (10) are printed. The report is one line with the number of
instructions. Module builds call it on the module ELF without `--objects`; that ELF must keep `.ARM.attributes`.

#### 3.3.5 `kwcheck.py`

```
kwcheck.py discarded MAP [--sources LIST] [-o map.ok]
kwcheck.py inventory --baseline FILE.tsv [--renames FILE] [--removed FILE] FILE.c...
kwcheck.py inventory --list FILE.c...
kwcheck.py sources ROOT [--rule atomic-builtin|module-flag|option-form|option-place|chip-name|soc-include|
                                export-place|removed-names]...
```

(thin-layers) `export-place`: a `KW_EXPORT*()` line stands at file scope directly behind its function or in the block at the end of a class core, never in a header or a driver.
`removed-names`: none of the names of `tests/removed-names.txt` (thin-layers.md 12) in a source, header, script, test or `doc/` file outside `tests/check-inventory.removed`.

Inventory files: baseline = header line, then `file<TAB>line<TAB>function<TAB>condition`; renames = `old identifier<TAB>new identifier`; removed =
`condition<TAB>reason`, one line per occurrence. `#` starts a comment line.

#### 3.3.6 `kwtest.py`, `kwbuild.py`

```
kwtest.py run --exe PATH --cores N [--timeout 150] [--lock-timeout 1500] [--lock FILE]
kwbuild.py [--boards A,B|all] [--root DIR]... [--generator Ninja|"Unix Makefiles"] [--target T]... [--keep-going] [--require-all] [-j N] [-D NAME=VALUE]...
```

`kwtest.py` ends with `kwtest: PASS|FAIL <exe>: <summary line>; ran 2.5 s, waited 0.0 s for the lock, load 2.1 -> 3.0` and one line per problem; status 2 = not run. The line of a
run is `...; ran 2.5 s, used 1.9 s of CPU, waited 0.0 s for the lock, load 2.1 -> 3.0` from the review on. `--timeout` is counted as the harness counts its own limit
(3.1.5): in steps of half a second, at most 2 s per step.
**Negative controls** [step F4; amended 2026-12-24, cross-area]: `run` also has a mode that expects a failure or a time-out. The verdict is PASS if the program ends with a failure or is killed at
`--timeout`, and FAIL if it passes; the hard limit, the lock and the end of the whole process group stay as they are, and "not run" (status 2) stays "not run". CTest's
`WILL_FAIL` cannot replace it: it does not turn a time-out into a pass. First users: the controls of arch-locks 6.2 and of the devicetree document 6.2 and 6.4.
`kwbuild.py`: `all` = every board but `sim`, plus those of `DIR/boards/`; default generator Ninja when it is in `PATH`; default target `all`. It prints one row
per board and writes

```
build/summary.json: {"format": 1, "generator": "...", "targets": ["all"],
  "boards": [{"board": "ref_rv32", "tree": "<path>", "state": "FRONT END ONLY", "detail": "60 sources parsed; no RISC-V GCC", "seconds": 1.6}]}
```

### 3.4 The linker script template, `arch/common/image.ld.in`

Complete text: the file of the chief designer's record (12 of 12 links on Cortex-M0 and M3, three kinds, with and without a shared region [M]; also linked here for M4,
M4F, M7, M7F, with LTO, and executed on the simulator as `bl0`, `bl1` and firmware) with ONE change made by the review: the build attributes are kept as a section that
is not loaded instead of being discarded (OPEN POINT 1) [C: 24 links, every load image unchanged]. The line for RISC-V beside it is not link-tested, like the rest of the
RISC-V part:

```
/* kw-rtos image link script template (decision record tree-build, T11). Preprocessed per image. */
#define KW_ROUND_UP(x, a) (((x) + (a) - 1) / (a) * (a))
#if KW_DT_NUM_CPUS > 1
#define KW_BOOT_SHARE_SIZE KW_ROUND_UP(48 + 12 * (KW_DT_NUM_CPUS - 1), 8)
#else
#define KW_BOOT_SHARE_SIZE 48
#endif
#define KW_BL1_BASE (KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE - KW_DT_BL1_RAM_SIZE)
MEMORY
{
#if defined(KW_IMAGE_BL0)
    LOAD (rx)   : ORIGIN = KW_DT_ROM_BASE, LENGTH = KW_DT_ROM_SIZE
#elif defined(KW_IMAGE_BL1)
    LOAD (rwx)  : ORIGIN = KW_BL1_BASE, LENGTH = KW_DT_BL1_RAM_SIZE
#else
    LOAD (rwx)  : ORIGIN = KW_DT_CODE_RAM_BASE, LENGTH = KW_DT_CODE_RAM_SIZE
#endif
    DATA (rw)   : ORIGIN = KW_DT_DATA_RAM_BASE, LENGTH = KW_DT_DATA_RAM_SIZE
#ifdef KW_DT_SHARED_RAM_BASE
    SHARED (rw) : ORIGIN = KW_DT_SHARED_RAM_BASE, LENGTH = KW_DT_SHARED_RAM_SIZE
#endif
}
#ifndef KW_DT_SHARED_RAM_BASE
REGION_ALIAS("SHARED", DATA)
#endif
ENTRY(kw_reset)
SECTIONS
{
    .text :
    {
        __kw_image_start = .;
        KEEP(*(.kw_vectors))
        *(.text .text.*)
        *(.glue_7 .glue_7t .vfp11_veneer .v4_bx)   /* linker stubs (empty on Cortex-M) */
        . = ALIGN(4);
    } > LOAD
    .rodata :
    {
        *(.rodata .rodata.*)
#ifdef __riscv
        *(.srodata .srodata.*)
#endif
        . = ALIGN(4);
    } > LOAD
    .kw_ctors : { KEEP(*(.preinit_array .preinit_array.* .init_array .init_array.* .fini_array .fini_array.* .ctors .ctors.* .dtors .dtors.*)) } > LOAD
    ASSERT(SIZEOF(.kw_ctors) == 0, "constructors and destructors are not supported")
    .iplt     : { *(.iplt) }     > LOAD
    .rel.iplt : { *(.rel.iplt) } > LOAD
    .igot.plt : { *(.igot.plt) } > LOAD
    ASSERT(SIZEOF(.iplt) + SIZEOF(.rel.iplt) + SIZEOF(.igot.plt) == 0, "indirect functions are not supported")
    .kw_boot_share (NOLOAD) :
    {
        __kw_boot_share = .;
        . += KW_BOOT_SHARE_SIZE;
    } > DATA
    .kw_hstack (NOLOAD) : ALIGN(8)
    {
        __kw_hstack_start = .;
        KEEP(*(.kw_hstack))
        . = ALIGN(8);
        __kw_hstack_end = .;
    } > DATA
    .data : ALIGN(4)
    {
        __kw_data_start = .;
        *(.data .data.*)
#ifdef __riscv
        *(.sdata .sdata.*)
#endif
        . = ALIGN(4);
        __kw_data_end = .;
    } > DATA AT > LOAD
    __kw_data_load = LOADADDR(.data);
    __kw_image_end = LOADADDR(.data) + SIZEOF(.data);
    .bss (NOLOAD) : ALIGN(4)
    {
        __kw_bss_start = .;
        *(.bss .bss.*)
#ifdef __riscv
        *(.sbss .sbss.*)
#endif
        *(COMMON)
        . = ALIGN(4);
        __kw_bss_end = .;
    } > DATA
    .kw_noinit (NOLOAD) : ALIGN(8)
    {
        *(.kw_noinit .kw_noinit.*)
        . = ALIGN(8);
    } > DATA
    __kw_data_free_start = .;
    __kw_data_free_end = ORIGIN(DATA) + LENGTH(DATA);
    .kw_shared (NOLOAD) : ALIGN(4)
    {
        __kw_shared_start = .;
        *(.kw_shared .kw_shared.*)
        . = ALIGN(4);
        __kw_shared_end = .;
    } > SHARED
#ifndef KW_DT_SHARED_RAM_BASE
    __kw_data_free_start = .;
#endif
    __kw_code_free_start = ALIGN(__kw_image_end, 8);
#if defined(KW_IMAGE_FIRMWARE)
    __kw_code_free_end = KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE;
    ASSERT(__kw_image_end <= KW_BL1_BASE, "firmware load image reaches the BL1 area")
#else
    __kw_code_free_end = __kw_code_free_start;
#endif
    ASSERT(__kw_hstack_end - __kw_hstack_start == KW_CFG_NUM_CORES * KW_CFG_HANDLER_STACK_SIZE, "handler stack array does not match the configuration")
    ASSERT(__kw_boot_share == KW_DT_DATA_RAM_BASE, "boot share block must be the first bytes of data RAM")
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .note.GNU-stack .eh_frame*) }
    .ARM.attributes 0 : { KEEP(*(.ARM.attributes)) }
#ifdef __riscv
    .riscv.attributes 0 : { KEEP(*(.riscv.attributes)) }
#endif
    .debug_info 0 : { *(.debug_info .gnu.linkonce.wi.*) }  .debug_abbrev 0 : { *(.debug_abbrev) }
    .debug_line 0 : { *(.debug_line .debug_line.* .debug_line_end) }  .debug_frame 0 : { *(.debug_frame) }
    .debug_str 0 : { *(.debug_str) }  .debug_loc 0 : { *(.debug_loc) }  .debug_aranges 0 : { *(.debug_aranges) }
    .debug_ranges 0 : { *(.debug_ranges) }  .debug_line_str 0 : { *(.debug_line_str) }
    .debug_loclists 0 : { *(.debug_loclists) }  .debug_rnglists 0 : { *(.debug_rnglists) }
    .symtab 0 : { *(.symtab) }  .strtab 0 : { *(.strtab) }  .shstrtab 0 : { *(.shstrtab) }
}
```

Sections that code may use; every other name is a link error if something refers to it, and a finding of the map check if nothing does:

| Section | Who | Treatment |
|---|---|---|
| `.kw_vectors` | architecture, one object | first in the image |
| `.kw_hstack` | architecture, one array | first in data RAM behind the boot share block; not loaded, not cleared |
| `.kw_noinit` (`KW_NOINIT`) | anybody | C objects that are not loaded and not cleared |
| `.kw_shared` (`KW_ARCH_SHARED_DATA`) | architecture | zeroed by core 0; in the uncached region when there is one |
| `.text* .rodata* .data* .bss* COMMON` | compiler | constructors are a link error |

| Kind | Load image | Data RAM, ascending |
|---|---|---|
| `bl0` | ROM | boot share block, `.kw_hstack` (2,048), `.data`, `.bss`, `.kw_noinit`, `.kw_shared`, free |
| `bl1` | last `KW_DT_BL1_RAM_SIZE` bytes of code RAM | same |
| `firmware` | base of code RAM, must end below the BL1 area; then free up to the end of code RAM | same, one handler stack per core |

### 3.5 Contracts with the other generators

**Devicetree** (owner: dt-driver-model). `kw_add_objects()` calls, before the options are resolved:
`kw_dts_generate(<set> [BOARD_DTS <file>] [OVERLAYS <file>...] MODEL <full|none> [MODULES <driver>...] [ROOTS <name>...])`. `DTS full` -> `BOARD_DTS
<board.dts of the board, else of its nearest base> MODEL full`; `boot` -> the same with `MODEL none` and `ROOTS`; `none` -> `MODEL full` without a board file (empty
tables). It writes into `<build>/images/<set>/gen/` and sets in the caller's scope `KW_DT_DRIVER_SOURCES` and `KW_DT_CLASS_SOURCES` (relative to `drivers/` of this tree; the source of
a driver in another root is an absolute path and is compiled as it is), `KW_DT_INCLUDE_DIRS` (with `<root>/drivers` of every root that brings a binding), `KW_DT_PLACEHOLDER`. The set compiles exactly these files and `gen/devicetree_generated.c`. The top-level file sets before the first
call: `KW_SOC_DIRS`, `KW_BOARD_DIRS` (absolute, derivative first), `KW_ROOTS` (this tree, then `KW_EXTRA_ROOTS`), `KW_CPU_COMPATIBLE`, `KW_EXTRA_BINDINGS`
(`<root>/dts/bindings` of the extra roots; in the host tree also `tests/drivers/*/bindings`). Search path of the devicetree preprocessor (OPEN POINT 16):
`dts/common`, `${KW_SOC_DIRS}`, then `<root>/soc` and `<root>/boards` of every root. So `#include "soc.dtsi"` in a board file is the file of the SoC that is
built, `#include <kwref_arm/soc.dtsi>` the one of a base. [M: joined with the generator of that area: `ref_m3`, `ref_m3_r2`, `ref_m3_s`; host test `drivers_core`,
4,728 checks on 1, 2, 4 and 16 cores]

**Export step and SDK** (owner: modules-symbols, `shared.md` 15). This area only calls. For an image with `EXPORTS`, `kw_add_image()` has written `<dir>/cflags.txt` (the exact
C compile line of the image, one argument per line, `file(GENERATE)`) and `<dir>/sources.txt` (the C sources of the set, one per line, the same way) and has set the handle properties
`KW_SET_<name>_FLAGS`, `KW_SET_<name>_INCLUDES` and `KW_SET_<name>_SOURCES`; then it calls (thin-layers)

```cmake
kw_image_exports(<name> <dir> "<groups>" "<modules>" <objects-var>)    # defined in cmake/module.cmake, modules document 3.9
```

`<groups>` are the words of `EXPORTS`: `ALL` (every group the image has, but not `libgcc64` and `libgcc64s`), or a list; `<modules>` the targets of `EXPORTS_FOR`, or empty. `kw_add_image()` adds
`lib/libgcc/kw_libgcc64.c` or `kw_libgcc64s.c` to the sources of the set when `EXPORTS` names that group, also beside `ALL` (13:25). A word that is no group is an error of `kwmod.py`.
There are no manifest files: the tool finds the export lines by preprocessing the listed sources. The function reads the sources from the property, not from `sources.txt`, which exists only after the
configure step. A module target of `EXPORTS_FOR` names its file with the target property `KW_MODULE_FILE`.
`GATES <file>...` (IP-5) goes into the property `KW_SET_<name>_GATES`; with `KW_CFG_USERSPACE=1` `kw_image_exports()` hands the choice and these files to `kw_user_gates()` (posix-isolation 3.9), so that the gate tables hold the names of the export table and no others.

The function runs `kwmod.py exports` and `kwmod.py table`, makes `<dir>/exports.json`, `<dir>/kw_exports.c`, the directory `<dir>/sdk/` and the target `<name>.sdk`, and appends the object of the table (compiled with
the image's flags, never with LTO) to the list variable `<objects-var>` of the caller, which links it. The command line of the tool, the contents of the SDK, its `cflags.txt`
(written at configure time, because `kw_add_module()` reads it then), the baseline `abi/<image>.keys` of the board chain and `kw_add_module()` are specified in the modules
document. The top-level file includes `cmake/module.cmake` before the first image is defined.

This document used to print a second version of the function and of the SDK list. With it no module could be built: `sdk/cflags.txt` did not exist when `kw_add_module()`
read it, and `modhost.h` and `kwelf.py` were not in the SDK [K]. It is deleted here, and EXP's `kw_image_exports()` in `kw_image.cmake` goes with it.

## 4. Algorithms

The CMake texts below are the tested files of EXP with the changes of the review; each changed place carries a comment `# review` (list: 1.3), and those
lines have not been run in EXP yet. Invariants of the whole build:

- **I1** A set is one configuration. Every translation unit of a set is compiled with the set's `kw_autoconf.h` and is rebuilt when an option, a
  devicetree fact or a default changes, assembly included. A file of the SoC or board chain that appears or disappears is such a change (4.11).
- **I2** The configuration comes after the devicetree and before the source list. Nothing after it changes a value.
- **I3** Every generated file has one producer and is rewritten only when its text changes.
- **I4** An image target is up to date only if `size.json`, `lint.txt` and `map.ok` exist, and a tool writes its report only when its check passed.
  `<name>.bin` exists only when all three do: the link and every gate remove it first.
- **I5** The export step sees the compile line of the image, so a changed struct or option changes the keys. The keys do not depend on the choice of `EXPORTS`, and the
  table does not feed the keys: no cycle (thin-layers).
- **I6** CMake never decides by the name of a board or SoC, except `emu_m0` in the chain (which boards run on the simulator) and `sim`.

### 4.1 Top-level file

Order: board chain -> SoC chain -> CPU kind -> toolchain file -> `project()` -> checks -> option entries -> components -> tests, or images and modules -> `kw_finish()`.

```cmake
cmake_minimum_required(VERSION 3.21)

if(CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR
    "Build outside the source tree: cmake -S . -B build/host\n"
    "CMake has already left CMakeCache.txt and CMakeFiles/ here: delete them.")
endif()

set(KW_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(KW_BOARD sim CACHE STRING "Board to build for (a directory under boards/)")
set(KW_CPU "" CACHE STRING "CPU kind of include/kw/cpu_kind.h; empty: the board's default")
option(KW_ALLOW_PLACEHOLDER "Build for boards that describe TEMPORARY placeholder hardware" ON)
include(cmake/python.cmake)          # KW_PYTHON
include(cmake/fixed_setting.cmake)
kw_fixed_setting(KW_BOARD CHECK_ONLY)

# Read before project(), because project() is what looks for the compiler:
# board and its bases -> SoC and its bases -> CPU kind -> architecture, flags, toolchain file.
include(cmake/profile/small.cmake)   # KW_PROFILE_SMALL
include(cmake/profile/test.cmake)    # KW_PROFILE_TEST
include(cmake/kw_chain.cmake)
kw_read_chain(board BOARD "${KW_BOARD}")
kw_read_chain(soc SOC "${KW_SOC}")
set(kw_cpu "$CACHE{KW_CPU}")
if(kw_cpu STREQUAL "")
  set(kw_cpu ${KW_CPU_DEFAULT})
elseif(NOT kw_cpu STREQUAL KW_CPU_DEFAULT AND NOT kw_cpu IN_LIST KW_CPU_CHOICES)
  message(FATAL_ERROR "Board ${KW_BOARD} is built for ${KW_CPU_DEFAULT} ${KW_CPU_CHOICES}, not for '${kw_cpu}'")
endif()
include(cmake/kw_cpu.cmake)
kw_cpu_select(${kw_cpu})
kw_fixed_setting(KW_CPU CHECK_ONLY)
# CMake takes a CMAKE_TOOLCHAIN_FILE of the shell as if it were given with -D: that one is for other projects.
if("${CMAKE_TOOLCHAIN_FILE}" STREQUAL "$ENV{CMAKE_TOOLCHAIN_FILE}")
  unset(CMAKE_TOOLCHAIN_FILE CACHE)
  unset(CMAKE_TOOLCHAIN_FILE)
endif()
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE ${KW_ROOT}/cmake/toolchain/${KW_TOOLCHAIN}.cmake)
  # project() reads it, too, but after an error in there (no compiler) it goes
  # on to complain about the build program.
  include(${CMAKE_TOOLCHAIN_FILE})
endif()

# Every optimisation, debug and link flag is written in this tree: CMake must not add CFLAGS and LDFLAGS
# of the shell, nor the flags of CMAKE_BUILD_TYPE. An explicit -DCMAKE_C_FLAGS=... is taken over below.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{LDFLAGS})
project(kw_rtos LANGUAGES C ASM)
foreach(lang C ASM)
  foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_${lang}_FLAGS_${config} "")
  endforeach()
endforeach()
get_property(kw_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(kw_multi)
  message(FATAL_ERROR "kw-rtos needs a single-configuration generator: Ninja or Unix Makefiles")
endif()

# review: flags given by hand. A KW_CFG_ option among them would reach the compiler but not the probe,
# the linker script, cflags.txt, the export step and the module SDK: refused. The other words become
# part of the flags of every set (kw_add_objects), and CMake must not add them a second time.
foreach(lang C ASM)
  if("${CMAKE_${lang}_FLAGS}" MATCHES "KW_CFG_")
    message(FATAL_ERROR "CMAKE_${lang}_FLAGS sets a KW_CFG_ option. Write -DKW_CFG_X=v or "
                        "-D<image>_KW_CFG_X=v instead (cmake -LH lists the options).")
  endif()
endforeach()
if(NOT "${CMAKE_ASM_FLAGS}" STREQUAL "" AND NOT "${CMAKE_ASM_FLAGS}" STREQUAL "${CMAKE_C_FLAGS}")
  message(FATAL_ERROR "CMAKE_ASM_FLAGS is not used: CMAKE_C_FLAGS holds the extra flags for C and assembly")
endif()
separate_arguments(KW_USER_FLAGS NATIVE_COMMAND "${CMAKE_C_FLAGS}")
set(CMAKE_C_FLAGS "")
set(CMAKE_ASM_FLAGS "")

kw_fixed_setting(KW_BOARD)
kw_fixed_setting(KW_CPU)
kw_cpu_check()
list(JOIN KW_BOARD_CHAIN " <- " kw_boards)
list(JOIN KW_SOC_CHAIN " <- " kw_socs)
message(STATUS "kw-rtos: board ${kw_boards}, SoC ${kw_socs}, CPU ${KW_CPU}")

enable_testing()
include(cmake/component.cmake)
include(cmake/kw_config.cmake)
# Bindings beside dts/bindings: those of the trees outside and, for the host tests, those of the tests.
set(KW_EXTRA_BINDINGS)
foreach(kw_dir ${KW_EXTRA_ROOTS})
  file(GLOB kw_files CONFIGURE_DEPENDS ${kw_dir}/dts/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
endforeach()
if(KW_ARCH STREQUAL "sim")
  file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/drivers/*/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
endif()
include(cmake/kw_dts.cmake)
include(cmake/kw_image.cmake)
kw_chain_watch()                     # review: 4.11
kw_declare_options()

# Components first, then what is built from them.
add_subdirectory(arch/${KW_ARCH})
add_subdirectory(arch/common)
kw_chain_sources(SOC kw_files)
kw_component(soc SOURCES ${kw_files})
kw_chain_sources(BOARD kw_files)
kw_component(board SOURCES ${kw_files})
add_subdirectory(lib)
add_subdirectory(kernel)
add_subdirectory(subsys)
include(cmake/littlefs.cmake)

if(KW_ARCH STREQUAL "sim")
  include(cmake/kw_test.cmake)
  add_subdirectory(tests)
  include(cmake/nested.cmake)        # targets that build the trees of the boards
else()
  include(cmake/cross.cmake)
  include(cmake/module.cmake)
  add_subdirectory(boot)
  add_subdirectory(samples)
  if("emu_m0" IN_LIST KW_SOC_CHAIN)
    add_subdirectory(tests/target)   # test firmware that runs on scripts/kwemu
  endif()
endif()
add_subdirectory(tests/build)        # compile-only sets of configurations that broke before

kw_finish()
```

Traps this file closes, each seen in stage 1 or here: a changed `KW_BOARD` must be compared before the board file is read, or the wrong file is reported
as missing; a `CMAKE_TOOLCHAIN_FILE` of the shell looks like one given with `-D`; `unset(ENV{CFLAGS})` must come before `project()`, which copies
it into the cache; after an error inside `project()` CMake goes on and complains about something else, so the toolchain file is read once before.
`cmake/fixed_setting.cmake` gets one argument: `kw_fixed_setting(<var> [CHECK_ONLY])` compares with `<var>_FIXED` in the cache; on a difference it puts the
old value back and stops, so the tree stays usable. `CHECK_ONLY` does not record.

`CMAKE_C_FLAGS` (TB-C08). In stage 1 it was the only way to set an option, and the README recommends it for extra flags, so it will be used. Its words reached the compiler
but not the probe, `kw_autoconf.cmake`, the linker script, `cflags.txt`, the export step and the SDK: `-DCMAKE_C_FLAGS=-DKW_CFG_TICK_HZ=100` built an image with another tick
rate than every tool reported, and module keys for a firmware that did not exist; all gates passed [K]. Now a `KW_CFG_` in it stops the configure step, and its other words
move into `KW_USER_FLAGS`, which `kw_add_objects()` appends to the flags of every set: one place that everything sees. [C: `expC.sh`, host compiler and Unix Makefiles: the
words stand once on the compile line; `-DCMAKE_C_FLAGS=-DKW_CFG_TICK_HZ=100` is refused with status 1]

### 4.2 CPU table and toolchain files

```cmake
macro(kw_cpu_row kind)
  list(APPEND kw_cpu_kinds ${kind})
  if("${kind}" STREQUAL "${KW_CPU}")
    cmake_parse_arguments(kw_row "" "ARCH;TOOLCHAIN;COMPATIBLE;MULTILIB;ISA" "FLAGS;ATTRS;MACROS" ${ARGN})
    set(KW_ARCH         ${kw_row_ARCH})
    set(KW_TOOLCHAIN    ${kw_row_TOOLCHAIN})
    set(KW_CPU_FLAGS    ${kw_row_FLAGS})
    set(KW_CPU_COMPATIBLE "${kw_row_COMPATIBLE}")
    set(KW_CPU_MULTILIB "${kw_row_MULTILIB}")
    set(KW_CPU_ISA      ${kw_row_ISA})
    set(KW_CPU_ATTRS    ${kw_row_ATTRS})
    set(KW_CPU_MACROS   ${kw_row_MACROS})
  endif()
endmacro()

macro(kw_cpu_select kind)
  set(KW_CPU ${kind})
  set(kw_cpu_kinds)
  unset(KW_ARCH)
  kw_cpu_row(host          ARCH sim   TOOLCHAIN host          ISA none
             FLAGS -pthread -D_DEFAULT_SOURCE)     # with -std=c11 glibc hides the POSIX functions otherwise
  kw_cpu_row(cortex-m0     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m0 ISA v6m    MULTILIB thumb/v6-m/nofp
             FLAGS -mcpu=cortex-m0 -mthumb                    ATTRS 6=12 7=77 9=1 !10
             MACROS __ARM_ARCH_6M__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m0plus ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m0+ ISA v6m    MULTILIB thumb/v6-m/nofp
             FLAGS -mcpu=cortex-m0plus -mthumb                ATTRS 6=12 7=77 9=1 !10
             MACROS __ARM_ARCH_6M__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m3     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m3 ISA v7m    MULTILIB thumb/v7-m/nofp
             FLAGS -mcpu=cortex-m3 -mthumb                    ATTRS 6=10 7=77 9=2 !10
             MACROS __ARM_ARCH_7M__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m4     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m4 ISA v7m    MULTILIB thumb/v7e-m/nofp
             FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=soft   ATTRS 6=13 7=77 9=2 !10 !28
             MACROS __ARM_ARCH_7EM__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m4f    ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m4 ISA v7m-fp MULTILIB thumb/v7e-m+fp/hard
             FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16  ATTRS 6=13 7=77 9=2 10=6 27=1 28=1
             MACROS __ARM_ARCH_7EM__ __ARM_FP=4 __ARM_PCS_VFP)
  kw_cpu_row(cortex-m7     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m7 ISA v7m    MULTILIB thumb/v7e-m/nofp
             FLAGS -mcpu=cortex-m7 -mthumb -mfloat-abi=soft   ATTRS 6=13 7=77 9=2 !10 !28
             MACROS __ARM_ARCH_7EM__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m7f    ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m7 ISA v7m-fp MULTILIB thumb/v7e-m+fp/hard
             FLAGS -mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16  ATTRS 6=13 7=77 9=2 10=8 27=1 28=1
             MACROS __ARM_ARCH_7EM__ __ARM_FP=4 __ARM_PCS_VFP)
  kw_cpu_row(cortex-m7fd   ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m7 ISA v7m-fp MULTILIB thumb/v7e-m+dp/hard
             FLAGS -mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-d16     ATTRS 6=13 7=77 9=2 10=8 !27 28=1
             MACROS __ARM_ARCH_7EM__ __ARM_FP=14 __ARM_PCS_VFP)
  kw_cpu_row(rv32imc       ARCH riscv TOOLCHAIN riscv COMPATIBLE riscv ISA none            # MULTILIB: not verified, no compiler here
             FLAGS -march=rv32imc_zicsr_zifencei -mabi=ilp32
             MACROS __riscv __riscv_xlen=32 __riscv_compressed !__riscv_atomic)
  if(NOT DEFINED KW_ARCH)
    message(FATAL_ERROR "No CPU kind '${kind}'. cmake/kw_cpu.cmake knows: ${kw_cpu_kinds}")
  endif()
  if(KW_FRONT_END_ONLY)                            # the host clang as a parser (cmake/toolchain/riscv.cmake)
    list(PREPEND KW_CPU_FLAGS --target=riscv32-unknown-elf)
  endif()
endmacro()
```

`kw_cpu_check()`, after `project()`: `<cc> <flags> -print-multi-directory` must print the MULTILIB of the row; every macro of the row must (or with `!` must not) be in
`<cc> <flags> -E -dM -x c /dev/null`. All eight ARM rows hold for GCC 13.3.1 [M]; the RISC-V row is unverified. `ATTRS` are build attributes of the ARM ABI
(6 CPU architecture, 7 profile, 9 Thumb, 10 FP architecture, 27 and 28 float ABI); `!n` = absent.

Toolchain files find the compiler and nothing else. `arm-none-eabi.cmake`: today's file plus `CMAKE_ASM_COMPILER`, `KW_GCC_NM` (`<prefix>gcc-nm`: the lint reads the objects with it, LTO objects included; `riscv.cmake` sets
it too) and, before its error, the line
`-- KW_NOT_BUILT: no <prefix>gcc`, which `kwbuild.py` reads. `riscv.cmake`: prefixes `riscv32-unknown-elf-`, `riscv64-unknown-elf-`, `riscv-none-elf-`, then
`KW_NOT_BUILT: no RISC-V GCC`; with `-DKW_FRONT_END_ONLY=ON` it takes the host `clang`, forces the compiler checks and writes
`compile_commands.json`. `host.cmake` sets nothing; naming it keeps a toolchain file of the user's shell out of board `sim`. Another installation:
`-DKW_CROSS_COMPILE=/path/bin/arm-none-eabi-`.

### 4.3 Configuration

```
resolve(set, kind, cpu, facts, layers[lowest first]):
    for (origin, NAME=VALUE...) in layers:
        unknown NAME -> error with the nearest name; VALUE not of the type or out of range -> error
        if origin is a pin: an earlier pin, image CONFIG or image-cache value that differs -> error
                            an earlier cache value that differs -> notice
        value[NAME] = (VALUE, origin)                                       # the later layer wins
    text = the uses lines, include of the facts, KW_IMAGE_<KIND>, KW_CPU_KIND, "#define NAME VALUE /* origin */" in table order
           (an integer in the spelling of its option, 3.1.1),
           #include "kw/kw_config.h"
    write text to <out>.new; run  <cc> <flags of the set> -include <out>.new -E -dM -x c /dev/null
        fails -> print the texts of the #error lines, or the compiler's own messages when there is none; <out> stays as it was
    for every option of the table: follow its macro to a literal (or, for an enum, to one of its symbols); check type and range again
        (this is where defaults that depend on other options are checked)
    a KW_CFG_* macro without a block -> error
    write <out> and <out>.cmake if they changed; print the notices
```

The compiler, not the tool, evaluates `#if`, defaults and rules: there is one meaning of the header. The nearest name comes from
`difflib.get_close_matches(name, names, 1, 0.6)`. `kwconf.py vars` writes one empty cache entry per option with type, range, default and help; empty means "not set".

```cmake
set(KW_OPTION_TABLE ${KW_ROOT}/include/kw/kw_config.h)
set(KW_CONF ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwconf.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${KW_OPTION_TABLE} ${KW_ROOT}/include/kw/cpu_kind.h ${KW_ROOT}/scripts/kwconf.py)

# One empty cache entry per option, so that "cmake -LH" lists them and -DKW_CFG_X=v works.
macro(kw_declare_options)
  execute_process(COMMAND ${KW_CONF} vars --header ${KW_OPTION_TABLE} -o ${CMAKE_BINARY_DIR}/kw_options.cmake
                  RESULT_VARIABLE kw_rc ERROR_VARIABLE kw_err)
  if(kw_rc)
    message(FATAL_ERROR "${kw_err}")
  endif()
  include(${CMAKE_BINARY_DIR}/kw_options.cmake)       # the cache entries, KW_OPTION_NAMES
endmacro()

# kw_config_resolve(<set> KIND <kind> DIR <dir> FACTS <file> FLAGS <flag>... [CONFIG <N=V>...] [PIN <N=V>...])
# Writes <dir>/kw_autoconf.h and <dir>/kw_autoconf.cmake. Layers, lowest first: header default, SoC (base first),
# board (base first), image, -DKW_CFG_X=v, -D<set>_KW_CFG_X=v, pins (of the kind, then of the image).
# review: what every image or set for ONE core pins, whatever SoC, board and command line say (OPEN POINT 8).
# The first commit of F3 adds KW_CFG_IRQ_CORE=0 to the list, F4 adds KW_CFG_FPU=0 to the pins of the two boot kinds.
set(KW_PINS_ONE_CORE  KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0)
set(KW_KIND_PINS_bl0  ${KW_PINS_ONE_CORE} KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=2048)
set(KW_KIND_PINS_bl1  ${KW_KIND_PINS_bl0})
set(KW_KIND_PINS_firmware)
set(KW_KIND_PINS_host KW_CFG_SIM_BUS=1)

function(kw_config_resolve set)
  cmake_parse_arguments(A "" "KIND;DIR;FACTS" "FLAGS;CONFIG;PIN" ${ARGN})
  set(cache)
  set(image_cache)
  foreach(name ${KW_OPTION_NAMES})
    if(NOT "$CACHE{${name}}" STREQUAL "")
      list(APPEND cache "${name}=$CACHE{${name}}")
    endif()
    if(NOT "$CACHE{${set}_${name}}" STREQUAL "")
      list(APPEND image_cache "${name}=$CACHE{${set}_${name}}")
    endif()
  endforeach()
  # <origin>|<variable>, lowest first; the origin names the file where the value is written
  set(table)
  foreach(kind SOC BOARD)
    string(TOLOWER ${kind} word)
    foreach(name ${KW_${kind}_CHAIN})
      kw_find_dir(${word} ${name} file "")
      kw_short_path(${file}/${word}.cmake file)
      list(APPEND table "${word} ${name} in ${file}|KW_${kind}_CONFIG_${name}")
    endforeach()
  endforeach()
  kw_short_path(${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt file)
  list(APPEND table "image ${set} in ${file}|A_CONFIG" "cache|cache" "image-cache|image_cache"
                    "pin ${A_KIND} in cmake/kw_config.cmake|KW_KIND_PINS_${A_KIND}" "pin ${set} in ${file}|A_PIN")
  set(layers)
  foreach(layer ${table})
    string(REGEX MATCH "^(.*)[|](.*)$" layer "${layer}")
    if(${CMAKE_MATCH_2})
      list(JOIN ${CMAKE_MATCH_2} "," values)
      list(APPEND layers --layer "${CMAKE_MATCH_1}:${values}")
    endif()
  endforeach()
  foreach(use ${KW_CHAIN_USES})                      # review: the files taken from the chains (4.11)
    list(APPEND layers --uses "${use}")
  endforeach()
  list(JOIN A_FLAGS "\n" flags)
  file(WRITE ${A_DIR}/probe_flags.txt "${flags}\n")
  execute_process(
    COMMAND ${KW_CONF} resolve --header ${KW_OPTION_TABLE} --set ${set} --kind ${A_KIND} --cpu-kind ${KW_CPU}
            --facts ${A_FACTS} ${layers} -o ${A_DIR}/kw_autoconf.h --cmake ${A_DIR}/kw_autoconf.cmake
            --cc ${CMAKE_C_COMPILER} --cflags-file ${A_DIR}/probe_flags.txt
    RESULT_VARIABLE rc OUTPUT_VARIABLE notices ERROR_VARIABLE err OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(rc)
    message(FATAL_ERROR "${set}: ${err}")
  endif()
  if(notices)
    message(NOTICE "${notices}")
  endif()
endfunction()

# kw_get_config(<set> <KW_CFG_option> <out-var>): the resolved value; the symbol for an enum option.
function(kw_get_config set option out)
  get_property(dir GLOBAL PROPERTY KW_SET_${set}_DIR)
  if(NOT dir)
    message(FATAL_ERROR "kw_get_config: no set '${set}'")
  endif()
  include(${dir}/kw_autoconf.cmake)
  string(REGEX REPLACE "^KW_CFG_" "" name "${option}")
  if(NOT DEFINED CFG_${name})
    message(FATAL_ERROR "kw_get_config: no option '${option}'")
  endif()
  set(${out} "${CFG_${name}}" PARENT_SCOPE)
endfunction()

# A misspelt -DKW_CFG_X or -D<image>_KW_CFG_X must not be ignored. Called when every set exists.
function(kw_check_option_names)
  get_cmake_property(vars CACHE_VARIABLES)
  get_property(sets GLOBAL PROPERTY KW_SETS)
  set(unknown)
  foreach(var ${vars})
    if("$CACHE{${var}}" STREQUAL "")                  # not set; also an entry of an option that is gone
      continue()
    endif()
    if(var MATCHES "^(([A-Za-z0-9_]+)_)?(KW_CFG_[A-Za-z0-9_]*)$")
      set(prefix "${CMAKE_MATCH_2}")
      set(option "${CMAKE_MATCH_3}")
      if(NOT option IN_LIST KW_OPTION_NAMES)
        list(APPEND unknown ${option})
      elseif(prefix AND NOT prefix IN_LIST sets)
        message(FATAL_ERROR "-D${var}: this build tree has no image or set '${prefix}'. It has: ${sets}")
      endif()
    endif()
  endforeach()
  if(unknown)
    execute_process(COMMAND ${KW_CONF} check --header ${KW_OPTION_TABLE} ${unknown} ERROR_VARIABLE err)
    message(FATAL_ERROR "On the command line or in the cache: ${err}Remove it with cmake -U<name>.")
  endif()
endfunction()
```

### 4.4 Memory map until the devicetree step exists

F2 needs facts before F3 delivers the generator. `cmake/kw_dts.cmake` of F2 has the final signature, reads `KW_BOARD_MEMORY` and `KW_BOARD_PLACEHOLDER`, writes
`gen/devicetree_facts.h` with the macros of 3.1.2 (`KW_DT_IRQ_PRIO_MIN 255`, `KW_DT_NUM_IRQS 0`; no `KW_DT_IRQ_PRIO_BITS`, so the two rules on it rest until F3), and returns
no sources. A missing or misplaced entry is an error.

**Stand-in facts for several cores** [step F4; amended 2026-12-24, cross-area]. The architecture code of F4 needs four facts more in every image of a board with several cores: `KW_DT_IRQ_PRIO_BITS`
(Arm), `KW_DT_IPI_IRQ`, `KW_DT_IPI_IRQ_PRIO`, `KW_DT_IPI_REG_BASE` (arch-locks 8). Work package 5 of F4 adds them to the stand-in if it starts before the generator of F3 is
merged; else it takes them from the generator, which replaces the stand-in. Values: the TEMPORARY ones of the devicetree document 3.4 for the boards on `kwref_arm`
(3 bits, on the Cortex-M0 2; line 31, level 3, 0x4000b000), those of the simulator for `emu_m0` (2 bits, line 31, level 3, 0x40001000). With `KW_DT_IRQ_PRIO_BITS`
defined the two rules on it are active.

F3 replaces the file and deletes the two variables from every `board.cmake`. That is not the whole change (TB-C02). From F3 on the generator returns `drivers/core/*.c` for
every set, also for one without a board file, and on the host these need the simulated bus; and the headers and rules of the devicetree area test options and use barriers
that F4 delivers. Without the commits below none of the 49 host tests links after F3 (undefined `kw_sim_bus_read`, `kw_sim_bus_write`, `kw_arch_irq_disable`; with the bus
added, `kw_arch_busy_wait` twice) and the target build stops at `"KW_CFG_ARM_CACHE" is not defined` [K]. The integrator makes them with or before the first commit of the
devicetree area (work packages 0 and D1 of its document):

| # | Commit of the integrator | Why |
|---|---|---|
| 1 | `arch/sim/CMakeLists.txt`: `kw_sim_bus.c` becomes the source of component `arch`; in the same commit `kw_arch_busy_wait()` leaves `arch/sim/kw_arch_sim.c` | every host set lists `arch`, so every host set gets the bus, and the function exists once [K: `kernel.c01`, `kernel.c04`, `sched.c04` pass in this state] |
| 2 | `kw_config.h`: the blocks of the devicetree area and, under the banner of arch-locks with default 0, `KW_CFG_ARM_CACHE`, `KW_CFG_ARM_DCACHE`, `KW_CFG_IRQ_CORE`; `KW_CFG_IRQ_CORE=0` joins `KW_PINS_ONE_CORE` | code and rules of the devicetree area test them; F4 takes the three blocks over |
| 3 | a first content of `include/kw/kw_arch.h` (`kw_barrier()`, `kw_arch_mb()`) and `kw_smp_mb()` in `kw/kw_atomic.h` | `kw/dma_map.h` needs them; F4 replaces them |
| 4 | `kw/kw.h` includes `kw/kw_err.h`, in the commit of the devicetree area that adds the header | `kw.h` has one owner |

Acceptance of F3 beyond `shared.md` 19: 49 of 49 host tests still pass; the `chk_*` sets compile with the driver core in them (OPEN POINT 18); `tool.sources` stays clean; `modhost.elf` and the three `.kwm` files still build (4.12).
`arch/sim/kw_arch_sim.c` has ONE owner while F3 and F4 overlap, arch-locks: commit 1 is the only change that F3 makes to the file, and F4 starts from it.

### 4.5 Object sets and images

`kw_component()` checks its files (`no file <path>`), makes paths absolute and stores them as `<option>|<file>` in global properties `KW_COMP_<name>_*`.

```cmake
set(KW_C_FLAGS      -std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)
set(KW_ALL_FLAGS    -g -fno-common -Werror=undef -Werror=date-time      # review: -Wundef alone only warns in assembly
                    -ffile-prefix-map=${KW_ROOT}=. -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)
set(KW_TARGET_FLAGS -ffreestanding -ffunction-sections)
set(KW_LINK_FLAGS   -nostdlib -nostartfiles -Wl,--gc-sections -Wl,--sort-section=alignment
                    -Wl,--orphan-handling=error -Wl,--fatal-warnings)
set(KW_BUDGETS)                                        # of the board and its bases, base first; interface (3.2.3)
foreach(kw_dir ${KW_BOARD_DIRS})
  file(GLOB kw_file CONFIGURE_DEPENDS ${kw_dir}/budgets.conf)
  list(PREPEND KW_BUDGETS ${kw_file})
endforeach()
set(KW_SET_KEYWORDS KIND COMPONENTS SOURCES CONFIG PIN DTS DT_OVERLAYS DT_MODULES DT_ROOTS LTO DATA_SECTIONS OPTIMIZE)

# kw_add_objects(<set> KIND <bl0|bl1|firmware|host> COMPONENTS <component>... [SOURCES <file>...]
#     [CONFIG <NAME=VALUE>...] [PIN <NAME=VALUE>...]
#     [DTS <full|boot|none>] [DT_OVERLAYS <file>...] [DT_MODULES <driver>...] [DT_ROOTS <name>...]
#     [LTO <ON|OFF>] [DATA_SECTIONS <ON|OFF>] [OPTIMIZE <flag>])
function(kw_add_objects set)
  cmake_parse_arguments(A "" "KIND;DTS;LTO;DATA_SECTIONS;OPTIMIZE"
    "COMPONENTS;SOURCES;CONFIG;PIN;DT_OVERLAYS;DT_MODULES;DT_ROOTS" ${ARGN})
  if(A_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "${set}: unknown argument: ${A_UNPARSED_ARGUMENTS}")
  endif()
  if(NOT set MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
    message(FATAL_ERROR "'${set}': the name of a set or image is a C identifier (-D<name>_KW_CFG_X addresses it)")
  endif()
  if(KW_ARCH STREQUAL "sim")
    set(kinds host)
  else()
    set(kinds bl0 bl1 firmware)
  endif()
  if(NOT A_KIND IN_LIST kinds)
    message(FATAL_ERROR "${set}: board ${KW_BOARD} builds the kinds ${kinds}, not '${A_KIND}'")
  endif()
  # defaults per kind: DTS, LTO, OPTIMIZE
  set(defaults_bl0 boot ON -Os)
  set(defaults_bl1 boot ON -Os)
  set(defaults_firmware full OFF -Os)
  set(defaults_host none OFF -O2)
  set(i 0)
  foreach(key DTS LTO OPTIMIZE)
    if(NOT DEFINED A_${key})
      list(GET defaults_${A_KIND} ${i} A_${key})
    endif()
    math(EXPR i "${i} + 1")
  endforeach()
  if(NOT DEFINED A_DATA_SECTIONS)
    set(A_DATA_SECTIONS ON)
  endif()
  set(dir ${CMAKE_BINARY_DIR}/images/${set})
  file(MAKE_DIRECTORY ${dir})
  # review: an argument that the DTS mode would ignore is an error
  if(A_DTS STREQUAL "none" AND (A_DT_OVERLAYS OR A_DT_MODULES OR A_DT_ROOTS))
    message(FATAL_ERROR "${set}: DT_OVERLAYS, DT_MODULES and DT_ROOTS need DTS full or DTS boot")
  elseif(A_DTS STREQUAL "full" AND A_DT_ROOTS)
    message(FATAL_ERROR "${set}: DT_ROOTS belongs to DTS boot")
  elseif(A_DTS STREQUAL "boot" AND A_DT_MODULES)
    message(FATAL_ERROR "${set}: DT_MODULES belongs to DTS full")
  endif()

  # 1. devicetree: sets KW_DT_* here, writes ${dir}/gen/devicetree_*
  kw_chain_file(BOARD board.dts board_dts)
  if(NOT board_dts)
    set(board_dts ${KW_ROOT}/boards/${KW_BOARD}/board.dts)          # until step F3: KW_BOARD_MEMORY
  endif()
  if(A_DTS STREQUAL "full")
    kw_dts_generate(${set} BOARD_DTS ${board_dts} OVERLAYS ${A_DT_OVERLAYS} MODEL full MODULES ${A_DT_MODULES})
  elseif(A_DTS STREQUAL "boot")
    kw_dts_generate(${set} BOARD_DTS ${board_dts} OVERLAYS ${A_DT_OVERLAYS} MODEL none ROOTS ${A_DT_ROOTS})
  elseif(A_DTS STREQUAL "none")
    kw_dts_generate(${set} MODEL full)
  else()
    message(FATAL_ERROR "${set}: DTS is full, boot or none, not '${A_DTS}'")
  endif()
  if(KW_DT_PLACEHOLDER)
    kw_placeholder_warning()
  endif()

  # 2. configuration: every value of the set as CFG_<name>
  set(common ${KW_CPU_FLAGS} ${A_OPTIMIZE} ${KW_ALL_FLAGS})
  if(NOT A_KIND STREQUAL "host")
    list(APPEND common ${KW_TARGET_FLAGS})
    if(A_DATA_SECTIONS)
      list(APPEND common -fdata-sections)
    endif()
  endif()
  if(A_LTO)
    list(APPEND common -flto)
  endif()
  list(APPEND common ${KW_USER_FLAGS})               # review: the words of CMAKE_C_FLAGS (4.1)
  # <root>/soc: a derived kw_soc.h includes the one of its base as <base/kw_soc.h>
  set(roots ${KW_ROOTS})
  list(TRANSFORM roots APPEND /soc)
  set(includes ${KW_ROOT}/include ${KW_ROOT}/arch/${KW_ARCH}/include ${KW_SOC_DIRS} ${roots}
               ${dir} ${KW_DT_INCLUDE_DIRS})
  if(A_KIND STREQUAL "host")                         # a test may hold drivers of its own
    list(APPEND includes ${KW_ROOT}/arch/sim ${KW_ROOT}/tests/harness ${KW_ROOT}/tests/models)
  endif()
  list(TRANSFORM includes PREPEND -I OUTPUT_VARIABLE probe_includes)
  kw_config_resolve(${set} KIND ${A_KIND} DIR ${dir} FACTS ${dir}/gen/devicetree_facts.h
                    FLAGS ${common} -std=c11 ${probe_includes} CONFIG ${A_CONFIG} PIN ${A_PIN})
  include(${dir}/kw_autoconf.cmake)

  # 3. sources
  set(normal)
  set(tp)
  foreach(file ${A_SOURCES})
    get_filename_component(file "${file}" ABSOLUTE)
    list(APPEND normal ${file})
  endforeach()
  get_property(known GLOBAL PROPERTY KW_COMPONENTS)
  foreach(c ${A_COMPONENTS})
    if(NOT c IN_LIST known)
      message(FATAL_ERROR "${set}: no component '${c}'. Declared: ${known}")
    endif()
    foreach(key SOURCES INCLUDES ENABLE KINDS THIRD_PARTY TARGET_ONLY OPTIONS)
      get_property(${key} GLOBAL PROPERTY KW_COMP_${c}_${key})
    endforeach()
    if(TARGET_ONLY AND A_KIND STREQUAL "host")
      continue()
    endif()
    if(NOT A_KIND IN_LIST KINDS)
      message(FATAL_ERROR "${set}: component '${c}' may not be part of a ${A_KIND} image (KINDS ${KINDS})")
    endif()
    if(ENABLE)
      kw_config_value(${ENABLE} value)
      if(NOT value STREQUAL "1")
        continue()
      endif()
    endif()
    set(part normal)
    if(THIRD_PARTY)
      set(part tp)
    endif()
    foreach(item ${SOURCES})
      string(REGEX MATCH "^(.*)[|](.*)$" item "${item}")
      set(option "${CMAKE_MATCH_1}")
      set(file "${CMAKE_MATCH_2}")
      if(option)                                     # review: KW_CFG_X or KW_CFG_X=<value>
        set(want "")
        if(option MATCHES "^([^=]+)=(.*)$")
          set(option "${CMAKE_MATCH_1}")
          set(want "${CMAKE_MATCH_2}")
        endif()
        kw_config_value(${option} value)
        if(want STREQUAL "")
          if(NOT value MATCHES "^-?[0-9]+$")
            message(FATAL_ERROR "component '${c}': SOURCES_IF ${option}: an enum option needs the form ${option}=<symbol>")
          elseif(value STREQUAL "0")
            continue()
          endif()
        elseif(NOT value STREQUAL want)
          continue()
        endif()
      endif()
      if(file IN_LIST normal OR file IN_LIST tp)
        message(FATAL_ERROR "${set}: ${file} is compiled twice")
      endif()
      list(APPEND ${part} ${file})
      if(OPTIONS)
        set_property(SOURCE ${file} PROPERTY COMPILE_OPTIONS "${OPTIONS}")
      endif()
    endforeach()
    list(APPEND includes ${INCLUDES})
  endforeach()
  if(EXISTS ${dir}/gen/devicetree_generated.c)
    list(APPEND normal ${dir}/gen/devicetree_generated.c)
  endif()
  foreach(file ${KW_DT_DRIVER_SOURCES} ${KW_DT_CLASS_SOURCES})
    if(IS_ABSOLUTE "${file}")                        # review: the driver of a root outside the tree
      list(APPEND normal ${file})
    else()
      list(APPEND normal ${KW_ROOT}/drivers/${file})
    endif()
  endforeach()
  # Unix Makefiles does not see a forced include in assembly. Append: another set of this directory may
  # compile the same file.
  foreach(file ${normal})
    if(file MATCHES "\\.S$")
      set_property(SOURCE ${file} APPEND PROPERTY OBJECT_DEPENDS
                   ${dir}/kw_autoconf.h ${dir}/gen/devicetree_facts.h ${KW_OPTION_TABLE})
    endif()
  endforeach()

  # 4. objects
  list(APPEND common -include ${dir}/kw_autoconf.h)
  set(flags_normal ${common} "$<$<COMPILE_LANGUAGE:C>:${KW_C_FLAGS}>")
  set(flags_tp     ${common} -std=c99 -w)
  set(objects)
  set(targets)
  foreach(part normal tp)
    if(${part})
      add_library(${set}.${part} OBJECT ${${part}})
      target_include_directories(${set}.${part} PRIVATE ${includes})
      target_compile_options(${set}.${part} PRIVATE ${flags_${part}})
      list(APPEND targets ${set}.${part})
      list(APPEND objects $<TARGET_OBJECTS:${set}.${part}>)
    endif()
  endforeach()

  # 5. the handle
  set_property(GLOBAL APPEND PROPERTY KW_SETS ${set})
  set_property(GLOBAL PROPERTY KW_SET_${set}_DIR ${dir})
  set_property(GLOBAL PROPERTY KW_SET_${set}_OBJECTS "${objects}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_SOURCES "${normal}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_TARGETS "${targets}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_FLAGS "${common};${KW_C_FLAGS}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_INCLUDES "${includes}")
endfunction()

# The value of an option inside kw_add_objects(); a component that names no option of the table is an error.
macro(kw_config_value option out)
  string(REGEX REPLACE "^KW_CFG_" "" kw_name "${option}")
  if(NOT DEFINED CFG_${kw_name})
    message(FATAL_ERROR "component '${c}': no option '${option}' in ${KW_OPTION_TABLE}")
  endif()
  set(${out} "${CFG_${kw_name}}")
endmacro()

# kw_add_image(<name> <every argument of kw_add_objects> [EXPORTS ALL | <group>... [EXPORTS_FOR <module>...]] [GATES <file>...])
#
# (thin-layers) EXPORTS: which export groups the table holds; EXPORTS_FOR: only what these modules import.
# Target <name> (part of all) = <dir>/<name>.elf, .map, .bin and three gates that must exist:
# size.json, lint.txt, map.ok. A tool that finds something writes no report, so the next build fails again.
function(kw_add_image name)
  if(KW_ARCH STREQUAL "sim")
    message(FATAL_ERROR "kw_add_image(${name}): board ${KW_BOARD} has no images; use kw_add_host_test()")
  endif()
  if(name IN_LIST KW_BOARD_SKIP_IMAGES)
    message(STATUS "kw-rtos: image ${name} is not built (KW_BOARD_SKIP_IMAGES)")
    return()
  endif()
  # EXPORTS and EXPORTS_FOR are ours (thin-layers), everything else goes to kw_add_objects().
  set(exports)
  set(exports_for)
  set(gates)                                           # (IP-5) for kw_user_gates()
  set(rest)
  set(to rest)
  foreach(arg ${ARGN})
    if(arg STREQUAL "EXPORTS")
      set(to exports)
    elseif(arg STREQUAL "EXPORTS_FOR")
      set(to exports_for)
    elseif(arg STREQUAL "GATES")
      set(to gates)
    else()
      if(arg IN_LIST KW_SET_KEYWORDS)
        set(to rest)
      endif()
      list(APPEND ${to} "${arg}")
    endif()
  endforeach()
  cmake_parse_arguments(A "" "KIND;DTS" "" ${rest})
  if(A_DTS STREQUAL "none")
    message(FATAL_ERROR "${name}: DTS none is for object sets; an image needs the memory map of the board")
  endif()
  if(exports AND NOT A_KIND STREQUAL "firmware")
    message(FATAL_ERROR "${name}: only a firmware image has EXPORTS")
  endif()
  if(exports_for AND NOT exports)
    message(FATAL_ERROR "${name}: EXPORTS_FOR needs EXPORTS")
  endif()
  foreach(group libgcc64 libgcc64s)                    # their lines are in the image only on demand (13:25)
    if(group IN_LIST exports)
      list(APPEND rest SOURCES ${KW_ROOT}/lib/libgcc/kw_${group}.c)
    endif()
  endforeach()
  set_property(DIRECTORY ${KW_ROOT} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_BUDGETS})
  execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py limits ${name} kind:${A_KIND} ${KW_BUDGETS}
                  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
  if(rc)
    message(FATAL_ERROR "${name}: ${err}")
  endif()

  kw_add_objects(${name} ${rest})
  list(TRANSFORM gates PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/ REGEX "^[^/]")
  set_property(GLOBAL PROPERTY KW_SET_${name}_GATES ${gates})
  foreach(key DIR OBJECTS SOURCES FLAGS INCLUDES)
    get_property(${key} GLOBAL PROPERTY KW_SET_${name}_${key})
  endforeach()
  list(TRANSFORM INCLUDES PREPEND -I)
  set(compile ${FLAGS} ${INCLUDES})                    # the exact C compile line of the image
  list(JOIN compile "\n" text)
  file(GENERATE OUTPUT ${DIR}/cflags.txt CONTENT "${text}\n")
  list(JOIN SOURCES "\n" text)
  file(GENERATE OUTPUT ${DIR}/sources.txt CONTENT "${text}\n")
  set(tool ${KW_PYTHON} -B ${KW_ROOT}/scripts)
  string(TOUPPER ${A_KIND} KIND)

  # export table and module SDK
  if(exports)
    kw_image_exports(${name} ${DIR} "${exports}" "${exports_for}" OBJECTS)
  endif()

  # link
  set(ld ${DIR}/image.ld)
  set(template ${KW_ROOT}/arch/common/image.ld.in)
  add_custom_command(OUTPUT ${ld}
    COMMAND ${CMAKE_C_COMPILER} ${compile} -DKW_IMAGE_${KIND}=1 -E -P -x c -MD -MF ${ld}.d -MT ${ld} -o ${ld} ${template}
    DEPENDS ${template}
    DEPFILE ${ld}.d
    COMMENT "Linker script of ${name}" VERBATIM)
  set(link ${FLAGS})
  list(FILTER link INCLUDE REGEX "^-(m|O|flto|ffreestanding|ffunction-sections|fdata-sections)")
  add_executable(${name}.elf ${OBJECTS} ${ld})
  set_target_properties(${name}.elf PROPERTIES OUTPUT_NAME ${name} SUFFIX .elf LINKER_LANGUAGE C
                        RUNTIME_OUTPUT_DIRECTORY ${DIR} LINK_DEPENDS ${ld})
  set(map ${DIR}/${name}.map)
  target_link_options(${name}.elf PRIVATE ${link} ${KW_LINK_FLAGS} -Wl,-T${ld} -Wl,-Map=${map})
  target_link_libraries(${name}.elf PRIVATE -lgcc)

  # gates
  set(elf $<TARGET_FILE:${name}.elf>)
  # review: no load image of an image that a gate refuses. The link and every gate remove it first.
  set(drop ${CMAKE_COMMAND} -E rm -f ${DIR}/${name}.bin)
  add_custom_command(TARGET ${name}.elf PRE_LINK COMMAND ${drop} VERBATIM)
  file(GENERATE OUTPUT ${DIR}/objects.txt CONTENT "$<JOIN:${OBJECTS},\n>\n")
  add_custom_command(OUTPUT ${DIR}/size.json
    COMMAND ${drop}
    COMMAND ${tool}/kwsize.py check ${elf} --image ${name} --kind ${A_KIND} --board ${KW_BOARD} --cpu ${KW_CPU}
            --facts ${DIR}/gen/devicetree_facts.h --map ${map} --budgets ${KW_BUDGETS} -o ${DIR}/size.json
    DEPENDS ${name}.elf ${KW_BUDGETS} ${DIR}/gen/devicetree_facts.h
            ${KW_ROOT}/scripts/kwsize.py ${KW_ROOT}/scripts/kwelf.py
    COMMENT "Size of ${name}" VERBATIM)
  set(isa ${KW_CPU_ISA})
  if(NOT A_KIND STREQUAL "firmware" AND isa STREQUAL "v7m-fp")
    set(isa v7m)                                       # BL0 and BL1 never switch the FPU on
  endif()
  set(deny)
  if(EXISTS ${KW_ROOT}/boot/${A_KIND}/forbidden.txt)
    set(deny ${KW_ROOT}/boot/${A_KIND}/forbidden.txt)
  endif()
  list(JOIN KW_CPU_ATTRS "," attrs)
  add_custom_command(OUTPUT ${DIR}/lint.txt
    COMMAND ${drop}
    COMMAND ${tool}/kwlint.py ${elf} --isa ${isa} --cpu ${KW_CPU} "--attrs=${attrs}" --objects ${DIR}/objects.txt --nm ${KW_GCC_NM}
            "$<$<BOOL:${deny}>:--deny=${deny}>" -o ${DIR}/lint.txt
    DEPENDS ${name}.elf ${deny} ${KW_ROOT}/scripts/kwlint.py ${KW_ROOT}/scripts/kwelf.py
    COMMENT "Instructions of ${name}" COMMAND_EXPAND_LISTS VERBATIM)
  add_custom_command(OUTPUT ${DIR}/map.ok
    COMMAND ${drop}
    COMMAND ${tool}/kwcheck.py discarded ${map} --sources ${DIR}/sources.txt -o ${DIR}/map.ok
    DEPENDS ${name}.elf ${KW_ROOT}/scripts/kwcheck.py
    COMMENT "Discarded sections of ${name}" VERBATIM)
  add_custom_command(OUTPUT ${DIR}/${name}.bin
    COMMAND ${CMAKE_OBJCOPY} -O binary ${elf} ${DIR}/${name}.bin
    DEPENDS ${name}.elf ${DIR}/size.json ${DIR}/lint.txt ${DIR}/map.ok
    COMMENT "Load image of ${name}" VERBATIM)
  add_custom_target(${name} ALL
    DEPENDS ${DIR}/size.json ${DIR}/lint.txt ${DIR}/map.ok ${DIR}/${name}.bin)
  set_property(GLOBAL APPEND PROPERTY KW_IMAGES ${name})
endfunction()
```

`kw_image_exports()` is the function of the modules area (3.5); `kw_image.cmake` does not define it. `kw_placeholder_warning()` warns once per configure run or stops. `kw_forbid_static_libraries()` walks all
directories and targets. `kw_finish()` runs both name checks and the check for budget lines that name
nothing (`kwsize.py unused`, 3.3.3), and adds `size-report`. Complete texts: EXP.

Why each part is needed:

- `--gc-sections` drops what nobody refers to; therefore the loader must refer to the export table (`kw_export_table`, `kw_export_count`). Without that reference every
  export was lost in the trial, and only the map check noticed it, through the `KW_USED` object `shell_out` [M].
- Every ELF file ends in `.elf`: without a suffix the ELF of a module has the name of the target that packs it, which Ninja refuses.
- Of the compile flags only those that select code generation (`-m*`, `-O*`, `-flto`, `-f*-sections`) are repeated at the link; `-lgcc` stands last.
- `LINK_DEPENDS` on `image.ld`, `DEPFILE` on the preprocessor: a changed devicetree fact, default or template relinks.
- What is rebuilt, Unix Makefiles, three small images and four compile-only sets [M] (compiled C / assembly / linked): nothing changed or configured again 0/0/0; one
  option of one image 2/3/3 (assembly is shared, so all three relink); a default in `kw_config.h` or a changed fact: every set concerned; `budgets.conf` only the size
  checks; `image.ld.in` 0/0/3; `kwlint.py` only the lint; `board.cmake` touched without a new value 0/0/0.

### 4.6 Host tests

```cmake
set(KW_TEST_VARIANTS
    c01:1:0:NATIVE c02:2:0:NATIVE c04:4:0:NATIVE c16:16:0:NATIVE c01t:1:1:NATIVE c04t:4:1:NATIVE c16t:16:1:NATIVE)
# Filled by step F4, when the lock backends exist:
#   c01-up:1:0:UP c02-swlock:2:0:SWLOCK c03-swlock:3:0:SWLOCK c04-swlock:4:0:SWLOCK c16-swlock:16:0:SWLOCK
#   c04t-swlock:4:1:SWLOCK c02-synclock:2:0:SYNCLOCK c04-synclock:4:0:SYNCLOCK
set(KW_TEST_BACKEND_VARIANTS)
set(KW_TEST_POOL ${KW_ROOT}/tests/harness/kw_test_pool.c)      # for areas that include kw_test_pool.h
set(KW_TEST_COMPONENTS kernel work fw fs littlefs module shell arch arch_kernel soc)
set(KW_TEST_LOCK "" CACHE FILEPATH "Lock file of the host tests; empty: one per user in the temporary directory")

# kw_add_host_test(<area> SOURCES <file>... [VARIANTS <name>...] [COMPONENTS <component>... [<arguments of kw_add_objects>]])
#
# Without COMPONENTS the area is linked with the shared sets host_<variant> (KW_TEST_COMPONENTS), which are
# compiled once per variant, and it also runs with the backend variants. With COMPONENTS (the complete list)
# it gets sets of its own, with the given devicetree and configuration, and runs with KW_TEST_VARIANTS.
# VARIANTS replaces either default by the names given, from both lists (a race test: c02; a boot test: c01).
# A list without the kernel has no harness: the test brings main() and prints the same summary line.
function(kw_add_host_test area)
  set(more ${KW_SET_KEYWORDS})
  list(REMOVE_ITEM more KIND SOURCES COMPONENTS)
  cmake_parse_arguments(A "" "" "SOURCES;COMPONENTS;VARIANTS;${more}" ${ARGN})
  if(NOT area MATCHES "^[a-z][a-z0-9_]*$")
    message(FATAL_ERROR "kw_add_host_test: '${area}': an area name is lower case letters, digits and _")
  endif()
  if(A_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "kw_add_host_test(${area}): unknown argument: ${A_UNPARSED_ARGUMENTS}")
  endif()
  set(rest)
  foreach(key ${more})
    if(A_${key} AND NOT A_COMPONENTS)
      message(FATAL_ERROR "kw_add_host_test(${area}): ${key} needs COMPONENTS: the shared sets are fixed")
    elseif(A_${key} AND NOT key STREQUAL "PIN")
      list(APPEND rest ${key} ${A_${key}})
    endif()
  endforeach()
  set(id ${area})
  if(A_VARIANTS)                                     # review: the area chooses its variants
    set(variants)
    foreach(name ${A_VARIANTS})
      set(found ${KW_TEST_VARIANTS} ${KW_TEST_BACKEND_VARIANTS})
      list(FILTER found INCLUDE REGEX "^${name}:")
      if(NOT found)
        message(FATAL_ERROR "kw_add_host_test(${area}): no variant '${name}' in KW_TEST_VARIANTS or KW_TEST_BACKEND_VARIANTS")
      endif()
      list(APPEND variants ${found})
    endforeach()
  else()
    set(variants ${KW_TEST_VARIANTS})
    if(NOT A_COMPONENTS)
      list(APPEND variants ${KW_TEST_BACKEND_VARIANTS})
    endif()
  endif()
  foreach(variant ${variants})
    string(REPLACE ":" ";" variant ${variant})
    list(GET variant 0 name)
    list(GET variant 1 cores)
    list(GET variant 2 tickless)
    list(GET variant 3 backend)
    string(REPLACE "-" "_" suffix ${name})
    set(pins ${KW_PROFILE_TEST} KW_CFG_NUM_CORES=${cores} KW_CFG_TICKLESS=${tickless}
             KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
    if(A_COMPONENTS)
      set(set host_${id}_${suffix})
      kw_add_objects(${set} KIND host COMPONENTS ${A_COMPONENTS} PIN ${pins} ${A_PIN} ${rest})
    else()
      set(set host_${suffix})
      get_property(sets GLOBAL PROPERTY KW_SETS)
      if(NOT set IN_LIST sets)
        kw_add_objects(${set} KIND host COMPONENTS ${KW_TEST_COMPONENTS} PIN ${pins})
      endif()
    endif()
    foreach(key OBJECTS FLAGS INCLUDES)
      get_property(${key} GLOBAL PROPERTY KW_SET_${set}_${key})
    endforeach()

    set(harness ${KW_ROOT}/tests/harness/kw_test.c)
    if(A_COMPONENTS AND NOT "kernel" IN_LIST A_COMPONENTS)
      set(harness)
    endif()
    set(fw 1)                                        # review: kw_test.c calls kw_fw_init() only where fw is linked
    if(A_COMPONENTS AND NOT "fw" IN_LIST A_COMPONENTS)
      set(fw 0)
    endif()
    set(exe t_${id}_${suffix})
    add_executable(${exe} ${A_SOURCES} ${harness} ${OBJECTS})
    target_include_directories(${exe} PRIVATE ${INCLUDES})
    target_compile_options(${exe} PRIVATE ${FLAGS})
    target_compile_definitions(${exe} PRIVATE KW_TEST_FW=${fw})
    target_link_options(${exe} PRIVATE ${KW_CPU_FLAGS} ${KW_USER_FLAGS})     # review: a sanitizer needs its flag at the link, too
    set(lock)
    if(KW_TEST_LOCK)
      set(lock --lock ${KW_TEST_LOCK})
    endif()
    add_test(NAME ${area}.${name}
      COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwtest.py run --exe $<TARGET_FILE:${exe}> --cores ${cores} ${lock})
    string(REGEX REPLACE "^([0-9])$" "0\\1" padded ${cores})
    set(labels area-${area} cores-${padded})
    if(tickless)
      list(APPEND labels tickless)
    endif()
    if("${name}" MATCHES "^[^-]*-(.*)$")
      list(APPEND labels backend-${CMAKE_MATCH_1})
      set_property(GLOBAL APPEND PROPERTY KW_BACKEND_TESTS ${exe})
    else()
      set_property(GLOBAL APPEND PROPERTY KW_HOST_TESTS ${exe})
    endif()
    math(EXPR processors "${cores} + 2")
    # kwtest.py waits up to 1500 s for the lock and lets a test run for 150 s; CTest must not kill a test
    # that only waits for its turn.
    set_tests_properties(${area}.${name} PROPERTIES LABELS "${labels}" RESOURCE_LOCK kw_host
                         PROCESSORS ${processors} TIMEOUT 1800)
  endforeach()
endfunction()
```

`kw_test_targets()` adds `check`, `check-tools`, `check-backends` (3.2.5). `tests/CMakeLists.txt` adds every sub-directory but `build` and `target` and calls it last.
Three later changes of this file come from other areas through the integrator: in F3 the simulated bus arrives as the source of component `arch` (4.4, no change here); in F4 `arch_common` joins
`KW_TEST_COMPONENTS` and `KW_TEST_BACKEND_VARIANTS` is filled [step F4; amended 2026-12-24, cross-area]; in F6 the modules
area adds its component `crc` to `KW_TEST_COMPONENTS` [step F6; amended 2026-12-24, cross-area] and `tests/harness/kw_test_modstub.c` to the sources of every test executable (weak definitions of an empty export table, so that
every host test can link the component `module`; modules document, section 2).
`tests/kernel/CMakeLists.txt`: `kw_add_host_test(kernel SOURCES test_kernel.c ${KW_TEST_POOL})`, the same for `ipc` with `test_ipc.c`, and
`kw_add_host_test(sched SOURCES test_sched.c)`.

`kwtest.py run`:

```
open the lock file; flock(LOCK_EX | LOCK_NB); if refused: print the holder once, sleep 0.2 s, open again, at most --lock-timeout
after success: the inode of the descriptor must be the one of the path, else start again   (the file was replaced meanwhile)
write "pid <n> running <test>" into the file; start the test with the lock descriptor inherited (pass_fds)
wait in steps of 0.5 s and count at most 2 s per step; at --timeout counted seconds SIGKILL; close the lock; print the output and the CPU time (os.wait4)
PASS  <=>  exit status 0  and  last line "N cores, C checks, F failures"  and  N = --cores  and  C > 0  and  F = 0
           and  no line ends with "FAILED"
```

The child holds the lock as well: a wrapper that is killed does not free it while its test still runs. The path is `/tmp/...`, not `$TMPDIR`: two terminals must meet at
one file. The timeout (150 s) is longer than the test's own limit (120 s); both count only time in which the process could run (3.1.5, OPEN POINT 19).
For a test that is registered as a negative control the two outcomes are exchanged: PASS <=> the rule above says FAIL, or the limit was reached (3.3.6) [step F4; amended 2026-12-24, cross-area].

**Split of `tests/test_main.c`** (check sites after the split: kernel 129, ipc 69, fw 27, module 12, shell 41, fs 83, sched 110, harness 2 = 473):

| New file | Test functions, in run order |
|---|---|
| `tests/kernel/test_kernel.c` | `test_sem_timeout test_isr_wakeup test_parallel test_mutex test_msgq test_evt test_priority test_round_robin test_priority_inheritance test_timers test_affinity test_suspend_resume test_join_states test_migration test_ipi_call test_event_preempt test_no_stranded_thread test_sched_lock test_abort_wakeup test_timer_time_misc` |
| `tests/kernel/test_ipc.c` | `test_condvar test_queue_stack test_pipe test_mailbox test_poll test_heap` |
| `tests/subsys/fw/test_fw.c`, `.../module/test_module.c`, `.../shell/test_shell.c` | `test_framework test_workq`; `test_module_validation`; `test_shell` |

Each block `/* ---- <n>. ... */` moves as a whole; `isr_give()` of the old runner moves with `test_isr_wakeup`. `test_fs.c` and `test_sched.c` lose their own `CHECK`, counters
and table and get `KW_TESTS_BEGIN` with the names they print today; `test_sched.c` keeps its `static kw_sem_t done` and defines
`void kw_test_area_init(void) { kw_sem_init(&done, 0, 0); }`.

**Inventory.** `CHECK(` sites are found in the source text: skip `#define` lines and comments, match parentheses with string and character literals skipped, turn white
space runs into one blank. Baseline conditions first pass through the rename list (whole words), then lose one occurrence per removal line. Missing = baseline minus
present, as multisets. No condition names a `kw_port_*` function, so the renames of F1 need no line [M].

### 4.7 The three gates

**`kwsize.py check`.** Category of a section: name `.kw_hstack`, `.kw_noinit`, `.kw_shared`, `.kw_boot_share` first; else NOBITS -> bss; writable -> data; executable -> code;
else rodata. Capacity, always checked:

```
load region: bl0 = the ROM; bl1 = the last KW_DT_BL1_RAM_SIZE bytes of code RAM; firmware = code RAM below that area
share = 48 for one CPU, else (48 + 12 * (cpus - 1)) rounded up to 8;  .kw_boot_share must be exactly [data RAM base, + share)
the load range must lie inside the load region
every other allocated section whose address is not its load address must lie in [data base + share, data end) or in the shared region
```

Then every limit of the merged budgets. Per-object table: from the part "Linker script and memory map" of the map file; a name that stands alone on its line continues on the
next one; the sum per output section must reach its size, else no table. `suggest`: `(used * 103 // 100 + 64) // 64 * 64`.

**`kwlint.py`.** Code is what a `$t` mapping symbol starts, up to the next mapping symbol; `$a` code is a finding; a section that starts without one is a finding.
A first half-word with bits 15..11 = 11101, 11110 or 11111 starts a 32-bit instruction. ARMv6-M:

| Encoding | Rule |
|---|---|
| `0100 01oo` (high registers, BX, BLX) | BX, BLX: bits 2..0 = 0 and not PC; CMP: not two low registers, no PC; ADD PC, PC refused |
| `1011 xxxx` | allowed: x = 0, 2, 14; 4, 5, 12, 13 with a register list; 6 only `CPSIE i`, `CPSID i` (`(hw & 0xFFEF) == 0xB662`); 10 unless bits 7..6 = 2; 15 only hints (low nibble 0). Refused: CBZ, CBNZ (1, 3, 9, 11), IT, the rest |
| `1100 xxxx` | register list not empty |
| other 16-bit | allowed (0xDExx is UDF, the deliberate trap) |
| 32-bit | BL (`hw2 & 0xD000 == 0xD000`); MSR, MRS with special register 0, 1, 2, 3, 5 to 9, 16, 20 and not SP, PC; DSB, DMB, ISB; UDF.W. Everything else refused |

ARMv7-M: MSR, MRS only with those registers and 17, 18, 19. `v7m` (soft-float images, BL0, BL1): additionally no instruction with `hw1 & 0xEC00 == 0xEC00` (coprocessor, FPU).
Literals: on ARMv6-M an aligned word in a `$d` range that is the address of SHPR1, CFSR, HFSR, MMFAR, BFAR, AFSR, CPACR, STIR, DEMCR, an ID register
(0xE000ED40 to 0xE000ED7F), the DWT block, or on Cortex-M0 VTOR or one of the five MPU registers (0xE000ED90 to 0xE000EDA0), is a finding. The compiler can also build an address with instructions; the check is a net, not a proof.
Then: the build attributes of the ELF against the row (the linker has merged those of every input, `libgcc` included: 3.4); `e_flags` bit 0x400 against the float ABI; weak
references: `PROGRAM` (`gcc-nm`, which reads LTO objects through the compiler's plugin) is run on the objects of LIST, and a symbol that is undefined weak (`w`, `v`) in one of
them and defined in none is a finding, in images with and without LTO (the linker would turn the call into a branch over it without a word); deny patterns (`fnmatch`) against
the defined symbols.

**`kwcheck.py discarded`.** In the part "Discarded input sections" of the map, with size > 0: a section `.kw_*` other than `.kw_noinit` and `.kw_noinit.<x>` is a finding; a section whose last name
component is marked `KW_USED` in one of the image's sources is a finding.

### 4.8 All boards

```
kwbuild: for each board: tree = build/<board>[-make]; flock <tree>/.kwbuild.lock (busy -> FAIL)
    arguments differ from <tree>/.kwbuild.args -> empty the tree (only a tree that kwbuild made)
    cmake -S . -B <tree> -G <generator> -DKW_BOARD=<board> [-D...] [-DKW_EXTRA_ROOTS=...]      environment without CMAKE_TOOLCHAIN_FILE,
        a line "KW_NOT_BUILT: <why>" -> NOT BUILT                                             CMAKE_GENERATOR, CFLAGS, ASMFLAGS, LDFLAGS
            RISC-V and the host clang accepts --target=riscv32-unknown-elf -march=rv32imc_zicsr_zifencei:
            configure with -DKW_FRONT_END_ONLY=ON; every existing .c file of compile_commands.json with -fsyntax-only -> FRONT END ONLY
    cmake --build <tree> --target <t> for every target;  a failure -> FAIL with the first CMake error text or the last error line
exit status 1 on FAIL, with --require-all also on NOT BUILT and FRONT END ONLY; without --keep-going boards after a FAIL are SKIPPED
```

A board name becomes the name of a directory that may be emptied: it must match `[A-Za-z0-9_-]+` and exist before anything is touched. `cmake/nested.cmake` maps the targets of
3.2.5 to calls of this script and passes generator, make program, Python and extra roots.

### 4.9 Boards, SoCs, start code

| Board | SoC, CPU kind | Cores | Board layer beside `KW_PROFILE_SMALL` | Further CPU kinds |
|---|---|---|---|---|
| `sim` | `sim`, `host` | per test | none | |
| `emu_m0` | `emu_m0`, `cortex-m0` | 2 | | |
| `ref_m0` | `kwref_arm`, `cortex-m0` | 2 | | |
| `ref_m3` | `kwref_arm`, `cortex-m3` | 4 | | |
| `ref_m4f` | `kwref_arm`, `cortex-m4f` | 2 | `KW_CFG_IDLE_STACK_SIZE=256` | `cortex-m4` |
| `ref_m7f` | `kwref_arm`, `cortex-m7f` | 2 | `KW_CFG_IDLE_STACK_SIZE=256` | `cortex-m7fd`, `cortex-m7` |
| `ref_rv32` | `kwref_rv32`, `rv32imc` | 2 | `KW_CFG_IDLE_STACK_SIZE=256` | |

Memory map of all of them, TEMPORARY: ROM 0x0, 16 KB; code RAM 0x10000000, 128 KB; data RAM 0x20000000, 64 KB; BL1 area 16 KB; 32 interrupt lines. On `emu_m0` it is a
choice of ours (the simulator has no fixed map). Final images of every target board: `bl0`, `bl1`, `smp_demo`, `smp_demo_lto`, `modhost`, the sample modules, `chk_*`; `emu_m0`
and derivatives also the test firmware of `tests/target/`. Until F4 the boards without a kernel port (M0, RV32) list the three samples in `KW_BOARD_SKIP_IMAGES`; from F4 on `emu_m0_s` lists `modhost` (3.2.3).

**Board `emu_m0p`** [step F4; amended 2026-12-24, cross-area], package 6 of arch-locks (its 6.3). The stack guard test needs a Cortex-M0+ with MPU and VTOR, which the simulator has and no other board
describes: `KW_BOARD_BASE emu_m0`, `KW_CPU_DEFAULT cortex-m0plus`, a SoC derived from `emu_m0` whose `kw_soc.h` defines `KW_SOC_HAS_MPU` and whose `/cpus` say `arm,cortex-m0+`,
`KW_CFG_VECTOR_MODE=KW_VECTOR_VTOR`, `KW_CFG_MPU_STACK_GUARD=1`, `KW_CFG_IDLE_STACK_SIZE` of at least 192 (rule in 3.1.1; the profile has 128). It registers `run_guard.py`. F4 also widens
the rule on `KW_CFG_MPU_STACK_GUARD` from ARMv7-M to every Arm CPU; `kw_arch_cpu.h` refuses the Cortex-M0 and a SoC without `KW_SOC_HAS_MPU`.

```cmake
# boards/ref_m3/board.cmake                                  # soc/kwref_arm/soc.cmake
set(KW_SOC          kwref_arm)                               set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL} KW_CFG_NUM_CORES=4)
# until F3:
set(KW_BOARD_PLACEHOLDER ON)
set(KW_BOARD_MEMORY rom=0x0:0x4000 code_ram=0x10000000:0x20000 data_ram=0x20000000:0x10000 bl1=0x4000 cpus=4 irq_lines=32)
```

`soc/sim` chooses `KW_ATOMIC_NATIVE`, every other SoC `KW_ATOMIC_SWLOCK`.

**Start code from F2 to F4.** `arch/arm/kw_arm_start.c` (component `arch`, ARMv7-M only) defines `kw_arch_hstack`, `kw_reset` (naked: core id, stack, `kw_arm_start`), the copy
and clear loops of 3.1.4, VTOR and the vector table, all made from `board_stub.c`. It serves every image kind and so must not need the kernel: `#if defined(KW_IMAGE_FIRMWARE)`
the table names the handlers of `arch_kernel` (`kw_arm_port.c`) and `kw_arm_start()` goes on as `board_reset_c()` does today; in a `bl0` or `bl1` image every exception entry is
`kw_arm_stop` (a loop) and `kw_arm_start()` calls the early hook of the SoC and `main()`. This is what the BL0 sample of step F3 links with on `ref_m3`; EXP's file has the
firmware form only. It does not park surplus cores yet: rule 3 of the start contract is met from F4 on, when arch-locks replaces the file. The ARMv6-M boards have no start
code before F4; the layout program brings its own `start.S`.

### 4.10 Known build breakers (step F0) and their guards

Names as after F1 (at F0 the port file is still `arch/arm/cortex_m/kw_port.c`, the start function `board_reset_c()` in `board_stub.c`).

| Breaker | Fix | Guard |
|---|---|---|
| 32 cores: `1u << 32` in `kw_kernel.c` (two sites) | `#define KW_CORE_MASK_ALL (0xFFFFFFFFu >> (32 - KW_CFG_NUM_CORES))` in `kw_internal.h`; `affinity &= KW_CORE_MASK_ALL;` | `chk_max` |
| one core at `-O2`: `-Warray-bounds` | accessor below at the `&kw_cpus[x]` sites of `kw_kernel.c` and of the two ports | `chk_o2_up` |
| `KW_CFG_SHELL_HISTORY=0`: unused `redraw()` | `redraw()` inside `#if KW_CFG_SHELL_HISTORY > 0` | `chk_min` |
| `KW_CFG_SHELL_HISTORY=1`: `memmove` past the array | that call inside `#if KW_CFG_SHELL_HISTORY > 1` | `chk_hist1`, also on `sim` |
| LTO: functions called only from assembly vanish | `KW_USED` on `kw_sched_swap`, `kw_idle_loop`, `kw_arch_start_prepare`, `kw_arch_fault`, the C start function, `shell_out` | `smp_demo_lto`, map check |
| ARMv7-M system registers on ARMv6-M | - | lint, rule `KW_CFG_KERNEL_IRQ_PRIO` |
| littlefs options differ between users of `kw_fs.h` | derived in `kw_config.h` only; `kw_fs.h` stops unless all seven are defined and `LFS_NAME_MAX == KW_CFG_FS_NAME_MAX` | every compile |
| 8 priority levels: `counter_app` asks for the fixed priority 10, which the loader refuses | `KW_APP("counter", 1, app_main, 1024, KW_PRIO_LOWEST / 2)`; a module is compiled with the configuration of its firmware | `test-modules-unicorn`; from F6 `test-modules` |

```c
extern struct kw_cpu kw_cpus[KW_CFG_NUM_CORES];
static inline struct kw_cpu *kw_cpu_ptr(uint32_t core)
{
#if KW_CFG_NUM_CORES == 1
    (void)core;
    return &kw_cpus[0];         /* constant: smaller, and the compiler knows that no other element exists */
#else
    return &kw_cpus[core];
#endif
}
```

The accessor goes where it removes the warning and saves bytes: the `&kw_cpus[x]` sites of `kw_kernel.c` and of the two ports. `kw_self()` and the other inline functions of
`kw_internal.h` keep `kw_cpus[...]`; `-O2` is clean without them [K]. `kw_kernel.o`, one core, Cortex-M3, `-Os`: 5,441 today, 5,265 with this change [J] (5,453 and 5,269 with
`-fdata-sections` [K]). EXP's `mkproto.py` converts `kw_self()` too: that gives 5,337 (5,349) and makes the seven kernel objects of a one-core image 184 bytes larger on
Cortex-M3 (14,910 against 14,726) and 160 on Cortex-M0 (15,070 against 14,910) [K].

`tests/build/CMakeLists.txt`, on every board, components `kernel work fw fs littlefs module shell libc`, `DTS none`:

```cmake
set(portable kernel work fw fs littlefs module shell libc)
set(on KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1)      # off by default (OP-06): without it these sets would compile the kernel only
set(up ${KW_PINS_ONE_CORE} ${on})
if(KW_ARCH STREQUAL "sim")
  # -Warray-bounds of the host clang; the other breakers show with ARM GCC only.
  kw_add_objects(chk_hist1 KIND host COMPONENTS ${portable} PIN ${up} KW_CFG_SHELL_HISTORY=1 KW_CFG_SHELL_LINE=64)
else()
  kw_add_objects(chk_max KIND firmware DTS none COMPONENTS ${portable}
    PIN ${on} KW_CFG_NUM_CORES=32 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK KW_CFG_PRIO_LEVELS=32 KW_CFG_LOCK_STATS=1)
  kw_add_objects(chk_o2_up KIND firmware DTS none COMPONENTS ${portable} OPTIMIZE -O2 PIN ${up})
  kw_add_objects(chk_min KIND firmware DTS none COMPONENTS ${portable}
    PIN ${up} KW_CFG_PRIO_LEVELS=4 KW_CFG_SHELL_HISTORY=0 KW_CFG_SHELL_THREADS=1 KW_CFG_FW_MAX_ACTORS=1
        KW_CFG_FW_MAX_SIG=1 KW_CFG_FW_MAX_POOLS=1)
  kw_add_objects(chk_hist1 KIND firmware DTS none COMPONENTS ${portable} PIN ${up} KW_CFG_SHELL_HISTORY=1)
endif()
```

### 4.11 Derived chips and boards

`cmake/kw_chain.cmake` reads the chain of the board, then the chain of its `KW_SOC`. The files are read twice: first upwards to find the bases, then base first.
`kw_find_dir()` looks for `<root>/<soc|boards>/<name>/<soc|board>.cmake` in `KW_ROOT` and `KW_EXTRA_ROOTS`; none or more than one is an error that names the file with the wrong name.
A chain has at most four names, a derivative and three bases: FRAME orders a short chain, and every level is one more file to read for a value.

```cmake
# kw_read_chain(<soc|board> <SOC|BOARD> <name>)   a macro: the files set variables of the top-level file
# Sets KW_<KIND>_CHAIN (names, base first), KW_<KIND>_DIRS (absolute, derivative first) and, per name,
# KW_<KIND>_CONFIG_<name>. Every other variable has the value of the last file, base first, that sets it.
macro(kw_read_chain kind KIND name)
  set(KW_${KIND}_CHAIN)
  set(KW_${KIND}_DIRS)
  set(kw_next "${name}")
  set(kw_who "KW_${KIND}")
  while(NOT "${kw_next}" STREQUAL "")
    if("${kw_next}" IN_LIST KW_${KIND}_CHAIN)
      message(FATAL_ERROR "KW_${KIND}_BASE: '${kw_next}' is derived from itself: ${KW_${KIND}_CHAIN}")
    endif()
    list(LENGTH KW_${KIND}_CHAIN kw_len)
    if(kw_len GREATER 3)                          # review: at most four names
      message(FATAL_ERROR "KW_${KIND}_BASE: the chain ${kw_next} <- ${KW_${KIND}_CHAIN} is too long: at most four names")
    endif()
    kw_find_dir(${kind} "${kw_next}" kw_dir "${kw_who}")
    list(PREPEND KW_${KIND}_CHAIN ${kw_next})
    list(APPEND KW_${KIND}_DIRS ${kw_dir})
    unset(KW_${KIND}_BASE)
    include(${kw_dir}/${kind}.cmake)              # first pass: only the name of the base counts
    set(kw_who "KW_${KIND}_BASE in ${kw_dir}/${kind}.cmake")
    set(kw_next "${KW_${KIND}_BASE}")
  endwhile()
  set(kw_dirs ${KW_${KIND}_DIRS})
  list(REVERSE kw_dirs)
  foreach(kw_dir ${kw_dirs})                      # second pass, base first: the derivative wins
    unset(KW_${KIND}_CONFIG)
    include(${kw_dir}/${kind}.cmake)
    get_filename_component(kw_name ${kw_dir} NAME)
    set(KW_${KIND}_CONFIG_${kw_name} ${KW_${KIND}_CONFIG})
  endforeach()
endmacro()

# kw_chain_sources(<SOC|BOARD> <out>): every *.c and *.S of the chain; of files with one name the derivative's.
function(kw_chain_sources KIND out)
  set(names)
  set(files)
  foreach(dir ${KW_${KIND}_DIRS})
    file(GLOB found CONFIGURE_DEPENDS ${dir}/*.c ${dir}/*.S)
    list(SORT found)
    foreach(file ${found})
      get_filename_component(name ${file} NAME)
      if(NOT name IN_LIST names)
        list(APPEND names ${name})
        list(APPEND files ${file})
      endif()
    endforeach()
  endforeach()
  set(${out} ${files} PARENT_SCOPE)
endfunction()

# kw_chain_watch(): called once by the top-level file (review, TB-C06).
# 1. A file that appears in or leaves a directory of a chain makes the next build configure again.
# 2. KW_CHAIN_USES: "<name>=<file>" for every file name of the SoC chain but *.c, *.S, *.cmake (the first
#    directory that has it, as the include path finds it) and for board.dts. kwconf.py writes them into
#    kw_autoconf.h: another choice changes that text, and every object of every set is compiled again.
function(kw_chain_watch)
  set(uses)
  set(names)
  foreach(dir ${KW_SOC_DIRS})
    file(GLOB found RELATIVE ${dir} ${dir}/*)
    list(SORT found)
    foreach(name ${found})
      if(NOT name IN_LIST names AND NOT name MATCHES "\\.(c|S|cmake)$" AND NOT IS_DIRECTORY ${dir}/${name})
        list(APPEND names ${name})
        kw_short_path(${dir}/${name} file)
        list(APPEND uses "${name}=${file}")
      endif()
    endforeach()
  endforeach()
  kw_chain_file(BOARD board.dts file)
  if(file)
    kw_short_path(${file} file)
    list(APPEND uses "board.dts=${file}")
  endif()
  foreach(dir ${KW_SOC_DIRS} ${KW_BOARD_DIRS})
    file(GLOB_RECURSE found CONFIGURE_DEPENDS ${dir}/*)      # for its effect only
  endforeach()
  set(KW_CHAIN_USES ${uses} PARENT_SCOPE)
endfunction()
```

Why `kw_chain_watch()` (TB-C06). A derivative takes a file from its base until it has its own, and the first file a derived chip gets is usually a `kw_soc.h` with one other
address. Before the review a used build tree did not notice it: nothing was rebuilt and every gate passed with the base chip's addresses; after an explicit configure only the
assembly files took the new header, so one image mixed both [K]. [C: `expC.sh`, a model of this function with the host compiler and Unix Makefiles: a header that appears in the
derivative's directory, and one that leaves it, makes the next plain build configure again, compile all three files (two C, one assembly) and link the other value; a build
without a change compiles nothing]

Each file of the chain is an option layer of its own. What follows from `KW_<KIND>_DIRS`:

| What | Rule |
|---|---|
| variables of `board.cmake`, `soc.cmake` | the last file of the chain that sets one |
| options | header < SoC base < SoC < board base < board < image < command line; every generated line names the file |
| `kw_soc.h`, `kw_soc_asm.inc` | include path `KW_SOC_DIRS`, then `<root>/soc`. A derived header includes its base by name and changes macros with `#undef` / `#define` |
| `soc.c`, `board.c`, any other `*.c`, `*.S` there | per file name, the first directory that has it. What a derivative may replace alone goes into a file of its own |
| `board.dts`, `soc.dtsi`, `abi/<image>.keys` | the first directory that has it; a derived `.dts` / `.dtsi` starts with `#include <base/...>` |
| `budgets.conf` | all files of the chain, base first; the later file wins key by key (`KW_BUDGETS`, 3.2.3) |
| bindings and drivers of a root in `KW_EXTRA_ROOTS` | `<root>/dts/bindings/<class>/<driver>.json`, `<root>/drivers/<class>/<driver>.c`; the generator returns such a source as an absolute path (3.5) |
| a file that appears in or leaves a directory of a chain | the next build configures again, and another choice of a header, of `soc.dtsi` or of `board.dts` rebuilds every set (`kw_chain_watch()`) |
| CPU kind | the board sets `KW_CPU_DEFAULT`; a derived chip with another CPU needs such a board. If `/cpus` of its devicetree names another core than the kind, configuring stops |

**Devicetree of a derivative** (rules of the devicetree document, 3.17, which owns them; OPEN POINT 16). A board file includes its chip as `"soc.dtsi"`; a derived `soc.dtsi`
starts with `#include <base/soc.dtsi>`, a derived `board.dts` with `#include <base/board.dts>`. Fewer cores, another interrupt, clock or size: override the property or
`/delete-node/`. The same IP at another address: delete the node and write it again under its label. An IP that the derived chip lacks: `/delete-node/` in the derived
`soc.dtsi` only if no board file of the family names the label (`&label` of a missing node is an error); if a base board names it, the derived board sets
`status = "disabled"` after it has included its base. References are resolved after the whole text is merged.

Example, the complete derived chip and board that run on the simulator:

```cmake
# soc/emu_m0_s/soc.cmake                                     # boards/emu_m0_s/board.cmake
set(KW_SOC_BASE   emu_m0)                                    set(KW_BOARD_BASE   emu_m0)
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP)        set(KW_SOC          emu_m0_s)
                                                             set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=1)
# boards/emu_m0_s/budgets.conf                               # until F3: KW_BOARD_MEMORY with 96 KB, 48 KB, cpus=1
kind:firmware  load=81920 ram=49104
```

**Errata.** `kw_soc.h` of the oldest SoC of a family defines `KW_SOC_ERRATUM_<NAME>` for every known erratum, 0 or 1; a silicon revision that has it is a derived SoC whose
`kw_soc.h` redefines the flag to 1 (`soc/kwref_arm_r1`, placeholder). C code writes `if (KW_SOC_ERRATUM_X)`, never `#if`. So one SoC may turn the flag into an expression,
`((kw_soc_errata & 1u) != 0)`, with a word that `kw_soc_early_init()` sets from the revision register, when one image must serve several revisions: 16 bytes of code per place and
4 bytes of RAM instead of 0 [M]. Only `soc/` and `arch/` may test these flags; a driver gets the fact as a devicetree property or match data.

```c
/* soc/kwref_arm_r1/kw_soc.h */
#ifndef KW_SOC_KWREF_ARM_R1_H
#define KW_SOC_KWREF_ARM_R1_H
#include <kwref_arm/kw_soc.h>
#undef  KW_SOC_ERRATUM_IPI_CLEAR
#define KW_SOC_ERRATUM_IPI_CLEAR 1      /* invented: one write does not always clear an IPI */
#endif
```

Answer to the nine rules of `FRAME.md` 8a: 1, 3 this section; 2 the search path of 3.5 and the devicetree document, 3.17; 4 rule `chip-name` of `kwcheck.py`; 5 errata above; 6, 7 OPEN POINT 17
(a user module depends on CPU kind and export keys only, and `abi/<image>.keys` is inherited); 8 no byte differs on `ref_m3`; 9 `emu_m0_s` (derived chip and board), `kwref_arm_r1`
(revision with an erratum), `ref_m3_r2` (board revision), from F3 `kwref_arm_s` and `ref_m3_s` (IP moved, replaced, removed), and a chip and a board outside the tree that the
build-system test makes in a temporary directory. `kwbuild.py --boards all` builds every derivative with the same images and checks as its base, and `check-emu` runs those of
`emu_m0`, so a change in a base is tested on all of them. Cases: 6.2.

### 4.12 Module host and sample modules from F2 to F6

Until the modules area rewrites tool, format and loader (F6), `modhost` and the three sample modules stay what they are in stage 1; only the way they get their objects
changes. The state is specified here because it lasts for several steps and was not built before the review: with `arch` and `soc` in the list the old link fails (undefined
`__kw_data_start` and others, then `kw_board_core_id` defined twice) [K].

```cmake
# samples/modhost/CMakeLists.txt, F2 to F6
kw_add_objects(modhost KIND firmware
  COMPONENTS kernel work fw fs littlefs module shell arch_kernel     # no arch, soc, board, libc: main.c brings reset code
  SOURCES    main.c                                                  # and board functions, link.ld the layout, newlib
  PIN        ${KW_PINS_ONE_CORE}                                     # the string functions, as in stage 1
  CONFIG     KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1 # off by default (OP-06)
  DTS        none)                                                   # no facts needed: the layout is in link.ld
get_property(objects GLOBAL PROPERTY KW_SET_modhost_OBJECTS)
get_property(flags   GLOBAL PROPERTY KW_SET_modhost_FLAGS)
# Then the link of stage 1, unchanged: every object, link.ld, no --gc-sections, -lc -lgcc, two passes with
# cmake/script/build_id.cmake; target modhost with the properties KW_ELF and KW_SDK that cmake/module.cmake reads.
```

| Item | From F2 to F6 |
|---|---|
| image | NOT made by `kw_add_image()`: no template, no gates, no budget line, not in `KW_IMAGES`; its size is not measured (7.1 gives the F6 form) |
| modules | stage 1's `cmake/module.cmake` and `scripts/kwmod.py`. The interface library `modhost_sdk` gets flags and include directories from the set handle instead of the old component targets, so a module is compiled with the `kw_autoconf.h` of its firmware |
| `counter_app` | priority `KW_PRIO_LOWEST / 2` (4.10): with the 8 levels of the profile its fixed 10 is refused and `load app` fails |
| targets | `modhost` and `modules` in `all`; `test-modules-unicorn` (stage 1's `test-modules` under its final name) in `samples/modules/CMakeLists.txt` |
| boards | those with a kernel port that do not list `modhost` in `KW_BOARD_SKIP_IMAGES`: the ARMv7-M boards until F4 |
| from F3 on | the generator returns `drivers/core/*.c` for every set, also with `DTS none` (4.4). This link has no garbage collection, so every reference of every object must resolve, and the driver core refers to `kw_arch_irq_*`, which F4 delivers. The link line therefore leaves out the objects of `drivers/core/` (`$<FILTER:${objects},EXCLUDE,/drivers/core/>`); the old `main.c` uses no device. Not built here [R]: each commit of F3, F4 and F5 has "`modhost.elf` and the three `.kwm` files still build" as an acceptance item |

Acceptance of F2 for this part: `modhost.elf` and the three `.kwm` files build on `ref_m3` and on its derivatives; with the flags of stage 1 (work package C) they are
byte-identical to those of an F1 tree built with the same option values (the module files as well: their addresses come from the firmware); `test-modules-unicorn` passes on a machine that has the package unicorn (this one has not: 6.6). F6 deletes `link.ld`, `build_id.cmake` and
`file_sizes.cmake` and turns `modhost` into the ordinary image of 3.2.2.

## 5. Configuration

### 5.1 Options

Header defaults stay as today (owner: 16 cores), but for the switches of additional features, which are 0 (OP-06). "Small" = `KW_PROFILE_SMALL`, "Test" = `KW_PROFILE_TEST` (blank: default, or not pinned; V = value of the variant). Costs: bytes on
Cortex-M3 [N], unless marked. A component switch that is 1 costs nothing in an image that does not refer to the subsystem, but for `KW_CFG_MODULES`, which also changes the driver core and the kernel (D4).

| Option | Type, range | Default | Small | Test | Effect; cost |
|---|---|---|---|---|---|
| `KW_CFG_NUM_CORES` | int 1..32 | 16 | board | V | cores of the kernel. RAM per core: 192 + 8 x levels + idle stack + 4 + handler stack: 1,988 with the defaults, 900 with Small |
| `KW_CFG_PRIO_LEVELS` | int 4..32 | 32 | 8 | 32 | 8 RAM per level and core; 32 -> 8 also -60 code |
| `KW_CFG_TICK_HZ` | int 1..100000 | 1000 | | 1000 | compiled into modules by `KW_MS()`; must divide 1000000 (rule of F4) |
| `KW_CFG_TICK_CORE` | int 0..31 | 0 | | 0 | core that keeps time; pinned to 0 in every image for one core |
| `KW_CFG_TIME_SLICE_TICKS` | int 0..65535 | 10 | | 10 | round robin; 0: no time slicing, 192 code less [N] (OPEN POINT 6) |
| `KW_CFG_TICKLESS` | bool | 0 | | V | on: +252 code, +4 RAM |
| `KW_CFG_CLOCK_HZ` | int 1..4000000000 | 1000000u | | | tickless clock of today's port; deleted in F4 |
| `KW_CFG_LOCK_STATS` | bool | 0 | | 1 | on: +44 code, +4 RAM |
| `KW_CFG_WORKQ` | bool | 1 | | 1 | component `work`: 393 when used |
| `KW_CFG_SYS_WORKQ_STACK_SIZE` | int 256..65536 | 1024 | 512 | 1024 | 1:1 RAM, only if the system queue is used; with `KW_CFG_RECOVERY` and `KW_CFG_MODULES` at least 1024, with `KW_CFG_FS` 2304 (rules of the systems block; IP-3, OP-16) |
| `KW_CFG_SYS_WORKQ_PRIO` | int 0..255 | 255 | | | 255 = one above the lowest (OPEN POINT 5) |
| `KW_CFG_ATOMIC_BACKEND` | enum of 3.1.1 | UP with one core, else `#error` | SoC | V | arch-locks; `NATIVE` needs exclusive-access instructions (rule) |
| `KW_CFG_HANDLER_STACK_SIZE` | int 256..65536 | 1024 | 512 | | 1:1 RAM per core; 2048 pinned in BL0, BL1 |
| `KW_CFG_IDLE_STACK_SIZE` | int 96..65536 | 512 | 128 | | 1:1 RAM per core; at least 192 with the MPU guard or on RISC-V, 256 with the FPU |
| `KW_CFG_CPU_HZ` | int 1..4000000000 | 100000000u | | | highest core clock of the image |
| `KW_CFG_KERNEL_IRQ_PRIO` | int 0..255 | 0 | | | not 0: BASEPRI, +88 code; 0 on ARMv6-M, RISC-V; a value that the priority bits of the SoC can hold (rule) |
| `KW_CFG_MPU_STACK_GUARD` | bool | 0 | | | on: +100 code; ARMv7-M only (rule) |
| `KW_CFG_FW` | bool | 0 (OP-06) | | 1 | component `fw`: 776 when used |
| `KW_CFG_FW_MAX_SIG` | int 1..1024 | 64 | 32 | 64 | 4 RAM each |
| `KW_CFG_FW_MAX_POOLS` | int 1..8 | 3 | | 3 | 16 RAM each |
| `KW_CFG_FW_MAX_ACTORS` | int 1..32 | 32 | 8 | 32 | 4 RAM each; was `KW_FW_MAX_ACTORS` |
| `KW_CFG_SHELL` | bool | 0 (OP-06) | | 1 | component `shell`: 5,046 when used; also the shell commands of `fs` |
| `KW_CFG_SHELL_LINE` | int 16..255 | 80 | 64 | 80 | RAM per shell: line, and line per recalled line |
| `KW_CFG_SHELL_ARGS` | int 1..32 | 8 | | 8 | |
| `KW_CFG_SHELL_HISTORY` | int 0..16 | 4 | 1 | 4 | 0: no history code |
| `KW_CFG_SHELL_THREADS` | int 1..64 | 24 | 8 | 24 | 56 RAM each |
| `KW_CFG_FS` | bool | 0 (OP-06) | | 1 | components `fs`, `littlefs`: 18,103 when used |
| `KW_CFG_FS_CACHE` | int 16..4096 | 64 | | 64 | RAM: 2 x per file system, 1 x per open file |
| `KW_CFG_FS_LOOKAHEAD` | int 8..1024 | 16 | | 16 | 1:1 RAM per file system; multiple of 8 |
| `KW_CFG_FS_BLOCK_CYCLES` | int -1..1000000 | 500 | | | wear levelling |
| `KW_CFG_FS_NAME_MAX` | int 1..255 | 63 | | 63 | `LFS_NAME_MAX`, stored in the volume |
| `KW_CFG_MODULES` | bool | 0 (IP-9, OP-06) | | 1 | component `module`: about 2,320 when used (modules-symbols 7), and holds and purges in the driver core about 220 + 64 RAM, kernel helpers up to 600; an image that hosts modules sets it: `samples/modhost`, `samples/product`, the module tests |
| `KW_CFG_USERSPACE` | bool | 0 | | | isolation; 0 bytes when off (modules area) |
| `KW_CFG_DRIVER_MODEL` | bool | 1 | | | 0 pinned in BL0, BL1; cost: devicetree document, section 5 |
| `KW_CFG_SIM_BUS` | bool | 0 | | | 1 pinned in host sets; marks the simulation |
| `KW_CFG_POSIX` | bool | 0 | | | POSIX layer |

Blocks that other areas add under their banner, with their rules: arch-locks (F4) `KW_CFG_SWLOCK_VARIANT`, `KW_CFG_SWLOCK_WORD_FLAGS`, `KW_CFG_KLOCK_FAIR`, `KW_CFG_SMP_BARRIER`,
`KW_CFG_SMP_START_POLLS`, `KW_CFG_VECTOR_MODE`, `KW_CFG_IRQ_CORE`, `KW_CFG_FPU` (rules: idle stack at least 256; `KW_CFG_FPU=1` needs `__ARM_FP`, not the reverse), `KW_CFG_ARM_CACHE`, `KW_CFG_ARM_DCACHE`, `KW_CFG_ATOMIC_SELFTEST`,
`KW_CFG_LOCK_DEBUG`, `KW_CFG_SYNCLOCK_STUB` and the rest of its list; dt-driver-model (F3) `KW_CFG_DRIVER_MODULES` (default 0: INT; an image with `DT_MODULES` sets it), `KW_CFG_DRIVER_DEBUG`, `KW_CFG_DMA_CACHE_LINE`; modules-symbols (F6)
`KW_CFG_MOD_KILL_WAIT_MS`, `KW_CFG_MOD_APP_PRIO`. The rule about `KW_CFG_SHELL` without `KW_CFG_MODULES` is deleted in F6, when the module commands leave `kw_shell.c`. "NATIVE on several ARM
cores needs `KW_SOC_HAS_GLOBAL_MONITOR`" is tested in C by the architecture code, because the table does not see `kw_soc.h`; so is "the core of this SoC has an MPU".

Three blocks of arch-locks arrive earlier, with default 0, in the first commit of F3, because code and rules of the devicetree area test them: `KW_CFG_ARM_CACHE`,
`KW_CFG_ARM_DCACHE`, `KW_CFG_IRQ_CORE` (4.4). Two options join pins when their block arrives (3.2.1): `KW_CFG_IRQ_CORE=0` the list `KW_PINS_ONE_CORE`, `KW_CFG_FPU=0` the pins
of `bl0` and `bl1`. BL0 and BL1 of an FPU board are compiled for the hard-float ABI of their tree (D9) and never switch the FPU on; a rule "`__ARM_FP` needs `KW_CFG_FPU=1`"
would refuse them, so the rule runs the other way, and the lint proves that they hold no FPU instruction.

Switches of the build that change bytes: `LTO`, `DATA_SECTIONS`, `OPTIMIZE`, `EXPORTS` of an image (D10; an export that nobody needs costs 75.8 bytes on average, table included [J]) and `KW_CPU`.

### 5.2 Profiles: the configuration for 64 KB of read-write RAM

```cmake
# Values that fit a chip with 64 KB of data RAM. Every target board starts from them and adds its own.
set(KW_PROFILE_SMALL
    KW_CFG_PRIO_LEVELS=8
    KW_CFG_IDLE_STACK_SIZE=128
    KW_CFG_HANDLER_STACK_SIZE=512
    KW_CFG_FW_MAX_SIG=32
    KW_CFG_FW_MAX_ACTORS=8
    KW_CFG_SYS_WORKQ_STACK_SIZE=512
    KW_CFG_SHELL_LINE=64
    KW_CFG_SHELL_HISTORY=1
    KW_CFG_SHELL_THREADS=8)
```
```cmake
# What the host tests assume. Pinned in every host test set, together with KW_CFG_NUM_CORES,
# KW_CFG_TICKLESS and KW_CFG_ATOMIC_BACKEND of the variant.
set(KW_PROFILE_TEST
    KW_CFG_PRIO_LEVELS=32 KW_CFG_TICK_HZ=1000 KW_CFG_TICK_CORE=0 KW_CFG_TIME_SLICE_TICKS=10
    KW_CFG_LOCK_STATS=1
    KW_CFG_WORKQ=1 KW_CFG_SYS_WORKQ_STACK_SIZE=1024
    KW_CFG_FW=1 KW_CFG_FW_MAX_SIG=64 KW_CFG_FW_MAX_POOLS=3 KW_CFG_FW_MAX_ACTORS=32
    KW_CFG_SHELL=1 KW_CFG_SHELL_LINE=80 KW_CFG_SHELL_ARGS=8 KW_CFG_SHELL_HISTORY=4 KW_CFG_SHELL_THREADS=24
    KW_CFG_FS=1 KW_CFG_FS_CACHE=64 KW_CFG_FS_LOOKAHEAD=16 KW_CFG_FS_NAME_MAX=63
    KW_CFG_MODULES=1)
```

RAM of kernel and all subsystems (`KW_CFG_FW`, `_SHELL`, `_FS`, `_MODULES` on) before the first application thread, one core, without handler stack: 8,636 with the header defaults, 6,028 with Small and an idle stack of 256 [N], so 5,900 with
128 [R]. Every further core: 900 (1,028 with an idle stack of 256) instead of 1,988. With the header defaults 16 cores take 31.8 KB: half of such a chip.

## 6. Test plan

"Passes" = exists in EXP and passed there on EXP's files, which are older than the review (1.3). "New" = to be written.

### 6.1 Tool tests (`tests/tools/`, `unittest`, label `tool`, target `check-tools`)

| Test | Cases | Expected |
|---|---|---|
| `test_kwelf.py` (passes) | hand-built ELF files with load address != address; overlap; no ELF, ELF64, big endian, cut files; compiler output of three CPUs | `lma`, `load_range()`; `ElfError`; sums equal `arm-none-eabi-size`, attributes equal the rows of 4.2 |
| `test_kwconf.py` (passes) | layer order and origins; pins against cache, image, pin; 7 wrong values; dependent default; three rules; 6 malformed tables; second run | generated text; exact messages; no output after an error; file not rewritten |
| `test_kwsize.py` (passes) | one section per category; budget equal to the use, one byte below; name against kind line; files of a derived board; 6 wrong budget files; every region error; cut files; module, suggest, report | sizes to the byte; status 0, 1, 2; no stale `size.json` |
| `test_kwlint.py` (passes) | (thin-layers, new: a pass-on function found, one of the allow file accepted; the deny list of an image without isolation) 17 allowed and 23 refused ARMv6-M encodings, each also as data; ARM state, no mapping symbol; literals; ARMv7-M, FPU; attributes; weak symbol; deny list | finding with its reason, none for data |
| `test_kwlint_vs_kwemu.py` (passes, 8 s) | all 16-bit encodings and 2.4 million 32-bit ones against the decoder of `scripts/kwemu` | 0 differences (UDF is compared by neither) |
| `test_kwcheck.py` (passes) | map: named section, `KW_USED`, long names, `.kw_noinit`; inventory: lost, renamed, removed, weakened check; every source rule with a bad and a clean file, `export-place` and `removed-names` included (thin-layers) | findings with file and line |
| `test_kwtest.py` (passes) | 9 verdicts with fake executables; timeout; three wrappers at once; wrapper killed while its test runs; lock timeout | at most one test at a time in every case |
| `test_kwbuild.py` (passes) | a fake `cmake`: every state, `--keep-going`, `--require-all`, wrapped message, changed arguments, tree of somebody else, `--root`, bad names | table, `summary.json`, exit status |
| `tool.sources`, `tool.check_inventory` (pass) | the real tree; `tool.sources` with five rules, and with `atomic-builtin` from F4 on (2.4) | 0 findings; 473 baseline checks, 0 missing |

New with the review, to be written together with the tool changes of 1.3. `test_kwconf.py`: a layer value with suffix and one in hex for an option that the linker script reads, a
large option without suffix, a default in the wrong spelling; the `uses` lines. `test_kwsize.py`: `unused` with an image, a module, a skipped image and a misspelt name.
`test_kwlint.py`: a weak reference in objects with and without `-flto`, once defined in another object and once nowhere (needs the ARM compiler, else skipped); an object list with
a blank in a path; an MPU register as literal on Cortex-M0 and on Cortex-M3; an ELF whose merged attributes show another architecture than the row. `test_kwtest.py`: a test that is
stopped for longer than its limit and then continued passes; one that hangs fails when the limit is reached. With the mode for negative controls [step F4; amended 2026-12-24, cross-area]: a program that fails, one
that hangs (both pass), one that passes (fails), a missing program (not run).

### 6.2 Build-system cases

`cases.sh` (45 cases), `chain.sh` (16), `deps.sh` in EXP pass with Unix Makefiles. They become `tests/tools/test_build_system.py` (new): it copies the tree without `build/` into a temporary directory and runs CMake there,
exits 77 without `arm-none-eabi-gcc`, and runs the list a second time with Ninja when there is one.

- **Configure must fail**, with the text of 3.2.1 or 3.3.1: misspelt option on the command line; the same for one image; unknown image prefix; value out of range; more cores than cpu nodes; `-D<image>_` against a
  pin; `CONFIG` against a pin of the kind; BASEPRI on Cortex-M0; placeholder refused; unknown board; CPU not of the board; other board or CPU in a used tree (and the tree still works afterwards); no ARM GCC; no
  RISC-V GCC; bad `KW_PYTHON`; `kernel` in a `bl0` image; image with `DTS none`; host kind; unknown component; component listed or declared twice; `EXPORTS` on a boot image; `EXPORTS_FOR` without `EXPORTS`, a word that is no group (thin-layers), `EXPORTS ALL libgcc64` puts one source more into the set (13:25); static library; missing source file; image
  without a budget line.
- **Configure must work**: global `-D` against a pin (one notice); `CFLAGS`, `LDFLAGS`, `CMAKE_TOOLCHAIN_FILE` of the shell are ignored.
- **Build must fail**: `msr basepri` in inline assembly; literal of CFSR; call of an undefined weak function; section that the template does not name; constructor; misspelt `.kw_` section that nobody refers to;
  `KW_USED` object that nobody refers to; misspelt `#if KW_CFG_...`; `__DATE__`; firmware that reaches the BL1 area; data RAM full; load over budget (fails again on the next build, passes when the line is gone);
  symbol on the deny list of BL0.
- **Derivation**: chip and board outside the tree configure and build; every value names its file; the derived budget wins, the rest is inherited; `soc.c` of the base sees the derived `kw_soc.h`; no file of the tree
  changed; a changed base board and a changed base budget reach the derivative; two-element cycles, self reference, unknown base, one name in two places, relative root are errors.
- **Rebuild**: the counts of 4.5.
- **New with the review** (the check found the first group failing or passing wrongly [K]; none is in `cases.sh` yet). *Configure must fail*: `KW_CFG_` in `CMAKE_C_FLAGS`; the stack
  guard and `KW_ATOMIC_NATIVE` on Cortex-M0; `KW_CFG_KERNEL_IRQ_PRIO=0x10` with 3 priority bits; code RAM at 0x10000040; `DT_OVERLAYS` in a set with `DTS none`; a budget line for an
  image that does not exist; `SOURCES_IF` with a bare enum option; a chain of five names; an unknown variant. *Configure must work*: `-DKW_CFG_TICK_CORE=1` on a board with two cores
  (one notice per one-core image); `-DCMAKE_C_FLAGS=-DEXTRA=1` (the word is in `probe_flags.txt` and `cflags.txt`, and once on the compile line); a build directory with a blank in its
  path. *Build must work*: an image `KIND bl0 COMPONENTS arch soc board libc` on `ref_m3`; `modhost.elf` and three `.kwm` files in the state of 4.12. *Build must fail*: a misspelt
  `#if KW_CFG_...` in a `.S` file; a call of an undefined weak function in a `bl0` image (LTO) as in a firmware image; and after any failed gate there is no `<name>.bin`.
  *Derivation*: a `kw_soc.h` that appears in the derivative of a built tree makes the next build compile every object again, and the images hold the new value; the same for a
  `board.dts` (F3); a module of a derived board without a `budgets.conf` of its own passes its size check (F6); a chip outside the tree with one binding and one driver builds (F3,
  together with the test `dt.derived` of the devicetree area).

### 6.3 Host tests

Model: the simulation port, unchanged. Cases: the 473 existing check sites in 7 areas x 7 variants. Expected: 49 of 49 pass through `check`, one at a time (passes: 52 s on a quiet machine, 105 s with the build and
a foreign load of 10; Apple clang, Unix Makefiles). The executed totals depend on timing and are not compared. From F4 the backend variants of 3.2.7.

### 6.4 Emulator tests (real Cortex-M0 code in `scripts/kwemu`; `emu_m0` and its derivatives; label `emu`)

| Test | What | Expected |
|---|---|---|
| `emu.self` (host tree, label `emu-self`; passes) | the simulator's own suite | passes |
| `emu.layout_bl0`, `_bl1`, `_firmware` (pass on both boards) | `tests/target/layout`: one program linked as each kind; RAM filled with 0xA5; one core and all cores, lockstep and random order | console `layout ok`, exit code 0. The program checks: `.data` loaded, `.bss` and `.kw_shared` zero, stack inside `kw_arch_hstack[0]`, `.kw_noinit` and the boot share block untouched, array directly behind the block, free regions end at the end of their RAM |
| `emu.smp_demo` (new, F4) | the sample | progress counters of the workers AND of the logger grow |
| stack guard (new) [step F4; amended 2026-12-24, cross-area] | `run_guard.py` of arch-locks on board `emu_m0p` (4.9) | overflow reported, thread killed, the others go on |
| `emu.boot_chain` (new, boot area) | `tests/emu/run_chain.py --image <elf>... --storage <file> [--fault <spec>]...`; the storage is a C register model of `tests/models/`, the same object as on the host bus | BL0 -> BL1 -> firmware; the stack area is filled with a pattern from outside: at most 75 % of `KW_CFG_HANDLER_STACK_SIZE` used |

A runner takes addresses from `gen/devicetree_facts.h` (names and values are separated by any white space) and `__kw_image_start` as the vector table.

### 6.5 Cross-compile checks (target `boards`)

| Board | Built, all gates | State |
|---|---|---|
| `emu_m0`, `emu_m0_s`, `ref_m0` | layout images (`emu_*`), `chk_*`; from F4 everything | passes |
| `ref_m3`, `ref_m3_r2` | `smp_demo`, `smp_demo_lto`, `modhost` (as in F6, with a stand-in for `kwmod.py exports`), `chk_*` | passes |
| `ref_m4f` (also `-DKW_CPU=cortex-m4`), `ref_m7f` (also `cortex-m7`, `cortex-m7fd`) | same | passes |
| `ref_rv32` | 60 C sources parsed by clang | FRONT END ONLY |

### 6.6 Not verifiable here

- Hardware: reset, VTOR write, relay on a Cortex-M0, real stack depth against 512 and 2,048 bytes, memory map, contents of the boot share block over a warm reset, whether code RAM can be written.
- RISC-V: assembler, linker, small-data sections of the template, multilib, sizes.
- Ninja: not installed when this was written; builds and `check-all` have since run with Ninja 1.13 on macOS. At that time the generated Ninja files of `ref_m3`, `emu_m0`, `emu_m0_s` and `sim` were checked statically: no output twice, no input without a producer [M]. First real run: acceptance item of F2.
- Linux and GCC as host compiler. `emu_modules.py` (needs unicorn).
- The CMake texts as changed by the review, as a whole (1.3): only the mechanisms were tried, on small models [C]. Why the 4-core suite stalls under a foreign load (OPEN POINT 19).

## 7. Size estimates

The build system adds no code. What this area adds to an image:

| Item | Bytes | Basis |
|---|---|---|
| vector table | 4 x (16 + lines): 192 at 32 lines; BL0 on Cortex-M0 the same | format |
| start code | 144 on Cortex-M3 (`kw_reset` 36, `kw_arm_start` 108) | stand-in of F2 [M]; final code: arch-locks. The layout program, 192 of vectors and its checks included, is 556 as `bl0` on Cortex-M0 [M] |
| `lib/libc` | up to 300 (M0), 338 (M3); only what is referenced | [M] |
| relay in BL0 on a CPU without VTOR | 32 code, 0 RAM beyond the block | arch-locks 3.12 |
| boot share block | 48; 64 with 2 CPUs; 88 with 4 | data RAM |
| BL0, BL1 stack | 2,048 | data RAM |
| padding | at most 3 per section | |

### 7.1 Firmware images of today's code, final flags and board profiles [M]

| Image | CPU | code | rodata | data | bss | handler stacks | load | RAM |
|---|---|---|---|---|---|---|---|---|
| `smp_demo`, 4 cores | M3 | 7,840 | 36 | 0 | 17,832 | 2,048 | 7,876 | 19,880 |
| `smp_demo`, 2 cores | M4 / M4F | 7,844 / 7,840 | 36 | 0 | 17,304 | 1,024 | 7,880 / 7,876 | 18,328 |
| `smp_demo`, 2 cores | M7 / M7F / M7FD | 7,840 / 7,836 / 7,836 | 36 | 0 | 17,304 | 1,024 | 7,876 / 7,872 / 7,872 | 18,328 |
| `smp_demo_lto`, 4 cores | M3 | 6,544 | 36 | 0 | 17,760 | 2,048 | 6,580 | 19,808 |
| `modhost`, 1 core, 27 exports | M3 | 29,724 | 2,692 | 128 | 55,788 | 512 | 32,544 | 56,428 |
| the same | M4F / M7F | 29,708 / 29,704 | 2,692 | 128 | 55,916 | 512 | 32,528 / 32,524 | 56,556 |
| the same with LTO | M3 / M4F | 28,132 / 28,112 | 2,692 | 128 | 55,716 / 55,844 | 512 | 30,952 / 30,932 | 56,356 / 56,484 |

`modhost` is measured as the ordinary image that it becomes in F6; a stand-in took the place of `kwmod.py exports`. Of the RAM of `smp_demo` about 16 KB are the threads and stacks of the demo; of `modhost` 53,696 are its own buffers (module arena, RAM disk, capture), which move to the unused rest of code and data RAM in F6. Today:
`smp_demo` 7,908 / 0 / 31,984 plus 16,384 hidden handler stacks, `modhost` 46,428 / 128 / 59,200 (its script keeps everything) [N].

Exports move the firmware more than any flag: 7 exports 30,344, the 105 functions of `kw/kw.h` 38,540, everything 44,528 [J].

The gate for the sum of all areas is the image `samples/product` (bus-class 7 has the sum: 63 to 66 KB of 114,688 B, about 20 KB of 65,472 B; package W11 there; INT-15). Its lines in `boards/<board>/budgets.conf` until the first measurement:
`product load=72000 ram=22000` on Cortex-M3, `product load=75000 ram=22000` on Cortex-M0; then the measured value + 3 % (`kwsize.py suggest`).

### 7.2 Per image kind and CPU class

| Image | Cortex-M0 | Cortex-M3, M4, M7 | RISC-V | Limit |
|---|---|---|---|---|
| BL0 | 5.6 to 7.6 KB without signature check [N]; LTO -7 to -12 % [J] | smaller by the denser code; not measured | not measured | 16,384 load, 4,096 RAM |
| BL1 | no code yet | no code yet | | 16,384 load, 8,192 RAM |
| firmware (today's features) | about +0.8 % on portable code, +300 for libgcc, plus atomic emulation of 200 to 400 [N] [R] | 7.1 | not measured | 114,688 load, 65,472 RAM |
| module | 428 (driver), 128 (program) today [N] | same | | 16,384 file, 16,384 RAM |

A line per image with the measured size + 3 % (`kwsize.py suggest`) is committed when the content of the image is stable; `modhost` only after the modules area has fixed its export lines.

## 8. Requires from other areas

**Architecture (arch-locks).** `kw_reset`, `.kw_vectors`, `kw_arch_hstack` as in 3.1.4. TWO components per architecture in `arch/<arch>/CMakeLists.txt` (3.2.2): `arch` holds what needs
no kernel (reset, parking, vector table, stop on a fault, busy wait) and must link in a `bl0` image; `arch_kernel`, `KINDS firmware host`, holds the kernel port (context switch, tick,
IPI, thread faults, MPU guard, FPU context); plus `kw_component(arch_common ...)` in `arch/common/`. A conditional file is `SOURCES_IF KW_CFG_X <file>` or, for an enum option,
`SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK <file>`. From F4 for ARMv6-M, which ends `KW_BOARD_SKIP_IMAGES`; F4 replaces the `kw_arm_start.c` of 4.9. `KW_USED` on every C function
that only assembly calls. No reference to a `__atomic_*` library function (there is no `libatomic`). `soc/<soc>/kw_soc.h` with a guard that holds the SoC name, included as `<kw_soc.h>`;
`kw_soc_asm.inc` for assembly (registers only, no C); `soc.c` and `board.c` call nothing of the kernel. Headers of `kernel/`, `subsys/`, `include/kw/` compile with only `KW_DT_NUM_IRQS`
of the facts defined (`chk_*` sets). Its option blocks and rules (5.1), with these points fixed here: `KW_CFG_IRQ_CORE=0` belongs to `KW_PINS_ONE_CORE` and `KW_CFG_FPU=0` to the pins of
`bl0` and `bl1`; `KW_CFG_FPU=1` needs `__ARM_FP`, not the reverse; the rule on `KW_CFG_MPU_STACK_GUARD` (3.1.1) is widened when guard code for the ARMv6-M MPU exists, and whether the core
of the SoC has an MPU is tested in C; `kw_self()` keeps plain indexing (4.10). `arch/sim/kw_arch_sim.c` has one owner, arch-locks; F3 changes it once, through the integrator (4.4). Task
of F4: find out why the 4-core suite stalls under a foreign load (OPEN POINT 19); run time and CPU time in the line of `kwtest.py` tell starving from spinning. The hook that reads the
silicon revision, if a SoC wants the run-time form of 4.11 (OPEN POINT 17).

**Devicetree and driver model.** `kw_dts_generate()` with the contract of 3.5: the search path for derived SoCs and boards, and an absolute path for the source of a driver in another
root; the facts of 3.1.2. `soc.dtsi`, `board.dts` for every board, `soc/kwref_arm_s`, `boards/ref_m3_s`. `arch/sim/kw_sim_bus.c` calls nothing of the kernel: from F3 it is the source of
component `arch` on `sim` (4.4). Firmware and host sets with the kernel list `arch arch_kernel`. `drivers/core/kw_device.c` must pass `chk_o2_up` (GCC 13, `-O2`, no devices; OPEN POINT 18). A test that brings its own `main()` ends with
`"%d cores, %d checks, %d failures\n"`. `kw_err.h` is included by `kw/kw.h` in the commit that adds it. Its host test areas are `drivers_core`, `drivers_core_line32`, `drivers_boot`,
`drivers_empty`, `drivers_race`, `drivers_kernel`, each with the `VARIANTS` that its document names. The shared library of `tests/models/*.c` that its emulator tests load is an ordinary
`add_library(... SHARED)` in a `CMakeLists.txt` of that area; only static libraries are refused. Its wish that `kwtest.py` limit CPU time is answered in OPEN POINT 19.

**Modules.** `cmake/module.cmake` with `kw_image_exports()` (the call of 3.5), the SDK and `kw_add_module()`, which registers its targets in `modules` and its names in the global property
`KW_MODULES`, runs `kwlint.py` and `kwsize.py module --budgets ${KW_BUDGETS}`, depends on every file of that list (3.2.3) and sets the target property `KW_MODULE_FILE`; `scripts/kwmod.py exports` and `table`; symbols `kw_export_table`,
`kw_export_count` that the loader refers to; `scripts/kwid.py`, `scripts/kwmod.ld` (keeps `.ARM.attributes`); words at offsets 4, 8, 16 of the `.kwm` header = image, bss, stack in 32-bit
words, byte 3 = CPU kind. Export lines beside the functions, in groups (thin-layers; modules-symbols 3.5, 3.6). `modhost`: `arch arch_kernel` in the component list, and `PIN ${KW_PINS_ONE_CORE}` instead of the core count
alone (the SoC layer would otherwise give a one-core image the lock backend of several cores). Its host test area is `module`, after `tests/subsys/module`, not `modules`, with
`VARIANTS c01 c02 c04 c04t`. Until F6 the samples stay as in 4.12. With F6 it hands in: `lib/utils/CMakeLists.txt` with the component `crc` (every kind), `crc` in `KW_TEST_COMPONENTS` and
`kw_test_modstub.c` in the harness (4.6), and three additions to `scripts/kwelf.py` (3.3.2).

**Boot (OP-03, OP-04, OP-12).** `kw_add_objects()` checks that a set with `arch` and `KW_CFG_BOOT=1` lists `boot` and `crc`; `kwconf.py resolve` writes the identity numbers; the chain check allows `KW_BOARD_BOOT_CPU_ACCEPT` in
`soc.cmake`; `kw_boot_image()` refuses an entry of `KW_BOARD_BOOT_ALSO` whose chip id is not `KW_BOARD_BOOT_CHIP_ID`. Header field, list of boards and version of the hand-off are settled (`boot-contract.md`, `boot-firmware.md` 5). The rest of
this paragraph is void (SEPARATION): `boot/{bl0,bl1}/CMakeLists.txt` with `kw_add_image()` and component lists that hold `arch`, never `arch_kernel`; component `boot_common`, the storage model and `run_chain.py` of
6.4; the image header field for SoC and board identity, the list of further boards an image may run on and the version of the ROM hand-off (`FRAME.md` 8a, rules 6 and 7; OPEN POINT 17):
the build offers `KW_BOARD`, `KW_BOARD_CHAIN`, `KW_SOC_CHAIN`; `load_range` and `<name>.bin` for its packer. A `.bin` exists only for an image that passed its gates.

**All areas.** Components and tests only through the functions of 3.2.1; options only in `kw_config.h`; sections only those of 3.4; a check that is removed gets a line in `tests/check-inventory.removed`.

## 9. Work packages

| WP | Step | Content | Files it owns | Needs | Done when |
|---|---|---|---|---|---|
| A | F0 | fixes of 4.10 (build breakers, priority of `counter_app`), sample priorities, `include/kw/linker.h` with `KW_USED` only | `kw_kernel.c`, `kw_internal.h`, `arch/arm/cortex_m/kw_port.c`, `kw_shell.c`, the samples' `main.c`, `counter_app.c`, `board_stub.c` | - | the 7 host suites pass; the four configurations compile by hand |
| B | F1 | scripted rename `kw_port_*` -> `kw_arch_*`, moves of 2.2, `include/kw/kw_arch.h` | every moved file, for one commit | A | `objdump -d` of every object, M3 and host, unchanged; the host suites pass |
| C | F2a | build core: `CMakeLists.txt`, `cmake/kw_*.cmake` but `kw_test.cmake`, `component.cmake`, `cross.cmake`, `kwconf.py`, `kwelf.py`, option table, `soc/{sim,kwref_arm}`, `boards/{sim,ref_m3}`, component files with `arch` and `arch_kernel`, the samples' CMake files with `modhost` as in 4.12, the first `tests/CMakeLists.txt` and the placeholders (below) | those | B; one integrator | binaries identical to F1, see below; the 7 host suites pass; `modhost.elf` and three `.kwm` files build (4.12) |
| D | F2b | flags of D10, template, `linker.h`, `kw_arm_start.c` for all three kinds, `lib/libc`: one commit per change with its measured delta | `image.ld.in`, `arch/arm/kw_arm_start.c`, `lib/libc/*`, flag lines of `kw_image.cmake` | C | gates pass; the host suites pass; a `bl0` image of `arch soc board libc` links on `ref_m3`; deltas in the commit messages |
| E | F2c | `kwsize.py`, `kwlint.py`, `kwcheck.py` and their tests | those, `budgets.conf` | `kwelf.py` | 6.1 |
| F | F2c | test split, harness, `kwtest.py`, `cmake/kw_test.cmake`, the final `tests/CMakeLists.txt`, inventory | `tests/harness`, `tests/kernel`, `tests/subsys`, `tests/check-inventory.*`; from the merge of C until its own merge also `cmake/kw_test.cmake` and `tests/CMakeLists.txt` | C's `kw_add_objects()` | 49 of 49; 0 missing |
| G | F2c | remaining SoCs, boards, derivatives, `riscv.cmake`, `tests/target/layout`, `tests/build` | those | C | 6.4 layout, 6.5 |
| H | F2d | `kwbuild.py`, `nested.cmake`, presets, `test_build_system.py` with the cases of 6.2, the build chapter of `README.md`, `doc/BUILD.md`, generated tables | those | C to G | 6.2; first run with Ninja and on Linux (project owner) |

Order: A -> B -> C -> D, with E beside C, then F and G beside D, then H. After F2 the steps F3, F4 and the tool half of F6 run in parallel; F3 starts with the commits of the integrator that 4.4 lists.

**What C does beyond the build core, so that every later package starts from a tree that builds and tests** (TB-C13). (1) It first brings EXP's files to this text (1.3) and runs EXP's
`cases.sh`, `chain.sh`, `deps.sh` again. (2) `component.cmake` no longer creates targets, and today's `tests/CMakeLists.txt` links those targets. So C rewrites that file in the same
commit: the three unsplit files `test_main.c test_fs.c test_sched.c` are linked with the objects of seven sets `host_<variant>` (`kw_add_objects()`, pins as in 4.6), and `check` runs the
seven suites through `cmake/script/run_suite.cmake` as today. F replaces file and script. (3) The top-level file of 4.1 names files of later packages, and CMake stops at a missing one.
C creates each with one comment line, and its owner fills it: `cmake/kw_test.cmake` (F), `tests/build/CMakeLists.txt` and `tests/target/CMakeLists.txt` (G), `boot/CMakeLists.txt` (boot
area). `cmake/nested.cmake` and `cmake/module.cmake` exist since stage 1: C changes in them only what the set handle requires; H and F6 rewrite them.

**Changes of the integration review (OP) to what is built already**, for the integrator, one commit each. (1) Defaults of `KW_CFG_FW`, `_SHELL`, `_FS`, `_MODULES` to 0 (OP-06, IP-9), and in the same commit the `CONFIG` lines of
`smp_demo` (`FW`), `modhost` (all four) and of every image or set of `tests/` that lists one of these components and is not pinned by `KW_PROFILE_TEST`, the list `on` of the `chk_*` sets, and `doc/OPTIONS.md`, `doc/SIZES.md` made again. (2) The identity
numbers in `kw_autoconf.h`, `KW_BOARD_BOOT_CPU_ACCEPT`, the refusal of a foreign chip id in `KW_BOARD_BOOT_ALSO` (OP-04, OP-12; its test in `test_build_image_file.py` names two foreign chips today). (3) The check of `kw_add_objects()` for `boot` and `crc` (OP-03).

**Proof of C.** `kw_add_image()` takes a temporary argument `LEGACY_LINKER_SCRIPT <file>`, the flags are those of stage 1 (no `-fno-common`, no path map; link only `-nostartfiles -Wl,--gc-sections`), and `smp_demo` keeps `board_stub.c` and `link.ld`.
Then `objcopy -O binary` of the new image is identical to the one of the F1 tree built with the same options. Tried here on the prototype, both sides compiled with one configuration:
identical, 7,844 bytes [M]. The reference is the F1 tree, not the files of stage 1 (7,908 and 46,556 bytes): step F0 changes code. `modhost` stays on the two-pass link of stage 1 (4.12)
until F6; its ELF and the three `.kwm` files are compared with F1 in the same way. The argument disappears with D.

**Single integrator** (the owner of C) for: `CMakeLists.txt`, `CMakePresets.json`, `cmake/kw_*.cmake`, `include/kw/kw_config.h` (areas hand in blocks), `arch/common/image.ld.in`, `include/kw/linker.h`, `tests/CMakeLists.txt`,
`cmake/profile/*`; `cmake/kw_test.cmake` and `tests/CMakeLists.txt` only after F is merged. Everything else belongs to one package or one area; a new component, image, test, board or SoC
is a new directory and touches none of these files.

## 10. Needs confirmation

| # | Question to the hardware owner | Default |
|---|---|---|
| 1 | Base and size of ROM, code RAM, data RAM? May BL1 run in the last bytes of code RAM, and in how many? | placeholders of 4.9; 16 KB |
| 2 | Can the firmware write and execute the unused part of code RAM (module arena)? | yes |
| 3 | Does an access below the base of data RAM fault? | unknown; nothing relies on it |
| 4 | Is link-time optimisation of the whole firmware wanted from the start (-3.8 to -4.9 %, no per-object sizes)? | no, only BL0 and BL1 |
| 5 | Are 8 priority levels enough on chips with 64 KB? | yes; samples use relative priorities |
| 6 | Who runs the first Ninja and the first Linux build? | project owner, acceptance of F2 |
| 7 | Do parts with 64 KB and 128 KB of data RAM share one ROM? | yes |
| 8 | Derivatives: is a silicon revision usually built as an image of its own, or must one image serve several revisions? | an image of its own (0 bytes) |
| 9 | Derivatives: do boards of a customer live in another repository? | possible: `KW_EXTRA_ROOTS` |
| 10 | Derivatives: is a chain of at most four names (a chip or board and three bases) enough? | yes; the limit is one number in `cmake/kw_chain.cmake` |
