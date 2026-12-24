# Design: devicetree generator, driver model, register access, interrupt and DMA-mapping helpers

> **ORDER OF THE OWNER, 2026-12-24 08:30, wins over everything below:** ROM code (BL0), BL1 and firmware (kw-rtos) are three completely separate projects in
> separate folders and share NOTHING: no source, header, driver, build file, script or test. Read `SEPARATION.md` first. Every
> statement below about image kinds `bl0` / `bl1`, "kernel-less" or "boot-safe" drivers, `--model none`, a shared slot selection, `boot/common`, or about reusing
> kw-rtos code in a boot loader is VOID.

> **ORDER OF THE OWNER, 2026-12-24 11:20 and 11:24 (thin-layers):** a driver call is ONE jump through the table that hangs on the device
> (`dev->api->op`); the common open, close, read, write and ioctl of devices are gone. `thin-layers.md` wins over this document; its section 12 is
> carried in here and every changed place is marked "(thin-layers)". REV, EXP and CHK still hold the form before this order: where a
> marked place and REV differ, the marked place is what gets built. Numbers with [E] at a marked place are computed, not measured.
> Places marked "(13:25)" carry the decisions of `decisions/shared.md` 21, entry 13:25, which win over `thin-layers.md`. Places marked "(INT-n)" carry the
> corrections of the integration review of 2026-12-24 (drivers and storage); they win over older text.

Area `dt-driver-model`. Binding inputs: `decisions/shared.md` and `decisions/dt-driver-model.md`, both as amended by the design review of
2026-12-24 (1.2, 1.3), and `FRAME.md` 8a (derived chips and boards: 3.17). Paths are relative to
`kw-rtos` unless they start with `/`.

Three directories below `design/tmp-judge-dt-driver-model/` belong to this document:

- `EXP` = `final`: the reference implementation in the tree layout of section 2, as it was checked.
- `REV` = `review`: a copy of EXP with the decisions of the design review applied to the driver core, the waits, the dispatch, the worked
  example driver, the headers, the sample devicetree, the derived examples and two facts of the generator. `REV/REVIEW.diff` is the complete
  list of its changes against EXP (28 files). Its tests pass [M]: 29 generator tests, 4,731 + 13 + 10 + 9 host checks, the race test with
  its negative control, the real kernel on 1, 2 and 4 simulated cores (4,392 to 5,350 checks a run, the number depends on the timing),
  the two Cortex-M0 programs of 6.6, the cross-compile checks of 6.7.
- `CHK` = `check`: the experiments of the check that found DT-01 to DT-23 (1.3).

**Copy from REV.** The C listings of sections 3 and 4 are the text of REV. What the review decided but REV does not contain yet, above all in
the generator, is listed in 9.1, each item with its test: for those this document is the specification. If a file and this document
differ, the document wins; that is so at every place marked (thin-layers). Keep the three directories until steps F3 and F5 are done. Not deliverables: `stub` (stand-in for the
architecture header), `realk` (scratch copy of today's simulation port), `bl0eq`, `checks`, `out`, the scripts in the top directory of EXP
and REV, the one-line stand-in sources under `drivers/<class>/`.

Tags: [USER] owner decision; [M] measured or executed in EXP or REV (arm-none-eabi-gcc 13.3.1 `-std=c11 -Os` with the project
warnings plus `-Wundef`, Apple clang 21, Python 3.12, cmake 3.30 with Unix Makefiles); [P] measured by an earlier note;
[A] argued, not measured. "x / y" = Cortex-M0 / Cortex-M3 bytes. **OPEN POINT n**: section 1.2 (all settled). **DT-nn**: a finding of the
check, section 1.3. "Kernel-less image" = BL0, BL1. "Boot context" = code of a core before that core schedules.

## 1. Decisions

### 1.1 List

**D1. Own parser for a strict subset of DTS, Python standard library only.** Reason: no dtc on the build machines, no
devicetree blob on the target [USER], messages aimed at our mistakes. Every accepted file is meant to be valid dtc input
with the same meaning. Rejected: Zephyr's `dtlib` (accepts constructs we cannot generate code for; its typed layer needs
PyYAML); a blob walked at run time (about 4.1 KB for such a board [P] against 0.6 KB of tables, plus a parser). Cost:
2,660 lines of Python, 40 ms per image at configure time [M], 0 B on the target.

**D2. Nothing is skipped silently.** Misspelt compatible, an enabled node without `compatible` that is not a structural node, `okay`
under a disabled parent, unknown property (also in the root node and in the interrupt controller), provider of the wrong class or disabled,
overlapping registers, two users of one line, an interrupt parent that is not the CPU's controller, partition behind the end of the chip:
errors with file and line. Reason: a device that vanishes from an image is found late. Rejected: ignoring what has no driver (Linux, Zephyr).
Cost: hardware without a driver needs a five-line binding with `"driver": null`.

**D3. One JSON file per driver, `dts/bindings/<class>/<driver>.json`, is the only source of the configuration struct.** The
generator writes the declaration (`kw/dtcfg/<driver>.h`) and every initialiser; members are sorted wide to narrow. Reason:
a member the binding forgets cannot be silently zero, and the layout is a function of the binding (D4). Rejected:
hand-written struct plus generated agreement checks (82 lines for the sample board); YAML (not in the standard library).
Cost: 0 B; the author reads the struct in a generated header.

**D4. The id that binds a loadable driver to a device covers the layout.** `id32(b"kwdev\0" + text)`; the text names
compatible, class, reserved words, every member with its C type, every generated constant (4.1.5). A module built against
another version of the binding finds no device (`KW_ENODEV`) instead of corrupting memory. Rejected: id of the string
alone; a second hash function (one `id32` for the project). Cost: 0 B.

**D5. `status = "okay"` selects nodes; nodes select driver sources.** The board picks one of the two Synopsys eMMC hosts
[USER] by its status line; both bindings carry `"exclusive": "emmc-host"`, and enabling two drivers of one group is an
error. Kernel-less images keep only the dependency closure of their roots. Rejected: a driver list per image kept by hand
(forgets the clock controller of the flash). Cost: one generator run per image.

**D6. The generator runs at configure time and writes a file only when its content changes.** CMake needs the source list
before it generates the build, and the options need the facts. Rejected: build-time generation (needs a second configure
pass). Cost: reconfigure when a `.dts`, binding or generator file changes; one changed property rebuilds one object [M].

**D7. A reference to a provider is a device pointer plus numbers.** Clocks have a type of their own, `struct kw_clk_ref`;
`dev == NULL` means a fixed clock whose rate is the number: an oscillator costs no device and `kw_clk_get_rate()` is right
for what it feeds. The class of every provider is checked; the driver never sees its interrupt line. Rejected: one-byte
clock handles (40 B less in the sample, own table machinery, rate 0 for fixed clocks). Cost: 8 B per clock reference.

**D8. `struct kw_driver` keeps the life cycle only: `isr probe remove suspend resume api`, 24 B** (thin-layers; it had 13 slots, 52 B).
`probe` is the device init function; hardware bring-up is `<driver>_hw_init()`, called by `probe` and `resume`. `remove` cannot fail. `init` and
`exit` (once per driver) had no user; a loadable driver has the `init()` and `exit()` of its module. The owner's order of 11:24 replaces the six
mandatory callbacks: there is no file interface of a driver or a class. Cost: 24 B per driver.

**D9. A device is 20 B of constants plus 4 B of RAM** (state, flags, one reference count, error; the table `api` is its first member, thin-layers); a device that waits for
a loadable driver is the same struct in RAM. Kernel-less: 8 B (`cfg`, `data`), and code that touches `drv` or `state` does
not compile. Rejected: a mutex per device in the core (32 B each).

**D10. A device is probed, resumed and left bound only while everything it needs is ready.** The generator emits the
edges (1 B per device + 1 B per edge, at most 254 devices); the core enforces them. A consumer of a dead provider gets
`KW_ENODEV` without a call. Rejected: order alone; a readiness test in every driver. Cost: 22 B of tables in the sample,
64 B of code [M].

**D11. A failed device never stops the boot.** It stays `KW_DEV_FAILED` with its error; `KW_ENODEV` means "not fitted" and
is not counted as a failure. Rejected: stop at the first error, deferred probe.

**D12. One spinlock for counters and flags, one busy flag for sequences, no lock held across a callback.** A second boot /
register / unregister / suspend / resume sequence gets `KW_EBUSY`. `core_enter()` sets the flag only when it was clear
(with the unconditional store two cores lock the core up for ever [M, negative control in 6.2]). Rejected: a mutex held
across probe (deadlocks, 32 B). Cost: 5 B RAM, about 150 B code.

**D13. The core, never a driver, owns interrupt lines.** Generated table line -> device, handler in the driver object, one
dispatch function that the architecture's common entry calls. Lines go on after `probe` / `resume` succeeded, off before
`remove` / after `suspend`. A line nobody serves, or whose handler finds nothing 100 times in a row (counted per line), is masked and
counted. One core takes all device interrupts; shared lines are an error. Rejected: `{handler, argument}` rows (8 B per line, a
second mechanism for modules); drivers that enable their own line (race with suspend). Cost: 2 B of tables and 1 B of RAM per line,
100 / 96 B dispatch, 216 / 232 B switching; inside `probe`, `resume` and `remove` every wait polls.

**D14. Suspend consumers first, resume providers first, undo a refusal.** Node property `kw,always-on;`: the device and
everything it needs stay on. Who calls `kw_pm_suspend()` is the application's policy. Cost: 208 B, only if called; 1 B per
device when a node has the property.

**D15. Loadable drivers are checked at the door, bound device by device, unbound all or nothing.** The firmware's binding
reserves the module's data words, so one source is built in or loaded; a module drives only hardware the firmware's
devicetree describes. Rejected: undo of a partial bind (a device that was ready may already be in use). Cost: 628 / 624 B code
with `KW_CFG_DRIVER_MODULES` (default 0: INT); per waiting device 20 B data + 20 B load image + 12 B rodata, and 72 B once for `kw_api_none` (thin-layers; INT-13); its reserved data is aligned to 8 B.

**D16. A class = typed const ops table, mandatory operations first, thin functions (`KW_THIN`) of one jump `dev->api->op`, one core source with
`kw_<class>_driver_register()`** (thin-layers: 3.12). There is one binding, the table of the device; no class is bound at build time. Class numbers and counts live in `dts/bindings/classes.json`. Rejected: a class member in
the driver object; registration only through `kw_driver_register()` (its export key would not see a changed ops table).

**D17. Kernel-less images have no driver model.** The one driver of a class defines the class functions as plain wrappers
around its static functions. One bring-up function per root plus one for all; the device that failed is in `kw_dt_failed`.
A device that several roots need is brought up once (36 B and 1 B of RAM per such device; nothing with one root).
Rejected: a small driver model in BL0; macros or assembler names that rebind functions (a driver could not call its own
operation by its own name). Cost: equal toy BL0 (clock + SPI + NOR read): 648 / 632 B without LTO, 452 / 404 B with [M].

**D18. A read-only image does not pay for program and erase** (thin-layers: no ioctl exists). An unwanted operation is compiled out and its slot is NULL; slots are never removed.

**D19. `kw/reg.h`: address first, exact-width single accesses, update masks the value, one mask describes a field.** The
field macros are constant expressions and refuse a variable mask. On the host the same functions go to the simulated bus.
Rejected: struct overlays, value-first order. Cost: inline; each poll function 40 B, linked only when used.

**D20. Waits never depend on a clock that may stand still.** Polling counts delays of 1 us; blocking waits use thread
notification bit 31 and count ticks; before a time-out is reported the handler looks once more (a wrong interrupt number
makes a device slow and counted, not dead). The handler and the thread share the driver's spinlock, and the wake-up has an end mark,
so that neither a late completion nor a thread that ends early can be hit (4.3 R12, R13). Rejected: a semaphore per wait (28 to 40 B RAM,
stale completions). Cost: 8 B RAM per wait (1 B kernel-less), 270 / 244 B code with one core, 292 / 268 B with several (54 / 52 B
kernel-less); a driver that waits pays 38 / 42 B and 4 B of RAM per device for the lock (3.15 rules 5 and 7).

**D21. DMA buffers go through `kw_dma_map()` / `unmap()` / two sync calls; every call is a full barrier in every build.**
Without the barrier gcc returned the CPU's old value and dropped the first of two command blocks [P]. Alignment rule = the
target's cache line (4 without a data cache), the same on the host; a refused buffer takes the driver's bounce path. Data
cache with several cores is a build error. Rejected: always 32 on the host (the path that runs on the chip would never be
tested). Cost: 36 / 30 B per map, 6 B per unmap; 86 B once with a cache.

**D22. Host models live behind a small environment struct, never behind the bus.** The same C object runs on the host bus
and, through `ctypes`, under `scripts/kwemu`. Virtual time, level interrupts with a storm limit, DMA shadow copies, bus
masters with request lines. Rejected: generated model tables; recorded access sequences. Cost: host only.

**D23. `kw_blockdev_t` and the RAM disk leave `kw_fs.h` unchanged in name and layout;** partitions are emitted as
`#define`s (boot) and as a table (firmware). `KW_DT_PART_<LABEL>_INDEX` is the number the board file gives the partition
(`kw,index`): the same in every image, in every later release and on every derived board, which a position in the text is not (DT-11).
Cost: 0 B in BL0, 12 B per partition where the table is used.

**D24. `kw/kw_err.h` depends on nothing** and holds all result codes. The ioctl numbers are gone
(thin-layers): what an ioctl did is a function of its class (thin-layers.md 2.4).

**D25. CPU special registers: one accessor header per architecture;** what a CPU lacks is not declared for it.

**D26. The driver core is in every kernel image, also without devices** (the generator runs without a board file and
writes empty tables): kernel start-up and interrupt entry need no `#if`. Cost: 32 B, 6 B RAM.

**D27. Rules are checked by tools:** kernel-less link, violation counters, the lint `kwdtgen.py lint` (OPEN POINT 12) and, for chip
and board names, `kwcheck.py sources --rule chip-name` of tree-build.

**D28. A derived chip or board holds only its differences (FRAME 8a, [USER]).** Its `soc.dtsi` / `board.dts` includes its base by name
and changes it with dtc's ordinary means. A driver learns about a variant from a property, from data attached to the compatible string
(`"by-compatible"`) or from an erratum flag, never from the name of a chip. SoCs, boards, bindings and drivers may live in roots outside
the tree. All of it is resolved by the generator. Rejected: a second description format for variants; `#ifdef` on chip names. Cost: 0 B
on the target. Details: 3.17.

Price of the whole on the sample board of 3.4 (11 devices, loadable drivers on): core 1,942 / 1,930 B, tables 613 B, ten
driver objects 520 B = 3,075 / 3,063 B, 2.3 % of 128 KB code RAM [M, REV]. BL0 pays none of it.

### 1.2 Open points (settled by the design review of 2026-12-24)

The records left these undecided or contradicted each other. Each is settled as written here; where a record was wrong it has been
corrected and the place is marked there as amended.

1. **A driver lock can fail.** arch-locks 3.18 (c) makes a contended `kw_mutex_lock()` return `KW_EISR` without the mutex
   when the caller has interrupts masked; the proposal's `void` wrapper would go on without the lock, and its wait loop
   would spin for ever where time stands still. Settled: `kw_drv_mutex_lock()` returns `int` (`warn_unused_result`) and
   `kw_drv_wait()` can return `KW_EISR` (3.9). Record 3.12 amended.
2. **Failed consumer at unload.** Record 3.10 ignored a FAILED consumer outside the range and `shared.md` 16 named only a
   "ready" one; race argument R4 needs it to count, because its `remove()` may still call the provider. Settled: R4 wins. A consumer
   that is still bound counts whatever its state; suspended devices of the range refuse too; the check and the step to
   STOPPING are one critical section (4.2). Record 3.10 and `shared.md` 16 amended.
3. **Units of the interrupt priority rule.** `shared.md` 11 compared `KW_DT_IRQ_PRIO_MIN` (devicetree levels) with
   `KW_CFG_KERNEL_IRQ_PRIO` (raw BASEPRI value). Settled: the rule shifts by `8 - KW_DT_IRQ_PRIO_BITS` (section 8), and the devicetree
   is the only source of the number of priority bits (DT-10). `shared.md` 11 amended.
4. **RISC-V barrier.** `kw_arch_mb()` = `fence rw,rw` orders memory accesses among themselves, not against the register write that
   starts a transfer, so it does not do what D21 needs. Settled: `fence iorw,iorw`, the same four bytes (section 8). `shared.md` 12 amended.
5. **`KW_DT_NUM_IRQS`** was "the highest line named by an enabled node + 1", while `KW_ARCH_NUM_IRQS` adds the IPI line by
   itself. Settled: the node labelled `ipi` is not counted (a one-core image would pay 21 table rows and 21 vectors for a line it does
   not use); other `"driver": null` lines are counted and are served through `kw_soc_irq()` (4.5, DT-15). `shared.md` 11 amended.
6. **Who models the interrupt controller on the host.** arch-locks 3.17 puts the latch of `kw_sim_irq_raise()` into the
   simulation port, record 3.15 puts lines, enables and the storm limit into the bus. Settled: `arch/sim/kw_sim_bus.c` defines all of
   it, with `kw_arch_irq_*` and `kw_arch_busy_wait()` of the host, and the port only runs the delivery loop (3.13.2, section 8): the
   tests on the kernel stand-in have no port and still need the controller. `shared.md` 11 amended; it wins over arch-locks 3.17.
7. **Devicetree of a host test.** Settled by tree-build (its 3.5 and its OPEN POINT 10): after `COMPONENTS`, `kw_add_host_test()`
   passes every argument of `kw_add_objects()` on, so `DTS`, `DT_OVERLAYS`, `DT_MODULES`, `DT_ROOTS`, `CONFIG` work. A test is an
   overlay of `boards/sim/board.dts`.
8. **Default of `KW_CFG_DMA_CACHE_LINE`.** `KW_ARCH_CACHE_LINE` is a macro of another header, which the option tool cannot
   evaluate. Settled: the default follows the options `KW_CFG_ARM_CACHE` and `KW_CFG_ARM_DCACHE` (section 5). Both must exist, with
   default 0, in the commit that adds the block of this area: section 9.
9. **Class name of UARTs.** `shared.md` fixes `drivers/serial/`, and the class must equal the directory. Settled: the class is
   `serial` (`KW_CLASS_SERIAL`, `struct kw_serial_ops`), not `uart`.
10. **Device of a partition in boot code.** The ordered defines gave start, size, area and index, not the device. Settled: two more
    defines per partition, `KW_DT_PART_<LABEL>_DEVICE` and `_CLASS` (0 B), so that one boot source also serves a derived board that
    keeps a partition on another medium (3.4, 4.1.7).
11. **Core sources of kernel-less images.** `shared.md` 14 listed `core/*.c` only with the model, but the poll functions and
    waits that boot-safe drivers call live there. Settled: `KW_DT_CLASS_SOURCES` of a kernel-less image starts with
    `core/kw_drv_wait.c core/kw_dma_map.c` (3.3). `shared.md` 14 amended.
12. **Place of the driver lint.** No record named its file. Settled: a sub-command of `kwdtgen.py`, because it needs the
    bindings (written and tested). `kwcheck.py sources` of tree-build keeps the rules that need none, among them `chip-name`.

### 1.3 Findings of the check, and what was done

All 23 findings were accepted; none was rejected. "REV" = the repair is in REV and tested there; otherwise it is specified here and
listed in 9.1.

| Finding | Decision | Where |
|---|---|---|
| DT-01 no answer to derived chips and boards | new decision D28; examples generated in REV; generator keys specified | 3.17, 3.2.2, 3.6, 6.1 |
| DT-02 a reference in deleted or overridden text is still resolved | references are resolved on the merged tree (REV: parser of `CHK/w2`) | 3.1, 4.1.1 |
| DT-03 a time-out can make the next operation succeed early | handler holds the driver's spinlock from the cause to the wake-up; clean-up under it (REV) | 3.15 rules 5 and 7, 3.9, 4.3 R13 |
| DT-04 the handler uses a thread that has already ended | end mark `done = 2`; the wait does not return before it (REV) | 4.4, 4.3 R12 |
| DT-05 a later root brings a shared provider up again | generated once-function per shared device | 3.5, 4.1.4 |
| DT-06 another line resets the idle guard | one counter per line (REV) | 4.2, 4.5, 4.3 R9 |
| DT-07 step F3 cannot be done as described | table corrected, first commit of the integrator added | 9 |
| DT-08 boot core blocks once a secondary core is online | a caller may block only if its own core schedules (REV) | 4.4, 8 |
| DT-09 interrupt parent that is not the CPU's controller | error; one controller, named by compatible | 3.1, 4.1.3 |
| DT-10 the chip cannot state its priority bits; second source in arch-locks | `soc.dtsi` includes the core file and sets the bits (REV); one fact | 3.1, 3.4, 8 |
| DT-11 partition INDEX depends on the text of the board file | explicit `kw,index` | D23, 3.1, 4.1.7 |
| DT-12 enabled node without `compatible` vanishes | error, with fixed lists for the root and the controller | 3.1, 4.1.2 |
| DT-13 refused line after a successful probe leaves the driver running | the core calls `remove()` (REV) | 4.2 |
| DT-14 reserved data of a loadable driver is aligned to 4 | aligned to `KW_DEV_DATA_ALIGN`; the module checks | 3.2.2, 3.7.2 |
| DT-15 lines of code that is not a driver are masked | hook `kw_soc_irq()`, compiled only for such boards (REV) | 3.7.4, 4.2, 4.5 |
| DT-16 interrupt core other than the boot core | build error with early devices | 5 |
| DT-17 driver with a lock but without `suspend` | rule 6 and a lint rule | 3.15, 6.5 |
| DT-18 debug wrapper is not exported to modules | plain form in module builds; since thin-layers a module compiles no table access of a class at all | 3.7.2, 3.16 |
| DT-19 CMake variables survive from the previous set | unset before the include | 3.6 |
| DT-20 byte stores next to locked bytes | stated and asked (question 14); price of the lock measured: 76 / 52 B | 4.2, 10 |
| DT-21 tracebacks, disabled clock used, labels that differ in case | errors with messages | 3.1, 3.3 |
| DT-22 priority unit on a PLIC | one unit in the devicetree, conversion by the architecture, fact `KW_DT_IRQ_PRIO_LEVELS` | 3.1, 3.7.4 |
| DT-23 a disabled row child is an error | empty row | 3.2.2 |

## 2. Files

N new, M moved, C changed. "REV" = the file exists there and is copied (9.1 lists what is still to be changed in it); "new" = still to
be written.

**Generator**

| | Path | Content |
|---|---|---|
| N | `scripts/kwdtgen.py` | entry point (REV) |
| N | `scripts/kwdt/__init__.py`, `source.py`, `tree.py`, `parser.py`, `stdprops.py` | error type; `/include/` and line markers; nodes; grammar; standard properties (REV) |
| N | `scripts/kwdt/binding.py`, `model.py` | classes, bindings, member layout, ids, `kw/dtcfg/*.h`; selection, values, checks, order, partitions (REV) |
| N | `scripts/kwdt/emit.py`, `cli.py`, `lint.py` | output files; command line; driver lint (REV) |
| - | `scripts/kwid.py` | `id32()`; owner modules-symbols |
| N | `cmake/kw_dts.cmake` | `kw_dts_generate()` (REV); replaces the stop-gap of build step F2 |
| N | `tests/tools/test_kwdt_parse.py`, `test_kwdt_model.py`, `test_kwdt_lint.py`, `kwdt_messages.txt` | unit tests and the 113 pinned messages (REV); the cases and messages of the review are added in step F3 (6.1, 9.1) |
| N | `tests/tools/test_kwdt_golden.py`, `tests/tools/golden/ref_m3_{firmware,bl0}/*` | the generated files of `ref_m3`, pinned (new). They are written by the finished tool and compared once, by a person, with 3.4 and 3.5; from then on they are the reference |

**Devicetree sources and bindings**

| | Path | Content |
|---|---|---|
| N | `dts/common/armv6-m.dtsi`, `armv7-m.dtsi` | interrupt controller of the core; included by `soc.dtsi`, never by a board (REV) |
| N | `soc/kwref_arm/soc.dtsi`, `kwref_clocks.h` | placeholder SoC, `kw,placeholder;`, with its core file, `/cpus` and its number of priority bits (REV) |
| N | `soc/emu_m0/soc.dtsi`, `soc/kwref_rv32/soc.dtsi` | devices of `scripts/kwemu` (from its README); placeholder RISC-V SoC (new) |
| N | `boards/ref_m3/board.dts` | sample of 3.4 (REV); `boards/{ref_m0,ref_m4f,ref_m7f}/board.dts` differ in the CPU macro of the placeholder SoC and in the devices they enable; `ref_rv32` and `emu_m0` sit on their own SoC (new) |
| N | `soc/kwref_arm_s/soc.dtsi`, `soc/kwref_arm_r1/soc.dtsi`, `boards/ref_m3_s/board.dts` | TEMPORARY examples of 3.17: derived chip, silicon revision with an erratum flag, derived board (REV). `boards/ref_m3_r2` of tree-build needs no devicetree file |
| N | `boards/ref_m3/bl0_emmc.overlay.dts` | BL0 from eMMC (REV); its use is the boot area's choice |
| N | `soc/sim/soc.dtsi`, `boards/sim/board.dts` | empty simulated bus with its interrupt controller; tests add overlays (REV) |
| N | `dts/bindings/classes.json` | classes (REV; each class area owns its line) |
| N | `dts/bindings/<class>/<driver>.json` | one per driver, written by its class area; the thirteen of the sample are in REV |
| N | `dts/bindings/none/kw_ipi.json` | `"driver": null` for the IPI node (REV) |

**Headers and driver core**

| | Path | Content |
|---|---|---|
| N | `include/kw/kw_err.h`, `device.h`, `partition.h`, `drv_arch.h`, `reg.h`, `drv_os.h`, `dma_map.h`, `blockdev.h` | 3.7 to 3.10, 3.14 (REV) |
| N | `include/kw/arch/arm/sysreg.h`, `include/kw/arch/riscv/csr.h` | special registers, 3.11 (REV) |
| N | `drivers/core/kw_device.c`, `kw_irq.c`, `kw_core.h` | life cycle, look-up, power, modules, references of modules (`kw_dev_purge()`, `kw_dev_cb_purge()`, `kw_dev_hold_mark()`); lines and dispatch; internal header (REV; no file calls: thin-layers) |
| N | `drivers/core/kw_drv_wait.c` | `kw_reg_poll*`, FIFO helpers, waits (REV) |
| N | `drivers/core/kw_dma_map.c` | mapping with a data cache (REV) |
| M | `subsys/fs/kw_fs.c` RAM disk part -> `drivers/block/ramdisk.c` | unchanged code |
| C | `subsys/CMakeLists.txt` (after step F2: the file that defines the component of the file system) | compiles `drivers/block/ramdisk.c` with that component |
| C | `include/kw/kw_fs.h` | loses `kw_blockdev_t`, `kw_ramdisk_t`, `kw_ramdisk_init`, `KW_ENOENT`, `KW_ENOSPC`, `KW_EIO`; gains `#include "kw/blockdev.h"`. `kw_spinor_t` and `kw_spinor_init()` stay until the storage area moves them |
| C | `include/kw/kw.h` | the result-code lines become `#include "kw/kw_err.h"` (integrator, in the commit that adds `kw_err.h`) |
| C | `subsys/shell/kw_shell.c` | named codes instead of the literals -11, -12, -13 |
| C | `include/kw/kw_config.h` | option blocks of section 5 (integrator) |

**Simulation and tests**

| | Path | Content |
|---|---|---|
| N | `arch/sim/kw_sim_model.h`, `kw_sim_bus.h`, `kw_sim_bus.c` | model interface, simulated bus (REV) |
| N | `tests/harness/kw_stub_kernel.h`, `.c` | one-thread kernel stand-in (REV) |
| N | `tests/models/kw_regfile.*`, `regtest_model.*`, `busmaster_model.*` | register file helper, synthetic device, synthetic bus master (REV) |
| - | export lines `KW_EXPORT*()` | beside the functions in the files above, 3.16; there are no `*.exp` files (thin-layers) |
| N | `tests/drivers/core/regtest.h`, `regtest_drv.c`, `drvtest.overlay.dts`, `bindings/{test,none}/*.json` | synthetic driver = worked example of every rule; its devicetree and bindings (REV) |
| N | `tests/drivers/core/test_drv_core.c`, `test_boot.c`, `test_empty.c`, `test_drv_race.c`, `test_drv_kernel.c` | 6.2 to 6.4 (REV) |
| N | `tests/emu/kwsim.py`, `test_drv_m0.py`, `tests/emu/drv/*` | C models under `kwemu`, two Cortex-M0 tests (REV) |
| N | `doc/devicetree.md`, `doc/drivers.md` | for board and driver authors: text of 3.1 to 3.3 and 3.12, 3.15 (new) |

Nothing is deleted but one function: `kw_arch_busy_wait()` of `arch/sim` (after step F1 the port has it as the renamed
`kw_port_busy_wait()`; the simulated bus defines it, section 9).

## 3. Interfaces

### 3.1 Devicetree source: accepted subset

```
file      := "/dts-v1/;" item*
item      := "/" body ";"                          root node; may appear many times (merged)
           | label* "&" ref body ";"               extend / override an existing node
           | "/delete-node/" "&" ref ";"
body      := "{" ( property | "/delete-property/" NAME ";" )*
                 ( label* NAME body ";" | "/delete-node/" NAME ";" )* "}"
property  := NAME ";"                              empty value (a flag)
           | NAME "=" component ( "," component )* ";"
component := STRING | "[" hex-byte* "]" | [ "/bits/" (8|16|32|64) ] "<" cell* ">" | "&" ref
cell      := INT | "(" expr ")" | "&" ref          a reference only in 32-bit cells
ref       := LABEL | "{" "/path/to/node" "}"
label     := LABEL ":"
```

| Item | Rule |
|---|---|
| Preprocessor | CMake runs `<cc> -E -x assembler-with-cpp -nostdinc -undef -D__DTS__` first (both odd flags are needed); macro names are UPPER_CASE; line markers set the position used in messages |
| `/include/ "file"` | understood by the tool itself: next to the including file, then `-I` directories |
| NAME | node: 1 to 31 characters `A-Za-z0-9,._+-`, first a letter, optional `@unit-address`; property: 1 to 31 of `A-Za-z0-9,._+?#-` |
| LABEL | C identifier, at most 31 characters; several per node; unique |
| INT | decimal or `0x`; suffixes `U L UL LL ULL` ignored; a leading zero is an error (dtc reads octal) |
| expr | dtc's operators and precedence, unsigned 64-bit arithmetic |
| Cell range | 0 .. 2^bits - 1; small negative results are stored in two's complement; anything else is an error |
| STRING | printable ASCII on one line, escapes `\"` and `\\` |
| Merging | as dtc: later text wins per property, children merge by name, labels add up. Board file and overlays are ONE input in this order: an overlay has no `/dts-v1/` line and sees the board's macros. References (`&label`, `&{/path}`) are resolved after the merge, in the properties and nodes that are left: a reference that was deleted or overridden is no error, whatever it named (DT-02) |

Meaning:

- **Enabled** = `status` absent or `"okay"` on the node and every ancestor.
- **`reg`** is a CPU address only if every bus above has `ranges;`; otherwise (I2C, SPI, SPMI, partitions) it is local and
  a binding asks for it with `"local": true`. Non-empty `ranges` is rejected. The unit address equals the first address,
  lowercase hexadecimal.
- **Interrupts**: nearest `interrupt-parent`, else nearest ancestor with `interrupt-controller;`. That node must be THE interrupt
  controller of the CPU: the one enabled node whose `compatible` is in the table below. Any other controller as interrupt parent (a
  GPIO block, a PMIC) is an error: cascaded controllers are not supported (DT-09). Cell 0 = line, cell 1 = priority in devicetree
  levels, 0 = most urgent .. LEVELS - 1 = least urgent, on every architecture; without cell 1 the least urgent level.
  `interrupts-extended` is rejected.

  | `compatible` of the controller | LEVELS |
  |---|---|
  | `arm,v6m-nvic` | 4: two bits, fixed by the architecture; `arm,num-irq-priority-bits`, if written, must be 2 |
  | `arm,v7m-nvic` | 2^`arm,num-irq-priority-bits`. The property is required (3 to 8) and is a fact of the chip: `soc.dtsi` sets it, the common core file does not (DT-10) |
  | `riscv,plic0`, `sifive,plic-1.0.0` | `riscv,max-priority` (required). A PLIC counts the other way and its 0 means "never": the architecture converts, 3.7.4 (DT-22; unverified like everything RISC-V) |
  | `kw,sim-intc` | 2^`arm,num-irq-priority-bits`: the controller of `arch/sim/kw_sim_bus.c` |

  Other properties of that node: `reg`, `interrupt-controller`, `#interrupt-cells` (2), `riscv,ndev`, `status`; anything else is an
  error with a spelling suggestion.
- **`clocks`, `dmas`**, any `<name>s` list: decoded with `#<name>-cells` of the provider, names from `<name>-names`.
- **`compatible`**: the first string that has a binding selects it. No binding is needed by `simple-bus`, `fixed-clock`,
  `fixed-partitions`, `mmc-card`, the interrupt controller of the CPU and `/cpus/*`. **Every other enabled node must have
  `compatible`** (DT-12: with `compatable = ...` a watchdog vanished from the image without a word), except the structural nodes:
  `/`, `/aliases`, `/chosen`, `/cpus`, the memory nodes named in `/chosen`, the children of a `fixed-partitions` node and the child
  nodes that a `children` member of the parent's binding reads. The root node may have `#address-cells`, `#size-cells`, `model`,
  `compatible`, `interrupt-parent`, `kw,placeholder`; anything else there is an error with a spelling suggestion.
- **`/aliases`**: `name = &label;` (no angle brackets), at most 15 characters `0-9a-z-`: the name under which `kw_dev_find()` finds the device (8 B per alias; no `/dev` path exists; thin-layers). One device kind has one name on every reference board, because one module file serves a family of boards: `uart0 i2c0 mmc0 nor0 wdt0 spmi0 ram0`; `doc/devicetree.md` lists them as the names that modules may rely on (INT-12).
- **`kw,placeholder;`** in the root: `KW_DT_PLACEHOLDER`. **`kw,always-on;`** in a device node: 4.2.
- **Label `ipi`**: the node of the inter-processor interrupt; its binding has `"driver": null`; no line of the board may
  be less urgent (equal is allowed).
- **`/cpus`**: number of enabled children = `KW_DT_NUM_CPUS`. The node belongs to `soc.dtsi`. A board without it defines no count
  (boards/sim).
- **Partitions**: nodes `partitions`, `partitions-boot1`, `partitions-boot2` with `compatible = "fixed-partitions"` below a
  storage device (for eMMC inside the `mmc-card` child); children have `reg = <offset size>` in bytes, `label`,
  `kw,index = <n>` (required, 0 to 254, unique on the board: 4.1.7), `read-only`. Checked: unit of the binding, ascending, no overlap, unique labels, and for `partitions` the end against
  the property `size` of the device node, **in bytes** (Zephyr's property of that name counts bits).
- **`/chosen`** (any other property is an error):

| Property | Value | Result |
|---|---|---|
| `stdout-path` | `&label` or path | `KW_DT_CONSOLE`; the device and its needs are early; default root of kernel-less images |
| `kw,boot-device` | `&label` | `KW_DT_BOOT_DEVICE`; default root of kernel-less images |
| `kw,system-timer` | `&label` | `KW_DT_SYSTEM_TIMER`; early (so is every device of class `watchdog`, without a property: 4.1.6; INT-03) |
| `kw,rom`, `kw,code-ram`, `kw,data-ram`, `kw,shared-ram` | `&label` of an enabled node with one `reg` entry | facts `KW_DT_<ROM, CODE_RAM, DATA_RAM, SHARED_RAM>_BASE` / `_SIZE`; must not overlap |
| `kw,bl1-ram-size`, `kw,irq-lines` | one cell | facts `KW_DT_BL1_RAM_SIZE` (less than the code RAM), `KW_DT_IRQ_LINES` (no line may reach it) |

Messages have the form `file:line: error: text` with the position in the original file. 113 of them are pinned in
`REV/tests/tools/kwdt_messages.txt` (41 syntax and tree, 51 board and image, 21 binding file). Typical ones:

| Mistake | Text after `file:line: error: ` |
|---|---|
| misspelled property | `property 'curent-speed' of /soc/serial@40001000 is not known to the binding of "kw,placeholder-uart" (did you mean 'current-speed'?)` |
| enabled node without a binding | `/soc/x@40009000 is enabled, but none of its compatible strings ("acme,unknown") has a binding: add dts/bindings/<class>/<driver>.json (with "driver": null if the node needs no driver), or set status = "disabled"` |
| enabled node under a disabled bus | `/soc/i2c@40003000/p@2d says status = "okay", but parent /soc/i2c@40003000 has status = "disabled": enable the parent as well, or remove the status line` |
| both eMMC hosts enabled | `board enables both '/soc/mmc@40005000' and '/soc/mmc@40006000' (exclusive group 'emmc-host'): enable only one` |
| device needs a disabled node | `/soc/mmc@40005000 needs /soc/dma-controller@40007000 ('dmas' entry "rx-tx"), but that node is not a device: status = "disabled"` |
| provider of the wrong class | `/soc/mmc@40005000: 'dmas' entry "rx-tx" must be a device of class 'dma', but /soc/i2c@40003000 (driver "xi2c") is of class 'i2c'` |
| value outside the allowed range | `field 'baud' of /soc/serial@40001000 (binding dts/bindings/serial/xuart.json): value 5000000 is outside 1200..4000000` |
| IPI more urgent than a device | `interrupt 1 of /soc/serial@40001000: priority 2 is less urgent than the inter-processor interrupt (/soc/ipi@4000b000, priority 1): the IPI must be the least urgent line` |
| built-in device needs a loadable driver | `/soc/mmc@40005000 is built in but needs /soc/dma-controller@40007000, whose driver "pl080" is a loadable module` |
| partition behind the end of the flash | `partition "a" ends at 0x101000, but /soc/spi@40004000/flash@0 has only 0x100000 bytes (property 'size')` |
| kernel-less image with a driver that needs the kernel | `/soc/i2c@40003000: driver "xi2c" is not marked "boot-safe" in dts/bindings/i2c/xi2c.json, so it cannot be part of the kernel-less image 'bl0'` |
| unknown label | `label 'uart1' is not defined (did you mean 'uart0'?)` |
| undefined macro in cells | `unexpected 'CLK_UART0' in a cell list (an undefined macro, or a missing #include?)` |

Messages added by the review; they join the pinned list in step F3 (9.1):

| Mistake | Text after `file:line: error: ` |
|---|---|
| enabled node without `compatible` (DT-12) | `/soc/watchdog@40008000 is enabled but has no 'compatible' property (it has 'compatable': did you mean 'compatible'?)` |
| unknown property of the root or of the controller (DT-12) | `property 'kw,placeholdr' is not known in the root node (did you mean 'kw,placeholder'?)`; `property 'arm,num-irq-priority-bit' is not known in the interrupt controller "arm,v7m-nvic" (did you mean 'arm,num-irq-priority-bits'?)` |
| cascaded controller (DT-09) | `interrupt 0 of /soc/spi@40004000: its interrupt parent /soc/gpio@4000c000 is not the interrupt controller of the CPU (/soc/interrupt-controller@e000e100): cascaded interrupt controllers are not supported` |
| number of levels missing or wrong (DT-10) | `/soc/interrupt-controller@e000e100 ("arm,v7m-nvic") needs 'arm,num-irq-priority-bits' (3 to 8): it is a fact of the chip, set it in soc.dtsi`; `'arm,num-irq-priority-bits' of an "arm,v6m-nvic" is 2, not 3` |
| partition number (DT-11) | `partition "fs" needs 'kw,index = <n>' (0 to 254): the number by which other images know it`; `partitions "fs" (/soc/mmc@40005000/card@0/partitions/partition@0) and "log" both have kw,index 0` |
| disabled node used (DT-21) | `/soc/clock-controller@40000000 needs /clock-24000000 ('clocks' entry 0), but that node has status = "disabled"`; `/chosen: 'kw,code-ram' names /memory@10000000, which has status = "disabled"` |
| labels that differ only in case (DT-21) | `labels 'uart0' (/soc/serial@40001000) and 'UART0' (/soc/serial@40002000) give the same C names (KW_DT_UART0_*): rename one` |
| not text; include loop; binding value of the wrong type (DT-21) | `not UTF-8 text (byte 0xbf at offset 17)`; `/include/ "./loop.dts": the file includes itself`; `dts/bindings/x/y.json: "sources" must be a list of strings` |
| row missing (DT-23) | `rows of /soc/clock-controller@40000000 (member 'gates'): unit address 1 is missing or disabled, and no row member of the binding has a non-zero "const" by which the driver could tell an empty row` |
| value for a compatible missing (DT-01) | `field 'channels' of dts/bindings/dma/pl080.json: "by-compatible" has no entry for "arm,pl081"` |
| partitions on a storage device whose driver is loadable (INT-09) | `/soc/spi@40004000/flash@0: a storage device with partitions needs a built-in driver ("spi_nor" is a loadable module)` |
| driver in two roots (DT-01) | `driver "acme_uart" is defined by /ext/dts/bindings/serial/acme_uart.json and by dts/bindings/serial/acme_uart.json` |

Not an error: a node without `status` under a disabled parent. It is left out and listed in the report.

### 3.2 Classes and bindings

#### 3.2.1 `dts/bindings/classes.json`

```json
{
  "none":     {"id": 0,  "doc": "no class interface and no table: dev->api is NULL"},
  "clock":    {"id": 1,  "mandatory-ops": 3, "sources": ["clock/clock_core.c"]},
  "timer":    {"id": 2,  "mandatory-ops": 2, "sources": ["timer/timer_core.c"]},
  "serial":   {"id": 3,  "mandatory-ops": 3, "sources": ["serial/serial_core.c"]},
  "i2c":      {"id": 4,  "mandatory-ops": 1, "sources": ["i2c/i2c_core.c"]},
  "spi":      {"id": 5,  "mandatory-ops": 2, "sources": ["spi/spi_core.c"]},
  "spmi":     {"id": 6,  "mandatory-ops": 3, "sources": ["spmi/spmi_core.c"]},
  "dma":      {"id": 7,  "mandatory-ops": 4, "sources": ["dma/dma_core.c"]},
  "mmc":      {"id": 8,  "mandatory-ops": 3, "sources": ["mmc/mmc_core.c"]},
  "flash":    {"id": 9,  "mandatory-ops": 1, "sources": ["flash/flash_core.c"]},
  "block":    {"id": 10, "mandatory-ops": 1, "sources": ["block/block_core.c"]},
  "watchdog": {"id": 11, "mandatory-ops": 3, "sources": ["watchdog/watchdog_core.c"]},
  "hwlock":   {"id": 12, "mandatory-ops": 2, "sources": ["hwlock/hwlock_core.c"]},
  "test":     {"id": 250, "mandatory-ops": 1, "doc": "host tests only"}
}
```

| Key | Meaning |
|---|---|
| name | 1 to 12 characters `[a-z][a-z0-9_]*`. It is the directory name in `drivers/`, `dts/bindings/` and `kw/drivers/`, gives `KW_CLASS_<NAME>`, `struct kw_<class>_ops`, `kw_<class>_driver_register()` and the export groups `<class>`, `<class>_drv` (3.12, 3.16; thin-layers: no class token) |
| | A UART is class `serial` (OPEN POINT 9) |
| `id` | 1..254, never renumbered (binary interface); 0 only for `none` |
| `mandatory-ops` | the first N operations of `struct kw_<class>_ops` are never NULL. The numbers above are placeholders until each class area defines its table (`serial`: 3, thin-layers.md 6.1) |
| `sources` | class core, relative to `drivers/`; compiled into every image that has a device of the class |

#### 3.2.2 `dts/bindings/<class>/<driver>.json`

Example, `mmc/dw_mshc.json`:

```json
{
  "compatible": "snps,dw-mshc",
  "driver": "dw_mshc",
  "class": "mmc",
  "exclusive": "emmc-host",
  "bus": "mmc",
  "sources": ["mmc/dw_mshc.c"],
  "header": "mmc/dw_mshc.h",
  "data": "struct dw_mshc_data",
  "isr": true,
  "boot-safe": true,
  "partition-unit": 512,
  "fields": [
    {"name": "res",        "type": "res", "clock": "biu"},
    {"name": "clk_ciu",    "type": "clk", "clock": "ciu"},
    {"name": "dma",        "type": "dev", "phandles": "dmas", "entry": "rx-tx", "class": "dma", "optional": true},
    {"name": "max_hz",     "type": "u32", "prop": "max-frequency", "default": 26000000, "max": 200000000},
    {"name": "fifo_depth", "type": "u16", "prop": "fifo-depth", "default": 0},
    {"name": "dma_req",    "type": "u8",  "phandles": "dmas", "entry": "rx-tx", "cell": 0, "default": 0},
    {"name": "bus_width",  "type": "u8",  "prop": "bus-width", "default": 1, "enum": [1, 4, 8]},
    {"name": "flags",      "type": "flags", "width": "u8",
     "bits": [["non-removable", "NONREMOVABLE"], ["cap-mmc-highspeed", "HS"]]}
  ],
  "ignore": ["no-sd", "no-sdio"]
}
```

| Key | Meaning (any other key is an error) |
|---|---|
| `compatible` | needed. String or list; the first is the primary one (part of the id) |
| `driver` | needed. Lower-case C identifier = file name: `kw_drv_<driver>`, the table `<driver>_api` (every class but `none`; thin-layers), `struct <driver>_cfg`, `kw/dtcfg/<driver>.h`. `null`: known hardware without a driver; only `compatible` and `doc` allowed, the file lives in `none/` under any name |
| `class` | default `none`; must equal the directory |
| `exclusive` | group name: a board may enable drivers of one group only for ONE driver (several devices of it are fine) |
| `sources`, `header` | files relative to the `drivers/` directory of the root the binding lies in: `<root>/drivers` for a binding below `<root>/dts/bindings`, else `drivers/` of `--source-dir` (3.17). They must exist (checked when `--source-dir` is given) |
| `data` | C type of the per-device RAM, declared in `header`; one zeroed object per device |
| `data-words` | pointer-sized words the FIRMWARE reserves per device when the driver is a loadable module, aligned to `KW_DEV_DATA_ALIGN` (3.7.2). The module checks size and alignment: `_Static_assert(sizeof(struct x_data) <= KW_DT_DATA_WORDS_<DRIVER> * sizeof(uintptr_t) && _Alignof(struct x_data) <= KW_DEV_DATA_ALIGN, "...")` (DT-14: a `KW_DMA_BUF` member needs 32 on a Cortex-M7 with the data cache) |
| `isr` | `true`: the driver has a handler; the node needs `interrupts`, every line enters the table |
| `early` | `true`: probed before the scheduler starts, with everything it needs |
| `boot-safe` | `true`: may be in a kernel-less image; provides `int <driver>_hw_init(const struct kw_device *)` |
| `bus` / `on-bus` | kind of bus this node offers / must sit on |
| `partition-unit` | bytes per unit of partitions below the device (1 NOR, 512 eMMC); without it none are allowed |
| `fields` | members of `struct <driver>_cfg`, below |
| `ignore` | properties a node may have that the driver does not use |
| `doc` | text |

Fields: `name` (lower-case C identifier), `type`, `doc`, and:

| `type` | C member | Keys and value |
|---|---|---|
| `res` | `struct kw_res` | `reg`: index or name (0); `clock`: index or name (0) or `null` = no clock; `optional` (clock may be absent) |
| `clk` | `struct kw_clk_ref` | `clock` (needed), `optional`. Fixed clock: `{ NULL, rate }`; else `{ &provider, cell 0 or 0 }`, provider of class `clock` |
| `dev` | `const struct kw_device *` | one of `phandles` + `entry`, `phandle` (property with one `<&node>`), `parent: true`; `class` (needed); `optional` -> `NULL` |
| `addr` | `uintptr_t` | `reg`: index or name of another register block; `optional` -> 0 |
| `u8 u16 u32 i8 i16 i32` | `uint8_t` ... | one source: `prop` (one cell; with `default min max enum scale`, or `map`: `[["string", "CONSTANT"], ...]` -> `<DRIVER>_<FIELD>_<CONSTANT>` = position); `phandles` + `entry` + `cell`; `reg` (+ `part: "size"` or `local: true`); `const`; `by-compatible`: `{"<compatible>": value, ...}` with one entry for every compatible string of the binding, the value of the string that selected the binding for this node (3.17). `hex: true` prints hexadecimal. Range-checked; without `default` the property is required |
| `flags` | `uint8_t` / 16 / 32 (`width`, default `u32`) | `bits`: `[["property", "CONSTANT"], ...]`; constant i = `<DRIVER>_F_<CONSTANT>` = 1 << i (field not called `flags`: `<DRIVER>_<FIELD>_`) |
| `u8-array u16-array u32-array` | `const uint8_t *` ... | `prop`: address of a generated `static const` array of the cells, `NULL` when empty; `optional` |
| `children` | `const struct <driver>_<name>_row *` | `fields`: members of one row, scalar types only (no `res`, array, count, children). Children with unit addresses: row number = unit address (so row n = `<&clkc n>`), from 0 to the highest enabled child. A unit address that is missing or disabled gives a row of zeros; that is accepted only if a row member has a non-zero `const` (for example `{"name": "used", "type": "u8", "const": 1}`), by which the driver knows an empty row and answers `KW_EINVAL` for its number (DT-23: a smaller chip is described by disabling or deleting rows). Children without unit addresses: one row per enabled child in source order. `NULL` if there is no row |
| `count` | `uint16_t` | `of`: number of elements of that array, or of rows (empty ones included) of that children member |

Members are sorted: pointers, structs and addresses first, then 32, 16, 8 bits; inside a group in the order of the
binding; rows likewise. An unknown property of a node or row is an error with a spelling suggestion; `reg`, `interrupts`,
`clocks`, `dmas` and their name lists are decoded and checked even when unused.

Example of rows (the clock area defines the real ones): a `children` member `gates` of driver `regclk` with the row fields
`parent` (`clk`), `offset` (`u16`), `bit` (`u8`) turns the node `gate@1 { reg = <1>; clocks = <&clkc 0>; acme,offset =
<0x14>; acme,bit = <0>; };` into the second row of `static const struct regclk_gates_row clkc_gates[2]`:
`{ .parent = { &kw_dev_clkc, 0u }, .offset = 20u, .bit = 0u },   /* gate@1 */` [M].

#### 3.2.3 `kw/dtcfg/<driver>.h` (from the binding alone; part of the module SDK, like `kw/class.h`)

```c
/* Id of "snps,dw-mshc" and of the layout of struct dw_mshc_cfg below. */
#define KW_DT_COMPAT_DW_MSHC 0x2309b155u     /* text version kwdt2, 4.1.5 (thin-layers) */

#define DW_MSHC_F_NONREMOVABLE 0x00000001u
#define DW_MSHC_F_HS           0x00000002u

struct dw_mshc_cfg {
    struct kw_res res;                  /* reg 0; clocks "biu" */
    struct kw_clk_ref clk_ciu;          /* clocks "ciu" */
    const struct kw_device *dma;        /* dmas "rx-tx" (class dma), NULL if absent */
    uint32_t max_hz;                    /* max-frequency, default 26000000, ..200000000 */
    uint16_t fifo_depth;                /* fifo-depth, default 0 */
    uint8_t dma_req;                    /* dmas "rx-tx", number 0 */
    uint8_t bus_width;                  /* bus-width, default 1: 1, 4, 8 */
    uint8_t flags;                      /* DW_MSHC_F_* */
};

#if KW_CFG_DRIVER_MODEL
extern const struct kw_driver kw_drv_dw_mshc;
extern const struct kw_mmc_ops dw_mshc_api;     /* the table of its class (thin-layers) */
#endif
/* Hardware bring-up: re-runnable, no kernel calls. Used by probe and resume. */
int dw_mshc_hw_init(const struct kw_device *dev);
```

(after `#include "kw/device.h"`, inside an include guard). The last prototype appears only with `"boot-safe"`;
`"data-words": 4` adds `#define KW_DT_DATA_WORDS_<DRIVER> 4u`. **The line of the table (thin-layers):** `extern const struct kw_<class>_ops
<driver>_api;` for every driver of a class; for class `none` nothing is declared and the device gets NULL (that class has no table type). The type may
stay incomplete here: only the address is taken, and a declaration of the wrong type is an error in the driver's own file.

### 3.3 Command line and outputs

```
kwdtgen.py board [<board.dts or its preprocessed form> [<overlay.dts> ...]]      no file: a board without devices
        -b <dir> [-b <dir> ...]      binding directories; exactly one of them has classes.json
        [--source-dir <kw-rtos>]     file names in comments become relative to it; files named by bindings must exist
        [-I <dir> ...]               for /include/
        [--image <name>]             for messages and comments (firmware)
        [--model full|none]          full: driver model. none: kernel-less image
        [--modules <drv>[,...]]      drivers that are loadable modules (model full)
        [--root <name> ...]          model none: /chosen property or node label (kw,boot-device and stdout-path)
        [--irq-prio-default <n>]     priority of lines written without one (least urgent)
        [--name <text>]              name of the board file in comments
        -o <dir>
kwdtgen.py bindings -b <dir> ... [--source-dir <dir>] -o <include dir>   writes kw/class.h, kw/dtcfg/<driver>.h
kwdtgen.py check <board.dts> [<overlay> ...] -b <dir> ... [--modules ...]   errors only, writes nothing
kwdtgen.py lint -b <dir> ... --source-dir <kw-rtos> [<file or directory> ...]   driver rules, 6.5 (OPEN POINT 12)
```

Exit status 0; 1 = error in the input, one line `file:line: error: text` on standard error (lint: one line per finding),
nothing written; 2 = bad command line. A Python traceback is a bug of the tool: also a file that is not UTF-8, a file that includes
itself and a binding value of the wrong JSON type end with a message (DT-21). Outputs of `board`: deterministic, no time
stamp, written to a temporary file and renamed, untouched when the content is the same.

| File | Content |
|---|---|
| `devicetree_facts.h` | plain numbers without suffix, for C, assembly and link script: `KW_DT_PLACEHOLDER`, memory regions, `KW_DT_BL1_RAM_SIZE`, `KW_DT_NUM_CPUS`, `KW_DT_IRQ_LINES`, `KW_DT_NUM_IRQS`, `KW_DT_NUM_HW_IRQS` (lines of enabled `"driver": null` nodes other than `ipi`; always defined), `KW_DT_IRQ_PRIO_BITS` (Arm controllers only), `KW_DT_IRQ_PRIO_LEVELS`, `KW_DT_IRQ_PRIO_MIN` (smallest priority number of a line counted in `KW_DT_NUM_IRQS`; 255 without a line), `KW_DT_IRQ_DEV_LEVELS` (number of DIFFERENT priorities among the lines of the image's devices and of hardware without a driver; the IPI and the lines of the `/chosen/kw,system-timer` device are not counted; 0 without lines; for the handler stack rule of 4.2; INT-04), and per enabled `"driver": null` node `KW_DT_<LABEL>_REG_BASE`, `_REG_SIZE`, `_IRQ`, `_IRQ_PRIO` (further lines `_IRQ_1` ...). A fact that the board does not state is not defined. Without a board file only `KW_DT_NUM_IRQS 0`, `KW_DT_NUM_HW_IRQS 0` and `KW_DT_IRQ_DEV_LEVELS 0` |
| `devicetree_generated.h` | includes the facts; devices, tables, `/chosen` and alias macros, partitions; only object-like macros |
| `devicetree_generated.c` | one configuration, data, state and device object per device, then the tables |
| `devicetree_generated.cmake` | `KW_DT_DRIVERS`, `KW_DT_MODULE_DRIVERS`, `KW_DT_CLASSES`, `KW_DT_DRIVER_SOURCES`, `KW_DT_CLASS_SOURCES` (both relative to `drivers/` of the tree; a file of another root is an absolute path, 3.17; the second starts with the four `core/*.c`, in a kernel-less image with `core/kw_drv_wait.c core/kw_dma_map.c`, OPEN POINT 11), `KW_DT_NUM_CPUS`, `KW_DT_NUM_IRQS`, `KW_DT_PLACEHOLDER`; and, where known, `KW_DT_CPU_COMPATIBLE`, the memory regions, `KW_DT_BL1_RAM_SIZE` |
| `devicetree_generated.json` | the same for tools and tests: `devices` (`index name symbol path compatible driver class loadable early always_on reg irqs needs aliases`), `hardware`, `roots`, `chosen`, `memory`, `partitions`, `left_out`, `placeholder` |
| `devicetree_report.txt` | for people: devices in probe order, hardware without a driver, nodes left out with the reason, partitions with INDEX |

`KW_DT_NUM_IRQS` = highest line of a device of this image that has a handler, or of an enabled `"driver": null` node other
than `ipi`, + 1 (OPEN POINT 5).

### 3.4 Sample board, firmware image

Output of REV's tool for the files shown [M]. Three things in it are applied by hand, because REV's generator does not have them yet
(9.1): comment, `_DEVICE` and `_CLASS` lines of the partition defines with the include of `kw/class.h`; `.index` in `kw_partitions[]`;
the alignment of `spmi0_data`; and, written here by hand after thin-layers.md 2.1 and 7 (thin-layers), the five members of every device object and
`kw_irq_devs[]`. **Every address, line, clock number and
`kw,placeholder-*` is invented**; real IP: PL080, the two Synopsys hosts, JEDEC NOR.

`soc/kwref_arm/soc.dtsi` includes the core file of its CPU first (`dts/common/armv7-m.dtsi`: the node `nvic`, without a number of
priority bits), then states what belongs to the chip:

```dts
#if defined(KWREF_CPU_M0)
#include "armv6-m.dtsi"
#define KWREF_CPU "arm,cortex-m0"
#elif defined(KWREF_CPU_M3)
#include "armv7-m.dtsi"
#define KWREF_CPU "arm,cortex-m3"
#elif defined(KWREF_CPU_M4F)
#include "armv7-m.dtsi"
#define KWREF_CPU "arm,cortex-m4"	/* the core without its FPU (amended 2026-12-24, cross-area) */
#elif defined(KWREF_CPU_M7F)
#include "armv7-m.dtsi"
#define KWREF_CPU "arm,cortex-m7"
#else
#error "soc/kwref_arm/soc.dtsi: define KWREF_CPU_M0, KWREF_CPU_M3, KWREF_CPU_M4F or KWREF_CPU_M7F before the include"
#endif
#include "kwref_clocks.h"

#ifndef KWREF_CPU_M0
&nvic {
	arm,num-irq-priority-bits = <3>;	/* PLACEHOLDER. A fact of the chip (3 to 8 on ARMv7-M) */
};
#endif
```

`/cpus` names the core without the FPU, whatever the CPU kind of the board (`shared.md` 6; amended 2026-12-24, cross-area; REV has the old strings).
A real `soc.dtsi` has no such switch: it names one core file and its CPUs. Further down the file has `kw,placeholder;`, `/chosen` with
`kw,rom`, `kw,code-ram`, `kw,data-ram`, `kw,bl1-ram-size = <0x4000>`, `kw,irq-lines = <32>`, the three memories, the CPUs

```dts
	cpus {
		#address-cells = <1>;
		#size-cells = <0>;

		cpu0: cpu@0 { compatible = KWREF_CPU; reg = <0>; };
		cpu1: cpu@1 { compatible = KWREF_CPU; reg = <1>; };
		cpu2: cpu@2 { compatible = KWREF_CPU; reg = <2>; };
		cpu3: cpu@3 { compatible = KWREF_CPU; reg = <3>; };
	};
```

a `fixed-clock` `osc` of 24 MHz and the peripherals `clkc uart0 uart1 i2c0 spi0 emmc_dw emmc_sdhci dma0 wdt0 spmi0 timer0 ipi` below
`soc` (`simple-bus`). All but `clkc` and `ipi` are `"disabled"` there, and all look like this:

```dts
		/* Two alternative eMMC hosts: a board enables ONE (the generator refuses both). */
		emmc_dw: mmc@40005000 {
			compatible = "snps,dw-mshc";
			reg = <0x40005000 0x1000>;
			interrupts = <5 2>;		/* every device line has one priority: 4.2, handler stack (INT-04) */
			clocks = <&clkc KWREF_CLK_MMC_BIU>, <&clkc KWREF_CLK_MMC_CIU>;
			clock-names = "biu", "ciu";
			fifo-depth = <128>;
			#address-cells = <1>;
			#size-cells = <0>;
			status = "disabled";
		};

		emmc_sdhci: mmc@40006000 {
			compatible = "snps,dwcmshc-sdhci";
			reg = <0x40006000 0x1000>;
			interrupts = <6 2>;
			clocks = <&clkc KWREF_CLK_MMC_CIU>;
			#address-cells = <1>;
			#size-cells = <0>;
			status = "disabled";
		};
```

`boards/ref_m3/board.dts`:

```dts
/* Reference board, Cortex-M3. The SoC is made up: see soc/kwref_arm/soc.dtsi. */
/dts-v1/;
#define KWREF_CPU_M3		/* TEMPORARY: the placeholder SoC stands for four chips, see its soc.dtsi */
#include "soc.dtsi"

#define KB(n) ((n) * 1024)

/ {
	model = "kw reference board (placeholder)";

	/* An alias gives a device the name that kw_dev_find() knows (thin-layers). */
	aliases {
		uart0 = &uart0;
		i2c0 = &i2c0;
		mmc0 = &emmc_dw;
		nor0 = &nor0;
		wdt0 = &wdt0;
		spmi0 = &spmi0;
	};

	chosen {
		stdout-path = &uart0;
		kw,boot-device = &nor0;
	};
};

&uart0 {
	status = "okay";
	current-speed = <115200>;
};

&i2c0 {
	status = "okay";
	clock-frequency = <400000>;

	pmic: pmic@2d {
		compatible = "kw,placeholder-pmic";
		reg = <0x2d>;
	};
};

&dma0 {
	status = "okay";
};

/* The board uses the DesignWare Mobile Storage Host; emmc_sdhci stays disabled. */
&emmc_dw {
	status = "okay";
	bus-width = <8>;
	max-frequency = <52000000>;
	non-removable;
	cap-mmc-highspeed;
	no-sd;
	no-sdio;
	dmas = <&dma0 3 0>;
	dma-names = "rx-tx";

	card@0 {
		compatible = "mmc-card";
		reg = <0>;

		partitions {
			compatible = "fixed-partitions";
			#address-cells = <2>;
			#size-cells = <2>;

			partition@0 {
				label = "fs";
				kw,index = <0>;
				reg = <0x0 0x0 0x1 0x00000000>;	/* 4 GiB, in bytes */
			};
		};
	};
};

&spi0 {
	status = "okay";

	nor0: flash@0 {
		compatible = "jedec,spi-nor";
		reg = <0>;
		size = <KB(1024)>;		/* capacity in BYTES: the partitions are checked against it */
		spi-max-frequency = <50000000>;

		partitions {
			compatible = "fixed-partitions";
			#address-cells = <1>;
			#size-cells = <1>;

			partition@0 {
				label = "bl1-a";
				kw,index = <1>;
				reg = <0x00000000 KB(64)>;
				read-only;
			};

			partition@10000 {
				label = "bl1-b";
				kw,index = <2>;
				reg = <0x00010000 KB(64)>;
				read-only;
			};

			partition@20000 {
				label = "fw-a";
				kw,index = <3>;
				reg = <0x00020000 KB(448)>;
			};

			partition@90000 {
				label = "fw-b";
				kw,index = <4>;
				reg = <0x00090000 KB(448)>;
			};
		};
	};
};

&timer0 {
	status = "okay";
};

&wdt0 {
	status = "okay";
	timeout-sec = <5>;
	kw,always-on;			/* keeps running in kw_pm_suspend(), and so does its clock */
};

/* Driven by a loadable driver module, not by a built-in driver. */
&spmi0 {
	status = "okay";
};
```

Call: `kw_dts_generate(firmware BOARD_DTS boards/ref_m3/board.dts MODEL full MODULES xspmi)`.

`devicetree_facts.h`:

```c
/* GENERATED by kwdtgen.py from boards/ref_m3/board.dts (image 'firmware', driver model). Do not edit.
 * Plain numbers only: read by C, by assembly and by the link script template. */
#ifndef KW_DEVICETREE_FACTS_H
#define KW_DEVICETREE_FACTS_H

#define KW_DT_PLACEHOLDER     1            /* the numbers of this board are invented (kw,placeholder) */
#define KW_DT_ROM_BASE        0x00000000   /* /rom@0 */
#define KW_DT_ROM_SIZE        0x00004000
#define KW_DT_CODE_RAM_BASE   0x10000000   /* /memory@10000000 */
#define KW_DT_CODE_RAM_SIZE   0x00020000
#define KW_DT_DATA_RAM_BASE   0x20000000   /* /memory@20000000 */
#define KW_DT_DATA_RAM_SIZE   0x00010000
#define KW_DT_BL1_RAM_SIZE    0x00004000   /* BL1 runs at the end of the code RAM */
#define KW_DT_NUM_CPUS        4            /* /cpus */
#define KW_DT_IRQ_LINES       32           /* lines of the interrupt controller */
#define KW_DT_NUM_IRQS        11           /* highest line used by this image + 1, without the IPI */
#define KW_DT_NUM_HW_IRQS     0            /* lines of hardware without a driver, the IPI apart */
#define KW_DT_IRQ_PRIO_BITS   3            /* /soc/interrupt-controller@e000e100 */
#define KW_DT_IRQ_PRIO_LEVELS 8            /* priorities 0 (most urgent) .. 7 */
#define KW_DT_IRQ_PRIO_MIN    2            /* most urgent priority of a line of this image */
#define KW_DT_IRQ_DEV_LEVELS  1            /* different priorities of device lines, without the IPI and the system timer */

/* Hardware without a driver ("driver": null): for architecture, SoC and board code. */
#define KW_DT_IPI_REG_BASE 0x4000b000   /* /soc/ipi@4000b000 */
#define KW_DT_IPI_REG_SIZE 0x00001000
#define KW_DT_IPI_IRQ      31
#define KW_DT_IPI_IRQ_PRIO 3

#endif /* KW_DEVICETREE_FACTS_H */
```

`devicetree_generated.h`:

```c
/* GENERATED by kwdtgen.py from boards/ref_m3/board.dts (image 'firmware', driver model). Do not edit. */
#ifndef KW_DEVICETREE_GENERATED_H
#define KW_DEVICETREE_GENERATED_H

#include "devicetree_facts.h"
#include "kw/class.h"
#include "kw/device.h"
#include "kw/partition.h"

/* Devices. kw_devices[] is in probe order: a device comes after everything it needs. */
#define KW_DT_NUM_DEVICES       11
#define KW_DT_NUM_EARLY_DEVICES 3   /* the first 3 are probed before the scheduler starts */
extern const struct kw_device kw_dev_clkc;      /*  0  /soc/clock-controller@40000000 */
extern const struct kw_device kw_dev_uart0;     /*  1  /soc/serial@40001000 */
extern const struct kw_device kw_dev_wdt0;      /*  2  /soc/watchdog@40008000 */
extern const struct kw_device kw_dev_i2c0;      /*  3  /soc/i2c@40003000 */
extern const struct kw_device kw_dev_pmic;      /*  4  /soc/i2c@40003000/pmic@2d */
extern const struct kw_device kw_dev_spi0;      /*  5  /soc/spi@40004000 */
extern const struct kw_device kw_dev_nor0;      /*  6  /soc/spi@40004000/flash@0 */
extern const struct kw_device kw_dev_dma0;      /*  7  /soc/dma-controller@40007000 */
extern const struct kw_device kw_dev_emmc_dw;   /*  8  /soc/mmc@40005000 */
extern const struct kw_device kw_dev_timer0;    /*  9  /soc/timer@4000a000 */
extern struct kw_device kw_dev_spmi0;           /* 10  /soc/spmi@40009000: waits for a loadable driver */
extern const struct kw_device *const kw_devices[KW_DT_NUM_DEVICES];
/* Class (KW_CLASS_* of kw/class.h) of each entry of kw_devices[]: the class purges of an unload walk both (13:25). */
extern const uint8_t kw_dev_class[KW_DT_NUM_DEVICES];

/* What each device needs: device i needs kw_devices[kw_dev_deps[k]] for
 * k = kw_dev_dep_end[i - 1] (0 for i = 0) .. kw_dev_dep_end[i] - 1. */
#define KW_DT_NUM_DEPS 11
extern const uint8_t kw_dev_dep_end[KW_DT_NUM_DEVICES];
extern const uint8_t kw_dev_deps[KW_DT_NUM_DEPS];

/* Set when kw_dev_cflags[] exists: bit 0 (KW_DEV_CF_ALWAYS_ON) = kw_pm_suspend() leaves the device on. */
#define KW_DT_HAS_DEV_CFLAGS 1
extern const uint8_t kw_dev_cflags[KW_DT_NUM_DEVICES];

/* Register blocks and interrupt lines, for tests and tools. Drivers use their configuration. */
#define KW_DT_CLKC_REG_BASE    0x40000000u
#define KW_DT_CLKC_REG_SIZE    0x00001000u
#define KW_DT_UART0_REG_BASE   0x40001000u
#define KW_DT_UART0_REG_SIZE   0x00001000u
#define KW_DT_UART0_IRQ        1
#define KW_DT_WDT0_REG_BASE    0x40008000u
#define KW_DT_WDT0_REG_SIZE    0x00001000u
#define KW_DT_I2C0_REG_BASE    0x40003000u
#define KW_DT_I2C0_REG_SIZE    0x00001000u
#define KW_DT_I2C0_IRQ         3
#define KW_DT_SPI0_REG_BASE    0x40004000u
#define KW_DT_SPI0_REG_SIZE    0x00001000u
#define KW_DT_SPI0_IRQ         4
#define KW_DT_DMA0_REG_BASE    0x40007000u
#define KW_DT_DMA0_REG_SIZE    0x00001000u
#define KW_DT_DMA0_IRQ         7
#define KW_DT_EMMC_DW_REG_BASE 0x40005000u
#define KW_DT_EMMC_DW_REG_SIZE 0x00001000u
#define KW_DT_EMMC_DW_IRQ      5
#define KW_DT_TIMER0_REG_BASE  0x4000a000u
#define KW_DT_TIMER0_REG_SIZE  0x00001000u
#define KW_DT_TIMER0_IRQ       10
#define KW_DT_SPMI0_REG_BASE   0x40009000u
#define KW_DT_SPMI0_REG_SIZE   0x00001000u
#define KW_DT_SPMI0_IRQ        9

/* Interrupt line -> its device (NULL: none) (thin-layers), and its priority (0 = most urgent).
 * KW_DT_NUM_IRQS is in devicetree_facts.h. */
extern const struct kw_device *const kw_irq_devs[KW_DT_NUM_IRQS];
extern const uint8_t kw_irq_prio[KW_DT_NUM_IRQS];

/* Devices picked in /chosen. */
#define KW_DT_CONSOLE     (&kw_dev_uart0)
#define KW_DT_BOOT_DEVICE (&kw_dev_nor0)

/* Names for kw_dev_find() (from /aliases), sorted by name, and the class of each device. */
#define KW_DT_NUM_DEVNAMES 6
extern const struct kw_devname kw_devnames[KW_DT_NUM_DEVNAMES];
extern const uint8_t kw_devname_class[KW_DT_NUM_DEVNAMES];
#define KW_DT_ALIAS_I2C0  (&kw_dev_i2c0)
#define KW_DT_ALIAS_MMC0  (&kw_dev_emmc_dw)
#define KW_DT_ALIAS_NOR0  (&kw_dev_nor0)
#define KW_DT_ALIAS_SPMI0 (&kw_dev_spmi0)
#define KW_DT_ALIAS_UART0 (&kw_dev_uart0)
#define KW_DT_ALIAS_WDT0  (&kw_dev_wdt0)

/* Devices that wait for a loadable driver, in probe order. */
#define KW_DT_NUM_UNBOUND 1
extern const struct kw_unbound kw_unbound[KW_DT_NUM_UNBOUND];

/* Fixed partitions as numbers: START and SIZE in units of the storage device, AREA = eMMC hardware
 * area, INDEX = kw,index of the board file: the same in every image, release and derived board.
 * DEVICE and CLASS (kw/class.h) say where the partition is. */
#define KW_DT_PART_BL1_A_START  0x00000000u   /* "bl1-a" on nor0 */
#define KW_DT_PART_BL1_A_SIZE   0x00010000u
#define KW_DT_PART_BL1_A_AREA   0u
#define KW_DT_PART_BL1_A_INDEX  1u
#define KW_DT_PART_BL1_A_DEVICE (&kw_dev_nor0)
#define KW_DT_PART_BL1_A_CLASS  KW_CLASS_FLASH
#define KW_DT_PART_BL1_B_START  0x00010000u   /* "bl1-b" on nor0 */
#define KW_DT_PART_BL1_B_SIZE   0x00010000u
#define KW_DT_PART_BL1_B_AREA   0u
#define KW_DT_PART_BL1_B_INDEX  2u
#define KW_DT_PART_BL1_B_DEVICE (&kw_dev_nor0)
#define KW_DT_PART_BL1_B_CLASS  KW_CLASS_FLASH
#define KW_DT_PART_FW_A_START   0x00020000u   /* "fw-a" on nor0 */
#define KW_DT_PART_FW_A_SIZE    0x00070000u
#define KW_DT_PART_FW_A_AREA    0u
#define KW_DT_PART_FW_A_INDEX   3u
#define KW_DT_PART_FW_A_DEVICE  (&kw_dev_nor0)
#define KW_DT_PART_FW_A_CLASS   KW_CLASS_FLASH
#define KW_DT_PART_FW_B_START   0x00090000u   /* "fw-b" on nor0 */
#define KW_DT_PART_FW_B_SIZE    0x00070000u
#define KW_DT_PART_FW_B_AREA    0u
#define KW_DT_PART_FW_B_INDEX   4u
#define KW_DT_PART_FW_B_DEVICE  (&kw_dev_nor0)
#define KW_DT_PART_FW_B_CLASS   KW_CLASS_FLASH
#define KW_DT_PART_FS_START     0x00000000u   /* "fs" on emmc_dw */
#define KW_DT_PART_FS_SIZE      0x00800000u
#define KW_DT_PART_FS_AREA      0u
#define KW_DT_PART_FS_INDEX     0u
#define KW_DT_PART_FS_DEVICE    (&kw_dev_emmc_dw)
#define KW_DT_PART_FS_CLASS     KW_CLASS_MMC

/* Boot slots: the partitions with kw,index 1 to 4, for the static check of the updater (OP-11). UNIT: bytes
 * of one unit of START and COUNT, one for all four. */
#define KW_DT_SLOT_UNIT         1u
#define KW_DT_SLOT1_START       0x00000000u
#define KW_DT_SLOT1_COUNT       0x00010000u
#define KW_DT_SLOT1_HWPART      0u
#define KW_DT_SLOT2_START       0x00010000u
#define KW_DT_SLOT2_COUNT       0x00010000u
#define KW_DT_SLOT2_HWPART      0u
#define KW_DT_SLOT3_START       0x00020000u
#define KW_DT_SLOT3_COUNT       0x00070000u
#define KW_DT_SLOT3_HWPART      0u
#define KW_DT_SLOT4_START       0x00090000u
#define KW_DT_SLOT4_COUNT       0x00070000u
#define KW_DT_SLOT4_HWPART      0u

/* The same as a table, for code that takes a partition as a parameter. */
enum kw_dt_storage {
    KW_STORAGE_NOR0,      /* /soc/spi@40004000/flash@0 */
    KW_STORAGE_EMMC_DW,   /* /soc/mmc@40005000 */
    KW_DT_NUM_STORAGE
};
extern const struct kw_device *const kw_storage[KW_DT_NUM_STORAGE];
/* Class (KW_CLASS_FLASH, _BLOCK or _MMC) of each entry of kw_storage[]: the partition layer branches on it (13:25). */
extern const uint8_t kw_storage_class[KW_DT_NUM_STORAGE];
/* The enumerator is the index into kw_partitions[] of THIS image: never pass it to another image. */
enum kw_dt_partition {
    KW_PART_BL1_A,
    KW_PART_BL1_B,
    KW_PART_FW_A,
    KW_PART_FW_B,
    KW_PART_FS,
    KW_DT_NUM_PARTITIONS
};
extern const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS];

#endif /* KW_DEVICETREE_GENERATED_H */
```

`devicetree_generated.c`:

```c
/* GENERATED by kwdtgen.py from boards/ref_m3/board.dts (image 'firmware', driver model). Do not edit. */
#include "devicetree_generated.h"
#include "kw/class.h"
#include "kw/dtcfg/clkc.h"
#include "kw/dtcfg/xuart.h"
#include "serial/xuart.h"
#include "kw/dtcfg/xwdt.h"
#include "kw/dtcfg/xi2c.h"
#include "i2c/xi2c.h"
#include "kw/dtcfg/xpmic.h"
#include "kw/dtcfg/xspi.h"
#include "spi/xspi.h"
#include "kw/dtcfg/spi_nor.h"
#include "flash/spi_nor.h"
#include "kw/dtcfg/pl080.h"
#include "dma/pl080.h"
#include "kw/dtcfg/dw_mshc.h"
#include "mmc/dw_mshc.h"
#include "kw/dtcfg/xtimer.h"
#include "kw/dtcfg/xspmi.h"

/*  0  /soc/clock-controller@40000000   (soc/kwref_arm/soc.dtsi:82)   "kw,placeholder-clkc" */
static const struct clkc_cfg clkc_cfg = {
    .res = { .base = 0x40000000u, .clk = { NULL, 24000000u } },     /* /clock-24000000 */
};
static struct kw_devstate clkc_state;
const struct kw_device kw_dev_clkc = { &clkc_api, &clkc_cfg, NULL, &clkc_state, &kw_drv_clkc };

/*  1  /soc/serial@40001000   (soc/kwref_arm/soc.dtsi:89)   "kw,placeholder-uart" */
static const struct xuart_cfg uart0_cfg = {
    .res = { .base = 0x40001000u, .clk = { &kw_dev_clkc, 1u } },
    .baud = 115200u,
    .flags = 0u,
};
static struct xuart_data uart0_data;
static struct kw_devstate uart0_state;
const struct kw_device kw_dev_uart0 = { &xuart_api, &uart0_cfg, &uart0_data, &uart0_state, &kw_drv_xuart };

/*  2  /soc/watchdog@40008000   (soc/kwref_arm/soc.dtsi:160)   "kw,placeholder-wdt" */
static const struct xwdt_cfg wdt0_cfg = {
    .res = { .base = 0x40008000u, .clk = { &kw_dev_clkc, 8u } },
    .timeout_ms = 5000u,
};
static struct kw_devstate wdt0_state;
const struct kw_device kw_dev_wdt0 = { &xwdt_api, &wdt0_cfg, NULL, &wdt0_state, &kw_drv_xwdt };

/*  3  /soc/i2c@40003000   (soc/kwref_arm/soc.dtsi:105)   "kw,placeholder-i2c" */
static const struct xi2c_cfg i2c0_cfg = {
    .res = { .base = 0x40003000u, .clk = { &kw_dev_clkc, 3u } },
    .bus_hz = 400000u,
};
static struct xi2c_data i2c0_data;
static struct kw_devstate i2c0_state;
const struct kw_device kw_dev_i2c0 = { &xi2c_api, &i2c0_cfg, &i2c0_data, &i2c0_state, &kw_drv_xi2c };

/*  4  /soc/i2c@40003000/pmic@2d   (boards/ref_m3/board.dts:36)   "kw,placeholder-pmic" */
static const struct xpmic_cfg pmic_cfg = {
    .bus = &kw_dev_i2c0,
    .addr = 0x2du,
};
static struct kw_devstate pmic_state;
const struct kw_device kw_dev_pmic = { NULL, &pmic_cfg, NULL, &pmic_state, &kw_drv_xpmic };   /* class none: no table */

/*  5  /soc/spi@40004000   (soc/kwref_arm/soc.dtsi:115)   "kw,placeholder-spi" */
static const struct xspi_cfg spi0_cfg = {
    .res = { .base = 0x40004000u, .clk = { &kw_dev_clkc, 4u } },
};
static struct xspi_data spi0_data;
static struct kw_devstate spi0_state;
const struct kw_device kw_dev_spi0 = { &xspi_api, &spi0_cfg, &spi0_data, &spi0_state, &kw_drv_xspi };

/*  6  /soc/spi@40004000/flash@0   (boards/ref_m3/board.dts:79)   "jedec,spi-nor" */
static const struct spi_nor_cfg nor0_cfg = {
    .bus = &kw_dev_spi0,
    .max_hz = 50000000u,
    .cs = 0u,
};
static struct spi_nor_data nor0_data;
static struct kw_devstate nor0_state;
const struct kw_device kw_dev_nor0 = { &spi_nor_api, &nor0_cfg, &nor0_data, &nor0_state, &kw_drv_spi_nor };

/*  7  /soc/dma-controller@40007000   (soc/kwref_arm/soc.dtsi:148)   "arm,pl080" */
static const struct pl080_cfg dma0_cfg = {
    .res = { .base = 0x40007000u, .clk = { &kw_dev_clkc, 7u } },
    .memcpy_burst = 1u,
    .flags = PL080_F_LLI_AHB1 | PL080_F_MEM_AHB1,
    .memcpy_width = 32u,
};
static struct pl080_data dma0_data;
static struct kw_devstate dma0_state;
const struct kw_device kw_dev_dma0 = { &pl080_api, &dma0_cfg, &dma0_data, &dma0_state, &kw_drv_pl080 };

/*  8  /soc/mmc@40005000   (soc/kwref_arm/soc.dtsi:126)   "snps,dw-mshc" */
static const struct dw_mshc_cfg emmc_dw_cfg = {
    .res = { .base = 0x40005000u, .clk = { &kw_dev_clkc, 5u } },
    .clk_ciu = { &kw_dev_clkc, 6u },
    .dma = &kw_dev_dma0,
    .max_hz = 52000000u,
    .fifo_depth = 128u,
    .dma_req = 3u,
    .bus_width = 8u,
    .flags = DW_MSHC_F_NONREMOVABLE | DW_MSHC_F_HS,
};
static struct dw_mshc_data emmc_dw_data;
static struct kw_devstate emmc_dw_state;
const struct kw_device kw_dev_emmc_dw = { &dw_mshc_api, &emmc_dw_cfg, &emmc_dw_data, &emmc_dw_state, &kw_drv_dw_mshc };

/*  9  /soc/timer@4000a000   (soc/kwref_arm/soc.dtsi:177)   "kw,placeholder-timer" */
static const struct xtimer_cfg timer0_cfg = {
    .res = { .base = 0x4000a000u, .clk = { &kw_dev_clkc, 10u } },
};
static struct kw_devstate timer0_state;
const struct kw_device kw_dev_timer0 = { &xtimer_api, &timer0_cfg, NULL, &timer0_state, &kw_drv_xtimer };

/* 10  /soc/spmi@40009000   (soc/kwref_arm/soc.dtsi:167)   "kw,placeholder-spmi"   loadable driver "xspmi" */
static const struct xspmi_cfg spmi0_cfg = {
    .res = { .base = 0x40009000u, .clk = { &kw_dev_clkc, 9u } },
};
static uintptr_t spmi0_data[KW_DT_DATA_WORDS_XSPMI] __attribute__((aligned(KW_DEV_DATA_ALIGN)));
static struct kw_devstate spmi0_state;
struct kw_device kw_dev_spmi0 = { kw_api_none, &spmi0_cfg, spmi0_data, &spmi0_state, NULL };   /* in RAM: bound when its driver registers */

/* Probe order. */
const struct kw_device *const kw_devices[KW_DT_NUM_DEVICES] = {
    &kw_dev_clkc,      /*  0 */
    &kw_dev_uart0,     /*  1  needs: clkc */
    &kw_dev_wdt0,      /*  2  needs: clkc */
    &kw_dev_i2c0,      /*  3  needs: clkc */
    &kw_dev_pmic,      /*  4  needs: i2c0 */
    &kw_dev_spi0,      /*  5  needs: clkc */
    &kw_dev_nor0,      /*  6  needs: spi0 */
    &kw_dev_dma0,      /*  7  needs: clkc */
    &kw_dev_emmc_dw,   /*  8  needs: clkc, dma0 */
    &kw_dev_timer0,    /*  9  needs: clkc */
    &kw_dev_spmi0,     /* 10  needs: clkc */
};
const uint8_t kw_dev_class[KW_DT_NUM_DEVICES] = {                   /* (13:25) */
    KW_CLASS_CLOCK,     /*  0 clkc */
    KW_CLASS_SERIAL,    /*  1 uart0 */
    KW_CLASS_WATCHDOG,  /*  2 wdt0 */
    KW_CLASS_I2C,       /*  3 i2c0 */
    KW_CLASS_NONE,      /*  4 pmic */
    KW_CLASS_SPI,       /*  5 spi0 */
    KW_CLASS_FLASH,     /*  6 nor0 */
    KW_CLASS_DMA,       /*  7 dma0 */
    KW_CLASS_MMC,       /*  8 emmc_dw */
    KW_CLASS_TIMER,     /*  9 timer0 */
    KW_CLASS_SPMI,      /* 10 spmi0 */
};

const uint8_t kw_dev_dep_end[KW_DT_NUM_DEVICES] = { 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11 };
const uint8_t kw_dev_deps[KW_DT_NUM_DEPS] = {
    0,      /*  1 uart0 */
    0,      /*  2 wdt0 */
    0,      /*  3 i2c0 */
    3,      /*  4 pmic */
    0,      /*  5 spi0 */
    5,      /*  6 nor0 */
    0,      /*  7 dma0 */
    0, 7,   /*  8 emmc_dw */
    0,      /*  9 timer0 */
    0,      /* 10 spmi0 */
};
const uint8_t kw_dev_cflags[KW_DT_NUM_DEVICES] = { KW_DEV_CF_ALWAYS_ON, 0, KW_DEV_CF_ALWAYS_ON, 0, 0, 0, 0, 0, 0, 0, 0 };

const struct kw_device *const kw_irq_devs[KW_DT_NUM_IRQS] = {       /* (thin-layers) */
    NULL,               /*  0 */
    &kw_dev_uart0,      /*  1 */
    NULL,               /*  2 */
    &kw_dev_i2c0,       /*  3 */
    &kw_dev_spi0,       /*  4 */
    &kw_dev_emmc_dw,    /*  5 */
    NULL,               /*  6 */
    &kw_dev_dma0,       /*  7 */
    NULL,               /*  8 */
    &kw_dev_spmi0,      /*  9 */
    &kw_dev_timer0,     /* 10 */
};
const uint8_t kw_irq_prio[KW_DT_NUM_IRQS] = { 0, 2, 0, 2, 2, 2, 0, 2, 0, 2, 2 };

const struct kw_devname kw_devnames[KW_DT_NUM_DEVNAMES] = {
    { "i2c0", &kw_dev_i2c0 },
    { "mmc0", &kw_dev_emmc_dw },
    { "nor0", &kw_dev_nor0 },
    { "spmi0", &kw_dev_spmi0 },
    { "uart0", &kw_dev_uart0 },
    { "wdt0", &kw_dev_wdt0 },
};
const uint8_t kw_devname_class[KW_DT_NUM_DEVNAMES] = {
    KW_CLASS_I2C, KW_CLASS_MMC, KW_CLASS_FLASH, KW_CLASS_SPMI, KW_CLASS_SERIAL, KW_CLASS_WATCHDOG,
};

const struct kw_unbound kw_unbound[KW_DT_NUM_UNBOUND] = {
    { KW_DT_COMPAT_XSPMI, &kw_dev_spmi0, 3, 4 * sizeof(void *) },   /* "kw,placeholder-spmi", class spmi */
};

const struct kw_device *const kw_storage[KW_DT_NUM_STORAGE] = {
    [KW_STORAGE_NOR0] = &kw_dev_nor0,
    [KW_STORAGE_EMMC_DW] = &kw_dev_emmc_dw,
};
const uint8_t kw_storage_class[KW_DT_NUM_STORAGE] = {               /* (13:25) */
    [KW_STORAGE_NOR0] = KW_CLASS_FLASH,
    [KW_STORAGE_EMMC_DW] = KW_CLASS_MMC,
};

const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS] = {
    [KW_PART_BL1_A] = { .start = 0x00000000u, .count = 0x00010000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = KW_PART_RO, .index = 1 },
    [KW_PART_BL1_B] = { .start = 0x00010000u, .count = 0x00010000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = KW_PART_RO, .index = 2 },
    [KW_PART_FW_A]  = { .start = 0x00020000u, .count = 0x00070000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = 0, .index = 3 },
    [KW_PART_FW_B]  = { .start = 0x00090000u, .count = 0x00070000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = 0, .index = 4 },
    [KW_PART_FS]    = { .start = 0x00000000u, .count = 0x00800000u, .storage = KW_STORAGE_EMMC_DW, .hw_part = 0, .flags = 0, .index = 0 },
};
```

From `devicetree_generated.cmake`:

```cmake
set(KW_DT_MODULE_DRIVERS xspmi)
set(KW_DT_CLASSES clock serial watchdog i2c spi flash dma mmc timer spmi)
set(KW_DT_DRIVER_SOURCES clock/clkc.c serial/xuart.c watchdog/xwdt.c i2c/xi2c.c none/xpmic.c spi/xspi.c flash/spi_nor.c dma/pl080.c mmc/dw_mshc.c timer/xtimer.c)
set(KW_DT_CLASS_SOURCES core/kw_device.c core/kw_irq.c core/kw_drv_wait.c core/kw_dma_map.c clock/clock_core.c serial/serial_core.c watchdog/watchdog_core.c i2c/i2c_core.c spi/spi_core.c flash/flash_core.c dma/dma_core.c mmc/mmc_core.c timer/timer_core.c spmi/spmi_core.c)
```

Reading guide: `emmc_dw` is written before `dma0` in the SoC file and probed after it, because it needs it. `emmc_sdhci` and `uart1` leave no byte, and `mmc/dwcmshc.c` is not in the source list: this is how the board picks
one host. The oscillator is not a device; its rate sits in the configuration of `clkc`. `spmi0` waits for a module and is
the one RAM device object. `wdt0` is always on, therefore `clkc` is too; it is an early device because it is a watchdog (4.1.6; INT-03).
(The order, the numbers and the two facts changed by INT-03, INT-04 and INT-06 were taken from a run of the implemented generator with these changes on `ref_m3` [M].) Size (thin-layers, computed; 13:25: + 13 B for the two class tables): 683 B rodata, 20 B data, 114 B bss (70 of
them stand-in driver data) on all four CPUs [M]; the alignment of `spmi0_data` can add 4 B of bss.

### 3.5 The same board for BL0

`kw_dts_generate(bl0 BOARD_DTS boards/ref_m3/board.dts MODEL none)`: roots `nor0` and `uart0`, 4 of 11 devices. The facts
file differs in `KW_DT_NUM_IRQS 5`, `KW_DT_IRQ_PRIO_MIN 2`. `devicetree_generated.h` declares the four devices, the register
constants, `KW_DT_CONSOLE`, `KW_DT_BOOT_DEVICE`, the `KW_DT_PART_*` defines and tables of the four NOR partitions with the same
values as above, and

```c
/* Hardware bring-up: calls <driver>_hw_init() of the named device and of everything it needs,
 * providers first. Stops at the first error, returns it and leaves the device that failed in
 * kw_dt_failed. KW_OK: all of them work. May be called again; a device that more than one of
 * these functions needs is brought up only once. */
int kw_dt_init_nor0(void);
int kw_dt_init_uart0(void);
int kw_dt_init_all(void);
extern const struct kw_device *kw_dt_failed;
```
```c
#define KW_DT_INIT_CONSOLE     kw_dt_init_uart0
#define KW_DT_INIT_BOOT_DEVICE kw_dt_init_nor0
```

`devicetree_generated.c` has the configurations and data objects of 3.4, 8-byte device objects, and:

```c
const struct kw_device kw_dev_nor0 = { &nor0_cfg, &nor0_data };

const struct kw_device *kw_dt_failed;

/* clkc is needed by more than one root: it is brought up once, so that a later root does not
 * disturb the devices of an earlier one. */
static int kw_dt_once_clkc(const struct kw_device *dev)
{
    static uint8_t up;
    int r = KW_OK;

    if (!up && (r = clkc_hw_init(dev)) >= 0)
        up = 1;
    return r;
}

int kw_dt_init_nor0(void)
{
    const struct kw_device *dev;
    int r;

    if ((r = kw_dt_once_clkc(dev = &kw_dev_clkc)) < 0 ||
        (r = xspi_hw_init(dev = &kw_dev_spi0)) < 0 ||
        (r = spi_nor_hw_init(dev = &kw_dev_nor0)) < 0) {
        kw_dt_failed = dev;
        return r;
    }
    return KW_OK;
}
```

`kw_dt_init_uart0()` and `kw_dt_init_all()` have the same form. `clkc` is in the closure of both roots. Without the once-function the
second root runs `clkc_hw_init()` again under the device of the first: with a clock driver whose bring-up writes its gate register,
the usual order "console, then boot device" switched the clock of the UART off (`CHK/twice`: gates 0x03 after
`KW_DT_INIT_CONSOLE()`, 0x11 after `KW_DT_INIT_BOOT_DEVICE()`), and that would be frozen in ROM (DT-05). A device of one root only is
called directly. So `<driver>_hw_init()` keeps a simple contract: when it runs, nothing uses the device. Cost: 36 B and 1 B of RAM
per shared device, the call sites do not grow; a board with one root has no such function [M: `REV/measure2.sh` with the hand-written
form `REV/checks/bl0_once_after.c`; the generator does not emit it yet, 9.1].

Size if everything were linked: 140 B rodata, 228 / 236 B text, 27 B bss; with `--gc-sections` only the called function and the used
objects remain, and with LTO `kw_dt_failed` disappears unless boot code reads it [M].

BL0 from eMMC is the same board plus an overlay (`OVERLAYS boards/ref_m3/bl0_emmc.overlay.dts`):

```dts
/* BL0 variant: boot from eMMC and read through the FIFO, so that the DMA controller stays out of
 * ROM. An overlay: no /dts-v1/ line; it sees the macros of the board file (KB). */
/ {
	chosen {
		kw,boot-device = &emmc_dw;
	};
};

&emmc_dw {
	/delete-property/ dmas;
	/delete-property/ dma-names;
	fifo-depth = <(KB(1) / 8)>;
};
```

Result: `clkc`, `uart0`, `emmc_dw` with `.dma = NULL`. Without the two delete lines the tool stops: `driver "pl080" is not
marked "boot-safe" in dts/bindings/dma/pl080.json, so it cannot be part of the kernel-less image 'bl0'`. A BL0 with both
media names both roots: `ROOTS nor0 emmc_dw`; classes `flash` and `mmc` are separate, so this is legal.

### 3.6 CMake (`cmake/kw_dts.cmake`; text in REV, 108 lines, still without the search path and the unset below: 9.1)

```cmake
kw_dts_generate(<set> [BOARD_DTS <file>] [OVERLAYS <file>...] MODEL <full|none> [MODULES <driver>...] [ROOTS <name>...])
```

Called by `kw_add_objects()` only, before the options are resolved. Without `BOARD_DTS`: empty tables. Needs `KW_ROOT`,
`KW_ROOTS` (this tree, then the extra roots), `KW_SOC_DIRS` (directory of the SoC that is built, then those of its bases), `KW_PYTHON`,
`CMAKE_C_COMPILER`, all set by the top-level file (tree-build 3.5); optional `KW_EXTRA_BINDINGS` (list of directories), `KW_CPU_COMPATIBLE` (must
equal `KW_DT_CPU_COMPATIBLE`, else error). All at configure time; a failure is a `FATAL_ERROR` that ends with the tool's
own line:

1. once per build tree: `kwdtgen.py bindings` into `<build>/gen/include`;
2. write `<build>/images/<set>/gen/board.dts.in` with one `#include "<absolute path>"` per input file, board first; run the
   preprocessor with `-I dts/common`, then `-I` each directory of `KW_SOC_DIRS`, then `-I <root>/soc -I <root>/boards` for each root, and
   `-MD -MF board.dts.d -MT board.dts.pre`. So `#include "soc.dtsi"` in a board file is the file of the SoC that is built, or of its
   nearest base that has one, and `#include <kwref_arm/soc.dtsi>` or `<ref_m3/board.dts>` names a base (3.17) [M: `REV/derive.sh`];
3. `kwdtgen.py board board.dts.pre ... --source-dir ${KW_ROOT} -o <build>/images/<set>/gen`;
4. add to `CMAKE_CONFIGURE_DEPENDS`: every file of `board.dts.d`, every `*.json` below the binding directories (glob with
   `CONFIGURE_DEPENDS`), `scripts/kwdtgen.py`, `scripts/kwdt/*.py`, `scripts/kwid.py`;
5. unset every variable the fragment can set (3.3), then include it and set in the caller's scope every variable of it plus
   `KW_DT_GEN_DIR` and `KW_DT_INCLUDE_DIRS` (`<gen dir>`, `<build>/gen/include`, `${KW_ROOT}/drivers` and the `drivers` directory of
   every other root that supplies a driver of the set; the generated C includes driver headers relative to them). Without the unset
   a set without a board file reported the code RAM and the CPU of the set before it (DT-19).

Host tests use `boards/sim/board.dts` (includes `soc/sim/soc.dtsi`: node `bus`, interrupt controller with 64 lines and 4
priorities) plus an overlay with `&bus { ... };` (OPEN POINT 7). That is all it takes to point register bases at the
simulated bus: `reg` values are any numbers below 0x80000000, and the test places a model at `KW_DT_<LABEL>_REG_BASE`.
Nothing in the generator knows about simulation.

### 3.7 C interfaces of the driver model

All of 3.7 to 3.14 compiles with the project flags for Cortex-M0, M3, M4, M7 and the host [M]. Sizes are for 32-bit
targets. Listings leave out the include guard and `#include` lines; "needs" names the project headers (all need
`<stdint.h>`).

#### 3.7.1 `include/kw/kw_err.h`

Kernel-free, depends on nothing; `kw/kw.h` includes it. `KW_OK` 0 and -1 .. -10 (`KW_ETIMEOUT` .. `KW_EVERSION`) as today in
`kw.h`, -11 .. -13 as today in `kw_fs.h`, and:

```c
#define KW_EISR     (-4)    /* blocking is not allowed here: interrupt handler, or interrupts masked */
```
```c
#define KW_ENODEV   (-14)   /* no such device: not fitted, unbound, failed, suspended; driver id mismatch */
#define KW_ENOTSUP  (-15)   /* operation not supported */
#define KW_ENOSYM   (-16)   /* module imports a symbol this firmware does not export */
```

The next free number is -17; numbers are assigned in this file only. Rule for every function of this area: 0 or a count on success, a negative code on failure.

#### 3.7.2 `include/kw/device.h` (needs `<stddef.h>`, `kw/kw_config.h`, `kw/kw_err.h`, `kw/linker.h`)

```c
struct kw_device;

/* ---- references written by the devicetree generator ---- */
/* One clock input of a device: 8 bytes. */
struct kw_clk_ref {
    const struct kw_device *dev;    /* clock controller. NULL: a fixed clock that always runs */
    uint32_t id;                    /* dev != NULL: number at the controller. dev == NULL: rate in Hz, 0 = no clock */
};

/* Member "res" of the configuration of a memory-mapped device: 12 bytes. */
struct kw_res {
    uintptr_t base;                 /* register base: a bus address, never a host pointer */
    struct kw_clk_ref clk;          /* clock of the register interface */
};

#if KW_CFG_DRIVER_MODEL
/* ---- driver: one const object per driver, 6 pointers = 24 bytes (thin-layers) ---- */
struct kw_driver {
    int  (*isr)(const struct kw_device *dev);       /* interrupt: every line of the device; 1 = it had work, 0 = none.
                                                     * NULL only if the binding has no "isr": true */
    int  (*probe)(const struct kw_device *dev);     /* the init function of a device: once per device; boot or thread; lines off */
    void (*remove)(const struct kw_device *dev);    /* thread; lines off; must not fail, also after a failed resume; NULL = nothing to do */
    int  (*suspend)(const struct kw_device *dev);   /* thread; lines still on; < 0 refuses; NULL = nothing to do */
    int  (*resume)(const struct kw_device *dev);    /* thread; lines off; like probe, the hardware may have lost its state; NULL = nothing to do */
    const void *api;                                /* &<driver>_api, a const struct kw_<class>_ops; NULL for class none */
};
/* A driver with a lock or a wait needs suspend and remove (rule 6). There is no init, exit, open, close, read,
 * write or ioctl: a loadable driver has the init() and exit() of its module. */

/* ---- device ---- */
/* Mutable part: 4 bytes of zero-initialised RAM per device. */
struct kw_devstate {
    uint8_t state;      /* KW_DEV_*: written by the driver core only */
    uint8_t flags;      /* KW_DEV_F_*: written under the core lock */
    uint8_t refs;       /* kw_dev_get() references: written under the core lock */
    int8_t  err;        /* why the device is KW_DEV_FAILED */
};
#define KW_DEV_UNBOUND   0u     /* no driver yet, or not probed yet */
#define KW_DEV_STARTING  1u     /* probe() or resume() is running */
#define KW_DEV_READY     2u
#define KW_DEV_STOPPING  3u     /* suspend() or remove() is running */
#define KW_DEV_SUSPENDED 4u
#define KW_DEV_FAILED    5u
#define KW_DEV_F_IRQ     0x01u  /* its interrupt lines are on: waits block instead of polling */

/* Const part: 20 bytes (thin-layers). A device that waits for a loadable driver is the same struct in RAM:
 * { kw_api_none, cfg, data, &state, NULL }. */
struct kw_device {
    const void *api;                /* const struct kw_<class>_ops * of the driver that serves the device; NULL only for class none */
    const void *cfg;                /* const struct <driver>_cfg *; NULL if the binding has no fields */
    void *data;                     /* struct <driver>_data *, RAM that is zero before every probe(); NULL if the driver has none */
    struct kw_devstate *state;
    const struct kw_driver *drv;    /* NULL: waits for a loadable driver */
};

/* The table of a device that waits for a loadable driver: every entry is one function that returns
 * KW_ENODEV. Exists (72 B with its function) only when KW_DT_NUM_UNBOUND > 0. A device that a loadable
 * driver of class none serves keeps it: the api of a waiting device object is never NULL (INT-14).
 * 16: the longest table is that of class flash, 14 operations; the core of every class asserts that its table
 * fits (bus-class 3.1; INT-13). */
#define KW_API_NONE_OPS 16u
extern const void *const kw_api_none[KW_API_NONE_OPS];

/* ---- generated tables (devicetree_generated.c) ---- */
struct kw_devname {                 /* 8 bytes: one alias, for kw_dev_find() */
    const char *name;
    const struct kw_device *dev;
};
struct kw_unbound {                 /* 12 bytes: one device that waits for a loadable driver */
    uint32_t compat;                /* KW_DT_COMPAT_<DRIVER> */
    struct kw_device *dev;
    uint8_t api_ops;                /* number of mandatory operations of its class, 0 for class none: checked in drv->api (13:25; was class_ops) */
    uint16_t data_bytes;            /* size of what dev->data points at, 0 without data: cleared before every probe() (INT-06) */
};
#define KW_DEV_CF_ALWAYS_ON 0x01u   /* kw_dev_cflags[]: kw_pm_suspend() leaves the device on */
/* Alignment of the RAM the firmware reserves for the data of a loadable driver ("data-words"). */
#define KW_DEV_DATA_ALIGN   (KW_CFG_DMA_CACHE_LINE > 8 ? KW_CFG_DMA_CACHE_LINE : 8)

/* ---- driver core API ---- */
/* Probe the devices of a phase in table order. 0: early devices, boot context, nothing blocks.
 * 1: the others, thread. Returns the number of failures (absent devices, KW_ENODEV, and devices
 * that need a failed one are not counted), or KW_EBUSY. */
int kw_dev_init(uint32_t phase);

/* KW_THIN (kw/linker.h; IP-2): in place for built-in code, real functions for a module, because an isolated program cannot read
 * the state, which is kernel RAM, and one module file must run with and without isolation. */
KW_THIN uint32_t kw_dev_state(const struct kw_device *dev);
KW_THIN int kw_dev_is_ready(const struct kw_device *dev);
KW_THIN int kw_dev_error(const struct kw_device *dev);
#ifndef KW_MODULE_BUILD
KW_THIN uint32_t kw_dev_state(const struct kw_device *dev) { return dev->state->state; }
KW_THIN int kw_dev_is_ready(const struct kw_device *dev) { return dev->state->state == KW_DEV_READY; }
KW_THIN int kw_dev_error(const struct kw_device *dev) { return dev->state->err; }
#endif

/* Device with this alias (a name of /aliases in the devicetree), or NULL. class_id (kw/class.h) 0: any class, else also NULL for
 * a device of another class. Any context. */
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id);
static inline const struct kw_device *kw_dev_find(const char *name) { return kw_dev_find_class(name, 0u); }

/* Keep a device and its driver from being removed while in use. KW_ENODEV unless the device is
 * ready; KW_EBUSY at 255 references. Thread or ISR.
 * The firmware's own references are only counted. The code of a module writes the same two calls; there they are
 * inline over the _from pair and pass __kwm_self, an address of the module itself (IP-1: a return address does not
 * tell who calls, because a call at the end of a function is a jump on ARMv7-M). Such a reference is noted
 * in kw_dev_holds[8] as { dev, base of the module }: KW_ENOMEM when that table is full; KW_EINVAL when self lies in no
 * module. kw_dev_put_from() gives back a reference that this module holds on that device, else it changes nothing. */
#ifdef KW_MODULE_BUILD
extern const char __kwm_self[];         /* scripts/kwmod.ld: start of the image of this module */
int  kw_dev_get_from(const struct kw_device *dev, const void *self);
void kw_dev_put_from(const struct kw_device *dev, const void *self);
static inline __attribute__((always_inline)) int kw_dev_get(const struct kw_device *dev) { return kw_dev_get_from(dev, __kwm_self); }
static inline __attribute__((always_inline)) void kw_dev_put(const struct kw_device *dev) { kw_dev_put_from(dev, __kwm_self); }
#else
int  kw_dev_get(const struct kw_device *dev);
void kw_dev_put(const struct kw_device *dev);
#if KW_CFG_MODULES
int  kw_dev_get_from(const struct kw_device *dev, const void *self);
void kw_dev_put_from(const struct kw_device *dev, const void *self);
#endif
#endif

#if KW_CFG_MODULES
/* For the unload of a module (thin-layers; decisions/shared.md 16). Thread context.
 * Step 6, no thread of the range is left: drops every reference that code of a module with its base
 * in [lo, hi) still holds, and forgets its entries. Returns their number. */
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi);
/* Step 4, behind kw_driver_unregister_range(): calls the purge of every class in the image and cancels
 * the alarm of every marked hold of the range. Returns the number of callbacks it cancelled; other
 * than 0 counts as "alive" in step 5. */
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi);
#endif

/* Suspend every ready device but the always-on ones, consumers first. The first refusal undoes
 * what was suspended and is returned. Thread context. */
int kw_pm_suspend(void);
/* Resume every suspended device, providers first. Number of devices that failed, or KW_EBUSY. Thread. */
int kw_pm_resume(void);

#if KW_CFG_DRIVER_MODULES
/* Bind a loadable driver to every waiting device with the id compat (KW_DT_COMPAT_<DRIVER>) whose
 * providers are ready. KW_OK: at least one more device is bound. Otherwise nothing new is bound
 * and the result is KW_EINVAL (no probe, no table for a device of a class, a table for one of class none, a
 * mandatory class operation NULL, or a device with interrupt lines and no isr), the first error of probe(), KW_EEXIST (all bound already), KW_ENODEV (no device
 * for this id, or its providers are not ready), KW_EBUSY (another sequence runs). A device whose
 * probe failed is KW_DEV_FAILED and is tried again by the next call. The data of the device is zeroed
 * before every probe(). Thread context.
 * Drivers of a class call kw_<class>_driver_register() (same contract): its export key covers the
 * ops table of the class. */
int kw_driver_register(const struct kw_driver *drv, uint32_t compat);
/* remove() for all devices of the driver in reverse probe order. KW_EBUSY while one is
 * referenced, suspended or needed by a bound device of another driver: nothing changed.
 * KW_ENODEV: no device is bound to it. Thread context. */
int kw_driver_unregister(const struct kw_driver *drv);
/* The same for every driver object located in [lo, hi), all or nothing: for the module loader,
 * before the module's exit(). KW_OK also when no device is bound to such a driver. */
int kw_driver_unregister_range(const void *lo, const void *hi);
#else
static inline int kw_driver_unregister_range(const void *lo, const void *hi) { (void)lo; (void)hi; return KW_OK; }
#endif

/* Interrupt lines belong to the core; a driver never switches one. They go on when probe() or
 * resume() has succeeded, and off, with no handler left running, after suspend() and before
 * remove(). A line or priority the controller refuses fails the device; if probe() had succeeded,
 * the core then calls remove(). Inside probe(), resume() and remove() kw_drv_wait() polls.
 * kw_irq_dispatch() is called by the architecture's external interrupt entry on core
 * KW_CFG_IRQ_CORE. A line without a handler, or whose handler reports "no work" KW_IRQ_IDLE_LIMIT
 * times in a row (counted per line), is disabled and counted; on a board with lines of hardware
 * without a driver, kw_soc_irq() of kw/drv_arch.h is asked first. */
void kw_irq_dispatch(uint32_t line);
#define KW_IRQ_IDLE_LIMIT 100u
extern uint32_t kw_irq_spurious;        /* lines that were disabled for that reason */
extern uint16_t kw_irq_spurious_line;   /* the last one */

/* The class operations of a device: two loads and one jump (thin-layers; it replaces KW_CLASS_OPS()). Only the
 * thin functions of a class header and class cores use it. With KW_CFG_DRIVER_DEBUG a call to a device that is not
 * ready is counted, and made all the same: the driver answers KW_ENODEV (driver rule 6). Not in a
 * module build: a module calls the real functions of the class core and reads no table. */
#if KW_CFG_DRIVER_DEBUG && !defined(KW_MODULE_BUILD)
extern uint32_t kw_dev_unready_calls;               /* class calls to devices that were not ready */
extern const struct kw_device *kw_dev_unready_last; /* the last one */
const void *kw_dev_api(const struct kw_device *dev);
#define KW_API(dev, type) ((const type *)kw_dev_api(dev))
#else
#define KW_API(dev, type) ((const type *)(dev)->api)
#endif

#else /* !KW_CFG_DRIVER_MODEL */

/* Kernel-less image: 8 bytes per device, no driver objects, no state. */
struct kw_device {
    const void *cfg;
    void *data;
};
static inline int kw_dev_is_ready(const struct kw_device *dev) { (void)dev; return 1; }

#endif /* KW_CFG_DRIVER_MODEL */
```

Built-in code never searches for a device: it uses the generated symbols (`&kw_dev_uart0`), `KW_DT_ALIAS_*` or
`KW_DT_CONSOLE`, link-time constants. A module calls `kw_dev_find("<alias>")` once at start, then `kw_dev_get(dev)` if a loadable driver may
serve the device; the shell uses the same function. No `/dev` path exists (thin-layers).

**What the 11:24 order removed from this header (thin-layers):** `struct kw_ofile`, `KW_IOC*` with `struct kw_ioc_geometry`, `kw_dev_open() _close()
_read() _write() _ioctl()`, the five defaults `kw_drv_*_ok / _nosup`, `KW_CLASS_OPS`, `kw_dev_class_ops()`, `KW_IRQ_NO_DEVICE`.

**A device that waits for a loadable driver (thin-layers).** A class call on it returns -14 (`KW_ENODEV`) through `kw_api_none`. One-jump functions that
return `uint32_t` (`kw_clkdev_get_rate()`, `kw_hwtimer_get_freq()`, `kw_wdt_time_left()`, `kw_wdt_status()`) return 0xFFFFFFF2 there, not 0. Rule: the
user of such a device calls `kw_dev_get()` first (it answers `KW_ENODEV` while no driver is bound) and makes no query without it.

Boot sequence of a firmware image (call sites belong to its `main()`):

```c
int main(void)                      /* boot core, before the scheduler */
{
    kw_kernel_init();
    (void)kw_dev_init(0);           /* early devices: console, system timer, watchdogs and what they need; polling only.
                                     * Before kw_kernel_start() it is mandatory on a board with /chosen/kw,system-timer, whose
                                     * time base kw_kernel_start() starts (else kw_fatal_hook(5, NULL); bus-class R-AL-1, INT-02) */
    /* a watchdog that a loader may have armed: kw_wdt_service_start() here, because kw_dev_init(1) can last
     * longer than its time-out (bus-class 4.13; INT-03) */
    /* create the first thread, start the secondary cores */
    kw_kernel_start();              /* never returns */
}

static void first_thread(void *arg)
{
    (void)arg;
    if (kw_dev_init(1) != 0) {      /* everything else; may block */
        /* the application decides what a failure means: kw_dev_state(), kw_dev_error() */
    }
}
```

A built-in device that is `KW_DEV_FAILED` stays so until reset: there is no deferred or repeated probe.

Between `kw_dev_init(0)` and `kw_kernel_start()` the boot core is in boot context: its driver calls poll (4.4, DT-08). No other core
schedules before the boot core is online (`shared.md` 10 rule 3; amended 2026-12-24, cross-area). `KW_CFG_IRQ_CORE` must be the boot core on a board with early devices (section 5, DT-16).

#### 3.7.3 `include/kw/partition.h`

```c
struct kw_partition {       /* 12 bytes */
    uint32_t start;         /* first unit: bytes on NOR flash, 512-byte blocks on eMMC */
    uint32_t count;         /* number of units */
    uint8_t  storage;       /* enum kw_dt_storage: index into kw_storage[] */
    uint8_t  hw_part;       /* eMMC: 0 user area, 1 boot area 1, 2 boot area 2. Others: 0 */
    uint8_t  flags;         /* KW_PART_* */
    uint8_t  index;         /* kw,index of the devicetree: the number by which other images know the partition */
};
#define KW_PART_RO 0x01u    /* "read-only" in the devicetree: writes and erases are refused */
```

#### 3.7.4 `include/kw/drv_arch.h`: what drivers and driver core need from the architecture besides `kw/kw_arch.h`

```c
/* Enable external interrupt `line` with priority `prio` (devicetree levels: 0 = most urgent ..
 * KW_DT_IRQ_PRIO_LEVELS - 1). On return it is enabled on core KW_CFG_IRQ_CORE, whichever core called. KW_OK or KW_EINVAL (no such
 * line, the line of the IPI, priority not representable). Thread or boot context. */
int  kw_arch_irq_enable(uint32_t line, uint32_t prio);
/* Mask the line; does not wait. Any context. In effect on return when called on the interrupt core,
 * from another core at the latest when kw_arch_irq_sync() returns. */
void kw_arch_irq_disable(uint32_t line);
/* After kw_arch_irq_disable(line): returns when the line is masked and no handler of it runs on any
 * core. Empty on the interrupt core and with one core. Thread or boot context. */
void kw_arch_irq_sync(uint32_t line);
/* Busy wait of AT LEAST us microseconds. Any context, also masked, before kw_kernel_init() and in
 * images without a kernel. */
void kw_arch_busy_wait(uint32_t us);
/* SoC hook, needed only when the devicetree gives a line to hardware without a driver
 * (KW_DT_NUM_HW_IRQS > 0): called by kw_irq_dispatch() in interrupt context on the interrupt core
 * for a line that no device handler served. 1: it was the hook's line and is served. 0: not its
 * line; the line is then masked and counted. The SoC code enables its lines itself with
 * kw_arch_irq_enable(KW_DT_<LABEL>_IRQ, KW_DT_<LABEL>_IRQ_PRIO). */
int kw_soc_irq(uint32_t line);
```

The priority is converted by the architecture: ARMv7-M writes `prio << (8 - KW_DT_IRQ_PRIO_BITS)`, ARMv6-M `prio << 6`; a PLIC gets
`KW_DT_IRQ_PRIO_LEVELS - prio` (1 = least urgent; 0 would switch the line off), and its threshold is converted the same way (DT-22,
unverified). `KW_DT_IRQ_PRIO_BITS` is the only source of the number of priority bits: there is no `KW_SOC_NVIC_PRIO_BITS` (DT-10; with
4 real bits and a second source that says 3, the kernel-mask rule of section 8 accepts a line that is more urgent than the mask).

### 3.8 `include/kw/reg.h` (needs `kw/kw_config.h`)

The only way a driver touches registers. On the target one volatile access of exactly the named width, on the host a call
of the simulated bus. Address first, then the value. Any context.

```c
/* ---- bits and fields ---- */
#define KW_BIT(n)           (1u << (n))                     /* 0 <= n <= 31 */
/* Bits high..low inclusive, 0 <= low <= high <= 31. */
#define KW_MASK(high, low)  ((0xFFFFFFFFu >> (31 - (high))) & (0xFFFFFFFFu << (low)))
/* Lowest set bit of a mask. */
#define KW_MASK_LSB(mask)   ((mask) & (0u - (mask)))
/* The mask alone defines a field. It must be a non-zero compile-time constant: then the multiply and
 * divide below are shifts. A variable mask does not compile ("bit-field ... not an integer
 * constant"). This macro is a constant expression of value 0, so the field macros also work in
 * static initialisers, _Static_assert and case labels. */
#define KW_MASK_CONST(mask) \
    ((uint32_t)(0u * sizeof(struct { int mask_must_be_a_constant : (__builtin_constant_p(mask) ? 1 : -1); })))
/* Value of the field inside a register value. */
#define KW_FIELD_GET(mask, reg)     ((((reg) & (mask)) / KW_MASK_LSB(mask)) + KW_MASK_CONST(mask))
/* A value moved to the place of the field; bits that do not fit are cut. */
#define KW_FIELD_PREP(mask, value)  ((((uint32_t)(value) * KW_MASK_LSB(mask)) & (mask)) + KW_MASK_CONST(mask))
/* Largest value the field can hold. */
#define KW_FIELD_MAX(mask)          ((uint32_t)((mask) / KW_MASK_LSB(mask)))
/* 1 if the value fits into the field. */
#define KW_FIELD_FIT(mask, value)   ((uint32_t)(value) <= KW_FIELD_MAX(mask))

/* ---- single accesses ---- */
#if KW_CFG_SIM_BUS
uint32_t kw_sim_bus_read(uintptr_t addr, uint32_t width);
void     kw_sim_bus_write(uintptr_t addr, uint32_t width, uint32_t value);

static inline uint8_t  kw_reg_read8(uintptr_t addr)  { return (uint8_t)kw_sim_bus_read(addr, 1u); }
static inline uint16_t kw_reg_read16(uintptr_t addr) { return (uint16_t)kw_sim_bus_read(addr, 2u); }
static inline uint32_t kw_reg_read32(uintptr_t addr) { return kw_sim_bus_read(addr, 4u); }
static inline void kw_reg_write8(uintptr_t addr, uint8_t value)   { kw_sim_bus_write(addr, 1u, value); }
static inline void kw_reg_write16(uintptr_t addr, uint16_t value) { kw_sim_bus_write(addr, 2u, value); }
static inline void kw_reg_write32(uintptr_t addr, uint32_t value) { kw_sim_bus_write(addr, 4u, value); }
#else
static inline uint8_t  kw_reg_read8(uintptr_t addr)  { return *(volatile uint8_t *)addr; }
static inline uint16_t kw_reg_read16(uintptr_t addr) { return *(volatile uint16_t *)addr; }
static inline uint32_t kw_reg_read32(uintptr_t addr) { return *(volatile uint32_t *)addr; }
static inline void kw_reg_write8(uintptr_t addr, uint8_t value)   { *(volatile uint8_t *)addr = value; }
static inline void kw_reg_write16(uintptr_t addr, uint16_t value) { *(volatile uint16_t *)addr = value; }
static inline void kw_reg_write32(uintptr_t addr, uint32_t value) { *(volatile uint32_t *)addr = value; }
#endif

/* ---- read-modify-write: NOT atomic ---- */
/* The caller excludes every other writer of the register (driver lock; kw_drv_spin_lock() if the
 * handler writes it too). Never on a register with write-1-to-clear bits or bits that change by
 * themselves. update: the bits of `mask` take those of `value`, the others stay. */
static inline void kw_reg_update32(uintptr_t addr, uint32_t mask, uint32_t value)
{
    kw_reg_write32(addr, (kw_reg_read32(addr) & ~mask) | (value & mask));
}
static inline void kw_reg_set32(uintptr_t addr, uint32_t bits)   { kw_reg_update32(addr, bits, bits); }
static inline void kw_reg_clear32(uintptr_t addr, uint32_t bits) { kw_reg_update32(addr, bits, 0u); }
```
```c
/* One field of a 32-bit register (the mask is a constant, see above). */
#define KW_REG_FIELD_GET32(addr, mask)          KW_FIELD_GET(mask, kw_reg_read32(addr))
#define KW_REG_FIELD_SET32(addr, mask, value)   kw_reg_update32(addr, mask, KW_FIELD_PREP(mask, value))

/* ---- FIFO registers: the same address, count times ---- */
/* buf may have any alignment; 32-bit words are stored little endian. */
void kw_reg_read_rep8(uintptr_t addr, uint8_t *buf, uint32_t count);
void kw_reg_write_rep8(uintptr_t addr, const uint8_t *buf, uint32_t count);
void kw_reg_read_rep32(uintptr_t addr, uint8_t *buf, uint32_t words);
void kw_reg_write_rep32(uintptr_t addr, const uint8_t *buf, uint32_t words);

/* ---- wait for bits ---- */
/* Read until (register & mask) == value. KW_OK or KW_ETIMEOUT. Busy-waits in steps of 1 us, needs no
 * clock, never gives up before timeout_us have passed, reads once more after the last delay. For
 * waits up to about 1 ms in a thread; longer ones belong to kw_drv_wait(). */
int kw_reg_poll8(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
int kw_reg_poll16(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
int kw_reg_poll32(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
```

In between: `kw_reg_update16 / set16 / clear16 (uintptr_t addr, uint16_t ...)` and `kw_reg_update8 / set8 / clear8 (uintptr_t
addr, uint8_t ...)`, the same three for the other widths.

There is no 64-bit and no big-endian access. A write is not followed by a barrier: where memory and registers must be
ordered (DMA), the calls of 3.10 do it.

### 3.9 `include/kw/drv_os.h` (needs `kw/device.h`, `kw/drv_arch.h`, with the model `kw/kw.h`)

What a driver may use from the system in code that is also built into kernel-less images. There locks are empty, waits poll
the hardware and nothing needs the kernel. That a lock can fail and a wait can return `KW_EISR` is OPEN POINT 1.

```c
/* Busy wait of at least us microseconds. Any context. */
static inline void kw_drv_udelay(uint32_t us) { kw_arch_busy_wait(us); }

#if KW_CFG_DRIVER_MODEL
#include "kw/kw.h"

/* ---- mutual exclusion ---- */
typedef kw_mutex_t kw_drv_mutex_t;                      /* thread context (and boot, uncontended) */
static inline void kw_drv_mutex_init(kw_drv_mutex_t *m)   { kw_mutex_init(m); }
/* KW_OK: the caller owns the mutex. KW_EISR: it does NOT, because the mutex is taken and the caller
 * may not block (interrupts masked, spinlock held). The result must be used. */
__attribute__((warn_unused_result))
static inline int kw_drv_mutex_lock(kw_drv_mutex_t *m)    { return kw_mutex_lock(m, KW_FOREVER); }
static inline void kw_drv_mutex_unlock(kw_drv_mutex_t *m) { (void)kw_mutex_unlock(m); }

typedef kw_spinlock_t kw_drv_spin_t;                    /* any context; data shared with the interrupt handler */
static inline uint32_t kw_drv_spin_lock(kw_drv_spin_t *l)            { return kw_spin_lock(l); }
static inline void kw_drv_spin_unlock(kw_drv_spin_t *l, uint32_t k)  { kw_spin_unlock(l, k); }

/* ---- wait for the interrupt handler ---- */
struct kw_drv_wait {                    /* 8 bytes */
    kw_thread_t *waiter;                /* thread that will block in kw_drv_wait(), or NULL: poll */
    volatile uint8_t done;
};
#define KW_NOTIFY_DRV 0x80000000u       /* thread notification bit 31: reserved for kw_drv_wait() */
extern uint32_t kw_drv_irq_missed;      /* waits that ended by polling although interrupts were on */

#else /* !KW_CFG_DRIVER_MODEL */

typedef struct { char unused; } kw_drv_mutex_t;
static inline void kw_drv_mutex_init(kw_drv_mutex_t *m)   { (void)m; }
__attribute__((warn_unused_result))
static inline int kw_drv_mutex_lock(kw_drv_mutex_t *m)    { (void)m; return KW_OK; }
static inline void kw_drv_mutex_unlock(kw_drv_mutex_t *m) { (void)m; }

typedef struct { char unused; } kw_drv_spin_t;
static inline uint32_t kw_drv_spin_lock(kw_drv_spin_t *l)            { (void)l; return 0u; }
static inline void kw_drv_spin_unlock(kw_drv_spin_t *l, uint32_t k)  { (void)l; (void)k; }

struct kw_drv_wait {                    /* 1 byte */
    volatile uint8_t done;
};
#endif

/* Protocol, with the driver's device lock held:
 *
 *     kw_drv_wait_prepare(&d->wait, dev);
 *     <start the hardware operation>
 *     r = kw_drv_wait(&d->wait, dev, xxx_isr, timeout_us);
 *     if (r != KW_OK) {
 *         key = kw_drv_spin_lock(&d->irq_lock);
 *         <stop the operation and clear its interrupt cause>
 *         kw_drv_spin_unlock(&d->irq_lock, key);
 *     }
 *
 * The interrupt handler takes the same spinlock before it reads the cause and releases it after
 * kw_drv_wake(), which it calls when the operation is complete (driver rules 5 and 7).
 * kw_drv_wait() blocks the thread when it can (the caller's core schedules, the caller is no
 * handler, the interrupt lines of the device are on); otherwise (boot,
 * probe / resume / remove, kernel-less image) it calls service(dev), the driver's interrupt
 * handler, once per microsecond. KW_OK; KW_ETIMEOUT, never earlier than timeout_us; KW_EISR: the
 * caller has interrupts masked or holds a spinlock (a mistake). Thread or boot context. */
void kw_drv_wait_prepare(struct kw_drv_wait *w, const struct kw_device *dev);
int  kw_drv_wait(struct kw_drv_wait *w, const struct kw_device *dev,
                 int (*service)(const struct kw_device *dev), uint32_t timeout_us);
void kw_drv_wake(struct kw_drv_wait *w);                                         /* any context */
```

A boot-safe driver includes only `kw/kw_err.h`, `kw/device.h`, `kw/reg.h`, `kw/drv_os.h`, `kw/dma_map.h`,
`kw/partition.h`, its `kw/dtcfg/<driver>.h` and class headers, and may call `memcpy`, `memset`, `memcmp`. A stray kernel
call is a link error, because the image has no kernel.

### 3.10 `include/kw/dma_map.h` (needs `kw/kw_arch.h`, `kw/kw_config.h`, `kw/kw_err.h`)

A driver never gives a C pointer to a device that masters the bus. Between map and unmap the buffer belongs to the device:
the CPU neither reads nor writes it, except between `kw_dma_sync_for_cpu()` and the next `kw_dma_sync_for_device()`. Order:
write descriptors and data; `kw_dma_map()` or `kw_dma_sync_for_device()`; then the register write that starts the transfer.
All four calls are full memory barriers in every build.

```c
enum kw_dma_dir {
    KW_DMA_TO_DEVICE     = 1,   /* the device reads the buffer */
    KW_DMA_FROM_DEVICE   = 2,   /* the device writes the buffer */
    KW_DMA_BIDIRECTIONAL = 3    /* both (descriptor tables the device updates) */
};

/* Start and length of every mapped buffer are multiples of this, on the host by the rule of the
 * target it stands for: a driver takes the same decision (DMA or bounce buffer) in both. */
#define KW_DMA_ALIGN ((uint32_t)KW_CFG_DMA_CACHE_LINE)

#if KW_CFG_SIM_BUS || KW_CFG_DMA_CACHE_LINE > 4
/* Give the buffer to the device; *bus = address for its registers and descriptors. KW_EINVAL (buf or
 * len not a multiple of KW_DMA_ALIGN, len 0): nothing is mapped, the driver uses its own aligned
 * bounce buffer or no DMA. Host only: KW_ENOMEM (16 live mappings). Any context. */
int  kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus);
/* Take it back. Same buf, len, dir and bus as in the kw_dma_map() call. */
void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus);
/* For a buffer that stays mapped: any part of it, bus and len multiples of KW_DMA_ALIGN, dir as mapped. */
void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir);   /* the CPU has finished writing */
void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir);      /* before the CPU reads or changes it */
#else
static inline void kw_dma_sync_for_device(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    (void)bus; (void)len; (void)dir;
    kw_barrier();
    kw_arch_mb();
}
static inline void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, enum kw_dma_dir dir)
{
    kw_dma_sync_for_device(bus, len, dir);
}
static inline int kw_dma_map(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t *bus)
{
    if ((((uintptr_t)buf | len) & (KW_DMA_ALIGN - 1u)) != 0u || len == 0u)
        return KW_EINVAL;
    *bus = (uint32_t)(uintptr_t)buf;
    kw_dma_sync_for_device(*bus, len, dir);
    return KW_OK;
}
static inline void kw_dma_unmap(const void *buf, uint32_t len, enum kw_dma_dir dir, uint32_t bus)
{
    (void)buf;
    kw_dma_sync_for_cpu(bus, len, dir);
}
#endif

/* A buffer that satisfies the rule: aligned and padded. Use as  static KW_DMA_BUF(name, 512); */
#define KW_DMA_SIZE(size)       (((size) + KW_DMA_ALIGN - 1u) & ~(KW_DMA_ALIGN - 1u))
#define KW_DMA_BUF(name, size)  uint8_t name[KW_DMA_SIZE(size)] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)))
```

Without a data cache (M0, M3, M4, M7, RISC-V) these are the inline functions above, with one (M7, one core) 4.7, on the host
4.6; a data cache with several cores is an `#error`.

Rules for a driver: map immediately before the start, unmap on every path after the hardware has stopped (done, error,
time-out); a caller's buffer that is refused goes through the driver's own `KW_DMA_BUF` or without DMA; no mapping survives
`remove()`. A table that stays mapped (PL080 lists, ADMA) is changed like this:

```c
kw_dma_sync_for_cpu(d->list_bus, sizeof d->list, KW_DMA_TO_DEVICE);
d->list[0].src = src_bus;                       /* ... */
kw_dma_sync_for_device(d->list_bus, sizeof d->list, KW_DMA_TO_DEVICE);
kw_reg_write32(base + X_START, 1u);             /* only now */
```

### 3.11 CPU special registers

Architecture and board code only; drivers must not include them (lint). Complete headers in REV.

`include/kw/arch/arm/sysreg.h`: every function is `static inline __attribute__((always_inline))`, one or two instructions,
6 to 10 B per use; `set` functions are compiler barriers.

```c
uint32_t kw_arm_primask_get(void);          void kw_arm_primask_set(uint32_t v);
uint32_t kw_arm_primask_save(void);         /* read, then cpsid i: the old value */
void     kw_arm_irq_disable(void);          void kw_arm_irq_enable(void);       /* cpsid i / cpsie i */
#if KW_ARM_HAS_BASEPRI                      /* ARMv7-M, ARMv7E-M (compiler macros); not declared on ARMv6-M */
uint32_t kw_arm_basepri_get(void);          void kw_arm_basepri_set(uint32_t v);
void     kw_arm_basepri_raise(uint32_t v);  /* BASEPRI_MAX: only makes the mask stricter */
uint32_t kw_arm_faultmask_get(void);        void kw_arm_faultmask_set(uint32_t v);
#endif
uint32_t kw_arm_control_get(void);          void kw_arm_control_set(uint32_t v); /* with the ISB it needs */
#define KW_ARM_CONTROL_NPRIV 0x1u           /* also _SPSEL 0x2u, _FPCA 0x4u */
uint32_t kw_arm_ipsr_get(void);             /* 0 = thread mode, else exception number */
uint32_t kw_arm_msp_get(void);              void kw_arm_msp_set(uint32_t v);
uint32_t kw_arm_psp_get(void);              void kw_arm_psp_set(uint32_t v);
void     kw_arm_isb(void);  void kw_arm_dsb(void);  void kw_arm_dmb(void);  void kw_arm_wfi(void);
```

`include/kw/arch/riscv/csr.h` (front end checked only: no RISC-V back end here): macros that take the NAME of the register,
one instruction each: `kw_riscv_csr_read(csr)`, `kw_riscv_csr_write(csr, v)`, `kw_riscv_csr_set(csr, bits)`,
`kw_riscv_csr_clear(csr, bits)`; returning the old value: `kw_riscv_csr_swap(csr, v)`, `kw_riscv_csr_read_clear(csr, bits)`,
`kw_riscv_csr_read_set(csr, bits)`; constants `KW_RISCV_MSTATUS_MIE` 0x8, `_MPIE` 0x80, `_MPP` 0x1800, `KW_RISCV_MIE_MSIE`
0x8, `_MTIE` 0x80, `_MEIE` 0x800.

Memory-mapped system registers go through `kw/reg.h`. The simulation has no special registers.

### 3.12 The pattern every class follows

The real class headers belong to their areas. Shown on the smallest class; compiled in both kinds of image [M].

**Header `include/kw/drivers/<class>.h`** (thin-layers): ops table (mandatory first, contexts as comments), then for every one-jump function one prototype line for both views and the body
for built-in code. `KW_THIN` is in `kw/linker.h`: nothing in a module build, `inline __attribute__((always_inline))` in built-in code. The header has one form, needs the driver model, and carries no class token.

```c
struct kw_watchdog_ops {
    int (*start)(const struct kw_device *dev);                      /* thread, boot */
    int (*feed)(const struct kw_device *dev);                       /* thread, ISR, boot; never blocks */
    int (*set_timeout)(const struct kw_device *dev, uint32_t ms);   /* thread, boot; KW_EINVAL if out of range */
    int (*stop)(const struct kw_device *dev);                       /* optional: hardware that cannot be stopped has none */
};

KW_THIN int kw_wdt_start(const struct kw_device *dev);
KW_THIN int kw_wdt_stop(const struct kw_device *dev);
#ifndef KW_MODULE_BUILD
/* One indirect call through the table of the device; no test of the state (driver rule 6). */
KW_THIN int kw_wdt_start(const struct kw_device *dev) { return KW_API(dev, struct kw_watchdog_ops)->start(dev); }
KW_THIN int kw_wdt_stop(const struct kw_device *dev)
{
#if KW_CFG_WDT_NOWAYOUT
    (void)dev;
    return KW_EPERM;
#else
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->stop != NULL ? ops->stop(dev) : KW_ENOTSUP;
#endif
}
#endif
#if KW_CFG_DRIVER_MODULES
/* What a loadable watchdog driver calls instead of kw_driver_register() (class core). */
int kw_watchdog_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif
```

**Class core `drivers/<class>/<class>_core.c`** (thin-layers): class state, the functions with a body, the real copies of the one-jump functions, and the export lines (3.16):

```c
#include "kw/drivers/watchdog.h"
#include "kw/kw_export.h"

/* In the core of every class (INT-13), 0 B: a call on a device that waits for its driver indexes kw_api_none[]. */
_Static_assert(sizeof(struct kw_watchdog_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#if KW_CFG_MODULES
KW_EXPORT_HEADER(watchdog, "kw/drivers/watchdog.h");
KW_EXPORT_THIN(watchdog, kw_wdt_start);     /* this file holds the real function (C11 6.7.4p7), and exports it */
KW_EXPORT_THIN(watchdog, kw_wdt_stop);
#endif
#if KW_CFG_DRIVER_MODULES
/* A function of its own so that its export key covers the ops table and struct kw_driver. */
int kw_watchdog_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_ATTR(watchdog_drv, kw_watchdog_driver_register, kw_watchdog_driver_register, "uses=kw_driver,kw_watchdog_ops");
#endif
```

**Driver**: static operations, `<driver>_hw_init()`, then the table and the driver object (thin-layers).

```c
static int xwdt_feed(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;

    kw_reg_write32(cfg->res.base + XW_KEY, XW_KEY_FEED);    /* one write: safe in any context */
    return KW_OK;
}
```
```c
/* Hardware bring-up: re-runnable, no kernel calls (probe, resume). */
int xwdt_hw_init(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    KW_REG_FIELD_SET32(cfg->res.base + XW_CTRL, XW_CTRL_DIV, 255u);
    return xwdt_set_timeout(dev, cfg->timeout_ms);
}

const struct kw_watchdog_ops xwdt_api = {           /* external name: the generated device object points to it */
    .start = xwdt_start, .feed = xwdt_feed, .set_timeout = xwdt_set_timeout,
    /* .stop: this hardware cannot be stopped */
};
const struct kw_driver kw_drv_xwdt = { .probe = xwdt_hw_init, .resume = xwdt_hw_init, .api = &xwdt_api };
```

**Consumer**: names a device, never a driver: `kw_wdt_feed(KW_DT_ALIAS_WDT0)`. Built in: `ldr r3,[r0]; ldr r3,[r3,#4]; blx r3`. A module: its own literal and
`blx` into the real copy in the class core. One module file runs on every derivative and with or without isolation (thin-layers.md 2.2).

**Reference to a provider** = device pointer + numbers in the generated configuration. For clocks (the real header belongs
to the clock area; `kw_clkdev_*` are its one-jump functions):

```c
/* What a consumer calls, with the reference from its generated configuration.
 * A fixed clock (dev == NULL) always runs and its rate is the id. */
static inline int kw_clk_enable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_enable(clk->dev, clk->id);
}
```
```c
static inline uint32_t kw_clk_get_rate(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? clk->id : kw_clkdev_get_rate(clk->dev, clk->id);
}
```

A DMA request is `cfg->dma` (class checked by the generator) + `cfg->dma_req`; a bus device has `cfg->bus` + address or chip
select, for example `kw_i2c_xfer(cfg->bus, cfg->addr, ...)`.

Rules:

- `<class>` is exactly the name in `classes.json`; consumer functions may use a shorter prefix (`kw_wdt_`, `kw_clk_`).
- An operation is never added, removed or reordered by an option (binary interface); new ones are appended. An unwanted
  one is compiled out, its slot is NULL.
- The function of an optional operation tests for NULL and returns `KW_ENOTSUP`; that of a mandatory one does not test.
- A class call does not check the device state; the driver does (3.15 rule 6). Debug builds count (`KW_CFG_DRIVER_DEBUG`).
- **Three kinds of class functions (thin-layers):** (1) one-jump functions for consumers: `KW_THIN`, exported with `KW_EXPORT_THIN`; (2) one-jump functions that only a class
  core calls: `static inline __attribute__((always_inline))` inside `#ifndef KW_MODULE_BUILD`, never exported; (3) functions with a body in the class core: real functions for everybody,
  exported by a line beside them, nothing wrapped around them. No function in a class header but the compositions of exported calls (`kw_clk_enable()`) is inline for a module.
- **No class token (thin-layers).** A module compiles no table of a class, so `kw_<class>_abi` and `KW_MODULE_NEEDS()` are gone, in `kw/device.h` too (IP-2: a module reads no state inline).
  A class table is covered for the driver modules of the class by the key of `kw_<class>_driver_register()`: `uses=kw_driver,kw_<class>_ops,<class part>`, where the class part is the structure a driver embeds
  first in its data (`kw_serial_port`, `kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus`, `kw_dma_ctlr`, `kw_mmc_host`; a class without one, as the watchdog, names none).

### 3.13 Host simulation

#### 3.13.1 `arch/sim/kw_sim_model.h`: a model and its host

```c
/* What a model may ask of its host. The first argument is always env->host. */
struct kw_sim_env {
    void *host;
    uint64_t (*now_us)(void *host);                                 /* virtual time */
    void (*irq_set)(void *host, uint32_t line, int level);          /* drive an interrupt line (level) */
    /* Memory as the device sees it. 0, or -1 when it may not touch that memory (counted as a violation). */
    int  (*mem_read)(void *host, uint32_t bus_addr, void *buf, uint32_t len);
    int  (*mem_write)(void *host, uint32_t bus_addr, const void *buf, uint32_t len);
    /* The driver broke a rule of the IP (wrote a read-only bit, started while busy ...). */
    void (*violation)(void *host, const char *what, uint32_t a, uint32_t b);
    /* DMA controllers: one access to memory or to a register of another model, and the request lines.
     * Rules and results: kw_sim_bus_master_read() ... kw_sim_req_get() in kw_sim_bus.h. */
    int  (*master_read)(void *host, uint32_t addr, uint32_t width, uint32_t *value);
    int  (*master_write)(void *host, uint32_t addr, uint32_t width, uint32_t value);
    void (*req_set)(void *host, uint32_t req, int level);
    int  (*req_get)(void *host, uint32_t req);
};

struct kw_sim_model_ops {
    uint32_t (*read)(void *model, uint32_t off, uint32_t width);    /* width 1, 2 or 4 bytes */
    void     (*write)(void *model, uint32_t off, uint32_t width, uint32_t value);
    void     (*tick)(void *model);                                  /* optional: virtual time has advanced */
};

/* How one instance is wired up. Unused members are 0. */
struct kw_sim_model_cfg {
    uint32_t irq[4];                /* interrupt lines */
    uint32_t param[8];              /* model specific */
    void    *link[2];               /* other models, e.g. the card behind a host controller */
};

/* One per model, exported as <name>_model_desc. */
struct kw_sim_model_desc {
    const char *name;
    uint32_t size;                  /* bytes of one model object */
    const struct kw_sim_model_ops *ops;
    void (*init)(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
};
```

Only function pointers and fixed-width integers, because `ctypes` declares the same structs.

A model is `tests/models/<ip>_model.c`; it includes this header and register definitions, exports `<ip>_model_ops`,
`_init`, `_desc`, keeps counters, reports every misuse with `env->violation()` and never calls the kernel or the bus by
name.

#### 3.13.2 `arch/sim/kw_sim_bus.h`: the simulated register bus (needs `kw_sim_model.h`)

```c
/* One address range. The object belongs to the test and must stay alive. */
struct kw_sim_region {
    uintptr_t base;                 /* bus address, e.g. KW_DT_UART0_REG_BASE */
    uint32_t size;
    const struct kw_sim_model_ops *ops;
    void *model;
    const char *name;               /* for messages */
};

/* Power-on state of everything, hooks and counters included. Call at the start of every test. */
void kw_sim_bus_reset(void);
/* KW_OK, KW_EEXIST (overlaps a region or the DMA window), KW_ENOMEM (more than 32 regions), KW_EINVAL. */
int  kw_sim_bus_map(const struct kw_sim_region *r);
/* The environment a model gets when the bus hosts it. */
extern const struct kw_sim_env kw_sim_host_env;

/* ---- rule violations ---- */
/* Unmapped address, access across the end of a region, bad width or alignment; DMA mapping errors; a
 * device touching memory not mapped for it; an interrupt storm; whatever a model reports. */
extern uint32_t kw_sim_violations;
const char *kw_sim_last_violation(void);
void kw_sim_violation(const char *what, uintptr_t a, uint32_t b);

/* ---- virtual time ---- */
/* Advances only by kw_arch_busy_wait(), a kernel tick (the simulation port calls
 * kw_sim_time_advance()) or the test. */
uint64_t kw_sim_time_us(void);
void kw_sim_time_advance(uint32_t us);

/* ---- interrupt controller model ---- */
/* 64 lines. Pending: a model drives the level high, or kw_sim_irq_raise() until delivered once. */
void kw_sim_irq_raise(uint32_t line);       /* latch only: never runs a handler. Any host thread */
int  kw_sim_irq_level(uint32_t line);       /* what the device drives */
/* Lowest line that is enabled and pending, or -1; its latch is cleared. The platform calls this
 * wherever the simulated interrupt core can take an interrupt and runs kw_irq_dispatch(line) in
 * interrupt context until it returns -1. 1000 returns of a line without its level going low and
 * without a new kw_sim_irq_raise() of it in between: an interrupt storm (violation, line disabled)
 * (amended 2026-12-24, cross-area). */
int  kw_sim_irq_next(void);
/* The platform's "interrupts may be pending now" function; NULL: none. */
void kw_sim_bus_set_irq_poll(void (*poll)(void));

/* ---- bus masters: what a DMA controller model may do ---- */
/* Only from a model's tick() callback, never from read() / write(). addr is a bus address: a
 * live DMA mapping or a register of ANOTHER model; a model reached this way must not master the
 * bus itself (the nested access is counted as a violation and reads 0). KW_OK or KW_EINVAL. */
int  kw_sim_bus_master_read(void *env, uint32_t addr, uint32_t width, uint32_t *value);
int  kw_sim_bus_master_write(void *env, uint32_t addr, uint32_t width, uint32_t value);
/* Request lines between models (peripheral -> DMA controller): 64 level lines per bus. */
void kw_sim_req_set(void *env, uint32_t req, int level);
int  kw_sim_req_get(void *env, uint32_t req);

/* ---- observing and disturbing ---- */
uint64_t kw_sim_access_count(void);         /* register accesses of the CPU since the reset */
/* Call fn(arg) once, right after the n-th register access from now (n >= 1): faults at an exact place. */
void kw_sim_at_access(uint64_t n, void (*fn)(void *arg), void *arg);
/* Call fn after every access of the CPU. is_write: 0 or 1. */
void kw_sim_watch(void (*fn)(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write), void *arg);
void kw_sim_trace_dump(void);               /* the last 64 accesses, to stderr */

uint32_t kw_sim_dma_live(void);             /* mappings that have not been unmapped */
```

`kw_sim_bus.c` also defines the four `kw_arch_*` functions of `kw/drv_arch.h` and the four of `kw/dma_map.h`: it is the interrupt
controller, the delay timer and the device-visible memory of the simulated chip. `kw_sim_irq_raise()` stays a call of the
simulation control API; its definition is here (OPEN POINT 6). Who takes interrupts is the platform:

| Platform | Build | CPU side | Use |
|---|---|---|---|
| bare | `KW_CFG_DRIVER_MODEL=0` | none: lines can only be inspected | code of BL0 / BL1 |
| kernel stand-in | model, `tests/harness/kw_stub_kernel.c` instead of the kernel | one host thread; interrupts at every unmask and time step | deterministic tests, fault and position sweeps |
| kernel simulation | model, kernel, `arch/sim/kw_arch_sim.c` | the port runs `while ((line = kw_sim_irq_next()) >= 0) kw_irq_dispatch(line);` in interrupt context on the thread that occupies the interrupt core | blocking, priorities, several cores |

Use:

```c
static struct regtest_model m0;
static const struct kw_sim_region r0 = { KW_DT_RT0_REG_BASE, KW_DT_RT0_REG_SIZE, &regtest_model_ops, &m0, "rt0" };
struct kw_sim_model_cfg cfg = { .irq = { KW_DT_RT0_IRQ } };

kw_sim_bus_reset();
regtest_model_init(&m0, &kw_sim_host_env, &cfg);
CHECK(kw_sim_bus_map(&r0) == KW_OK);
/* ... run the driver ... */
CHECK(kw_sim_violations == 0 && kw_sim_dma_live() == 0);
```

#### 3.13.3 `tests/harness/kw_stub_kernel.h`

`void kw_stub_reset(void)` (boot context), `void kw_stub_start(void)` (the caller is a thread from now on),
`uint32_t kw_stub_isr_count(void)`. It defines, with the prototypes and types of `kw/kw.h`: `kw_irq_lock`,
`kw_irq_unlock`, `kw_spin_lock`, `kw_spin_unlock`, `kw_is_in_isr`, `kw_cores_online`, `kw_core_id`, `kw_thread_self`, `kw_tick_get`
(bus time / tick), `kw_mutex_init`, `kw_mutex_lock`, `kw_mutex_unlock`, `kw_thread_notify`, `kw_thread_notify_wait`. A
blocked thread lets virtual time pass tick by tick. Misuse is a violation: blocking in a handler, blocking masked or under
a spinlock (`KW_EISR`), releasing what is not held. A driver that needs another kernel call does not link: either the call
is not for drivers, or this list and section 8 grow together.

#### 3.13.4 `tests/emu/kwsim.py`

```python
class KwSim:
    def __init__(self, machine, lib_path, cycles_per_us=8, time_reg=None)   # kwemu.Machine; shared library of tests/models/*.c;
                                                                            # address of a 32-bit register with virtual microseconds
    def attach(self, name, base, size, irqs=(), params=())                  # one <name>_model_desc instance as a register block
    def tick(self)                                                          # tick() of every model, then the interrupt lines
    def run(self, max_steps, slice_steps=256)                               # machine.run() in slices with tick() between them
    violations, levels, reqs, dma_reads, dma_writes
```

It provides the complete `struct kw_sim_env`, bus-master and request-line services included, with the rules of 3.13.2.

#### 3.13.5 `tests/models/kw_regfile.h`: the table-driven part of a model (needs `kw_sim_model.h`)

It reports by itself: an offset without a register, another access width, a write to a register without a writable bit, a 1
written to a read-only or reserved bit.

```c
/* One register. A bit in none of the masks is read-only: a 1 written to it is a violation. */
struct kw_regdef {
    uint16_t off;           /* byte offset in the model; a multiple of width */
    uint8_t  width;         /* 1, 2 or 4: the only access width the register takes */
    uint32_t reset;         /* value after reset */
    uint32_t rw;            /* written by the driver and read back */
    uint32_t w1c;           /* cleared by writing 1 */
    uint32_t wo;            /* write-only (strobes, FIFO data): given to on_write, never stored, read as 0 */
    uint32_t rc;            /* cleared by reading */
    uint32_t ign;           /* read-only bits that a read-modify-write may write back: no violation */
};

struct kw_regfile {
    const struct kw_regdef *defs;
    uint32_t ndefs;
    uint32_t *val;                  /* current values: one word per definition, memory of the model */
    const struct kw_sim_env *env;
    void *owner;                    /* the model, for the callbacks */
    /* May be NULL. on_write: after the update; old = stored value before, val = what was written.
     * on_read: returns what the driver sees; val = stored value. */
    void     (*on_write)(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val);
    uint32_t (*on_read)(struct kw_regfile *f, uint32_t off, uint32_t val);
    uint32_t nread, nwrite;         /* accepted accesses */
    uint8_t  mode;                  /* KW_REGFILE_* */
};
#define KW_REGFILE_LIVE   0u
#define KW_REGFILE_DEAD   1u        /* power is gone: reads give all ones, writes are ignored */
#define KW_REGFILE_FROZEN 2u        /* stuck: reads give the last values, writes are ignored */

/* val must have ndefs words. Sets every register to its reset value. */
void kw_regfile_init(struct kw_regfile *f, const struct kw_regdef *defs, uint32_t ndefs, uint32_t *val,
                     const struct kw_sim_env *env, void *owner);
void kw_regfile_reset(struct kw_regfile *f);        /* reset values, counters 0, mode LIVE; callbacks stay */

/* The driver's accesses: called from the read and write operations of the model. */
uint32_t kw_regfile_read(struct kw_regfile *f, uint32_t off, uint32_t width);
void     kw_regfile_write(struct kw_regfile *f, uint32_t off, uint32_t width, uint32_t val);

/* The model's own view of a register that exists: no check, no callback, no side effect. */
uint32_t kw_regfile_get(const struct kw_regfile *f, uint32_t off);
void     kw_regfile_set(struct kw_regfile *f, uint32_t off, uint32_t val);
```

A model is a table, two callbacks and three forwarding functions; `REV/tests/models/busmaster_model.c` (81 lines) is the
shortest complete example, `regtest_model.c` one with FIFO, interrupt, DMA and request line.

### 3.14 `include/kw/blockdev.h`

Includes `<stdint.h>` and `kw/kw_err.h` only and takes over unchanged from today's `include/kw/kw_fs.h`: `kw_blockdev_t`
(`read`, `prog`, `erase`, `sync`, `ctx`, `read_size`, `prog_size`, `block_size`, `block_count`; lines 57-67 with their
comment) and `kw_ramdisk_t`, `kw_ramdisk_init()` (lines 144-151). Tried in a copy of the tree (`REV/split/split.patch`): the host suites
`test_1` and `test_4` compile unchanged and pass (7,069 and 7,184 checks [M]); the other suites were not run. Boot loaders do not use it: they call the class functions of
the flash or eMMC driver.
`kw_blockdev_from_partition()` (`KW_EINVAL` when the partition exceeds the capacity the device reports) belongs to the
storage area.

### 3.15 Driver rules

1. Registers only through `kw/reg.h` at `base + offset`, the base from the configuration. No `volatile`, literal address,
   register struct, inline assembly, architecture header or `kw_arch_*` call. (lint; bus violation)
2. Configuration is `dev->cfg` (const), state is `dev->data`: zeroed before every `probe()` of a loadable driver, once at reset for a built-in device; `resume` never clears (INT-06). So "all zero = free"
   of a `kw_drv_spin_t` and "all zero = not set yet" hold in `probe()` also when the device had another driver before. No file-scope variables: a second device must work.
3. `<driver>_hw_init()` touches hardware only and can be run again (resume, a second try) with the same result. It may assume that
   nothing uses the device while it runs: the callers see to that (3.5, 4.2). Locks are created in `probe`, never there.
4. `probe` returns `KW_ENODEV` when another or no IP answers, another error when the IP does not work; a `probe` that fails undoes
   what it has started itself. `resume` = `probe` without the one-time parts. `remove` may follow a failed `resume`. A driver never
   enables or disables a line.
5. The handler returns 1 if it found work, else 0; clears exactly the causes it read; never blocks; finding nothing is
   normal, because it is also the polling function of `kw_drv_wait()`. **It holds the driver's `kw_drv_spin_t` from before it reads
   the cause until after `kw_drv_wake()`**, and thread code takes the same lock for everything it shares with the handler: the last
   look of a wait runs the handler in a thread while the interrupt core may be running it too, and without the lock a time-out makes
   the NEXT operation report success while the hardware still works (4.3 R13, DT-03). (lint `wake-lock`)
6. After taking its lock an operation checks `kw_dev_is_ready(dev)` and returns `KW_ENODEV` if not. **A driver that has a
   `kw_drv_mutex_t` or calls `kw_drv_wait()` has `suspend` and `remove`, and both take that lock even if they do nothing else**: the
   lock is what makes them wait for an operation in flight (4.3 R6, DT-17). `remove` matters for a driver that can be a module (for a
   built-in device the core calls it only in the case of rule 11, a refused line) and may be compiled for module builds alone. (lint `lock-callbacks`)
7. After any result of `kw_drv_wait()` other than `KW_OK` the driver stops the operation and clears its interrupt cause **under the
   spinlock of rule 5**, before it releases the device lock: a handler that is running has then finished, and one that comes later
   finds nothing, so that a late completion cannot end the next wait.
8. The result of `kw_drv_mutex_lock()` is used. Waiting only with `kw_drv_wait()` or `kw_reg_poll*()`, never without a
   limit, never under a spinlock or in a handler.
9. Buffers for hardware go through `kw_dma_map()`; unmap on every path.
10. Boot-safe code uses only what 3.9 lists. (lint; kernel-less link)
11. `remove` stops everything the driver started; nobody uses the device and no handler runs any more when it is called. It follows a
    `probe` that succeeded: at unregister (also after a failed `resume`), or at once when the interrupt controller refused a line of
    the device (4.2); for an early device that is boot context.
12. The driver object names `probe` and `api`; the table is `<driver>_api`, with external linkage and the mandatory operations of its class, by
    designated initialisers. A driver of class `none` names `probe` only. (lint; checked for modules at registration) (thin-layers)
13. No name of a chip or a board: no `#ifdef` or comparison on one, no `KW_SOC_*` or `KW_BOARD_*` macro but `KW_SOC_HAS_*`. A variant
    is a property, a `by-compatible` value or an erratum flag of the configuration (3.17). (`kwcheck.py sources --rule chip-name`)
14. Poll helpers on the slow path only (thin-layers): a transfer loop tests the status register inline and calls `kw_reg_poll32()` only when the
    first test fails.

Worked example of all rules: `REV/tests/drivers/core/regtest_drv.c`. Every blocking operation has the shape: lock (return
its error); not ready -> unlock, `KW_ENODEV`; `kw_drv_wait_prepare()`; start; `r = kw_drv_wait()`; `r != KW_OK` or an error bit
-> under the handler's spinlock: stop the hardware, clear the cause; unlock; return `r`. The locks of rules 5 to 7 cost that driver:
handler +22 / +26 B, clean-up +16 B, `remove` +24 / +26 B, 4 B of RAM per device [M].

### 3.16 Export lines (thin-layers: they replace `core.exp`, `dma_cache.exp` and the class manifests)

A line stands at file scope directly behind its function (`kw/kw_export.h`, modules-symbols 3.5); the tool reads it from the sources of the image, inside the same `#if`.

```c
/* drivers/core/kw_device.c */
KW_EXPORT_HEADER(device, "kw/device.h");
KW_EXPORT_RULE(device, "const KW_DEV_UNBOUND KW_DEV_STARTING KW_DEV_READY KW_DEV_STOPPING KW_DEV_SUSPENDED KW_DEV_FAILED");
KW_EXPORT_RULE(device, "nofollow kw_driver kw_devstate");
#if KW_CFG_MODULES
KW_EXPORT_THIN(device, kw_dev_state);   /* this file holds the real copies for modules (IP-2): 26 B on M0 and M3 */
KW_EXPORT_THIN(device, kw_dev_is_ready);
KW_EXPORT_THIN(device, kw_dev_error);
KW_EXPORT(device, kw_dev_get_from);     /* and kw_dev_put_from (IP-1); the plain pair is not exported */
#endif
KW_EXPORT(device, kw_dev_find_class);
KW_EXPORT(device_drv, kw_driver_register);
```

| Group | Names |
|---|---|
| `device` | `kw_dev_find_class` (`kw_dev_find()` is an inline composition of it), `kw_dev_get_from`, `kw_dev_put_from` (IP-1), `kw_dev_state`, `kw_dev_is_ready`, `kw_dev_error` (IP-2; no token) |
| `device_drv` | `kw_driver_register`, `kw_driver_unregister` (with `KW_CFG_DRIVER_MODULES`), `kw_drv_wait_prepare`, `kw_drv_wait`, `kw_drv_wake`, `kw_drv_can_block`, `kw_drv_sleep`, `kw_reg_poll8 / 16 / 32`, the four FIFO helpers `kw_reg_*_rep*`, `kw_arch_busy_wait`; `kw_dma_map`, `kw_dma_unmap`, `kw_dma_sync_for_device`, `kw_dma_sync_for_cpu` where they are functions (`KW_CFG_DMA_CACHE_LINE` > 4), with `KW_EXPORT_RULE(device_drv, "const KW_CFG_DMA_CACHE_LINE")` |
| `<class>`, `<class>_drv` | consumer functions; what a driver of the class calls, first `kw_<class>_driver_register` with `uses=kw_driver,kw_<class>_ops,<class part>` (3.12) |

A function of a driver is never exported (the tool refuses a line in a source that a binding lists). `kw_dev_purge()` and `kw_dev_cb_purge()` are for the loader and not exported. Each `abi-link` note of the export step is answered with
`uses=` or `nofollow` (modules-symbols 3.5).

Modules get device pointers only from `probe(dev)` and `kw_dev_find_class()`, never by importing `kw_dev_<label>`. For a driver module, changes
of `struct kw_device`, `kw_devstate`, `kw_res`, `kw_clk_ref` are covered by the compatible id (`SIG_VERSION`,
4.1.5). `struct kw_device` is also in the key of every exported function with a device parameter, and of every `kw_<class>_driver_register()`, where it stands in the callbacks of `uses=kw_driver` (seen in the text that `kwmod.py` writes), so no line needs `uses=kw_device`; `struct kw_devstate` is compiled into no module (IP-2). A static assertion in `kw_device.c` reminds whoever changes them. `kw_dev_api()` is not exported: in a module build
`KW_API` is the plain form also with `KW_CFG_DRIVER_DEBUG` (3.7.2, DT-18), so one module file loads into both kinds of firmware.

### 3.17 Derived chips and boards (FRAME 8a)

A derivative holds only its differences. tree-build 4.11 owns the chain itself (`KW_SOC_BASE`, `KW_BOARD_BASE`, `KW_EXTRA_ROOTS`,
options, budgets, C sources of SoC and board); this section is the devicetree and driver side. All of it is resolved by the generator:
an image for a derivative has the bytes it would have if its devicetree were written out in full.

**Files.** A board file includes its chip through the one fixed name `"soc.dtsi"`; the search path of 3.6 finds the file of the SoC
that is built or, if that directory has none, of its nearest base. `soc.dtsi` includes the core file of its CPU first
(`"armv7-m.dtsi"`), has `/cpus` and states the facts of the chip (number of priority bits, `kw,irq-lines`, memories). A derived
`soc.dtsi` starts with `#include <base/soc.dtsi>`, a derived `board.dts` with `#include <base/board.dts>`, which also brings the
`/dts-v1/;` line. A derivative that changes nothing in the devicetree has no such file (`boards/ref_m3_r2`).

**Means**: dtc's own (3.1). References are resolved after the merge (DT-02), so the order of "delete it" and "stop referring to it"
does not matter, and a label that is deleted and written again is found by everything that names it.

| Difference | How it is written |
|---|---|
| more or less RAM | `&data_ram { reg = <0x20000000 0x8000>; };` when the address stays; else delete the node and write it again |
| fewer cores | `/delete-node/ &cpu3;` |
| another CPU of the same architecture version (M3 -> M4) | `&cpu0 { compatible = "arm,cortex-m4"; };` for each CPU, also for a chip with FPU (amended 2026-12-24, cross-area); the board of such a chip names the matching CPU kind (tree-build 4.11) |
| same IP, other interrupt, clock or parameter | override the property |
| same IP at another address | delete the node and write it again under the same label: a node is named after its address |
| IP added | a new node |
| IP removed | `/delete-node/` in the derived SoC if no board of the family names it. If a base board names it, the derived BOARD sets `status = "disabled"` after it has included its base and takes away what referred to it: `&label` of a node that does not exist stays an error, as in dtc |
| IP replaced (PL080 -> DMA-330, DW MSHC -> DWC MSHC) | both are described and the board enables the other one (an exclusive group keeps it to one); or delete and write again under the same label with the other `compatible`: a consumer that says `dmas = <&dma0 ...>` does not change if the cells mean the same |
| variant of an IP that one driver serves | a further `compatible` string of the same binding, with `by-compatible` values |
| silicon revision with an erratum | a flag property in the `soc.dtsi` of that revision |
| other storage, other partitions | a partition keeps its `kw,index` wherever it moves; boot code uses `KW_DT_PART_<LABEL>_DEVICE` and `_CLASS` |

**Data attached to the compatible string** (what Linux calls match data). An integer member may take its value from the string that
selected the binding: `{"name": "channels", "type": "u8", "by-compatible": {"arm,pl080": 8, "arm,pl081": 2}}` gives
`uint8_t channels;   /* by compatible: "arm,pl080" 8, "arm,pl081" 2 */` (the two numbers are those of the two cores; the example is
not part of the sample of 3.4, the DMA area writes the real binding). Every compatible string of the binding needs an entry, so a new
variant cannot be added without deciding it. Cost: the member; no table and no string on the target. In the layout text of 4.1.5 it
is an ordinary member, so a further string does not change the id of the driver. Without the key the two PL08x variants gave
byte-identical configurations and the driver could not know which one it drives (`CHK/ext/two.py`).

**Errata.** An erratum that a driver must know is a flag property `<vendor>,erratum-<name>` in a `flags` member of its binding; the
`soc.dtsi` of the silicon revision that has the bug sets it on the affected nodes; the driver tests `cfg->flags &
<DRIVER>_F_<CONSTANT>`. Cost: at most 1 B per device and 6 to 8 B per test [A]; the code of the work-around is in the image whenever
the driver is. The complete example, `soc/kwref_arm_r1/soc.dtsi` (binding `serial/xuart.json` gained the bit `["kw,erratum-tx-stall",
"ERR_TX_STALL"]`):

```dts
/*
 * TEMPORARY example of a silicon revision (placeholder): kwref_arm whose UART has an erratum.
 * The erratum is INVENTED. A flag property tells the driver; the driver never asks for the chip.
 */
#include <kwref_arm/soc.dtsi>

&uart0 {
	kw,erratum-tx-stall;
};

&uart1 {
	kw,erratum-tx-stall;
};
```

With it `uart0_cfg` of `ref_m3` has `.flags = XUART_F_ERR_TX_STALL` [M]. When ONE image must run on several revisions, its devicetree
sets the flag if ANY of them has the bug, and the work-around must then be harmless on the others: 0 B more. If it is not harmless,
the driver decides in `probe` from a version register of its own IP; it never asks which chip it runs on and never calls a SoC hook.
Errata of the chip itself, for architecture and SoC code, are the `KW_SOC_ERRATUM_*` flags of tree-build 4.11, whose run-time form
costs 16 B per place and 4 B of RAM.

**Outside the tree.** A root named in `KW_EXTRA_ROOTS` may hold `soc/<soc>/`, `boards/<board>/`, `dts/bindings/<class>/<driver>.json`
and `drivers/<class>/<driver>.c`. `kw_dts_generate()` gives the tool `-b <root>/dts/bindings` for each (`KW_EXTRA_BINDINGS`).
`sources` and `header` of such a binding are relative to `<root>/drivers`; in the CMake fragment its sources are absolute paths and
`KW_DT_INCLUDE_DIRS` gains `<root>/drivers`. A driver name or a compatible string that two bindings claim is an error. A class cannot
be added outside: `classes.json` is the tree's, because class numbers are a binary interface; an outside driver joins a class that
exists, or `none`. EXP and REV still refuse such a driver ("file serial/acme_uart.c does not exist below the drivers directory",
`CHK/ext`): 9.1.

**Names.** Drivers, class cores, bindings' C parts and `dts/common` never name a chip or a board (3.15 rule 13). A compatible string
names an IP.

**Examples**, placeholders marked TEMPORARY. `soc/kwref_arm_s/soc.dtsi`, a derived chip:

```dts
/*
 * TEMPORARY example of a derived chip (placeholder): kwref_arm with half the data RAM, two cores,
 * the I2C controller at another address and without the second UART. Only the differences.
 */
#include <kwref_arm/soc.dtsi>

&data_ram {
	reg = <0x20000000 0x8000>;		/* 32 KB */
};

/delete-node/ &cpu3;
/delete-node/ &cpu2;

/delete-node/ &uart1;			/* not on this chip; no board of the family names it */

/* Moved. A node is named after its address, so it is deleted and written again under the same
 * label: whatever refers to &i2c0, before or after this point, means the new node. */
/delete-node/ &i2c0;

&{/soc} {
	i2c0: i2c@40010000 {
		compatible = "kw,placeholder-i2c";
		reg = <0x40010000 0x1000>;
		interrupts = <3 2>;
		clocks = <&clkc KWREF_CLK_I2C0>;
		#address-cells = <1>;
		#size-cells = <0>;
		status = "disabled";
	};
};
```

`boards/ref_m3_s/board.dts`, a derived board on that chip:

```dts
/*
 * TEMPORARY example of a derived board (placeholder): ref_m3 on the chip kwref_arm_s, with the
 * other eMMC host, without DMA and without the watchdog. Only the differences.
 */
#include <ref_m3/board.dts>

/* Replaced: the DWC MSHC (SDHCI) host instead of the DesignWare Mobile Storage Host. */
&emmc_dw {
	status = "disabled";
};

&emmc_sdhci {
	status = "okay";
	bus-width = <8>;
	non-removable;

	card@0 {
		compatible = "mmc-card";
		reg = <0>;

		partitions {
			compatible = "fixed-partitions";
			#address-cells = <2>;
			#size-cells = <2>;

			partition@0 {
				label = "fs";
				kw,index = <0>;		/* the number it has on ref_m3 */
				reg = <0x0 0x0 0x1 0x00000000>;
			};
		};
	};
};

/* Removed: only emmc_dw used the DMA controller; this board has no watchdog. */
&dma0 {
	status = "disabled";
};

&wdt0 {
	status = "disabled";
};

/ {
	aliases {
		mmc0 = &emmc_sdhci;
		/delete-property/ wdt0;
	};
};
```

Result [M: `REV/derive.sh`, search path `dts/common`, `soc/kwref_arm_s`, `soc/kwref_arm`, `soc`, `boards`]: `KW_DT_NUM_CPUS 2`,
`KW_DT_DATA_RAM_SIZE 0x00008000`, 9 devices, `i2c0` at 0x40010000 with `pmic` and the alias on it, `emmc_sdhci` under the alias `mmc0`,
`mmc/dwcmshc.c` instead of `mmc/dw_mshc.c` in the source list, no `dma0`, no `wdt0`; BL0 of the derived board generates as well.
With REV's tool the partition `fs` gets INDEX 5 on this board and 0 on `ref_m3`, because that tool still counts positions: this is
DT-11, and the reason for `kw,index`.

**The rules of FRAME 8a, answered for this area.** 1, 2: this section and 3.6. 3: tree-build. 4: `by-compatible`, flags, rule 13. 5:
errata above. 6: a driver module binds by `KW_DT_COMPAT_<DRIVER>` and so runs on every derivative whose binding has the same layout;
the identity of an image belongs to the boot area. 7: partition numbers are explicit; the hand-over contract belongs to the boot
area. 8: 0 B. 9: the three examples, `soc/kwref_arm_r1`, and a root outside the tree in the test `dt.derived` (6.1).

## 4. Algorithms

### 4.1 Generator

#### 4.1.1 Pipeline

```
bindings:  classes.json, */*.json -> validate -> member order -> layout text -> id                     binding.py
board:     text of all inputs -> parse, merge -> resolve the references that are left                  parser.py
           validate() status, reg, unit address of EVERY node -> select() 4.1.2                        model.py
           -> evaluate() member values, tables, dependencies, lines, unknown properties, always-on closure
           -> check_board() 4.1.3: right for every image or for none -> restrict() 4.1.4, kernel-less only
           -> order() 4.1.6 -> aliases(), chosen(), collect_partitions()
           -> emit() the six files, each through write_if_changed()                                    emit.py
```

The first error ends the run (exception `DtError`); nothing is written. References are not resolved while the text is read: after
the merge the tool walks the properties of the tree that is left and looks every `&label` and `&{/path}` up there (5 lines, taken
from `CHK/w2`; in REV). EXP resolved everything that was ever written, so a node that anything had once referred to could not be
deleted, and the message pointed at the line of the base file (DT-02).

#### 4.1.2 Selection

```
for node in tree (document order):
    if it has no 'compatible':
        structural (3.1), or not enabled: continue;  the report lists the ones that are not enabled
        ERROR (enabled node without 'compatible'; the message names a property that looks like it)
    known = its compatible strings that have a binding, in the node's order
    if not known and node needs no binding (3.1): continue
    if node or an ancestor is not enabled:
        if the node itself says status = "okay": ERROR (parent disabled)
        report as left out; continue
    if not known: ERROR (enabled node without a binding)
    if bindings[known[0]].driver is null: hardware += node
    else: devices += Device(node, bindings[known[0]]); loadable = driver in --modules
C name = first label, else node name with every character outside [A-Za-z0-9_] replaced by '_'; must be unique, also when
         case is ignored: the macros are upper case
```

#### 4.1.3 Checks of the whole board

Before any device is dropped: at most one driver per exclusive group; every `interrupts` property resolves to the one interrupt
controller of the CPU, and that node states its number of levels (3.1); every line used by one node only (devices with a
handler and `"driver": null` nodes); line below `kw,irq-lines`, priority below the number of levels; no line less
urgent than the node labelled `ipi`; no overlapping `reg` ranges of two devices; a `fixed-clock` and a memory node of `/chosen` that
are used are enabled; `kw,index` present and unique among the partitions of all enabled storage devices of the board; no device with
partitions (an entry of `kw_storage[]`) waits for a loadable driver, because the partition layer and a mounted file system jump through its table without holding a reference (4.3 R3, bus-class 4.8; INT-09).

#### 4.1.4 Kernel-less image

```
roots   = --root options, else [kw,boot-device, stdout-path] where /chosen has them; each must be a device
devices = closure of the roots over dependencies; every binding "boot-safe": true, at most one driver per class but none
for each root:  kw_dt_init_<name>() = <driver>_hw_init() of its own closure, in probe order
kw_dt_init_all() = <driver>_hw_init() of all devices, each once
a device in the closure of more than one root: static kw_dt_once_<name>() with one byte of state; all these functions call it
        in place of <driver>_hw_init() (3.5)
```

#### 4.1.5 Member order and layout text (frozen binary interface)

Rank 0: `res`, `clk`, `dev`, `addr`, arrays, `children`; 1: 32-bit integers and flags; 2: 16-bit, `count`; 3: 8-bit. Stable
sort by rank. Invariant: every member is aligned without padding in front of it on ILP32 and LP64; `sizeof` is minimal.

```
text = "kwdt2\n"                                                   SIG_VERSION (was kwdt1; thin-layers)
     + "compatible=" + <first compatible> + "\n" + "class=" + <class> + "\n" + "data-words=" + <decimal> + "\n"
     + for each member in struct order:    <C type> + " " + <name> + ";\n"
     + for each children member in struct order:  "row=" + <name> + "\n" + its row members in the same form
     + for each generated constant in order of appearance:  <NAME> + "=" + <decimal> + "\n"
id   = id32(b"kwdev\0" + text)          0 and two drivers with one id are errors
```

C types are spelled as in 3.2.2, pointers with a blank before and after the asterisk. For `mmc/dw_mshc.json` (id
`0x2309b155`; it was 0x931fd51a with version `kwdt1`, so a driver module of the old layout no longer binds; thin-layers):

```
kwdt2
compatible=snps,dw-mshc
class=mmc
data-words=0
struct kw_res res;
struct kw_clk_ref clk_ciu;
const struct kw_device * dma;
uint32_t max_hz;
uint16_t fifo_depth;
uint8_t dma_req;
uint8_t bus_width;
uint8_t flags;
DW_MSHC_F_NONREMOVABLE=1
DW_MSHC_F_HS=2
```

`SIG_VERSION` is bumped by hand when `struct kw_device`, `kw_devstate`, `kw_res` or `kw_clk_ref` changes. A
`by-compatible` member is an ordinary member in this text and its table is not part of it.

#### 4.1.6 Probe order

```
edges of a device: providers named by clk / dev members and by integer members with "phandles" (fixed clocks: none),
        also those of its rows; the parent for "parent": true. A reference to itself is no edge.
ERROR if a built-in device needs a device of a loadable driver
early = closure of { stdout-path, kw,system-timer, every enabled device of class watchdog, bindings with "early" } without loadable devices
todo  = devices sorted by (loadable, not early, place in the source);  done = []
while todo: move the first device whose needs are all in done;  none: ERROR, the message lists the loop
```

A watchdog is early because a loader may have armed it, and the probes of the other devices can last longer than its time-out (bus-class 4.13; INT-03). `KW_CFG_IRQ_CORE` must then be 0 on a board with a watchdog (4.2, DT-16).

(O1) every device comes after everything it needs; (O2) the early devices are the first `KW_DT_NUM_EARLY_DEVICES`; (O3)
loadable ones are last; (O4) otherwise the order is that of the source.

#### 4.1.7 Tables

- `kw_dev_dep_end[i]` = number of edges of devices 0..i (`uint8_t`: at most 255 edges); `kw_dev_deps[]` = device numbers.
- Device objects (thin-layers): `{ &<driver>_api, cfg, data, &state, &kw_drv_<driver> }`; class `none`: NULL in the first place; a device that waits for a loadable
  driver, in RAM: `{ kw_api_none, cfg, data, &state, NULL }`.
- `kw_irq_devs[line]` (device pointers; no device: NULL; thin-layers), `kw_irq_prio[line]` for lines 0 .. `KW_DT_NUM_IRQS` - 1.
- `kw_dev_cflags[i]` only when some node has `kw,always-on;`: bit 0 for that device and everything it needs.
- `kw_devnames[]` sorted by name, `kw_devname_class[]` parallel; `kw_unbound[]` in probe order; its `data_bytes` = `data-words` x `sizeof(void *)`, 0 without `data-words` (at most 4,096 words: fits 16 bits; INT-06).
- Class of a device at run time (13:25): `kw_dev_class[i]` = `KW_CLASS_*` of `kw_devices[i]` (`KW_CLASS_NONE` for class `none`; a device that waits for a loadable
  driver has the class of its binding), and `kw_storage_class[i]` = that of `kw_storage[i]`, one byte each. Both are always written, beside the table they belong
  to; the linker drops one that nothing reads. `struct kw_partition` has no member for the class.
- Partition INDEX = `kw,index` of the node, and `struct kw_partition.index` holds the same number. Required and unique among the
  partitions of all enabled storage devices of the BOARD, checked before an image is restricted, so that every image sees one
  numbering. A number that a released ROM knows is never given to another partition: later board files and derived boards keep it (a
  node that is inherited keeps it by itself, a partition that is written again repeats it). EXP counted positions in the text: one
  more partition in a later release turned BL0's "fw-a = 3" into "bl1-b" for the new firmware (`CHK/gen/t_index.py`, DT-11).
  DEVICE = `(&kw_dev_<name>)` of the storage device, CLASS = its `KW_CLASS_*`.
- Boot slots (OP-11; boot-firmware F4): for each partition with `kw,index` n = 1 to 4, whatever its label, `KW_DT_SLOT<n>_START`, `KW_DT_SLOT<n>_COUNT` (units of the device), `KW_DT_SLOT<n>_HWPART`
  (0, 1, 2 as `_AREA`), and once `KW_DT_SLOT_UNIT` = the `partition-unit` of the binding (512 for class `mmc` and `block`, 1 for `flash`). They stand in `devicetree_generated.h` behind the
  `KW_DT_PART_*` lines; a slot that does not exist has no macros. The four on more than one storage device: `boot slots (kw,index 1 to 4) lie on two devices: "fw-a" on <path>, "fw-b" on <path>`. The numbers are
  not compared with anything here: the updater asserts them against the boot contract when it is compiled.
- Rows of a `children` member: 3.2.2. An empty row is `{ 0 }`.
- `write_if_changed()`: same bytes: do nothing (time stamp stays); else write `<path>.tmp<pid>`, `os.replace()`.

### 4.2 Driver core

State transitions. Only the thread that holds `core_busy` (the "sequence") writes a state byte.

| From | To | By | Condition and effect |
|---|---|---|---|
| UNBOUND, or FAILED without driver | STARTING | `kw_dev_init`, `kw_driver_register` | every provider READY; `dev->api` and `dev->drv` set (register); `probe()` runs, lines off (thin-layers) |
| UNBOUND | FAILED | same | a provider not READY (`KW_ENODEV`) |
| SUSPENDED | STARTING / FAILED | `kw_pm_resume`, undo in `kw_pm_suspend` | every provider READY: `resume()` runs / else `KW_ENODEV` |
| STARTING | READY | all of these | callback returned >= 0 and the lines went on |
| STARTING | FAILED | all of these | callback failed, or the controller refused a line (all lines off again; after `probe()` the core then calls `remove()`, DT-13) |
| READY | STOPPING | `kw_pm_suspend` | not always-on; `suspend()` runs, lines still on |
| STOPPING | SUSPENDED / READY | `kw_pm_suspend` | lines off / it refused, nothing changed |
| READY or FAILED, loadable driver | STOPPING | unregister, under `kw_core_lock` | ALL devices of the range READY or FAILED with `refs == 0`, no bound device outside needs one |
| STOPPING | UNBOUND | unregister | lines off, `remove()`, `api = kw_api_none`, `drv = NULL` (thin-layers) |

Invariants (I) and their users in 4.3:

- **I1** A state byte has one writer at a time: the sequence. It stores `state` and `err` without the lock, next to `flags` and
  `refs`, which other cores write under the lock: this needs byte stores that leave their neighbours alone (section 10, question 14).
- **I2** `refs` grows only while the state is READY, only under the lock.
- **I3** `drv == NULL` implies `api == kw_api_none`, `refs == 0` and all lines off (thin-layers).
- **I4** `KW_DEV_F_IRQ` clear implies: every line of the device is masked and no handler runs through `kw_irq_dispatch()`.
- **I5** While a device is READY, everything it needs is READY (also in suspend: always-on is closed under "needs").
- **I6** Lines are on only between a successful `probe` / `resume` and the end of `suspend` or the start of `remove`.

`drivers/core/kw_device.c`. References (thin-layers: there are no file calls):

```
get:    lock; READY and refs < 255 -> refs++, KW_OK;  else KW_ENODEV / KW_EBUSY; unlock          put: lock; refs--; unlock
with KW_CFG_MODULES (also when no driver is loadable: KW_CFG_DRIVER_MODULES = 0), for a module (IP-1):
get_from, put_from:  base = kw_mod_base(self);  NULL -> KW_EINVAL / nothing            self: __kwm_self, the module that contains the CALL, not the calling thread
get_from:  as get, and note { dev, base } in kw_dev_holds[8] under the core's spinlock, or use the kept entry of this pair;  full -> KW_ENOMEM
put_from:  an entry { dev, base } exists: clear it (a marked one stays until the purge) and refs--;  none: nothing changes
```

The four functions share one static body with `base` as a constant 0 in the plain pair, `always_inline` (compiled: get 56 / 56 B, put 36 / 36 B without modules; `kw_dev_get_from` 112 / 124 B, `kw_dev_put_from` 96 / 96 B, M0 / M3). `module_of()`, the compare with the image and `noinline` go.
Why not the return address: GCC ends a function with `bx r3` or `b.w kw_dev_put` on ARMv7-M when the call is its last statement, in a module and in the firmware alike (`kw_dma_release()`), and the address then names the caller's caller [compiled].

A get from firmware code is never noted, also one that a class core takes for its caller (`kw_dma_request()`, `kw_i2c_target_register()`): the firmware function that
took it gives it back. Bit 0 of `base` marks a hold whose module has set an alarm on a timer device (`drivers/timer/timer_mod.c`, bus-class 3.5).

```
kw_dev_purge(lo, hi):      every entry whose base (bit 0 apart) is in [lo, hi): drop its reference if it still has one and refs != 0, clear it;  result: their number
kw_dev_cb_purge(lo, hi):   n = kw_serial_purge(lo, hi) + kw_i2c_target_purge(lo, hi) + kw_dma_purge(lo, hi), each call inside the #if of what
                           it needs (KW_DT_CLASS_SERIAL > 0; KW_DT_CLASS_I2C > 0 && KW_CFG_I2C_TARGET; KW_DT_CLASS_DMA > 0; 13:25);
                           cancel_alarm() of the table of every device with a marked hold in the range, counted;  result: n
```

Each class purge finds its devices with `for (i = 0; i < KW_DT_NUM_DEVICES; i++) if (kw_dev_class[i] == KW_CLASS_<CLASS>)` over `kw_devices[i]`, suspended
devices included: a callback that stayed in one would be called after the resume; a device that was never probed has a zeroed class part, so nothing of it lies in the
range (13:25). The mark is set through one function of the core, declared in `drivers/core/kw_core.h` with `KW_CFG_MODULES`:

```c
/* For timer_mod.c: find the hold on dev of the module that contains the address caller (any address inside it: the callback
 * of the alarm; IP-1) and mark it: the module has set an alarm, and kw_dev_cb_purge() cancels it. KW_OK; KW_ENOENT: that module holds no
 * reference on dev, or caller lies in no module. Any context. */
int kw_dev_hold_mark(const struct kw_device *dev, const void *caller);
```

`dev->api` is written in three places, each time together with `dev->drv`: bind and a failed `probe()` in `kw_driver_register()`, and unbind. A built-in device whose
probe fails keeps its table: the code stays in the image and driver rule 6 answers `KW_ENODEV`.

Power management (`start_one` is below):

```
suspend: core_enter; for i from last to first, READY and not always-on:
             state = STOPPING; suspend() refuses -> state = READY, start_one(j, resume) for every SUSPENDED j > i ascending,
                                                    return the error
             lines off; state = SUSPENDED
resume:  core_enter; for i ascending, SUSPENDED: start_one(i, resume), count the failures
```

Loadable drivers (`dev_index(dev)` = its place in `kw_devices[]`):

```
kw_driver_register(drv, compat):
    drv or drv->probe NULL -> KW_EINVAL;  core_enter                                 (thin-layers; a driver of class none has no table: INT-14)
    active = some device of kw_unbound[] is bound to drv already
    for each row of kw_unbound[] with this compat whose device has drv == NULL:
        not table_ok(drv->api, row.api_ops) -> err = KW_EINVAL, stop                (also a table for class none)
        the device has interrupt lines and drv->isr is NULL -> err = KW_EINVAL, stop
        not deps_ready(i) -> next row                                               stays unbound: load its provider first
        row.data_bytes != 0 -> memset(dev->data, 0, row.data_bytes)                 what the last driver, or a failed probe, left (INT-06)
        dev->api = row.api_ops != 0 ? drv->api : kw_api_none; dev->drv = drv; start_one(i, probe): KW_OK -> bound++
            else dev->api = kw_api_none; dev->drv = NULL; err = the first such error        the loader frees the block next
    core_leave
    result: bound ? KW_OK : err ? err : active ? KW_EEXIST : KW_ENODEV
unbind(lo, hi):                                 "ours" = bound to a driver object that lies in [lo, hi)
    core_enter
    busy = some device bound to a driver outside the range, whatever its state, has an edge to one of ours
    lock;  for each of ours: found = 1;  state neither READY nor FAILED, or refs != 0 -> busy = 1
           found and not busy -> the state of ALL of ours = STOPPING;  unlock
    not found -> core_leave, KW_ENODEV;  busy -> core_leave, KW_EBUSY: nothing has changed
    for each of ours, last in probe order first:
        kw_core_lines_off(dev) (waits for a running handler);  remove(dev);  dev->api = kw_api_none;  dev->drv = NULL;  state = UNBOUND
    core_leave;  KW_OK
kw_driver_unregister(drv)            = unbind(drv, drv + 1 byte);  NULL -> KW_EINVAL
kw_driver_unregister_range(lo, hi)   = unbind(lo, hi), KW_ENODEV -> KW_OK
```

The sequence flag, start of a device and boot as code (the rest are one-liners over 3.7.2, complete in REV):

```c
#if KW_DT_NUM_DEVICES > 0
/* One boot / register / unregister / suspend / resume sequence at a time.
 * Its holder is the only writer of every state byte. */
static uint8_t core_busy;

/* state and err have one writer, the sequence, and are stored without the lock; flags and refs
 * of the same word are written under kw_core_lock by any core. Like all C code for several
 * cores this needs byte stores that leave their neighbours alone (design, section 10, 14). */
static void st_set(const struct kw_device *dev, uint32_t state, int err)
{
    dev->state->state = (uint8_t)state;
    dev->state->err = (int8_t)err;
}

static int core_enter(void)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int busy = core_busy;

    if (!busy)                      /* a loser must not touch the flag: the holder clears it without the lock */
        core_busy = 1;
    kw_spin_unlock(&kw_core_lock, key);
    return busy ? KW_EBUSY : KW_OK;
}

static void core_leave(void)
{
    kw_smp_mb();                    /* the next sequence sees everything this one has written */
    core_busy = 0;                  /* a single byte store; core_enter() reads it under the lock */
}

/* ---- probe and resume ------------------------------------------------------- */
static int deps_ready(uint32_t i)
{
#if KW_DT_NUM_DEPS > 0
    uint32_t k = i ? kw_dev_dep_end[i - 1u] : 0u;

    for (; k < kw_dev_dep_end[i]; k++)
        if (kw_devices[kw_dev_deps[k]]->state->state != KW_DEV_READY)
            return 0;
#else
    (void)i;
#endif
    return 1;
}

/* Run probe() or resume() of device i and switch its interrupt lines on.
 * Returns KW_OK, or the error: the device is then KW_DEV_FAILED and its
 * lines are off (they are off whenever this function is entered). */
static int start_one(uint32_t i, int (*fn)(const struct kw_device *dev))
{
    const struct kw_device *dev = kw_devices[i];
    uint32_t was = dev->state->state;
    int r = KW_ENODEV;              /* something it needs is not ready */

    if (deps_ready(i)) {
        st_set(dev, KW_DEV_STARTING, 0);
        r = fn != NULL ? fn(dev) : KW_OK;
        if (r >= 0) {
            r = kw_core_lines_on(dev);
            if (r >= 0) {
                st_set(dev, KW_DEV_READY, 0);
                return KW_OK;
            }
            /* The controller refused a line after probe() had succeeded: nobody else would stop
             * what probe() started. (After resume() the device stays bound: remove() follows at
             * unregister, as after a failed resume().) */
            if (was != KW_DEV_SUSPENDED && dev->drv->remove != NULL)
                dev->drv->remove(dev);
        }
    }
    st_set(dev, KW_DEV_FAILED, r);
    return r;
}

int kw_dev_init(uint32_t phase)
{
    uint32_t i = phase ? KW_DT_NUM_EARLY_DEVICES : 0u;
    uint32_t end = phase ? KW_DT_NUM_DEVICES : KW_DT_NUM_EARLY_DEVICES;
    int failed = 0;
    int r = core_enter();

    if (r < 0)
        return r;
    for (; i < end; i++) {
        const struct kw_device *dev = kw_devices[i];
        const struct kw_driver *drv = dev->drv;

        if (drv == NULL || dev->state->state != KW_DEV_UNBOUND)
            continue;               /* waits for a loadable driver */
        r = start_one(i, drv->probe);
        if (r < 0 && r != KW_ENODEV)
            failed++;
    }
    core_leave();
    return failed;
}
```

`table_ok(table, n)`: n = 0 (class none): 1 if `table` is NULL (INT-14); else 1 if `table` and its first n words, function pointers, are not NULL; it reads the table as an array
of `void (*)(void)`, which holds on every supported CPU and the host. (thin-layers: `kw_dev_init()` has no `init()` of a driver any more.)

`kw_api_none` (thin-layers; only with `KW_DT_NUM_UNBOUND > 0`):

```c
#if KW_DT_NUM_UNBOUND > 0
/* Called through pointers of other types: outside ISO C, exact on the Arm and RISC-V calling
 * conventions (arguments ignored, result in the first register). */
static int api_none(void) { return KW_ENODEV; }
#define NONE4 (const void *)api_none, (const void *)api_none, (const void *)api_none, (const void *)api_none
const void *const kw_api_none[KW_API_NONE_OPS] = { NONE4, NONE4, NONE4, NONE4 };
#endif
```

`drivers/core/kw_irq.c`. `irq_lines(dev, what)` walks `kw_irq_devs[]` (compares pointers; thin-layers) and calls `kw_arch_irq_disable(line)` (0),
`kw_arch_irq_enable(line, kw_irq_prio[line])` (1) or `kw_arch_irq_sync(line)` (2) for every line of the device; it returns the
number of lines or the first error of an enable. `irq_flag(dev, on)` sets or clears `KW_DEV_F_IRQ` under `kw_core_lock`.

```c
void kw_core_lines_off(const struct kw_device *dev)
{
    if (!(dev->state->flags & KW_DEV_F_IRQ))
        return;
    (void)irq_lines(dev, 0u);
    (void)irq_lines(dev, 2u);
    irq_flag(dev, 0u);
}

int kw_core_lines_on(const struct kw_device *dev)
{
    int n;

    irq_flag(dev, KW_DEV_F_IRQ);    /* first: while the flag is clear a wait polls the handler itself */
    n = irq_lines(dev, 1u);
    if (n > 0)
        return KW_OK;
    kw_core_lines_off(dev);         /* the device has no line, or one was refused */
    return n;
}
#endif

#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
/* Per line: consecutive interrupts whose handler found nothing to do.
 * Only the one core that takes device interrupts touches these. */
static uint8_t idle_count[KW_DT_NUM_IRQS];
#endif

void kw_irq_dispatch(uint32_t line)
{
#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
    if (line < KW_DT_NUM_IRQS) {
        const struct kw_device *dev = kw_irq_devs[line];            /* (thin-layers) */

        if (dev != NULL) {          /* a line is on only between a successful probe and the unbind: drv and isr are set */
            if (dev->drv->isr(dev) != 0) {
                idle_count[line] = 0;
                return;
            }
            if (++idle_count[line] < KW_IRQ_IDLE_LIMIT)
                return;             /* once in a while is normal: the cause was served before */
            idle_count[line] = 0;
        }
    }
#endif
#if KW_DT_NUM_HW_IRQS > 0
    if (kw_soc_irq(line) != 0)      /* hardware without a driver ("driver": null) that has a line */
        return;
#endif
    kw_irq_spurious++;
    kw_irq_spurious_line = (uint16_t)line;
    kw_arch_irq_disable(line);      /* a line nobody serves must not fire for ever */
}
```

`kw_irq.c` also owns the ONE rule for the handler stack (INT-04; the test on 640 B leaves `drivers/timer/timer_sys.c`):

```c
#if defined(__arm__) && !KW_CFG_SIM_BUS         /* RISC-V: handlers do not nest (arch-locks 4.9); the host has other stacks */
#ifdef KW_DT_SYSTEM_TIMER
#define KW_IRQ_STACK_BASE 640u                  /* bus-class 4.11, R-AL-4 */
#else
#define KW_IRQ_STACK_BASE 512u                  /* arch-locks D14: 232 for the kernel, 184 for one level of device lines, frames */
#endif
#define KW_IRQ_STACK_LEVEL (KW_CFG_FPU ? 288u : 216u)   /* 184 B + the exception frame, 32 B or 104 B */
#if KW_CFG_HANDLER_STACK_SIZE < KW_IRQ_STACK_BASE + KW_IRQ_STACK_LEVEL * (KW_DT_IRQ_DEV_LEVELS > 1 ? KW_DT_IRQ_DEV_LEVELS - 1 : 0)
#error "handler stack: 512 B (640 with kw,system-timer) hold one priority level of device lines; every further level needs 216 B (288 with the FPU): give the lines one priority or raise KW_CFG_HANDLER_STACK_SIZE"
#endif
#endif
```

Why: a line of another priority preempts, so a handler of each level can stand on the stack at the same time with its 184 B. With the two levels that the reference SoC had (eMMC and DMA above the others) kernel, serial handler and
SDHCI handler added up to 560 B on 512. All its device lines have priority 2 now; no design needs two levels (a late eMMC handler stops the card clock: emmc D4). A chip or board that wants several states the larger stack in its options.

`kw_core.h` declares `kw_core_lock`, `kw_core_lines_on()`, `kw_core_lines_off()` for these two files only, and `kw_dev_hold_mark()` (4.2; 13:25) for `drivers/timer/timer_mod.c`. `kw_device.c` also has

```c
#if KW_CFG_IRQ_CORE != 0 && KW_DT_NUM_EARLY_DEVICES > 0
#error "KW_CFG_IRQ_CORE != 0: early devices are probed on the boot core, core 0, before another core runs, and their interrupt lines cannot be enabled on a core that is not running: use KW_CFG_IRQ_CORE=0 or have no early device"
#endif
```

(DT-16: the cross-call that enables a line on another core fails while that core is not online, and every early device with an
interrupt would be `KW_DEV_FAILED`; not in REV, whose stand-in configuration has no `KW_CFG_IRQ_CORE`.)

### 4.3 Why it is correct: the races

Setting: several cores, threads and handlers, a loadable driver whose code disappears after unregister returned `KW_OK`.

- **R1 Two sequences at once.** `core_enter()` tests and sets `core_busy` under the lock; the loser gets `KW_EBUSY` and has
  changed nothing, not even the flag: the holder clears it without the lock, so a store by a loser could survive it. The
  barrier in `core_leave()` makes the next sequence see every state byte. Hence I1.
- **R2 Reference against unregister.** `kw_dev_get()` tests READY and increments in one critical section; unregister tests
  `refs == 0` of all its devices and stores STOPPING in one critical section of the same lock. Either the reference came
  first (`KW_EBUSY`, nothing changed) or STOPPING did (`KW_ENODEV`). So while a reference is held,
  `dev->api`, `dev->drv` and all they point to are valid, and class calls use them without a lock (thin-layers).
- **R3 Call in flight against unregister** (thin-layers). A class with a core lock (serial, i2c, spi, spmi, mmc, dma): the core enters the driver only under its lock and
  after the state test under that lock; unbind stores STOPPING, then `remove()` takes the same lock (rule 6), so nobody is inside and nobody can enter: nothing
  per call, nothing for the user to do. A one-jump class (clock, timer, watchdog, flash, block): a consumer of a module-driven device holds `kw_dev_get()` from before
  its first call to after its last; consumers named in the devicetree are covered by R4. The partition layer holds no reference: a storage device with partitions always has a built-in driver (4.1.3; INT-09). The reference of a module that dies or forgets it is dropped by `kw_dev_purge()`.
  An unload has no priority over users: while references overlap without a gap every attempt returns `KW_EBUSY` (three
  threads that used a device without pauses kept its driver loaded for all of their 3,000 uses [M]). Who unloads stops the
  users first.
- **R4 Provider removed under its consumer** (OPEN POINT 2). Unregister refuses when a device bound to a driver outside the range needs
  one of its devices, also a FAILED one, because its `remove()` may still call the provider. No lock needed: binding
  changes only inside a sequence. Consumer and provider in one range: the consumer goes first.
- **R5 Handler against removal.** STOPPING, every line masked, `kw_arch_irq_sync()` on each, flag cleared, `remove()`,
  `api = kw_api_none`, `drv = NULL`. `kw_irq_dispatch()` reads `dev->drv` only inside an invocation for an enabled line, and therefore without a NULL test (thin-layers). On register, `api` and `drv` are
  stored before `probe()` and the lines go on after it.
- **R6 Operation in flight against suspend or remove.** The state changes before the callback runs. The callback takes the
  device lock and so waits for the operation that holds it (lines are still on in `suspend`); an operation that gets the
  lock later sees a state other than READY (rule 6). A driver without a lock has no operation that could be in flight across the
  callback; a driver with one must have both callbacks, or its last look would read a device whose clock is already off (DT-17).
- **R7 Reference against suspend.** A reference taken just before is handled as R6; a reference to a suspended
  device is legal, the device works again after resume, and it can be given back at any time (thin-layers).
- **R8 Handler on two cores.** A wait calls the handler from a thread only (a) before the scheduler runs, (b) with
  `KW_DEV_F_IRQ` clear (I4), (c) for the last look after a time-out. In (c) the look masks its own core only: the spinlock of
  rule 5 puts the two runs one after the other.
- **R9 Idle counters.** One byte per line, touched only by the dispatch of that line on the one core that takes device
  interrupts; a more urgent line that interrupts the dispatch touches another byte. A storming line is therefore masked after 100
  empty runs whatever the other lines do. With the one shared counter of EXP any other device that found work once per 99 runs
  kept the storm alive for ever, and a UART at 115200 baud does that (`CHK/idle`, DT-06).
- **R10 Boot.** Phase 0 runs on the boot core before any other core: uncontended. Phase 1 is an ordinary sequence.
- **R11 Lines against states.** Only the sequence switches lines, so no thread can re-enable a line of a device that is
  being suspended or removed.
- **R12 Wake-up against the end of the waiting thread** (DT-04). `kw_drv_wake()` stores `done = 1`, notifies the thread and, with
  several cores, then stores `done = 2`; `kw_drv_wait()` does not return `KW_OK` while `done == 1`. The handler has therefore
  finished with the thread's control block before the thread can go on, end and be freed (the thread of a user program lives in the
  heap block of its module). Without the end mark the address sanitizer showed the use after free (`CHK/wake/uaf.c`).
- **R13 Completion of an abandoned operation** (DT-03). The handler holds the driver's spinlock from before it reads the cause until
  after the wake-up; the thread stops the operation and clears the cause under the same lock (rules 5 and 7). So a handler that has
  read the cause has also finished its wake-up before the clean-up starts, and a handler that starts after the clean-up finds no
  cause: no `kw_drv_wake()` of the old operation can follow the `kw_drv_wait_prepare()` of the next. Without the lock: operation 1
  `KW_ETIMEOUT`, operation 2 `KW_OK` after 0 us with the busy bit still set (`CHK/wake/stale.c`).

Not made safe by the core: driver state against its own handler (rule 5); class calls on a module's device without a
reference (R3); an application that suspends in the middle of its own transactions (`KW_ENODEV`).

### 4.4 Polling and waiting (`drivers/core/kw_drv_wait.c`)

`kw_reg_poll<n>()`: `while ((read(addr) & mask) != value) { if (timeout_us-- == 0) return KW_ETIMEOUT; kw_drv_udelay(1); }
return KW_OK;`. FIFO helpers: one access per element, `buf` byte by byte, 32-bit words little endian. Waits:

```c
/* One look at the hardware by the driver's own interrupt handler. With the
 * driver model the real handler must not interrupt this call. */
static void service_once(const struct kw_device *dev, int (*service)(const struct kw_device *dev))
{
#if KW_CFG_DRIVER_MODEL
    uint32_t key = kw_irq_lock();

    (void)service(dev);
    kw_irq_unlock(key);
#else
    (void)service(dev);
#endif
}

static int wait_poll(struct kw_drv_wait *w, const struct kw_device *dev,
                     int (*service)(const struct kw_device *dev), uint32_t timeout_us)
{
    for (;;) {
        service_once(dev, service);
        if (w->done)
            return KW_OK;
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
}

#if KW_CFG_DRIVER_MODEL
uint32_t kw_drv_irq_missed;

void kw_drv_wait_prepare(struct kw_drv_wait *w, const struct kw_device *dev)
{
    w->done = 0;
    /* Block only where an interrupt can wake a thread: THIS core schedules (a thread never runs
     * on another kind of core), the caller is no handler, the lines of the device are on. */
    w->waiter = (((kw_cores_online() >> kw_core_id()) & 1u) != 0u && !kw_is_in_isr() &&
                 (dev->state->flags & KW_DEV_F_IRQ)) ? kw_thread_self() : NULL;
    kw_smp_mb();                    /* both stores are visible before the hardware is started */
}

int kw_drv_wait(struct kw_drv_wait *w, const struct kw_device *dev,
                int (*service)(const struct kw_device *dev), uint32_t timeout_us)
{
    kw_tick_t now, end;
    uint32_t bits;
    int r = KW_OK;

    if (w->waiter == NULL)
        return wait_poll(w, dev, service, timeout_us);
    /* Whole ticks, plus one for the rest and one for the tick that is already running. */
    end = kw_tick_get() + timeout_us / (1000000u / KW_CFG_TICK_HZ) + 2u;
    while (!w->done && r != KW_EISR && (now = kw_tick_get()) < end)
        r = kw_thread_notify_wait(KW_NOTIFY_DRV, (uint32_t)(end - now), &bits);
    w->waiter = NULL;               /* a late interrupt wakes nobody */
    if (!w->done) {
        if (r == KW_EISR)
            return r;               /* the caller may not block, and time may stand still for it */
        /* Time is up. Look at the hardware once more: if it has finished after
         * all, the interrupt did not arrive (wrong line number, line masked). */
        service_once(dev, service);
        if (!w->done)
            return KW_ETIMEOUT;
        kw_drv_irq_missed++;
    }
#if KW_CFG_NUM_CORES > 1
    while (w->done == 1u) {         /* a handler on the interrupt core is still inside kw_drv_wake() */
    }                               /* and uses this thread's control block: do not return before it */
#endif
    return KW_OK;
}

void kw_drv_wake(struct kw_drv_wait *w)
{
    kw_thread_t *t;

    w->done = 1;
    t = w->waiter;
    if (t != NULL)
        (void)kw_thread_notify(t, KW_NOTIFY_DRV);
#if KW_CFG_NUM_CORES > 1
    kw_smp_mb();
    w->done = 2;                    /* the waiting thread is not touched any more: it may go */
#endif
}
```
```c
#else   /* kernel-less: prepare = "done = 0", wake = "done = 1", wait = wait_poll() */
```

- **No early time-out.** N delays of at least 1 us lie between the first and the last read, and the last read comes after
  the last delay. The blocking wait runs `timeout_us / tick + 2` ticks: remainder and running tick are rounded up.
- **No lost wake-up.** `done = 0` and the waiter are visible before the hardware is started. The handler sets `done`, then
  notifies; the notification is sticky, so one that arrives between the test and the call ends the call at once. A stale
  notification costs one extra turn.
- **No stale completion.** `prepare` clears `done`; rules 5 and 7 keep the wake-up of an abandoned operation away from the next one
  (R13).
- **Lost interrupt** (wrong line number, masked line): the last look completes the operation, `kw_drv_irq_missed` counts it.
- **`KW_EISR`** (caller masked, spinlock held) comes at once instead of waiting for ticks that may never come.
- **The handler and the end of the thread**: R12. With one core a handler runs to its end before the thread goes on, and the
  end mark is not compiled (22 / 24 B less).
- **Boot context is a property of the calling core.** A caller may block only if the bit of its own core is set in
  `kw_cores_online()`. The boot core starts the secondary cores before it schedules itself and keeps polling until its
  `kw_kernel_start()`. EXP tested `kw_cores_online() != 0`: with one secondary core online a driver call of the boot core blocked
  the idle thread of a core that did not schedule yet (`CHK/boot`, DT-08). A thread only ever runs on a core that schedules, so a
  migration between the two calls changes nothing. Cost: 10 B. From step F4 on no core schedules before the boot core is online
  (`shared.md` 10 rule 3), so the state of DT-08 does not arise on the final kernel; the test of the own core stays (amended 2026-12-24, cross-area).
- On Cortex-M0 the tick conversion uses `__aeabi_uidiv` (in every kernel image); kernel-less code does not have it.

### 4.5 Interrupt dispatch and idle guard

Architecture entry -> `kw_irq_dispatch(line)` -> `kw_irq_devs[line]` -> `dev->drv->isr(dev)` (thin-layers: three dependent loads and one jump, 39 cycles instead of 47 on Cortex-M0). A handler
that returns 0 once in a while is normal (its cause was served by polling, the controller remembered the line); the 100th
in a row on the same line masks that line and counts it, and so does at once a line without a device. The count is
kept per line (R9). A handler that finds work every time while the cause never goes away is not detected: nothing on a chip tells it
from a fast device. The simulated bus reports it; on hardware the watchdog ends it.

Lines of hardware without a driver (`"driver": null` nodes other than `ipi`: a SoC alarm, a hook of the SoC code) have no device. On
a board that has such lines (`KW_DT_NUM_HW_IRQS > 0`) the dispatch asks `kw_soc_irq(line)` before it masks a line that nobody served;
the SoC code enables these lines itself. Cost: 12 B on such a board, 0 B on every other, and a link error instead of a dead line when
the SoC has no hook [M]. In EXP such a line was masked at its first interrupt (DT-15).

### 4.6 Simulated bus (`arch/sim/kw_sim_bus.c`, 595 lines)

One host mutex guards all state and is held while a model callback runs; hooks, watcher and the platform's interrupt poll
run after the access without it.

```
kw_sim_bus_read(addr, width):                               (write alike)
    lock
    bad width or alignment, no region that holds addr .. addr + width - 1   -> violation, all ones
    value = region.read(model, addr - base, width), cut to width;  n = ++access count;  ring of the last 64
    unlock;  watcher();  hook if kw_sim_at_access() asked for n (one shot);  irq poll;  return value
```

- **Lines** (64): level (model), latch (`kw_sim_irq_raise`), enable. `kw_sim_irq_next()` returns the lowest enabled line
  with level or latch, clears the latch, remembers the line as "running" until it is called again. 1,000 returns of one
  line without its level going low and without a new `kw_sim_irq_raise()` of that line in between (amended 2026-12-24, cross-area): violation
  "interrupt storm", line disabled. `kw_arch_irq_sync(line)` waits while
  `line` is "running". `kw_arch_irq_enable()`: `KW_EINVAL` from 64 on, then irq poll.
- **Time**: 64-bit microseconds. `kw_sim_time_advance(us)`: lock, add, `tick()` of every model in map order, unlock, irq
  poll. `kw_arch_busy_wait(us)` is that call. Nothing sleeps on the host.
- **DMA**: 16 slots, bus address = 0x80000000 + slot x 16 MiB + (pointer & 0xFFF), slots used in turn. `kw_dma_map()`:
  misaligned or empty -> `KW_EINVAL` without a violation (an ordinary answer: the driver uses its bounce buffer); overlap
  with a live mapping, bad direction, more than 16 MiB - 4 KiB -> violation; copy the buffer into a shadow; fill it with
  0xDD if the device may write. `unmap` must repeat all arguments; copies the shadow back if the device may write.
  `sync_for_device`: CPU part -> shadow (to device), 0xDD (from device); `sync_for_cpu`: shadow -> CPU part (from device).
  Device accesses check slot, range and direction and use the shadow.
- **Bus masters**: `master_read / write` are legal only while `tick()` of a model runs and not from inside such an access.
  Addresses in the DMA window go through the mapping checks, others to the region of ANOTHER model. They do not count as
  CPU accesses, so fault sweeps keep their positions. A model therefore starts a transfer in `write()` by noting it and
  moves data in `tick()`.
- **Request lines**: 64 levels, set by the peripheral model, read by the DMA controller model.

### 4.7 DMA mapping with a data cache (`drivers/core/kw_dma_map.c`)

```
sync_for_device: kw_barrier(); if (dir & TO_DEVICE) clean(bus, len); if (dir & FROM_DEVICE) invalidate(bus, len); kw_arch_mb()
sync_for_cpu:    kw_arch_mb(); if (dir & FROM_DEVICE) invalidate(bus, len); kw_barrier()
map = alignment test, *bus = pointer, sync_for_device;      unmap = sync_for_cpu
```

`clean` / `invalidate` = `kw_arch_dcache_clean / _invalidate`. Before the
device reads, dirty lines must be written; before it writes, no dirty line may overlap the buffer (a later eviction would
overwrite its data); after it wrote, the CPU must not see a cached copy. Whole lines only, hence the alignment rule.

### 4.8 Models under `kwemu` (`tests/emu/kwsim.py`, 187 lines)

`attach()` reads `<name>_model_desc` from the shared library, allocates `size` bytes, calls `init(model, &env, &cfg)` and maps
a register block whose accesses call `ops.read / write`. Time = cycles of core 0 / `cycles_per_us`; device memory = machine
memory at the bus address. `kwemu` has pending bits, not levels: after every access and tick each line whose level is high
is pended again. `run()` lets the models tick every 256 instructions, so a line can rise while the program waits.

### 4.9 Register file of a model (`tests/models/kw_regfile.c`, 111 lines)

```
read(off, width):   DEAD -> all ones.  no register at off, other width -> violation, all ones
                    v = stored & ~wo;  FROZEN -> v;  on_read may change v;  stored &= ~rc;  return v
write(off, width, val):  DEAD, FROZEN -> nothing.  no register, other width, no writable bit -> violation
                    a 1 outside rw | w1c | wo | ign -> violation, the write still happens
                    stored = ((old & ~rw) | (val & rw)) & ~(val & w1c);  on_write(off, old, val)
```

## 5. Configuration

Blocks for `include/kw/kw_config.h`, under the banner of this area and after the block of the architecture area:

```c
/* ==== dt-driver-model ==== */
/* @kwopt KW_CFG_DRIVER_MODEL bool
 * 1: driver objects, device states and tables, kw_dev_*, kw_irq_dispatch(). 0: image without a
 * kernel (boot loader): a device is its configuration and data. Pinned to 0 by the kinds bl0, bl1. */
#ifndef KW_CFG_DRIVER_MODEL
#define KW_CFG_DRIVER_MODEL 1
#endif

/* @kwopt KW_CFG_DRIVER_MODULES bool
 * kw_driver_register() and friends: drivers that arrive in a loadable module. Must be 1 in every image whose
 * devicetree has a device that waits for one (DT_MODULES; #error in drivers/core/kw_device.c). */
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
 * arch/sim. Pinned to 1 by the kind host. */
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

#if KW_CFG_DRIVER_MODULES && !KW_CFG_DRIVER_MODEL
#error "KW_CFG_DRIVER_MODULES=1: loadable drivers need the driver model: set KW_CFG_DRIVER_MODEL=1 or KW_CFG_DRIVER_MODULES=0"
#endif
#if KW_CFG_DMA_CACHE_LINE < 4 || (KW_CFG_DMA_CACHE_LINE & (KW_CFG_DMA_CACHE_LINE - 1)) != 0
#error "KW_CFG_DMA_CACHE_LINE: must be a power of two, at least 4"
#endif
#if KW_CFG_DMA_CACHE_LINE > 4 && KW_CFG_NUM_CORES > 1 && !KW_CFG_SIM_BUS
#error "KW_CFG_DMA_CACHE_LINE > 4 with several cores: every core has its own data cache and nothing keeps them coherent: switch the data cache off (KW_CFG_ARM_DCACHE=0)"
#endif
```

| Option | Pinned by | Cost when on / off |
|---|---|---|
| `KW_CFG_DRIVER_MODEL` | `bl0`, `bl1`: 0 | on: core about 1,010 B (was 1,314 / 1,306 with file calls [E], thin-layers), waits 270 / 244 B (292 / 268 B with several cores), 24 B per driver, 25 B + configuration per device, 11 B + 5 B per line + 4 B bss. off: 8 B per device, 0 B of core |
| `KW_CFG_DRIVER_MODULES` | - | default 0 (additional features are off, order of the owner; before the integration review: 1 whenever `KW_CFG_MODULES`). on: +672 / +668 B (+44 for INT-06 and INT-14 [M]), only what is referenced is linked; per waiting device 20 B data, 20 B load image, 12 B rodata, 4 B bss + its data words, and 72 B once for `kw_api_none` (thin-layers; INT-13); the registration functions of all classes and, with `EXPORTS ALL`, the names of the groups `<class>_drv`, about 400 B [E]. With `KW_CFG_MODULES`, whatever this option is: about 220 B and 64 B of RAM for the holds [E]. off: `kw_driver_unregister_range()` is an empty inline |
| `KW_CFG_DRIVER_DEBUG` | driver test sets: 1 | on: 8 B RAM, 36 B once, up to 4 B per call site. off: 0 |
| `KW_CFG_SIM_BUS` | `host`: 1 | host only |
| `KW_CFG_DMA_CACHE_LINE` | - (default: OPEN POINT 8) | 4: inline, 36 / 30 B per map. 32 (M7): 86 B once + the cache functions; buffers padded to 32 B |

`KW_CFG_IRQ_CORE` belongs to the architecture block; it must be 0, the boot core, on a board with early devices (`#error` in
`kw_device.c`, 4.2, DT-16). `KW_CFG_ARM_CACHE` and `KW_CFG_ARM_DCACHE` are options of the architecture block as well: they must exist,
with default 0, in the commit that adds the block above, because an undefined name in `#if` is an error (`-Wundef`; section 9).
`KW_IRQ_IDLE_LIMIT` (100) is a constant of `kw/device.h`.

CMake variables read: `KW_EXTRA_BINDINGS`, `KW_CPU_COMPATIBLE` (3.6). Per set, through `kw_add_objects()`: `DTS`,
`DT_OVERLAYS`, `DT_MODULES`, `DT_ROOTS`. The generator takes no option value.

`kw_device.c` is compiled at `-Os` like every file (thin-layers.md 8): the rule "`-O2`" of `shared.md` 21 rested on the checks of the file calls and is void.

## 6. Test plan

"passes" = exists in REV and passes there; to be ported and registered. "new" = to be written; a CHK program named with it is the
starting point. Every test program ends with the line `"%d cores, %d checks, %d failures\n"` that `scripts/kwtest.py` reads
(tree-build); the programs of REV print the last two numbers only. CTest names after `shared.md` 18:
`drivers_core.c01`, `drivers_core_line32.c01`, `drivers_boot.c01`, `drivers_empty.c01`, `drivers_race.c02`,
`drivers_kernel.c01 / .c02 / .c04`, label `area-<name>`, through `scripts/kwtest.py`; tool and emulator tests have labels
`tool`, `emu`. New `CHECK` rows go into the static inventory. Skeleton of every later driver test: model, overlay,
life cycle, both sweeps of 6.2, a caller's buffer at an odd address, `kw_sim_violations == 0`, `kw_sim_dma_live() == 0`;
DMA drivers also with `KW_CFG_DMA_CACHE_LINE=32`.

### 6.1 Generator and lint (Python `unittest`, label `tool`)

| Test | Cases | Expected |
|---|---|---|
| `test_kwdt_parse.py` (passes, 9) | values, 22 expression results of dtc's arithmetic, merge and delete, line markers, standard properties, no input file; 41 rejected inputs. New: the five cases of DT-02 (reference deleted with its property, reference overridden, node deleted after its alias and `/chosen` entries were removed), a label deleted and written again, input that is not UTF-8, a file that includes itself | exact values; exact messages |
| `test_kwdt_model.py` (passes, 17) | 51 board and image mistakes, 21 binding mistakes; closure and init functions per root; two drivers of one class; order and phases; always-on closure; facts with and without a board; partition INDEX in firmware, BL0 and with an overlay that deletes and adds; rows and arrays; id vectors `id32(b"") = 0x42c4b0e3`, `id32(b"abc") = 0xbf1678ba`; id changes with member order, member type, row member type; no padding; determinism; writer keeps the time stamp. New: every message added by the review (3.1); `kw,index` missing, twice, kept by a derived board; `by-compatible`; empty rows with and without a `const` member; a device shared by two roots; a line of hardware without a driver; levels of the four controllers; alignment of reserved data. New (thin-layers): the declaration of `<driver>_api` in `kw/dtcfg/<driver>.h`, none and NULL for a driver of class `none`; the five members of a device object, built in and waiting; `kw_irq_devs[]`. New (INT): a watchdog and its clock are early, a loadable one is not, a derived board without one has two early devices again; `KW_DT_IRQ_DEV_LEVELS` for one level, two levels, two levels of which one is the system timer only, hardware without a driver, no line, no board; partitions on a storage device of a loadable driver are refused, on the same device with a built-in driver accepted; `data_bytes` with and without `data-words` | exact messages and results |
| `test_kwdt_lint.py` (passes, 3) | one bad file per rule of 6.5, a clean one, the example drivers | finding with file, line, rule |
| `test_kwdt_golden.py` (new) | `ref_m3` firmware (`--modules xspmi`) and BL0 | byte-identical to the pinned files, which were compared once with 3.4 / 3.5; a deliberate change regenerates them in the same commit |
| `dt.check.<board>` (new) | `kwdtgen.py check` for every `boards/*/board.dts` | exit 0 |
| `dt.compile.<board>.<image>` | `devicetree_generated.c` with all warnings as errors, per board CPU and host | compiles (passes for ref_m3 on M0, M3, M4, M7) |
| `dt.derived` (new; `REV/derive.sh` is the start) | `kwref_arm_s` with `ref_m3_s`; `kwref_arm_r1` with the board file of `ref_m3`; a root in a temporary directory with a SoC, a board, a binding and a driver of its own: check, firmware and BL0, compile | the results of 3.17; the outside driver is in the source list with an absolute path; adding the root changes no file of the tree |
| CMake step | no change; binding touched; one property changed; misspelt property in board and overlay | 0 objects; reconfigure, 0 objects; 1 object; configuration stops with the tool's line (passes). New: a set without a board file after the firmware set sees no variable of it (DT-19) |

### 6.2 Core and rules on the kernel stand-in (`test_drv_core.c`, one host thread, virtual time; passes: 4,731 checks)

Devicetree `drvtest.overlay.dts`: three instances of the synthetic device, two hardware-less consumers, a table device,
four devices of loadable drivers, a bus master without a driver; written in an order that forces reordering.

| Case | Expected |
|---|---|
| boot context | only the early device probed; a class call polls and ends after 300..399 us; no handler dispatched |
| second instance answers with a wrong ID | it and its consumer FAILED / `KW_ENODEV`, consumer not probed, `kw_dev_init(1) == 0`; a second call changes nothing |
| errors at boot | `probe()` error other than `KW_ENODEV`: counted, the others go on |
| reference refused (thin-layers) | device not ready `KW_ENODEV`, 256th reference `KW_EBUSY`: `refs` unchanged |
| names | wrong class, prefix, longer name: NULL; count of references back to 0 |
| `kw_api_none` (new, thin-layers) | a class call on a device that waits for a driver: `KW_ENODEV`; the same after a failed `probe()` of a loadable driver and after its unregister; `api` and `drv` change together |
| holds of modules (new, thin-layers; with `KW_CFG_DRIVER_MODULES` 0 and 1, `kw_mod_base()` of the stand-in) | get in a module's thread and put in the loader's thread; get in a handler; a put without a hold changes nothing; the ninth hold: `KW_ENOMEM`; a module that ends with a reference: `kw_dev_purge()` gives it back and returns 1; a get by firmware code is not noted |
| `kw_dev_cb_purge()`, `kw_dev_hold_mark()` (new, thin-layers, 13:25) | a callback and a marked alarm in the range are cancelled and counted; one outside stays; a mark without a hold, and with a callback in the firmware image: `KW_ENOENT`; a purge of a hold on a device with `refs == 0` leaves 0 (IP-1) |
| `kw_dev_class[]`, `kw_storage_class[]` (new, 13:25) | equal the class numbers of the bindings for every device and storage device, one that waits for a driver included |
| blocking call; time-out; line masked behind the driver | one handler run, one tick; not early, nothing arrives later; success after the time-out, `kw_drv_irq_missed == 1` |
| DMA | odd address: `KW_EINVAL`, no violation; 0xDD before unmap; the device sees the content of map time; wrong direction, use after unmap, double unmap: one violation each |
| buffer that stays mapped | change invisible without `sync_for_device`, visible with it; misaligned part, wrong direction, too long: one violation each |
| bus master | memory to memory, one word per tick; memory to an 8-word FIFO stops at the request line and goes on when the CPU reads; unmapped address, own register, wrong direction, nested access, access outside `tick()`: violation, value 0 |
| latched line | raising runs nothing; delivered once at the next unmask |
| bus and register file checks | misaligned, past the end, unmapped, read-only register, wrong width, reserved bit |
| zeroed data (new, INT-06) | bind, the driver fills all of its data and takes its spinlock in it, unregister, bind again, and a `probe()` that fails after it wrote: every `probe()` sees zeros; a built-in device keeps its data over suspend and resume |
| driver of class none (new, INT-14) | a module without a table binds and its device shows `api == kw_api_none`; one with a table: `KW_EINVAL` without `probe()` |
| get and put, each as the last statement of a module function (new, IP-1; it replaces the row of INT-05), called through a trampoline of the test that lies in no module; `__kwm_self` of each test module lies inside its block (the stand-in loader puts it there) | get in a function that the loader calls, put in a thread of the module: `refs` 0 and no hold left; the same with `self` outside every module: `KW_EINVAL`, nothing changes |
| a firmware function that ends in `kw_dev_put()` for a module that called it (new, IP-1; pattern of `kw_dma_release()`) | the reference that the firmware took is given back; a hold of the module on the same device stays |
| register at the door | no `probe`, no table for a device of a class, a mandatory class operation NULL, a device with lines and no `isr`: `KW_EINVAL` without `probe()`; unknown id, provider not ready `KW_ENODEV`; probe error returned (thin-layers) |
| bind, busy rules, unbind | twice: `KW_EEXIST`; referenced / needed: `KW_EBUSY`; a missing second device is picked up later |
| range | nothing bound: `KW_OK`; one device referenced: `KW_EBUSY` and all three devices still work; provider alone: `KW_EBUSY`; both drivers: consumer first; then `kw_driver_unregister()` gives `KW_ENODEV` |
| idle guard, foreign lines | 100 empty runs mask the line; line without device, without driver, beyond the table: counted. New (`CHK/idle/t.c`): the line is also masked after 100 empty runs while another line finds work after every 50 or every 99 of them |
| refused line (new, `CHK/misc/norem.c`) | device of a loadable driver on line 70 of the 64-line controller: register returns the error, `remove()` ran once, nothing that `probe()` started is left |
| line of hardware without a driver (the bus master of the test board) | `kw_soc_irq()` of the test is asked: its line is served and stays on, any other line is masked and counted (passes) |
| suspend and resume | reverse probe order, then probe order; a refusal resumes exactly what was suspended; `kw,always-on` device and its provider stay READY and work by interrupt; the others refuse; class call on a suspended device counted once; a reference held over it is still good after resume; provider dead at resume takes its consumer down; then unload in the right order |
| fault sweep | device dead or stuck after access n of one operation, n = 1..A+1, boot and thread: 620 runs, 12 ok, 304 I/O errors, 304 time-outs, none hangs, lock free, nothing mapped |
| interrupt position sweep | completion after access n = 1..12: `KW_OK`, one handler run |
| masked caller | `KW_EISR` at once, operation stopped, next call works |
| variants | `KW_CFG_DMA_CACHE_LINE=32`; ASan + UBSan; both |

`test_drv_race.c` (passes; plain host threads and spinlocks): two threads x 200,000 sequences, then `kw_pm_resume() == 0`; a
"module" loads and goes 2,000 times against three threads that get, call a class function, put; its driver object and table are overwritten after
every unload: no callback after unregister (thin-layers). **Negative control**: with `core_busy = 1` unconditional the first part must
fail (it does).

### 6.3 Kernel-less build and image without devices (passes: 13 and 10 / 9 checks)

`test_boot.c`: the same driver source, `KW_CFG_DRIVER_MODEL=0`, no kernel on the link line: per-root and common bring-up,
`KW_DT_INIT_CONSOLE()`, polled operation, DMA, time-out, dead device gives `KW_ENODEV` and `kw_dt_failed`. New (`CHK/twice`): both
root functions one after the other, in both orders and twice: the shared device is brought up once and the device of the first root
still works. `test_empty.c`:
no board file: init 0, look-ups NULL, power calls 0, an interrupt is counted and masked, register `KW_ENODEV`, range
`KW_OK`.

### 6.4 On the real kernel (`test_drv_kernel.c`): mandatory in step F5

1, 2 and 4 simulated cores, run serially. The program passes today on the current kernel with a scratch copy of the
simulation port that has the delivery loop of section 8 (4, 4 and 2 runs on 1, 2 and 4 cores, 4,748 to 5,350 checks each, 0 failures [M]; REV: 4,392 to 5,350 checks a run, 0 failures [M]); step F5 repeats it on the kernel of step F4.

| Case | Expected |
|---|---|
| blocking call | `KW_OK`; the acknowledge was written in interrupt context on the interrupt core |
| two threads x 1,000 operations on one device | all `KW_OK`, 2,000 starts, never "START while busy" |
| four threads x 1,000 `kw_dev_get()` / `kw_dev_put()` of one device | all `KW_OK`, `refs == 0` at the end |
| two threads x 20,000 sequences (`kw_dev_init(1)`, `kw_pm_resume()`) | only 0 or `KW_EBUSY`; then `kw_pm_resume() == 0`. Negative control as in 6.2: fails on 2 and 4 cores [M] |
| three threads get / class call / put with pauses of 0 to 11 ticks, one registers and unregisters (both functions) | only `KW_OK`, `KW_EBUSY`, `KW_ENODEV`; no handler after `remove()`; at the end UNBOUND, `refs == 0`; at least 100 loads, 100 refused unloads and one refused get, else the run has tested nothing |
| 1,000 operations against 200 suspend / resume rounds | `KW_OK` or `KW_ENODEV`; no access to the device while suspended |
| driver call of the boot core after it has started the secondary cores, before its own `kw_kernel_start()` (new, `CHK/boot/t.c`) | `kw_cores_online()` is 0 (`shared.md` 10 rule 3; amended 2026-12-24, cross-area); it polls; the idle thread of the boot core is never blocked |
| time-out while the handler is held between clearing the cause and the wake-up, 2 cores (new, `CHK/wake/stale.c`) | operation 2 never returns `KW_OK` before its hardware time has passed |
| a thread ends right after its wait while the handler is held inside `kw_drv_wake()`, 2 cores, address sanitizer (new, `CHK/wake/uaf.c`) | no use after free: the wait returns only when the handler has finished |
| end | no violation, `kw_drv_irq_missed == 0`, `kw_irq_spurious == 0` |

Its watchdog counts the run time of the process, not wall-clock time: on a machine that pauses background jobs healthy runs
looked like deadlocks.

### 6.5 Lint (`kwdtgen.py lint`, passes on the example drivers)

Default scope: `drivers/` without `core/`; add `tests/drivers/core/regtest_drv.c`. Comments and strings are ignored.

| Rule | Finding |
|---|---|
| `reg-only` | `volatile`; cast of a literal >= 0x1000 to a pointer |
| `no-asm` | `asm`, `__asm`, `__asm__` |
| `no-arch` | include of `kw/arch/`, `kw_internal.h`, `kw/kw_arch.h`, `kw/drv_arch.h`, `arch/`; call of `kw_arch_*` |
| `boot-safe` | in a source of a `"boot-safe"` binding outside `#if KW_CFG_DRIVER_MODEL`: `kw/kw.h`, `kw_mutex_ kw_sem_ kw_thread_ kw_spin_ kw_irq_lock kw_tick_ kw_queue_`, `printf` |
| `mandatory` | driver object that does not name `probe` and `api` (class `none`: `probe`), or whose `api` is not `&<driver>_api` (rule 12; thin-layers) |
| `binding` | source that defines `kw_drv_<x>` without a binding that names it, and the reverse |
| `wake-lock` (new) | source that calls `kw_drv_wake(` and never `kw_drv_spin_lock(` (rule 5) |
| `lock-callbacks` (new) | source that calls `kw_drv_mutex_lock(` or `kw_drv_wait(` and whose driver object does not name `.suspend` and `.remove` (rule 6) |

Names of chips and boards in drivers are found by `kwcheck.py sources --rule chip-name` of tree-build (rule 13).

### 6.6 Real Cortex-M0 code in `kwemu` (`tests/emu/test_drv_m0.py boot|core`; passes)

| Program | Expected |
|---|---|
| `boot`: kernel-less build | bring-up, polled operation, refused odd buffer, DMA both ways, time-out and recovery, 8 / 16 bit registers, poll, bus master into the FIFO paced by a request line; exit 0, no violation (1,196 B image, 59,025 instructions) |
| `core`: driver model, 32 external vectors to one entry that calls `kw_irq_dispatch(IPSR - 16)`, one-thread stand-in | polling with interrupts masked; completion from the vector (notification sent with IPSR = 16 + line); time-out; masked line counted; suspend and resume with the enable bit in the NVIC checked; foreign line masked; exit 0 (3,564 B image, 81,018 instructions) |

Follow-up when the port and the kernel run under `kwemu`: the same program without stand-ins.

### 6.7 Cross-compile checks (Cortex-M0, M3, M4, M7; `REV/t1.sh`, `t2.sh`, `t4.sh`, `t5.sh`, `checks/run.sh`; pass)

Core with and without modules, 1, 2, 4 cores, debug; waits in both configurations (the kernel-less object has one undefined
symbol, `kw_arch_busy_wait`); field macros in an initialiser, `_Static_assert` and `case` label (gcc and clang), a variable
and a zero mask rejected; the two aliasing patterns of D21; cache variant on M7, `#error` with two cores and for modules
without the model; two priority levels of device lines with a handler stack of 512 B rejected, with 728 B accepted, one level with 512 B accepted, one level with `kw,system-timer` and 512 B rejected (INT-04); `kw_arm_basepri_*` on M0 rejected; every generated file of every board (so far `ref_m3`). RISC-V: `clang --target=riscv32-unknown-elf -fsyntax-only` accepts the core, the generated
sample, the example driver and `csr.h` (`checks/riscv.sh`); nothing RISC-V was assembled or run. REV adds `measure.sh` to
`measure4.sh` (numbers of section 7 and of question 14). The set `chk_o2_up` stays as a warning check of the core for a board without devices; images are built with `-Os` (thin-layers).

### 6.8 Not verifiable without hardware

1. Every address, line, clock number; wiring of lines to cores. 2. That each IP takes accesses of the stated width, and how
soon a register reacts after its clock is on. 3. Real length of delays (bounded below only). 4. Level or edge behaviour of
the interrupt controller (levels assumed; a controller that remembers a masked line is covered). 5. Cache maintenance and
barriers on a real Cortex-M7. 6. A device that keeps its interrupt asserted for ever: watchdog. 7. Bus timing. 8. RISC-V
code generation. 9. That dtc accepts every file this tool accepts.

## 7. Sizes

Measured on the objects of REV, `-Os`, one core [M: `REV/t1.sh`, `measure.sh`, `measure2.sh`]; M4 and M7 differ from M3 by at most 4 B, two cores add 4 B to the core. Per
function: the build with modules. Class cores and real drivers belong to other areas. Rows marked (thin-layers) are computed [E] from the measured ones: file calls
and defaults out (about 300 B), driver object 24 B, device object 20 B, one word per interrupt line.

| Code | M0 | M3 | Image |
|---|---|---|---|
| boot: `kw_dev_init`, `start_one`, `deps_ready`, `core_enter` + `leave` | 144, 104, 64, 64 | 148, 100, 64, 60 | firmware |
| `kw_dev_get` + `put` | 92 | 92 | if referenced |
| holds, `kw_dev_purge()`, `kw_dev_cb_purge()` (thin-layers) | about 220 [E], 64 B RAM | about 220 [E], 64 B RAM | `KW_CFG_MODULES` |
| `kw_api_none` (thin-layers; INT-13: 16 entries) | 72 | 72 | `KW_DT_NUM_UNBOUND > 0` |
| `kw_dev_find_class` | 72 | 72 | if referenced |
| switching of lines; `kw_irq_dispatch` (thin-layers: 88 -> 72 B on M0 in the model [T]) | 216; 100 -> about 84 | 232; 96 -> about 80 | firmware |
| `kw_soc_irq()` asked by the dispatch | +12 | +12 | boards with `KW_DT_NUM_HW_IRQS > 0` |
| `kw_pm_suspend`, `kw_pm_resume` | 148, 60 | 148, 64 | if called |
| **core without modules** (thin-layers) | **about 1,010 [E]** (was 1,314) | **about 1,010 [E]** (was 1,306) | |
| `kw_driver_register` (+44 for the zeroing and the choice of the table: INT-06, INT-14 [M]); `unbind` + two entries | 308; 348 | 296; 352 | with modules |
| **core with modules** (thin-layers) | **about 1,900 [E]** (was 1,942) | **about 1,890 [E]** (was 1,930) | |
| board without devices: `kw_dev_init` + `kw_irq_dispatch` | 4 + 28 | 4 + 24 | kernel tests |
| `kw_reg_poll8 / 16 / 32` | 40 each | 40, 48, 40 | if used |
| `read_rep8, write_rep8, read_rep32, write_rep32` | 16, 16, 30, 36 | 16, 16, 36, 14 | if used |
| wait: prepare, wait, wake; with the model | 56, 192, 22 | 54, 172, 18 | firmware, one core |
| end mark of the wake-up (4.3 R12) | +22 | +24 | firmware, several cores |
| locks of rules 5 and 7 in a driver that waits: handler, clean-up | +22, +16 | +26, +16 | per such driver, 4 B RAM per device |
| the same, kernel-less | 6, 42, 6 | 6, 40, 6 | BL0, BL1 |
| `kw_dma_map`, `unmap`, identity, as functions | 36, 6 | 30, 6 | per call site at most |
| DMA with data cache | | 86 (M7) | once |
| `kw_dt_init_nor0` (3 devices); once-function of a shared device | 64; 36 | 68; 36 | BL0, BL1 |

| Tables | firmware, 11 devices | BL0, 4 devices |
|---|---|---|
| configurations | 172 | 56 |
| device objects (thin-layers) | 200 + 20 data | 32 |
| `kw_devices[]`, `kw_dev_class[]` (13:25), edges, `kw_dev_cflags[]` | 44, 11, 22, 11 | - |
| interrupt tables (11 lines; thin-layers) | 55 | - |
| alias names (6) with strings and classes | 86 | - |
| `kw_unbound[]`, `kw_storage[]`, `kw_storage_class[]` (13:25), `kw_partitions[]` | 12, 8, 2, 60 | -, 4, -, 48 (dropped when unused) |
| **rodata / data** (thin-layers, 13:25) | **683 / 20** | **140 / 0** |
| bss: states, driver data (stand-ins), core | 44, 70, 22 + 4 | -, 22, 4 + 1 (`kw_dt_failed`, dropped by LTO when not read; once-flag of `clkc`) |

Per item (thin-layers): driver 24 B + 4 B per class operation; device 26 B (13:25: its class byte) + configuration (12 for a bare `res`) + 1 B per edge, 4 B RAM;
line 5 B and 1 B of RAM up to the highest used one; alias 9 B + string; partition 12 B.

| Image | Share of this area |
|---|---|
| **BL0** (16 KB ROM) | equal toy BL0 (clock, SPI, NOR drivers, 64-byte read): 648 / 632 B text + rodata, 452 / 404 B with LTO, the default of BL0. Framework inside it: init function 64, poll 40, devices and configurations 60. It has one root; a console as second root adds its own drivers and 36 B for the shared clock |
| **BL1** | the same structure with its own roots |
| **firmware**, sample board | (thin-layers, [E]) core about 1,900 + tables 690 + `kw_api_none` 72 + ten driver objects 240 = about 2,900 B (2.2 % of 128 KB code RAM; was 3,075 / 3,063); waits and one poll function add about 300 B. RAM: 20 B data + 70 B bss + 64 B for the holds without driver data (0.1 % of 64 KB) |
| **driver module** | its driver object, class table, code; nothing of the core. RISC-V: not measured |

## 8. Requires from other areas

**Architecture (arch-locks)**

| Need | Exactly |
|---|---|
| `kw/drv_arch.h` | the four `kw_arch_*` functions of 3.7.4. `kw_arch_busy_wait()` in every image, "at least". `kw_arch_irq_enable()` converts the devicetree level as 3.7.4 says, from `KW_DT_IRQ_PRIO_BITS` / `KW_DT_IRQ_PRIO_LEVELS`; `KW_SOC_NVIC_PRIO_BITS` of arch-locks 3.13 is not introduced (DT-10) |
| `kw/kw_arch.h` | includable without the kernel and by drivers (through `kw/dma_map.h`); provides `kw_barrier()`, `static inline void kw_arch_mb(void)`: `dmb` on Arm; **on RISC-V `fence iorw,iorw`** (OPEN POINT 4); on a CPU with a data cache `void kw_arch_dcache_clean(const void *addr, uint32_t len)`, `void kw_arch_dcache_invalidate(void *addr, uint32_t len)`, complete on return. A first version of the header with `kw_barrier()` and `kw_arch_mb()` is needed when step F3 starts (section 9); `EXP/stub/kw/kw_arch.h` is that version |
| `kw/kw_atomic.h` | `kw_smp_mb()`: full barrier with several cores, `kw_barrier()` with one; needed when step F3 starts |
| interrupt entry | every external line except the IPI calls `kw_irq_dispatch(line)` in interrupt context on core `KW_CFG_IRQ_CORE`. The IPI is the least urgent line. A SoC whose devicetree gives a line to hardware without a driver defines `int kw_soc_irq(uint32_t line)` and enables that line itself (3.7.4, DT-15) |
| `KW_ARCH_NUM_IRQS` | `max(KW_DT_NUM_IRQS, KW_DT_IPI_IRQ + 1 with several cores)`; other `"driver": null` lines are inside `KW_DT_NUM_IRQS` |
| rule in `kw_config.h` | `KW_CFG_KERNEL_IRQ_PRIO != 0` implies `(KW_DT_IRQ_PRIO_MIN << (8 - KW_DT_IRQ_PRIO_BITS)) >= KW_CFG_KERNEL_IRQ_PRIO` when `KW_DT_IRQ_PRIO_BITS` is defined (OPEN POINT 3) |
| options | `KW_CFG_ARM_CACHE`, `KW_CFG_ARM_DCACHE` (present with default 0 from the first commit of step F3), `KW_CFG_IRQ_CORE` (0 on a board with early devices, 4.2) |
| `arch/riscv` | PLIC priority = `KW_DT_IRQ_PRIO_LEVELS - prio`, the threshold likewise (3.7.4); unverified |
| `arch/sim` | does NOT define `kw_arch_irq_enable / disable / sync`, `kw_arch_busy_wait`, `kw_sim_irq_raise` (the bus does, OPEN POINT 6); runs `while ((line = kw_sim_irq_next()) >= 0) kw_irq_dispatch((uint32_t)line);` in interrupt context on the thread that occupies the interrupt core, wherever it unmasks, at its tick and in idle, and always until -1; registers with `kw_sim_bus_set_irq_poll()` a function that does this at once if its caller is that thread with interrupts unmasked and otherwise returns; calls `kw_sim_time_advance(1000000 / KW_CFG_TICK_HZ)` once per tick. The about 30 lines that did this for 6.4: `REV/realk/kw_port.c`, mark SCRATCH. `kw_arch_busy_wait()` leaves the port in the commit that links `kw_sim_bus.c` into the host sets, or the link reports the symbol twice (section 9) |

**Kernel.** The fourteen calls of 3.13.3, with: notification bit 31 (`KW_NOTIFY_DRV`) reserved; bit c of `kw_cores_online()` is
clear until core c schedules, which is what `kw.h` says today, and `kw_core_id()` works in boot context (4.4: nothing new is asked
of the kernel); mutex and spinlock work uncontended between `kw_kernel_init()` and `kw_kernel_start()`;
`kw_thread_notify_wait()` and a contended `kw_mutex_lock()` return `KW_EISR` when interrupts are masked or a spinlock is
held, and the mutex is then not owned; `kw/kw.h` includes `kw/kw_err.h`.

**Every firmware `main()`**: `kw_dev_init(0)` before `kw_kernel_start()` (mandatory on a board with `/chosen/kw,system-timer`: INT-02), the feeder of a watchdog that a loader may have armed between the two (INT-03), `kw_dev_init(1)` in the first thread; no guard for
boards without devices.

**Build (tree-build).** `kw_add_objects()` calls `kw_dts_generate()` before it resolves options (`DTS full` -> `MODEL full`,
`boot` -> `MODEL none`, `none` -> no `BOARD_DTS`), adds `KW_DT_INCLUDE_DIRS`, compiles `devicetree_generated.c` and
`${KW_ROOT}/drivers/<f>` for both source lists; host sets also get `arch/sim`, `tests/harness`, `tests/models` on the include
path. `arch/sim/kw_sim_bus.c` is the source of the component `arch` on `sim`. Component lists (amended 2026-12-24, cross-area; `shared.md` 3): a firmware and
a host set with the kernel (`drivers_kernel`) name `arch` AND `arch_kernel`, from step F4 on also `arch_common`; BL0, BL1 and the host tests
without the kernel (`drivers_core`, `drivers_core_line32`, `drivers_boot`, `drivers_empty`, `drivers_race`) name `arch` and never `arch_kernel`,
for example `kw_add_host_test(drivers_core SOURCES ... COMPONENTS arch DTS full DT_OVERLAYS ... DT_MODULES ... CONFIG KW_CFG_DRIVER_DEBUG=1)`. `kw_add_host_test()` forwards `DTS`, `DT_OVERLAYS`, `DT_MODULES`, `DT_ROOTS`,
`CONFIG` (OPEN POINT 7). `--gc-sections` for every image. A shared library of `tests/models/*.c` for 6.6. Python tests under
`tests/tools/`. Target SoCs have `/cpus` in `soc.dtsi` (the link script needs `KW_DT_NUM_CPUS`); `cmake/kw_cpu.cmake` sets
`KW_CPU_COMPATIBLE`. The top-level file sets `KW_ROOTS`, `KW_SOC_DIRS` and `KW_EXTRA_BINDINGS` (3.6); `DTS full` takes the `board.dts`
of the board or of its nearest base; an entry of `KW_DT_DRIVER_SOURCES` that is an absolute path is compiled as it is (3.17); no
`board.cmake` sets `KW_BOARD_MEMORY` any more, the regions are devicetree facts; a set that has no devicetree step yet (the stop-gap
of step F2) defines `KW_DT_NUM_HW_IRQS 0` beside `KW_DT_NUM_IRQS 0`. `scripts/kwtest.py` does not count time in
which the test could not run (this machine pauses background jobs from outside, and healthy runs then looked like deadlocks), and keeps a
hard limit: tree-build 3.1.5 and 4.6 (amended 2026-12-24, cross-area; this document asked for a limit in CPU time).

**Modules.** `kw_mod_unload()` calls `kw_driver_unregister_range(lo, hi)` and behind it `kw_dev_cb_purge(lo, hi)` before the module's `exit()`, gives up on
`KW_EBUSY`, and in step 6 of `shared.md` 16 calls `kw_dev_purge(lo, hi)` (thin-layers); `kw_mod_base()` answers in every context and for an entry in every state, from before `init()` to
the free of the block (4.2); the `uses=` attribute; `scripts/kwid.py`; the SDK ships `kw/class.h`, `kw/dtcfg/*.h`, `devicetree_facts.h` and the
headers of 3.7 to 3.10. A module's `exit()` ignores the `KW_ENODEV` of its own `kw_driver_unregister()`. Whoever unloads a driver
module stops its users first: an unload has no priority over them (4.3 R3). A driver module carries the size and alignment check
of 3.2.2.

**POSIX layer.** Nothing (thin-layers): it has no descriptor of a device. It uses `KW_DT_CONSOLE` and the functions of the serial class.

**Class areas** (clock, timer, serial, i2c, spi, spmi, dma, mmc, flash, block, watchdog, hwlock). Each: header in the shape of
3.12, class core with `kw_<class>_driver_register()`, the export lines of the groups `<class>` and `<class>_drv` (thin-layers: no token, no `*.exp`), the purge by range if it keeps callbacks (`uint32_t kw_serial_purge()`, `kw_i2c_target_purge()`, `kw_dma_purge()`, arguments `(uintptr_t lo, uintptr_t hi)`), its line in `classes.json`, one binding per driver, a
model per real IP, tests with the skeleton of 6. Clock: `kw_clk_enable / disable / get_rate(const struct kw_clk_ref *)` with
the `dev == NULL` meaning. DMA: controller models use the bus-master services.

**Boot.** Uses `KW_DT_PART_*` with `_DEVICE` and `_CLASS` (OPEN POINT 10), `KW_DT_BOOT_DEVICE`, `KW_DT_INIT_BOOT_DEVICE()`,
`kw_dt_failed`, class functions; hands INDEX (`kw,index`) to the next image, never an enumerator, and finds the partition of a
number it was handed through `kw_partitions[].index`. The version of the hand-over and the identity of an image (FRAME 8a rules 6
and 7) are its own. **Storage.** `kw_blockdev_from_partition()`, SPI NOR out of `kw_fs.h`.

**Answers to tree-build** (its OPEN POINT 16 and its section 8). (a) Search path of the preprocessor: 3.6. (b) A base board that
names a device which the derived chip has deleted cannot be included: a chip deletes only what no board of its family names,
otherwise the derived board disables it (3.17). (c) A reference in overridden or deleted text is no error any more (DT-02). (d) A
moved IP is deleted and written again under its label (3.17). `kw_device.c` has no file calls any more and
is built with `-Os` (thin-layers). The test programs end with
the line `kwtest.py` reads (section 6). `kw_err.h` and its include in `kw/kw.h` come in one commit (section 9).

## 9. Work packages

Interfaces are frozen by section 3, so packages of one step run in parallel; no two touch the same file. Steps F3 and F5
are those of `shared.md` 19. Every package starts from the files of REV and applies its rows of 9.1.

| WP | Step | Content and files | Needs | Done when |
|---|---|---|---|---|
| 0 | F3, first commit (integrator) | `include/kw/kw_config.h`: the blocks of section 5 and, under the banner of the architecture, `KW_CFG_ARM_CACHE`, `KW_CFG_ARM_DCACHE` and `KW_CFG_IRQ_CORE` (4.2 tests it; amended 2026-12-24, cross-area, as tree-build 4.4) with default 0; a first `include/kw/kw_arch.h` with `kw_barrier()` and `kw_arch_mb()`, and `kw_smp_mb()` in `kw/kw_atomic.h` (step F4 replaces them) | step F2 | every existing suite builds with `-Wundef` and passes |
| F | F3 | result codes and block device split: `kw/kw_err.h`, `kw/blockdev.h`, `drivers/block/ramdisk.c`, `kw_fs.h`, `kw_fs.c`, `kw_shell.c`, the CMake file of the fs component (`subsys/CMakeLists.txt`); the integrator changes `kw/kw.h` in the same commit | 0 | all existing suites pass, tests unchanged |
| A | F3 | generator: `scripts/kwdtgen.py`, `scripts/kwdt/*`, `tests/tools/*`; rows G1 to G11 of 9.1 | `scripts/kwid.py` | 6.1 passes with the new cases |
| B | F3 | devicetree sources of every SoC and board, the derived examples included; `classes.json`, `none/kw_ipi.json`, sample bindings with stand-in sources where a class area has not delivered; `cmake/kw_dts.cmake` (rows C1, C2); removal of `KW_BOARD_MEMORY` from every `board.cmake` (tree-build 3.16); `doc/devicetree.md` | A's command line | firmware and BL0 of `ref_m3` configure; `dt.check.*` and `dt.derived` pass |
| C | F3 | headers of 3.7 to 3.11 without `kw_err.h`; `drivers/core/kw_drv_wait.c`, `kw_dma_map.c`, their export lines, `doc/drivers.md` | 0, F | 6.7 |
| D1 | F3 | `arch/sim/kw_sim_model.h`, `kw_sim_bus.*`, `tests/harness/kw_stub_kernel.*`, `tests/models/*`, `tests/drivers/core/regtest.h`, `regtest_drv.c`, `drvtest.overlay.dts`, `bindings/*`, `test_boot.c`. With the integrator, in ONE commit: `kw_sim_bus.c` joins the host sets and `kw_arch_busy_wait()` leaves `arch/sim` | A, B, C | 6.3 without `test_empty.c`; the BL0 sample of `ref_m3` links (the joint acceptance of A, B, C) |
| E | F3 | `drivers/core/kw_device.c`, `kw_irq.c`, `kw_core.h`, `test_drv_race.c` (row K1) | C, D1 | race test with its negative control; sizes within 5 % of section 7 |
| D2 | F3 | `test_drv_core.c`, `test_empty.c` with the new cases of 6.2 and 6.3 | D1, E | 6.2, 6.3 |
| G | F3 | `tests/emu/kwsim.py`, `test_drv_m0.py`, `tests/emu/drv/*` | A, C, D1, E | 6.6 |
| H | F5 | `test_drv_kernel.c` with the three new cases of 6.4, fixes in E's files, lint registered over `drivers/` | step F4 (`arch/sim`, atomics, kernel), D1, E | 6.4 on 1, 2, 4 cores; lint clean |

Order: 0; then F and A; B after A's command line (frozen in 3.3: it can start on REV's tool); C after F; D1 after A, B, C; then E;
D2 and G last in F3; H after F4. Single integrator: `include/kw/kw_config.h`, `include/kw/kw.h` (step F4 changes it too: `kw_sem_t`
grows), `tests/CMakeLists.txt`, `kw_image.cmake` (section 8), the CTest entries `dt.check.*`, `dt.compile.*`, `dt.derived`.
`classes.json` is owned by this area; class areas send their line. What EXP's version of this table got wrong (DT-07): the bus and
the port both defined `kw_arch_busy_wait()`; the option block needed two options of step F4; package C needed the barriers of step
F4 and could not link a BL0 alone; D and E needed each other; the example driver, its devicetree and `subsys/CMakeLists.txt` had no
owner; `kw.h` had two.

**Changes of the integration review (INT) to what is built already.** Generator (owner of `scripts/kwdt`): the slot facts (G12, OP-11), early set with class `watchdog`, `KW_DT_IRQ_DEV_LEVELS`, `data_bytes`, the refusal of partitions on a loadable
storage device, lines 5, 6, 7 of `soc/kwref_arm/soc.dtsi` with priority 2; the pinned files of `ref_m3` are written again in the same commit. Driver core: `struct kw_unbound`, `KW_API_NONE_OPS` 16, `kw_driver_register()`,
the rule in `kw_irq.c`, the default of `KW_CFG_DRIVER_MODULES` (an image or test set with `DT_MODULES` sets the option), with the new rows of 6.1, 6.2 and 6.7.

### 9.1 Decided by the review, not yet in REV

For these rows this document is the specification; each row names the package that writes it and its test.

| # | WP | What | Test |
|---|---|---|---|
| G1 | A | `kw,index`: required, 0 to 254, unique on the board; INDEX, `.index`, `_DEVICE`, `_CLASS`, include of `kw/class.h` in the generated header (4.1.7). REV accepts the property and still counts positions | model test; golden files |
| G2 | A | the table of interrupt controllers of 3.1 with their fixed property lists and their number of levels (REV emits `KW_DT_IRQ_PRIO_LEVELS` only from `arm,num-irq-priority-bits`, and takes that property from any controller node); cascaded controller is an error; a line without cell 1 gets LEVELS - 1; `soc/sim/soc.dtsi` gets `compatible = "kw,sim-intc"` | messages; model test |
| G3 | A | enabled node without `compatible` is an error; fixed list of root properties (3.1, 4.1.2) | messages |
| G4 | A | once-function for a device in the closure of several roots (3.5, 4.1.4) | new case of `test_boot.c`; golden BL0 |
| G5 | A | `aligned(KW_DEV_DATA_ALIGN)` on reserved driver data (3.4); `KW_DEV_DATA_ALIGN` is in REV's `kw/device.h` | compile check on M7 with cache line 32; golden files |
| G6 | A | `by-compatible` (3.2.2, 3.17) | model test with the PL08x pair |
| G7 | A | empty rows of `children` (3.2.2) | model test |
| G8 | A | binding directories of other roots: `sources` relative to their root, absolute paths in the fragment, a driver or compatible in two roots (3.17) | `dt.derived` |
| G9 | A | DT-21: input that is not UTF-8, self-include by real path, JSON value types, disabled `fixed-clock` or `/chosen` memory, labels that differ in case | messages |
| G10 | A | lint rules `wake-lock` and `lock-callbacks` (6.5) | `test_kwdt_lint.py` |
| G11 | A | test cases for DT-02 (the repair is in REV) | 6.1 |
| G12 | A | the facts `KW_DT_SLOT<n>_*`, `KW_DT_SLOT_UNIT` and the error for slots on two devices (4.1.7; OP-11) | model test with slots on NOR, in boot areas, in the user area, without slots 1 and 2, on two devices; golden files |
| C1 | B | `kw_dts.cmake`: search path of 3.6 | `dt.derived` |
| C2 | B | `kw_dts.cmake`: unset before the include | CMake row of 6.1 |
| K1 | E | `#error` for `KW_CFG_IRQ_CORE` (4.2) | a configuration that must not compile |
| C3 | B | `soc/kwref_arm/soc.dtsi`: `/cpus` says `arm,cortex-m4`, `arm,cortex-m7` (amended 2026-12-24, cross-area; 3.4) | `ref_m4f`, `ref_m7f` configure |
| B1 | D1 | `kw_sim_bus.c`: `kw_sim_irq_raise()` of a line starts its storm count again (amended 2026-12-24, cross-area; 3.13.2, 4.6) | a line raised and delivered more than 1,000 times: no violation; a level that never goes low: violation |
| T1 | D2, H | the new test cases of 6.2 to 6.4; all test programs print the line `kwtest.py` reads | themselves |
| S1 | class areas | every driver that waits has the handler lock of rules 5 and 7, as `regtest_drv.c` | lint `wake-lock`; skeleton of section 6 |
| S2 | class areas | key of the registration function: `uses=kw_driver,kw_<class>_ops,<class part>` (thin-layers; 3.12, 3.16; it replaces the class token) | an old DRIVER module is refused after a change of the ops table, of `struct kw_driver` or of the class part; a program that only uses the class still loads |
| T3 | driver core, module SDK (IP-1, IP-2) | `kw/device.h`, `kw_device.c`, `scripts/kwmod.ld` (`__kwm_self`), `drivers/timer/timer_mod.c`, `drivers/core/core.gates`; `test_drv_holds.c` (its `NOT_LAST()` goes), the stand-in loader of `tests/harness`; `kw_dev_abi` and `KW_MODULE_NEEDS` join `tests/removed-names.txt` | the rows of 6.2 marked (IP-1); a module built for Cortex-M3 (modules-symbols 6.3) |
| T2 | driver core, generator (package TL1 of thin-layers.md 12, before F5 and before every class package) | everything marked (thin-layers) or (13:25) in 3.2.1, 3.2.3, 3.4, 3.7.2, 3.12, 3.15, 3.16, 4.1.5, 4.1.7, 4.2, 4.5, 6.5. In the implemented tree: `scripts/kwdt/lint.py` (`MANDATORY`), `emit.py`, `binding.py` (`SIG_VERSION = 'kwdt2'`); `tests/tools/test_kwdt_lint.py`, `test_driver_core.py`, `test_driver_headers.py`, `golden/ref_m3_firmware/*`; `tests/drivers/core/test_drv_race.c`, `regtest_drv.c`, `test_empty.c`; `tests/emu/drv/core_m0.c`; the size assertion in `kw_device.c`; every stand-in driver in `drivers/*/`; `doc/drivers.md`, `doc/devicetree.md` | 6.2 with its new rows; checks that go have their line in `tests/check-inventory.removed`; `tests/drivers/serial/derived/`: two ports with two drivers, each reaches its own |

## 10. Needs confirmation

| # | Question for the hardware owner | Default taken |
|---|---|---|
| 1 | Is about 2.9 KB (thin-layers; it was 3.1) of firmware code for core, tables and driver objects of an 11-device board acceptable (smallest proposal: 1.8 KB)? | yes |
| 2 | Settled by the owner (11:24, thin-layers): no common file callbacks; `probe`, `remove`, `suspend`, `resume`, `isr` and the class table | - |
| 3 | "The board picks ONE eMMC host" by `status` in the board file, and the tool refuses both? Which one does the SoC have? | yes; both described |
| 4 | Do all device interrupts go to one core? Are lines ever shared? Are they level sensitive? | one core, core 0 (it must be the boot core while a board has early devices); no; yes |
| 5 | Addresses, lines, clock numbers, memory map; UART, I2C, SPI, SPMI, watchdog, timer, clock and reset controller IPs | placeholders; bus layers and models only |
| 6 | Which devices must stay awake in suspend? Is suspend with loss of peripheral state needed? | those marked `kw,always-on`; yes, 208 B if called |
| 7 | Is busy-waiting during a device's probe acceptable (long eMMC bring-up at boot)? | yes |
| 8 | Does DMA-capable RAM need cache-line aligned buffers? Is a DMA master's address equal to the CPU address? | only on M7 with the data cache on, one core; yes |
| 9 | Does a read of an address without a peripheral fault? | assumed yes: hardware that is not fitted must be `disabled` |
| 10 | Which drivers must be loadable? May a module drive hardware the firmware's devicetree does not describe? | none by default; no |
| 11 | Capacity of the NOR flash (property `size`, bytes), for the check of the partitions | taken from the board file; without it the driver refuses at run time |
| 12 | Is there always a watchdog? A device that keeps its interrupt asserted cannot be stopped by software | yes |
| 13 | RISC-V interrupt controller: a PLIC (larger number = more urgent, 0 = never)? How many levels? | yes; same two cells as on Arm, devicetree levels converted by the architecture, `riscv,max-priority` gives the number |
| 14 | Can two cores store neighbouring bytes of the data RAM at the same time without disturbing each other? The core relies on it for the state bytes of a device (4.2, I1), `core_busy` and the idle counters. arch-locks asks the same for its guard words (its question 4) and avoids the answer there, because a wrong guess would break the lock itself | yes, as all C code for several cores assumes (C11 5.1.2.4). If not: `st_set()` takes `kw_core_lock` (+76 / +52 B [M: `REV/measure4.sh`]) and the byte variables of the core become words |
| 15 | Must ONE firmware image run on several silicon revisions whose errata a driver has to know? | no: flags fixed at build time; else the union rule of 3.17 |
| 16 | Is there hardware with an interrupt line that no driver serves (a SoC alarm, a wake-up line)? | none on the placeholder boards; `kw_soc_irq()` is there for it |
| 17 | Does any device interrupt arrive through a second interrupt controller (GPIO block, PMIC)? | no: a cascaded controller is an error of the tool |
| 18 | Number of interrupt priority bits of the chip (ARMv7-M: 3 to 8) | 3, placeholder in `soc/kwref_arm/soc.dtsi` |
