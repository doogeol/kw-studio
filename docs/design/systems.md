# kw-rtos design, wave 2: build front end, porting system, operating system (area `systems`)

Final design of the three systems around the kernel: **build** (one front-end command over CMake), **porting** (from an empty
directory to a proven port, derivatives as the normal case) and **operation** (release, update, observation, crash analysis,
recovery of devices in the field). "Operating system" is read as the system that OPERATES devices [A, brief 1]; if the owner
corrects that reading only part C changes.

Tags: [V] verified in the tree or in a decision record, [X] measured or run for this document (experiments in
`design/tmp-systems-w2/`: `e1` build id, dictionary section, reproducibility; `e3` application outside the tree; `sk/` the
on-chip code of section 4 compiled for Cortex-M0 and Cortex-M3 with `-Os -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes`;
`xfer_sim.py` the transfer protocol with faults; `e4` the corrected linker template in five links, the argument
conversion of the log macros and the claim model of 4.3; `check/` the experiments of the adversarial check, cited as
[X check] with the number of the finding), [E] estimate, [A] assumed. This is the revision after that check (findings SY-01
to SY-46). C that changed in the revision and was NOT compiled again carries [R]; the sizes of sections 5 and 7 are those
of the sketch before the revision. (OP-nn) marks a change of 2026-12-24, 15:40, from the review of start, update, build and operation
together; C changed there was not compiled on the chip side either. Sizes are bytes, "x / y" = Cortex-M0 / Cortex-M3.
Paths are relative to `kw-rtos/` unless they start with `kw-rom/`, `kw-bl1/`, `release/`, `chain-test/` or `docs/`.

## 0. Three projects: what belongs where

ROM code, BL1 and firmware share nothing (`SEPARATION.md`). Everything in this document lives in `kw-rtos/` and serves the
FIRMWARE, except the two items of the last column.

| Part | kw-rtos (this design) | kw-rom, kw-bl1 (their own designs) | Outside the three |
|---|---|---|---|
| Build | `scripts/kw`, `kwbuild.py`, presets | own `CMakeLists.txt`, presets, `tools/` | - |
| New chip or board | `kw new soc`, `kw new board`, `soc/`, `boards/` | by hand: `chips/<chip>/`, `boards/<board>/` (a header each) | `docs/PORTING.md`: one guide through all three, with the list of numbers that exist three times |
| Port proof | `kw port check`, conformance images | own host and simulator tests | `chain-test/` (boot area) |
| Release | `kw release`: images, ELF, SDK, manifest of the firmware | `tools/freeze.py` (ROM); build outputs (BL1) | `release/kwrelease.py`: takes FINISHED files of each, checks them against the boot contract with its own reader, writes the product manifest |
| Update, log, crash, supervision | all of part C | nothing (the ROM gets nothing from parts B and C) | - |
| CI file | `ci/github/kw-rtos.yml` | their own | `release/ci/product.yml` |

No file of `release/` is included, imported or run by a project, and it reads no path inside a project: its inputs are
arguments. It has its own copy of the contract reader (the fifth in the repository, accepted by the owner's rule).

## 1. Decisions

**D1. One front end, `scripts/kw`, a thin layer; `scripts/kwbuild.py` stays the engine.** `kw` is one Python file plus the
package `scripts/kwcli/` (standard library). For building, testing, sizes and options it only composes a command line of
`kwbuild.py`, `cmake`, `ctest`, `kwsize.py`, `kwconf.py` or `kwcheck.py`, prints it as `kw: $ <command>` and runs it; `-n`
prints without running. Everything it does for a build can therefore be done without it, and the CMake targets (`check-all`,
`boards`) never call it. The commands are ONE table (`kwcli/commands.py`): the argument parser, `kw help` and
`doc/COMMANDS.md` are made from it, so text and behaviour cannot differ. Rejected: CMake targets only (nothing can run
before a tree exists: `doctor`, `new`, `list`; arguments are awkward); a meta tool with a manifest (a
dependency that hides CMake); moving `kwbuild.py` into the front end (the targets of `cmake/nested.cmake` would depend on
it). Cost: about 900 lines of Python, 0 on the target.

**D2. `kw doctor` finds tools, never installs.** It prints tool, version, where found, what is missing and what that costs
(which boards cannot be built, which commands do not work). Ninja, a RISC-V compiler, `clang` (front-end-only parse of the
RISC-V sources), `git` and `addr2line` are optional; without Ninja every command uses `Unix Makefiles` and the `-make`
trees. Rejected: a bootstrap script (the owner's machine installs nothing).

**D3. Applications, boards, SoCs, bindings and drivers outside the tree: `find_package(KwRtos)`.** An application is a
directory with `CMakeLists.txt` (four lines) and one source; it finds the tree through `KW_ROOT` and uses the same
functions as the tree (`kw_add_image`, `kw_add_module`, `kw_component`). The application directory is itself an extra
root when it has `boards/`, `soc/`, `dts/bindings/` or `drivers/`; `KW_EXTRA_ROOTS` names more. Needed for it: the
top-level `CMakeLists.txt` is split into two files that both the tree and `cmake/KwRtosConfig.cmake` include, three files
of the build core stop naming `${KW_ROOT}` as a processed directory, and the application directory gets its own path
mapping (3.4 lists every change; built that way by the check [X check, SY-22]). `KW_BOARD` must be given: the default board
is `sim`, where `kw_add_image()` is an error, so the package stops with a sentence that says so. Every command of the
front end takes `--app DIR` and `--root DIR` (3.5): an outside application is built, measured, flashed, checked and
released like the tree. The
form is the one the owner asked for; that CMake finds `<KW_ROOT>/cmake/KwRtosConfig.cmake` through `HINTS`
and that `cmake_language(DEFER)` can run `kw_finish()` at the end was tried with CMake 3.30.1 [X e3]. Rejected:
`add_subdirectory(${KW_ROOT})` from the application (the toolchain must be chosen before the first `project()`); a copied
template tree (the brief forbids it); a second set of "application" functions. Cost: one integrator change, 0 on the target.

**D4. Continuous integration: one workflow file per project, written and NOT enabled.** `ci/github/kw-rtos.yml` runs the
local commands only (`kw doctor`, `kw check --quick`, `kw build --all`, `kw size --all --md`, `kw doc --check`, a release of `emu_m0`). It is
not under `.github/workflows/`; enabling it is a copy, done on the owner's word. Actions are pinned by commit id; the ids
and the SHA-256 of the toolchain archive are not invented here: they are `PIN-ME` marks that a tool test reports until
they are filled in (section 10). Rejected: a workflow that contains build logic of its own.

**D5. Incremental builds are specified by tests that count rebuilt files, never seconds.** This machine throttles
processes; a time limit would fail at random. `tests/tools/test_incremental.py` asserts, on a copy of the tree: a second
build compiles and links nothing; touching one kernel source rebuilds its objects (one per set) and relinks only images
that contain the component; ANY change of `kw_config.h`, a comment included, rebuilds every object of every set and relinks every image (the
forced `kw_autoconf.h` includes it: 42 of 42 objects [X check, SY-34]; the test states this as the expectation); a changed base board reconfigures
its derivatives. Build seconds are reported by `kwbuild.py` (`summary.json`), not judged. `compile_commands.json` is
exported in every tree; `kw compdb <board>` copies it to the root for an editor.

**D6. ONE porting contract, a JSON table, read by five users.** `scripts/kwcli/data/port_contract.json` lists every
function, macro, assembly macro, file, devicetree fact, start-up rule and static rule that an architecture, SoC and board
must provide. From it come: (1) `doc/porting/CONTRACT.md` (generated, committed, a test fails when stale), (2) the stubs
that `kw new soc|arch` writes, (3) `tests/port/probe.c`, generated at build time, which uses every item with its declared
type, so that BUILDING the conformance image proves macros and inline functions exist, (4) the rules of `kwcheck.py port`,
(5) the names of the conformance tests. A test compares the table with the headers (`kw_arch_*`, `kw_soc_*`, `kw_board_*`,
`KW_ARCH_*`, `KW_SOC_HAS_*`): a name in one and not in the other fails. Rejected: a Markdown table parsed by tools (prose
changes break tools); TOML (a second data format beside the JSON bindings); C comments as the source (no place for files,
devicetree facts and rules). Cost: one file of about 400 lines.

**D7. Generators write only what must differ, and what they write builds at once.** `kw new board|soc|driver|arch|app|module`
fill templates (`scripts/kwcli/templates/`) and take function stubs from the contract. A derivative (`--from <base>`) gets
`board.cmake` or `soc.cmake` with the base, its identity (`--chip-id`, `--board-id`, else the next free test numbers; or
`--same-identity` for a new silicon revision on an unchanged board, which by the boot contract is no identity) and nothing else; every further file is added by hand
when a difference exists. Every stub carries `KW_PORT_TODO("<contract id>")`, a string in a section that is not loaded
(0 bytes), by which the checker tells a placeholder from a finished function. Nothing existing is overwritten (status 1).
`kw new arch` cannot build for a compiler that is not there: its stubs are parsed with `-fsyntax-only`, and it prints the
integrator files that must be edited by hand (`cpu_kind.h`, `cmake/kw_cpu.cmake`, a toolchain file). Rejected: copying a
reference board (copies age; FRAME 8a forbids copied directories).

**D8. Static port check = build of `port_conf` + `kwcheck.py port`.** Extending `kwcheck.py` instead of a new script
(brief 4). Each rule of section 4.9 gives `DONE`, `MISSING`, `PLACEHOLDER` or `SKIP` with a reason; `--strict` turns
`PLACEHOLDER` into a failure for a product. A derivative is checked against its base as well (4.9, rules `derive.*`).

**D9. Conformance: one image for levels 1 to 3, one for level 4.** `port_conf` (start-up, one core, all cores) is
about 8 KB of tests on top of the kernel [E] and fits every board of the family, so one image shows how far a port got;
splitting it per level would triple the flashing work on a board without a probe. `port_drv` (drivers of the classes the
board enables, boot information, slots) is separate because it needs fixtures and may write storage. Both print one
machine line per item (`$KT`, D14); `kw port report` turns stored logs into `doc/porting/STATUS.md`. A level counts only
with a log whose `$KT,board` line names that board (identity numbers may be shared by silicon revisions, 4.9); a derivative never inherits a level. The same test sources run on the
host simulation (`kw_add_host_test(port ...)`) and on `kwemu` (label `emu`).

**D10. Driver conformance: the consumer-level test of a class, compiled for the target, with a fixture header.**
`tests/port/drv/<class>_conf.c` uses the class API only; what the board must supply (loop-back wiring, a known I2C device,
a scratch partition) is `port_fixture.h`, found along the board chain like every header, so a derivative states only what
differs. Without a fixture an item prints `skip`. On the host the same sources run against the models of the bus area,
which tests the conformance test itself.

**D11. Derivatives are visible and comparable.** `kw list boards --tree` (families), `kw show board` (every effective
option, fact, device and budget with the FILE it comes from), `kw diff board A B`, `kw affected` (which boards a changed
file selects: a file of a base selects all its derivatives). `show` and `diff` configure the board's tree and read its
products, so they never re-implement the chain rules of CMake.

**D12. Runners are command templates of the board; one built-in runner, `kwemu`.** `board.cmake` may set
`KW_RUNNER_FLASH`, `KW_RUNNER_DEBUG`, `KW_RUNNER_CONSOLE`, `KW_RUNNER_RUN`; `kw flash|debug|console|run` substitute
`{elf} {bin} {img} {build} {port} {baud} ...`, print the command and run it. No probe configuration is invented: a board
without the variable gets status 2 and a pointer to the guide. Derived boards inherit the value. Rejected: runner classes
in Python (nothing to put in them while the probe is unknown).

**D13. Version in one committed header; identity = 28-byte block + the linker's build id.** `include/kw/kw_version.h`
holds the three numbers of kw-rtos; tools read it with a regular expression, C includes it. Every image built with
`KW_CFG_IMAGE_INFO` carries `struct kw_image_info` (kw-rtos version, image version of the boot header, source id, chip and
board id of the BUILD, CPU kind, tick rate) directly followed by the GNU build-id note (`-Wl,--build-id=sha1`, 20 bytes). The linker
computes the id over the finished image, so ELF, `.bin`, `.img`, the crash record and the log all carry the same id
without a second link pass; `readelf -n` shows it (Linux convention); the host finds it in a raw image by the 16 fixed
bytes of the note header [X e1]. The id covers the debug sections, therefore identical bytes need `-ffile-prefix-map`
(present in the build core): with it two directories of different length gave the same `.bin`, without it not [X e1].
Rejected: a `VERSION` file (needs a generated header: two places); the old two-pass kernel build id (goes with
F6); a hash computed after the link (would have to patch ELF and image); `hdr_crc` of the boot header as identity (a
fault handler cannot read storage, a stream-loaded image has no slot). Cost: 64 B of read-only data, 0 B when off.

**D14. One machine-readable line format for everything a tool stores: `$K<type>,<fields>*<crc>`.** ASCII, fields
separated by commas, numbers in lower-case hex without leading zeros, at most one quoted string and only as the last
field, then `*` and the low 16 bits of the CRC-32 of the characters between `$` and `*`, as four hex digits, then a line
feed, which a carriage return may precede (the shell's text output adds one). Types: `V` identity, `L` `H` `O` log, `S`
`N` status, `C` crash record, `X` transfer, `T` conformance item. Such a line is recognised and checked in the middle of
shell output or a pasted bug report. Every producer writes a line with ONE call of the stream's write function (R-SH-2), which on
the console is one call of `kw_serial_write_atomic()` (OP-07; bus-class 3.3): lines of two threads do not mix. (A plain
`kw_serial_write()` of more than 16 bytes is cut every 16 bytes since 13:25, and a log line and a status line would destroy each
other.) A program that writes to the console with `write(1, ...)` may still damage a line; the host counts it. On a stream that only has a byte function a log line may land inside
another line: the host then reads the inner line and counts the outer one as damaged (4.1), and the commands that need a
complete answer ask again (4.8).
Component `mline`: 367 / 381 B [X]. Rejected: binary frames (a terminal shows garbage, a text console cannot be shared);
JSON on the chip (a formatter and long lines); NMEA's 8-bit XOR (too weak, and `kw_crc32()` is in the image already).

**D15. Log: deferred, level-filtered at compile time, dictionary by default, NO formatting on the chip.** A call stores
8 + 4 x arguments bytes into one ring under the log's own spinlock and sets one byte; it never takes a kernel lock and
never blocks (usable in every handler the kernel may mask, and on every core). The kernel's tick handler and idle loop
see the byte and wake the system work queue (`kw_log_kick()`, R-KN-4: the kernel lock is taken there, in a context of the
kernel's own), which outputs the lines at most one tick later. Arguments of the size of `long` are converted for the
compiler's format check, so `%x %u %d` fit a `uint32_t` on the target (where it is `unsigned long`) and on the host, and
no length modifier is ever written [X e4]. The chip never interprets the format string: it
prints the arguments in hex and either the string as it is (`KW_CFG_LOG_TEXT=1`, readable in any terminal) or its
dictionary number (default: the strings stand in an ELF section that is not loaded, 0 bytes in the image; `kw log`
resolves them with the ELF found by build id). When the ring is full the OLDEST record is overwritten and counted
(`$KO`), so the ring always holds what happened last, like Linux `printk`; with `KW_CFG_LOG_KEEP` it lies in `.kw_noinit`
and survives a warm reset (Linux `ramoops`), for the same image only (OP-21): another image has its ring elsewhere (the reason of
D17), so what a trial image logged is not readable by the image that follows; its crash record is. Measured: core 788 / 766 B, a call site with one argument 15 B, `lost`
counter 16 bit [X]. Rejected: formatted text on the chip (a `printf` core does not exist in `lib/`, about 600 B [E], and
every string in the image); one ring per core (RAM times cores); dropping the newest record (the ring would hold the
beginning of a fault, not its end); a drain thread of its own (a stack).

**D16. Status: the chip prints raw counters, the host computes.** `status` emits what the kernel already keeps (threads:
state, priority, core, stack size and never-used stack, switches, run ticks; cores: switches, ready, idle ticks; devices:
state and last error; boot information; faults; crash ledger) as `$KS` lines; CPU load per core and thread is the
difference of two samples, computed by `kw status --watch`. Not added to the kernel: a load average, per-thread
percentages (division, RAM). `KW_CFG_COUNTERS` gives drivers named error counters at 4 B of RAM each and no
registration: `KW_COUNTER(name)` puts a word into one section, `status` dumps the section, the host names the words by
the ELF symbols. Heap low-water, queue high-water and module arena marks need fields in objects of other areas: change requests (8,
R-KN-3 and R-MS-3); `status` prints one `$KS,mem` line per mark that exists and none otherwise.

**D17. Crash record at a FIXED place: the bytes below the loader data area, anchored at the top.** The record (reset
ledger, cause, build id, thread, core, registers, a stack excerpt, CRC-32) ends 4 bytes below `data RAM end - 4096`; its
last words are size, CRC and magic. Reason: `.kw_noinit` of one image is not at the address of another image's, and the
crash that matters most is that of a NEW image on trial, read after the reset by the OLD image; a record inside an
ordinary section would be lost or, worse, cleared as `.bss`. The loader data area above it is overwritten at every start
(boot contract 6), the shared block is at the base; the bytes between belong to the firmware and survive a warm reset if
the hardware keeps RAM. Anchoring at the top lets images with different `KW_CFG_CRASH_SIZE` read each other's record.
Which record stays: the first crash of a run whose action ENDS the run (reset, halt) is never overwritten; the record of
a crash the system survived (thread killed, module unloaded) is replaced by a later crash, which then carries
`KW_CRASH_F_LATER`. Cores that crash at the same instant, normal for clock-synchronous cores, claim the area with plain
loads and stores: one core writes, the others touch neither record nor action (4.3). The ledger word also counts the
starts since the record was written, so `status` and `kw crash` say whether a record is of this run, of the run before or
older. On a CPU with a data cache every seal and every ledger change is cleaned to RAM. After a power loss the record is
gone unless `KW_CFG_CRASH_SAVE` copies it into a partition labelled `crash` at the next start (a fault handler cannot
write storage). Rejected: a plain `KW_NOINIT` object (above); the base of data RAM after the shared block (its size
depends on the core count of the build); a record in the boot shared block (frozen with the ROM, 12 bytes free). Cost:
code 868 / 818 B [X, sketch before the claim, age and replace rules: about + 130 [E]]. RAM: the area (256) + 2 + 2 per
core, AND the main free area ends 4,096 bytes earlier than today, because the loader data area lies above the record:
4,352 B less in one piece (6.6 % of 64 KB; 13.3 % of the 32 KB of `ref_m3_s`). The 4,096 bytes stay usable: the template
gives them as a second free region, `__kw_data_top_start` / `__kw_data_top_end` (free for the running firmware by boot
contract 6, rewritten by the loaders at every start, so for nothing that must survive a reset); an application hands it
to a second heap or to the module arena; nothing takes it by default.

**D18. Supervision in a kernel timer, on top of the watchdog class.** Threads register with a time limit and check in
with one byte store; a periodic kernel timer looks at every client, feeds the hardware watchdog only while nobody is late,
and names the first missing client in the crash record. No thread and no stack are needed, and a client is identified
although the hardware only knows "not fed". If the tick itself dies, nobody feeds and the hardware resets: a watchdog
reset after which `$KS,up` shows no record of the run before (record age other than 1, 3.2) means "interrupts were masked
or the tick stopped". In a trial start with a running watchdog supervision starts only after the confirmation (OP-10,
boot-firmware F13): that watchdog is the deadline of the trial, and a kernel timer that fed it would let an image that hangs outside
its clients run unconfirmed for ever. Rejected: the feeder thread of
`KW_CFG_WDT_SERVICE` as the supervisor (it proves one priority runs, names nobody, costs a stack); checking deadlines in
each client (cannot detect a thread that never runs). Cost: 414 / 386 B, 8 B per client + one timer [X].

**D19. Recovery is a table from cause to action, and escalation is counted in retained RAM.** Actions: halt, kill the
thread, unload the module, reset. With `KW_CFG_RECOVERY` the subsystem owns `kw_fault_hook()` and `kw_fatal_hook()`; the
default table unloads a module whose OWN thread faulted while it held no mutex, and resets on everything else. "Own" is what the loader
says (`kw_mod_thread_base()`): `main()` of a program and its pthreads count, although they start in firmware functions (IP-3). A fault of an ISOLATED program ends that program without this
table (posix-isolation D29) and is recorded only. Module
code that faults in a thread of the firmware (the usual case of a driver module, mostly under the device mutex) resets:
killing such a thread leaves its mutexes locked, and the unload would wait for them for ever (shared 10:50 point 11). ONE
function turns cause, policy, what the fault allows and the level into the final action, the level last (4.4). `HALT`
means for every cause: the failing core stops with interrupts masked. A byte beside the crash record counts abnormal
starts in a row: from `KW_CFG_RECOVERY_SAFE_AFTER` (3) on, the safe level, the loader skips its start list (it asks
`kw_recovery_level()`; no boot request is written, OP-20), from
`_HALT_AFTER` (6) on it stops resetting ITSELF and `kw_sup_start()` neither starts nor feeds the hardware watchdog, so a
crash loop ends with a system that still answers on the console. A watchdog that a loader started or that cannot be
stopped still resets a halted system (chip fact, section 10 question 15): the loop then goes on at the watchdog's pace,
every start counted. Fatal errors of EVERY area are recorded and counted, because the record is taken inside
`kw_fatal_hook()` (4.3); before `kw_diag_init()` the level is read from the ledger in RAM. "Fall back
to the other slot" is not an action of its own: an image on trial falls back by being reset before it confirmed (the
loaders do it, boot contract 4.3), and a CONFIRMED image cannot remove itself (contract 4.2), which this design does not
change. "Restart the core group" is left out: the gates of the contract are one-way, a core cannot be parked again; a
reset is the only restart of a core. Cost: 350 / 326 B [X].

**D20. Transfer over the console: the RECEIVER asks for each block.** `xfer <command>` runs any command that takes
binary data (`update put`, `insmod`, `put`, `load`) and feeds its data from checked blocks: the device prints
`$KX,<offset>,<length>`, the host answers with one frame (start byte, length, offset, data, CRC-32). The host is a
file server without state, so a lost request, a lost, doubled, late or damaged frame all end the same way: the device
times out or rejects, waits for silence and asks again; data can never be taken twice or out of place because the frame
names its offset. After repeated failures the block is halved down to 16 bytes, which also serves a UART without
receive ring. No command of the boot or module areas changes: the existing raw upload keeps working by hand, and module
loading moves onto the transport for free. Model run [X `xfer_sim.py`]: section 6.5. Rejected: XMODEM (sender-driven:
the device cannot pause it while a NOR sector is erased, and it pads the last block); a sliding window (the receiver has
no flow control and little RAM); ASCII-hex frames (twice the time). Cost: 524 / 530 B, a block buffer on the shell stack.

**D21. Release in two tools.** `kw release` builds the named images (`--image`; default: all images of the application given with `--app`) for one
board or a whole family from a clean export of
the commit, twice in two directories, compares the results byte by byte and writes one directory with images, ELF, map,
module SDK, sizes, effective configuration, change notes and `manifest.json` + `SHA256SUMS`. `release/kwrelease.py`
(outside the projects) joins it with the finished files of kw-rom and kw-bl1, checks every image against the boot
contract, checks that they fit together (identities, `min_bl1`, `min_rom`) and records the gates that were run (the chain
test). Rejected: one tool inside kw-rtos that also packs BL1 and ROM files (forbidden); signing in the tool (only a hook:
`--sign-cmd`).

**D22. Documents that repeat tables are generated.** `doc/COMMANDS.md`, `doc/porting/CONTRACT.md`,
`doc/porting/STATUS.md` and the tables of `doc/ops/RUNBOOK.md` (reset reasons, reject codes, crash causes, recovery
actions, result codes) come from the same tables the tools decode with; `kw doc --check` fails when a committed copy is
stale.

**D23. Packaging and the zero-cost rule.** On-chip code of this area is the component `diag` (`subsys/diag/`, one source
per option through `SOURCES_IF`) and `mline` (`lib/utils/`). Every option defaults to 0. A tool test builds one image
twice, with the component and without it, and compares the `.bin` files: equal bytes are the proof of "0 bytes when
off"; a second test builds with each option on and fails when the growth exceeds the number printed in section 5.
`cmake/profile/field.cmake` offers `KW_PROFILE_FIELD`, the set a product normally switches on (about 4.6 KB of code, 1.1 KB of
RAM and 4.4 KB taken from the main free area, section 7), which no board uses by default.

**D24. Limits of the tools.** Serial ports are opened with `termios` (standard library): Linux and macOS, standard baud
rates; on other hosts `--cmd` connects any program that carries the bytes. All subprocesses started by a tool test run in a
session of their own and the whole process group is killed at the time limit. No output meant for release holds a path
of the build machine, a user or host name, or a clock time other than the commit's.

## 2. Files

N new, C changed, I = merged by the one integrator of the build core. One line each.

```
scripts/kw                           N  front end: parses by the command table, prints and runs command lines
scripts/kwcli/__init__.py            N
scripts/kwcli/commands.py            N  THE table of commands: name, arguments, help, files written, exit statuses
scripts/kwcli/run.py                 N  print + run; time limit that kills the process group; -n
scripts/kwcli/doctor.py              N  tools, versions, consequences
scripts/kwcli/boards.py              N  list, tree, show, diff, affected (reads board.cmake / soc.cmake and configured trees)
scripts/kwcli/new.py                 N  generators
scripts/kwcli/templates/             N  board/ soc/ arch/ app/ module/ driver/<class>.c.in driver/model.c.in driver/test.c.in ...
scripts/kwcli/data/port_contract.json N the porting contract (3.7)
scripts/kwcli/port.py                N  port doc, port report
scripts/kwcli/tables.py              N  decode tables for tools AND generated documents: reset reasons, reject codes,
                                        crash causes, recovery actions, device states, result codes (read from kw_err.h)
scripts/kwcli/mline.py               N  `$K` lines: find, check, split
scripts/kwcli/link.py                N  byte stream to a device: serial port, child process, file
scripts/kwcli/xfer.py                N  send, update (host side of 4.5)
scripts/kwcli/logdec.py              N  log: dictionary from the ELF, printf formatting on the host
scripts/kwcli/crash.py               N  crash: record decoder, stack scan, addr2line
scripts/kwcli/status.py              N  status: tables, load from two samples, counter names
scripts/kwcli/release.py             N  release
scripts/kwcheck.py                   C  + port, port-probe (3.6, 4.9); `discarded`: ld may collect .kw_logstr (3.3)
scripts/kwbuild.py                   C  + --source DIR; prints `kwbuild: $ <command>` before each command
scripts/kwelf.py                     C  + notes, symbol by address, bytes of a section
scripts/kwsize.py                    C  .kw_crash -> noinit; .kw_info, .note.gnu.build-id -> rodata; all three accounted
                                        without an input object, as .kw_boot_share is; paths in size.json relative to the tree
scripts/kwemu/__main__.py            N  built-in runner: python3 scripts/kwemu ELF --dt JSON (3.6)
scripts/kwemu/bootstub.py            N  writes the information block before every start (boot-firmware F14; its package W1b)
scripts/kwemu/devices.py             C  console of the emulator: receive data register and status register (R-AL-1)
dts/bindings/none/emu_console.json   C  names the driver kw_emu_console
drivers/serial/kw_emu_console.c      N  serial class driver of the emulator's console (about 60 lines); only where the node exists
CMakeLists.txt                       C I  becomes: include(cmake/kw_pre.cmake) project() include(cmake/kw_tree.cmake) samples tests
                                        (tests/port among them) kw_finish()
cmake/kw_pre.cmake, kw_tree.cmake    N I  the two halves of today's top-level file (before / after project())
cmake/KwRtosConfig.cmake             N I  find_package(KwRtos): both halves + deferred kw_finish()
cmake/kw_image.cmake                 C I  --build-id, gen/kw_build_info.h; directory scope ${CMAKE_SOURCE_DIR}, not ${KW_ROOT} (3.4)
cmake/kw_dts.cmake                   C I  directory scope as kw_image.cmake
cmake/kw_chain.cmake                 C I  board variables KW_RUNNER_FLASH _DEBUG _CONSOLE _RUN, KW_BOARD_SAME_IDENTITY; directory scope
cmake/script/source_id.cmake         N    writes gen/kw_build_info.h when its content changes
cmake/script/build_id.cmake          delete with F6 (the old two-pass id)
cmake/profile/field.cmake            N    KW_PROFILE_FIELD
arch/common/image.ld.in              C I  3.3
include/kw/kw_config.h               C I  blocks under /* ==== systems ==== */ (section 5)
include/kw/kw_version.h              N    the version of kw-rtos
include/kw/ident.h mline.h log.h counters.h crash.h supervise.h recovery.h xfer.h diag.h port.h   N  3.1
lib/utils/kw_mline.c                 N    component mline (line in lib/utils/CMakeLists.txt)
subsys/diag/CMakeLists.txt           N    component diag: every source by SOURCES_IF of its option
subsys/diag/kw_diag.c                N    kw_diag_init()
subsys/diag/kw_ident.c kw_log.c kw_crash.c kw_sup.c kw_recovery.c kw_status.c kw_diag_shell.c kw_xfer.c   N
subsys/diag/diag.gates               N    four `deny` lines (OP-24): kw_log_write (variadic, has no gate form), kw_sup_register,
                                        kw_sup_checkin, kw_sup_unregister: an isolated program neither writes the firmware's log
                                        nor registers a supervision client
(no export file)                          kw_log_write, kw_sup_register, kw_sup_checkin, kw_sup_unregister carry the export line
                                        beside their definition (shared 11:20 point 6; notation of the modules area)
tests/port/CMakeLists.txt            N    images port_conf, port_drv (target trees); host test area `port`
tests/port/port.h port_main.c port_boot.c port_core.c port_smp.c port_fault.c   N  items of levels 1 to 3
tests/port/irqdev/                   N    test device with two interrupt lines: binding, driver, overlay (4.10)
tests/port/arch/{arm,riscv,sim}/port_arch.[cS]   N  register patterns, a pended interrupt, an undefined instruction
tests/port/drv/<class>_conf.c        N    clock serial i2c spi spmi dma mmc flash block timer watchdog; boot_conf.c
tests/port/drv/default/port_fixture.h N   empty fixture (every item skips)
tests/subsys/diag/                   N    test_mline.c test_log.c test_crash.c test_sup.c test_recovery.c test_xfer.c test_status.c
tests/target/crash/                  N    firmware for emu_m0: real fault, reset, dump
tests/emu/test_crash.py test_port.py N    label emu
tests/build/diag/                    N    compile-only sets: all options on, per CPU; diag present / absent pair
tests/tools/test_kw_cli.py test_kw_doctor.py test_kw_new.py test_kw_boards.py test_port_contract.py
            test_port_report.py test_app_outside.py test_incremental.py test_mline.py test_xfer_host.py
            test_logdec.py test_crashdec.py test_release.py test_zero_cost.py test_ci_file.py test_docs.py
            test_update.py test_map.py   N
tests/tools/data/                    N    app_outside/, root_outside/ (board, SoC, binding, driver), port_cases/<rule>/
ci/github/kw-rtos.yml                N    workflow, not enabled (3.10)
ci/github/toolchain.sh               N    fetches the Arm GNU toolchain archive, checks its SHA-256 (PIN-ME); the one step that is no kw command
doc/COMMANDS.md doc/porting/CONTRACT.md doc/porting/STATUS.md   N generated, committed
doc/porting/GUIDE.md doc/porting/evidence/<board>/   N  the guide of this project; stored logs
doc/ops/OPERATING.md doc/ops/RUNBOOK.md   N  release, update, log, status, crash, supervision; symptom table (3.11)
boards/*/board.cmake (emu boards)    C    set(KW_RUNNER_RUN kwemu)
release/kwrelease.py contract.py selftest.py README.md ci/product.yml   N  top of the repository, outside the projects
docs/PORTING.md                      N    top of the repository: a new chip through kw-rom, kw-bl1, kw-rtos, chain-test (3.12)
```

Nothing is moved or renamed. `tests/port` is added for every board by one line of the integrator in the tree's
`CMakeLists.txt`, not in `kw_tree.cmake`, which every outside application includes.

## 3. Interfaces

### 3.1 On-chip headers

Every header starts with `#include "kw/kw_config.h"`. "Any context" excludes fault handlers unless said otherwise, and
always excludes a handler more urgent than `KW_CFG_KERNEL_IRQ_PRIO` (it may call no `kw_` function, arch-locks 3.4).

Option 0. A header still compiles, and every function that an application or a driver calls in its normal flow exists as
an empty `static inline` with a fixed result, so callers need no `#if`: `kw_log_flush()`, `kw_log_dump()`,
`kw_sup_purge_range()`, `kw_crash_resets()`, `kw_recovery_level()`, `kw_diag_init()` give 0; `kw_sup_start()`,
`kw_sup_unregister()`, `kw_crash_clear()` give `KW_OK`; `kw_sup_register()` gives id 0; `kw_crash_get()` gives NULL;
`kw_crash_healthy()`, `kw_sup_checkin()`, `kw_log_purge_range()`, `kw_log_kick()` do nothing; the `KW_LOG_*`, `KW_COUNT*`
macros expand to nothing. Everything else (`kw_crash_capture*()`, `kw_crash_set_action()`, `kw_crash_boot()`,
`kw_crash_sync()`, `kw_recovery_act()`, `kw_recovery_panic()`, `kw_xfer_get()`) is not declared without its option: a call
is a compile error on purpose (who calls them has decided to have the option).

Host builds (`KW_CFG_SIM_BUS`, the way `kw/linker.h` does it). The object format of the owner's machine takes no ELF
section names [X check, SY-17], so there `KW_LOG_STR_ATTR` and the section attribute of `kw_image_info` are empty,
`KW_PORT_TODO()` is a `_Static_assert`, `KW_COUNTER()` is a plain static word, and `__kw_build_id`, `__kw_cnt_start`,
`__kw_cnt_end` are objects of `tests/harness` (20 bytes; an array of 8 words that a test fills). Host tests pin
`KW_CFG_LOG_TEXT=1`. Dictionary mode, the counter section and the unloaded sections are tested where they exist: in the
target build (`tests/build/diag`, test MAP) and on the emulator (6.4).

```c
/* ---- include/kw/kw_version.h: the version of kw-rtos, the ONE place. Tools read the first three lines. ---- */
#define KW_VERSION_MAJOR 0
#define KW_VERSION_MINOR 1
#define KW_VERSION_PATCH 0
#define KW_VERSION_EXTRA "-dev"             /* "" in a release */
#define KW_VERSION_NUMBER ((KW_VERSION_MAJOR << 16) | (KW_VERSION_MINOR << 8) | KW_VERSION_PATCH)
#define KW_VERSION_STR_(x) #x
#define KW_VERSION_STR(x)  KW_VERSION_STR_(x)
#define KW_VERSION_STRING  KW_VERSION_STR(KW_VERSION_MAJOR) "." KW_VERSION_STR(KW_VERSION_MINOR) "." \
                           KW_VERSION_STR(KW_VERSION_PATCH) KW_VERSION_EXTRA

/* ---- include/kw/ident.h (KW_CFG_IMAGE_INFO): who this image is ---- */
#define KW_IMAGE_INFO_MAGIC     0x4949574Bu /* bytes 4B 57 49 49 "KWII" */
#define KW_IMAGE_F_DIRTY        0x0001u     /* built from a work tree with changes */
#define KW_IMAGE_F_PLACEHOLDER  0x0002u     /* the devicetree says kw,placeholder */
#define KW_IMAGE_F_NO_SOURCE    0x0004u     /* no commit id was available at build time */
struct kw_image_info {              /* 28 bytes in section .kw_info; the 36-byte build id note follows directly */
    uint32_t magic;                 /*  0  KW_IMAGE_INFO_MAGIC */
    uint8_t  size;                  /*  4  28 */
    uint8_t  cpu;                   /*  5  KW_CPU_KIND_* of the build */
    uint16_t flags;                 /*  6  KW_IMAGE_F_* */
    uint32_t kw_version;            /*  8  KW_VERSION_NUMBER */
    uint32_t image_version;         /* 12  KW_CFG_BOOT_VERSION: the version field of the image header */
    uint32_t source_id;             /* 16  first 8 hex digits of the commit id as a number; 0 unknown */
    uint16_t chip_id;               /* 20  chip id of the build (boot identity) */
    uint16_t board_id;              /* 22  board id of the build */
    uint32_t tick_hz;               /* 24  KW_CFG_TICK_HZ: what a tick in a log or status line means */
};
#if KW_CFG_IMAGE_INFO
extern const struct kw_image_info kw_image_info;
extern const uint8_t __kw_build_id[20];     /* linker script: the id bytes of the note */
/* The 20 bytes of the GNU build id of this image. Any context, fault handlers included. */
static inline const uint8_t *kw_build_id(void) { return __kw_build_id; }
/* Its first four bytes as a number whose hex text equals the first 8 hex digits of the id; 0 without
 * KW_CFG_IMAGE_INFO. Any context, fault handlers included. */
static inline uint32_t kw_build_word(void)
{
    return ((uint32_t)__kw_build_id[0] << 24) | ((uint32_t)__kw_build_id[1] << 16) |
           ((uint32_t)__kw_build_id[2] << 8) | __kw_build_id[3];
}
#else
static inline uint32_t kw_build_word(void) { return 0u; }
#endif

/* ---- include/kw/mline.h (component mline): build one machine line `$K<type>,...*hhhh\n` (3.2) ---- */
#define KW_MLINE_MAX 128u           /* longest line with its line feed and NUL */
struct kw_mline {                   /* 130 bytes; storage of the caller (stack or static) */
    uint8_t len;                    /* characters in buf so far */
    uint8_t cut;                    /* 1: a field did not fit; a cut string ends with "~ */
    char    buf[KW_MLINE_MAX];
};
/* Start a line of the given type (one upper-case letter). All five: any context, no lock, no global state. */
void kw_mline_begin(struct kw_mline *m, char type);
/* Append `,` and value as lower-case hex without leading zeros (0 -> "0"). */
void kw_mline_hex(struct kw_mline *m, uint32_t value);
/* Append `,` and a word of letters, digits, '.', '-', '_' as it is. */
void kw_mline_word(struct kw_mline *m, const char *word);
/* Append `,"` + at most max characters of s + `"`. A byte below 0x20, above 0x7E, `"` or `\` becomes `\xx` (two hex
 * digits). Must be the LAST field. What does not fit is cut and the field then ends with `"~`. */
void kw_mline_str(struct kw_mline *m, const char *s, uint32_t max);
/* Append `*`, the low 16 bits of kw_crc32() over the characters after `$`, a line feed and a NUL. Returns the
 * number of characters before the NUL (at most KW_MLINE_MAX - 1). */
uint32_t kw_mline_end(struct kw_mline *m);

/* ---- include/kw/log.h (KW_CFG_LOG_LEVEL > 0) ---- */
#define KW_LOG_ERR_LEVEL 1u         /* something failed */
#define KW_LOG_WRN_LEVEL 2u         /* unexpected, handled */
#define KW_LOG_INF_LEVEL 3u         /* state changes worth a line */
#define KW_LOG_DBG_LEVEL 4u         /* for the developer */
#define KW_LOG_DICT_BASE ((uintptr_t)KW_CFG_LOG_DICT_BASE) /* address of the unloaded string section: a format
                                       word in [base, base + 1 MiB) is a dictionary number. The value is an OPTION
                                       (int without suffix, default 0xFFF00000): header, linker template and host
                                       read the same number; a chip with memory there sets another one in soc.cmake */
#define KW_LOG_FMT_GONE  1u         /* the string no longer exists: its module was unloaded, also before a warm reset */
#define KW_LOG_FMT_BOOT  2u         /* start marker; arguments: kw_build_word(), reset reason */
/* A source may lower its own limit: #define KW_LOG_LEVEL 2 before this include. In a module (KW_MODULE_BUILD)
 * the limit is KW_LOG_LEVEL alone (default 0) and the strings are loaded with the module. */
/* KW_LOG_ERR(fmt, ...), KW_LOG_WRN, KW_LOG_INF, KW_LOG_DBG: record a message. fmt is a string literal in printf
 * form WITHOUT a line feed; 0 to 7 arguments, each an integer or pointer of at most 32 bits (a wider one is a
 * compile error); %s only for a string that lives as long as the image (the chip stores the pointer). The
 * compiler checks arguments against fmt. Above the limit of the file a call compiles to nothing; otherwise it
 * costs one function call and stores 8 + 4 x arguments bytes. fmt has NO length modifier: %d %i %u %x %X %c %p
 * %s %% only; an argument of type long or unsigned long (uint32_t and int32_t on the target) is checked as int
 * or unsigned (KW_LOG_A), so one spelling compiles for target and host. Any context on any core, also with
 * interrupts masked or a spinlock held: takes the log's own spinlock only, never the kernel lock, never blocks.
 * NOT in a fault handler, not in a handler more urgent than KW_CFG_KERNEL_IRQ_PRIO, not in kernel/ and arch/
 * sources. With KW_CFG_LOG_SYNC the call also outputs, but only where kw_drv_can_block() is 1 (a thread with
 * nothing masked); elsewhere the record waits as without the option. */
#define KW_LOG_ERR(...) KW_LOG_CALL(KW_LOG_ERR_LEVEL, __VA_ARGS__)
#define KW_LOG_WRN(...) KW_LOG_CALL(KW_LOG_WRN_LEVEL, __VA_ARGS__)
#define KW_LOG_INF(...) KW_LOG_CALL(KW_LOG_INF_LEVEL, __VA_ARGS__)
#define KW_LOG_DBG(...) KW_LOG_CALL(KW_LOG_DBG_LEVEL, __VA_ARGS__)
/* The machinery (complete; nothing else is generated): */
#define KW_LOG_N_(a1, a2, a3, a4, a5, a6, a7, n, ...) n
#define KW_LOG_N(...)   KW_LOG_N_(__VA_ARGS__ __VA_OPT__(,) 7, 6, 5, 4, 3, 2, 1, 0)
#define KW_LOG_W(x)     ((uintptr_t)(x) + 0u * sizeof(char[sizeof(0 ? (x) : (x)) <= sizeof(uintptr_t) ? 1 : -1]))
#define KW_LOG_A(x)     _Generic((x), long: (int)(uintptr_t)(x), unsigned long: (unsigned)(uintptr_t)(x), default: (x))
#define KW_LOG_K0()                 /* K: the arguments as the format check sees them [X e4] */
#define KW_LOG_K1(a)    , KW_LOG_A(a)
#define KW_LOG_K2(a, b) , KW_LOG_A(a), KW_LOG_A(b)
/* ... KW_LOG_K3 to KW_LOG_K7 in the same form */
#define KW_LOG_C0()                 /* C: the arguments as they are stored */
#define KW_LOG_C1(a)    , KW_LOG_W(a)
#define KW_LOG_C2(a, b) , KW_LOG_W(a), KW_LOG_W(b)
/* ... KW_LOG_C3 to KW_LOG_C7 in the same form */
#define KW_LOG_CAT_(a, b) a##b
#define KW_LOG_CAT(a, b)  KW_LOG_CAT_(a, b)
#define KW_LOG_CALL(level, fmt, ...) do { \
    if ((level) <= KW_LOG_LIMIT) { \
        static const char kw_log_fmt_[] KW_LOG_STR_ATTR = fmt; \
        if (0) { kw_log_check(fmt KW_LOG_CAT(KW_LOG_K, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); } \
        kw_log_write(kw_log_fmt_, ((level) << 4) | KW_LOG_N(__VA_ARGS__) \
                     KW_LOG_CAT(KW_LOG_C, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); \
    } } while (0)
/* KW_LOG_LIMIT: the smaller of KW_CFG_LOG_LEVEL and the file's KW_LOG_LEVEL. KW_LOG_STR_ATTR:
 * __attribute__((section(".kw_logstr"))) unless KW_CFG_LOG_TEXT, KW_MODULE_BUILD or KW_CFG_SIM_BUS (then empty). */
static inline void kw_log_check(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static inline void kw_log_check(const char *fmt, ...) { (void)fmt; }
/* The one entry behind the macros. meta = level << 4 | number of arguments; the arguments follow as uintptr_t.
 * Dropped when level is above the run-time level. Contexts as the macros. */
void kw_log_write(const char *fmt, uint32_t meta, ...);
/* Run-time level, 0 to KW_CFG_LOG_LEVEL; 0 until kw_diag_init() has run. A plain byte: any context. */
extern uint8_t kw_log_level;
/* Output every record that was not output yet, in this context. Returns the number of records; 0 also when
 * another context is doing it or kw_log_can_output() is 0 (the records then stay and are output later).
 * Thread, or boot after the console was probed; blocks as kw_log_output() does. The system work queue calls
 * it after kw_log_kick(); without KW_CFG_WORKQ the application calls it. */
uint32_t kw_log_flush(void);
/* For the kernel only (R-KN-4): called in the tick handler of every core and in the idle loop where it decides
 * to sleep. If records wait, output is possible and no flush is on its way, it submits the flush to the system
 * work queue. Handler or idle thread, no lock of the caller held. Does nothing without KW_CFG_WORKQ. */
void kw_log_kick(void);
/* Give every record that is still in the ring, oldest first, as `$KH` lines to out (history, also of the run
 * before a warm reset with KW_CFG_LOG_KEEP). Consumes nothing. Returns the number of lines. Thread. */
uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx);
/* Weak. Where lines go: default kw_serial_write_atomic(KW_DT_CONSOLE, line, len); nothing without a console.
 * Called by kw_log_flush() only, in its context (thread or boot), one whole line per call; may block. */
void kw_log_output(const char *line, uint32_t len);
/* Weak. 1 when kw_log_output() can work now; default: the console device is ready (one byte read). Called by
 * kw_log_flush() and by kw_log_kick(): any context; must not block and must not take a lock. */
int kw_log_can_output(void);
/* Unload protocol of modules, step 6 (shared 16): format strings inside [lo, hi) become KW_LOG_FMT_GONE. Returns when a
 * flush that took a record before has put its line out: afterwards nobody reads the range. Thread; may sleep. */
void kw_log_purge_range(uintptr_t lo, uintptr_t hi);

/* ---- include/kw/counters.h (KW_CFG_COUNTERS): named event counters without registration ---- */
/* At file scope: KW_COUNTER(uart_overrun);  in code: KW_COUNT(uart_overrun);  The word lies in one section that
 * `status` dumps; a host tool names it by its ELF symbol. Not atomic: counts may be lost between cores. Any
 * context, fault handlers included. With the option 0 both expand to nothing. */
#if KW_CFG_COUNTERS
#if KW_CFG_SIM_BUS                  /* host: a plain word; tests/harness supplies the two symbols as an array */
#define KW_COUNTER(name) static uint32_t name
#else
#define KW_COUNTER(name) static uint32_t name __attribute__((section(".bss.kw_cnt." #name), used))
#endif
#define KW_COUNT(name)   ((void)(name)++)
extern uint32_t __kw_cnt_start[], __kw_cnt_end[];
#else
#define KW_COUNTER(name) _Static_assert(1, #name)
#define KW_COUNT(name)   ((void)0)
#endif

/* ---- include/kw/crash.h (KW_CFG_CRASH_RECORD; needs KW_CFG_IMAGE_INFO): byte layout in 3.3 ---- */
#define KW_CRASH_FAULT        1u    /* CPU fault in a thread of the firmware; code = vector */
#define KW_CRASH_FAULT_MODULE 2u    /* CPU fault in code of a loaded module; code = vector */
#define KW_CRASH_FAULT_FATAL  3u    /* CPU fault that cannot be survived (handler, kernel, no frame); code = vector */
#define KW_CRASH_FATAL        4u    /* kw_fatal_hook() called by any area; code = its code (kw/kw.h and the areas' lists) */
#define KW_CRASH_SUPERVISION  5u    /* a supervised client did not check in; code = client id, name = its name */
#define KW_CRASH_PANIC        6u    /* kw_recovery_panic(); name = reason, aux[0] = value */
#define KW_CRASH_F_FRAME      0x01u /* registers are valid */
#define KW_CRASH_F_THREAD     0x02u /* thread code, not a handler */
#define KW_CRASH_F_OVERFLOW   0x04u /* the thread ran out of stack (no stack excerpt is taken) */
#define KW_CRASH_F_RECOVER    0x08u /* killing the thread was possible */
#define KW_CRASH_F_TRIAL      0x10u /* a stage ran on trial (fw_how or bl1_how == 2) */
#define KW_CRASH_F_LATER      0x20u /* not the first crash of its run: it replaced the record of a survived crash */
#define KW_CRASH_NEW          0x5243574Bu   /* "KWCR": a record nobody stored yet */
#define KW_CRASH_SAVED        0xADBCA8B4u   /* ~KW_CRASH_NEW, every bit differs: copied to the crash partition */
#define KW_CRASH_MIN          64u
#define KW_CRASH_MAX          1024u
struct kw_crash_head {              /* 52 bytes, first bytes of a record */
    uint8_t  build_id[8];           /*  0  first 8 bytes of kw_build_id() */
    uint32_t kw_version;            /*  8  KW_VERSION_NUMBER */
    uint32_t image_version;         /* 12  KW_CFG_BOOT_VERSION */
    uint32_t time;                  /* 16  kw_arch_time_us() >> 10: units of 1.024 ms since the start */
    uint32_t thread;                /* 20  address of the thread object, 0 none */
    char     name[12];              /* 24  thread name, client name or panic reason; cut, NUL padded */
    uint8_t  cause;                 /* 36  KW_CRASH_* */
    uint8_t  code;                  /* 37  see cause */
    uint8_t  core;                  /* 38 */
    uint8_t  flags;                 /* 39  KW_CRASH_F_* */
    uint8_t  action;                /* 40  KW_RECOVER_* that was taken, 0xFF not recorded */
    uint8_t  nregs;                 /* 41  32-bit words of registers after this head */
    uint8_t  nstack;                /* 42  32-bit words of stack excerpt after the registers */
    uint8_t  resets;                /* 43  abnormal starts in a row before this one */
    uint32_t aux[2];                /* 44  cause specific */
};
struct kw_crash_tail {              /* the 16 bytes below KW_CRASH_TOP: same place in every image of a chip */
    uint16_t size;                  /* -16 bytes of the record, from its head to the magic: 64..1024, multiple of 4 */
    uint8_t  format;                /* -14 1 */
    uint8_t  arch;                  /* -13 1 Arm (registers as kw_fault_info_t), 2 RISC-V, 127 host */
    uint32_t crc;                   /* -12 kw_crc32 of the size - 8 bytes before this word */
    uint32_t magic;                 /*  -8 KW_CRASH_NEW, KW_CRASH_SAVED; anything else: no record */
    uint32_t ledger;                /*  -4 0x4B << 24 | counted << 23 | age << 16 | n << 8 | check. n: abnormal
                                     *     starts in a row. age: starts since the record was sealed (0 this run, 1
                                     *     the run before, 127 older or unknown). check: makes the low three bytes
                                     *     add up to 0xFF modulo 256. Not part of the record */
};
#ifndef KW_CRASH_TOP                /* a host test points it into an array */
#define KW_CRASH_TOP ((uintptr_t)(KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE - 4096u))
#endif
/* The record in RAM, or NULL (magic, size or CRC wrong). *size (may be NULL) gets its bytes. The record of
 * ANY image of this chip is found, whatever its KW_CFG_CRASH_SIZE. Any context. */
const struct kw_crash_head *kw_crash_get(uint32_t *size);
/* Forget the record in RAM and, with KW_CFG_CRASH_SAVE, in the partition. KW_OK; else the result of the
 * partition call (the record in RAM is gone in every case, the copy may still be there). Thread; with
 * KW_CFG_CRASH_SAVE it blocks for an erase. */
int kw_crash_clear(void);
/* Write the record of a CPU fault: registers = the 14 words of *info before its member thread, then stack words
 * from info->sp upwards as far as they fit and lie in data RAM. Returns at once when a record of this run that
 * ends the run stands, or when another core is writing at this moment (4.3). Takes no lock, uses no atomic
 * operation, reads no device. Fault handler only: called by kw_fault_handle() before kw_fault_hook(). */
void kw_crash_capture_fault(const kw_fault_info_t *info);
/* Write a record without registers; the same rule for a record that stands. name NULL: the name of thread
 * (which may be NULL). Any context, fault handlers included, also with the kernel lock held and before
 * kw_diag_init(). Called by kw_fatal_hook() (the kernel's weak default and the one of KW_CFG_RECOVERY; an
 * application with a hook of its own calls it itself), by supervision and by kw_recovery_panic(). */
void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name,
                      uint32_t aux0, uint32_t aux1);
/* Note the action in the record of this run and renew its CRC. KW_RECOVER_KILL and KW_RECOVER_UNLOAD mark the
 * crash as survived: a later crash may then replace the record. Nothing happens without a record of this run,
 * or on a core that did not write it while another core owns the area. Contexts as kw_crash_capture(). */
void kw_crash_set_action(uint32_t action);
/* Start of a run: update the ledger. abnormal_reset: the reset reason is watchdog or lock-up. Rules: a crash
 * counted when it was captured is not counted twice; an abnormal reset without record counts one; any other
 * start sets the count to 0. A record found at this moment becomes one run older (age + 1). Returns the count
 * (0..255). Boot context, core 0, before another core runs; called once, by kw_diag_init(). */
uint32_t kw_crash_boot(uint32_t abnormal_reset);
/* Abnormal starts in a row as of now. Any context. */
uint32_t kw_crash_resets(void);
/* The system works: count = 0. The application calls it where it calls kw_update_confirm(). Any context. */
void kw_crash_healthy(void);
#if KW_CFG_CRASH_SAVE               /* needs a partition labelled "crash" and KW_CFG_STORAGE */
/* After the storage devices are ready: a KW_CRASH_NEW record in RAM is written to the partition and becomes
 * KW_CRASH_SAVED; if RAM holds no record (power was lost) the saved one is read back into RAM. KW_OK also
 * when there was nothing to do; KW_EINVAL: KW_CFG_CRASH_SIZE is no multiple of the partition's unit; else the
 * result of the partition call. Thread; blocks for an erase and a write. */
int kw_crash_sync(void);
#endif

/* ---- include/kw/supervise.h (KW_CFG_SUPERVISE) ---- */
/* Start supervision: a kernel timer every period_ms (1..60000). wdt: the watchdog to start and feed while no
 * client is late, or NULL (supervision without hardware watchdog). KW_OK; KW_EINVAL: period, or the time-out
 * of wdt is known and below 3 periods; KW_EBUSY: started already; KW_EPERM: wdt is not NULL and this start is a
 * trial whose watchdog runs (kw_wdt_trial_hold()): confirm first; else the result of kw_wdt_start(). Thread
 * or boot (the timer runs once the kernel does). A firmware whose loader may have armed the watchdog calls
 * it in main() between kw_dev_init(0), which probes every watchdog, and kw_kernel_start(): kw_dev_init(1) can
 * last longer than the time-out (bus-class 4.13; INT-03). Do not also use kw_wdt_service_start(). At recovery level
 * KW_RECOVERY_LAST the watchdog is neither started nor fed (D19); the result is KW_OK all the same. */
int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms);
/* Add a client that must check in at least every timeout_ms (rounded up to periods, 1..255 periods). name: a
 * string that stays valid; it goes into the crash record. A module passes a string that lies in the module, else the
 * purge of its unload does not find the client. Returns the id (0..KW_CFG_SUP_CLIENTS - 1);
 * KW_EINVAL; KW_ENOSPC (a negative value is no id). Thread, after kw_sup_start(); several threads may register
 * at the same time. The first check-in is due one time-out from now, never earlier. */
int kw_sup_register(const char *name, uint32_t timeout_ms);
/* "I am alive": one byte store. id from kw_sup_register(); a value outside 0..KW_CFG_SUP_CLIENTS - 1 (an error
 * code nobody checked) is ignored; an id is dead after kw_sup_unregister(). Any context. */
void kw_sup_checkin(int id);
/* Remove a client (before a long planned pause, before a module ends). KW_OK; KW_EINVAL. Thread. */
int kw_sup_unregister(int id);
/* Unload protocol of modules, first call of step 4 and again in step 6 (shared 16): clients whose name lies in [lo, hi)
 * are removed. Returns their number, which does not count as "alive". Thread. */
uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi);
/* Weak; called once, in the timer's context, after the record (KW_CRASH_SUPERVISION) was written and feeding
 * stopped. Default without KW_CFG_RECOVERY: nothing (the hardware watchdog resets); with it:
 * kw_recovery_act(KW_CRASH_SUPERVISION). */
void kw_sup_miss_hook(int id, const char *name);

/* ---- include/kw/recovery.h (KW_CFG_RECOVERY; needs KW_CFG_CRASH_RECORD) ---- */
#define KW_RECOVER_HALT   0u        /* the failing core stops with interrupts masked (today's behaviour); a running
                                       hardware watchdog still resets */
#define KW_RECOVER_KILL   1u        /* end the faulting thread. Only for a recoverable CPU fault in a thread that
                                       holds no mutex; for every other cause or state: KW_RECOVER_RESET */
#define KW_RECOVER_UNLOAD 2u        /* KILL, then unload the module (from the system work queue). For module code:
                                       only when the thread is the module's own and no other unload is pending,
                                       else KW_RECOVER_RESET; a failed unload resets. A fault outside a module:
                                       as KW_RECOVER_KILL */
#define KW_RECOVER_RESET  3u        /* system reset by kw_arch_reset(); storage is synced first (kw_boot_reset())
                                       only from kw_recovery_panic() where kw_drv_can_block() is 1. At level
                                       KW_RECOVERY_LAST: KW_RECOVER_HALT */
struct kw_recovery_rule { uint8_t cause; uint8_t action; };     /* KW_CRASH_*, KW_RECOVER_* */
/* The policy: first entry whose cause fits; the entry with cause 0 ends the table and is the default. Weak:
 * an application defines its own. Default: { KW_CRASH_FAULT_MODULE, KW_RECOVER_UNLOAD }, { 0, KW_RECOVER_RESET }. */
extern const struct kw_recovery_rule kw_recovery_rules[];
#define KW_RECOVERY_NORMAL 0u
#define KW_RECOVERY_SAFE   1u       /* KW_CFG_RECOVERY_SAFE_AFTER abnormal starts in a row: start the least */
#define KW_RECOVERY_LAST   2u       /* KW_CFG_RECOVERY_HALT_AFTER: the next failure halts instead of resetting */
/* Level of this run, fixed by kw_diag_init(). Any context. The application decides what it leaves out. */
uint32_t kw_recovery_level(void);
/* Apply the policy for a cause outside the CPU fault path (KILL and UNLOAD become RESET): notes the final
 * action in the record; RESET resets with kw_arch_reset() (from the safe level on the loader skips its start list,
 * because it asks kw_recovery_level()); HALT stops the calling core with interrupts masked. Does not
 * return. Any context, also with the kernel lock held; takes no lock and calls nothing of the kernel. */
void kw_recovery_act(uint32_t cause);
/* A failure the application found itself: record (KW_CRASH_PANIC, reason, value), then the policy as
 * kw_recovery_act(); a reset from a context that may block goes through kw_boot_reset() (storage synced).
 * Does not return. Any context. */
void kw_recovery_panic(const char *reason, uint32_t value);
/* With KW_CFG_RECOVERY the component defines kw_fault_hook() and kw_fatal_hook(); an application that wants its
 * own hooks leaves the option 0. With KW_CFG_USERSPACE it also defines kw_user_fault_hook() (kw/user.h): the fault of an
 * isolated program is recorded with action KILL; the program ends by itself and the loader reaps it (IP-3). With the option 0 the application calls kw_crash_capture() in its kw_fatal_hook() if it wants fatal errors recorded,
 * and may call kw_crash_set_action() and kw_arch_reset() itself. */

/* ---- include/kw/xfer.h (KW_CFG_XFER): checked blocks over a console (4.5) ---- */
/* Ask the other side for bytes [off, off + len) of its file and store them in buf: prints `$KX,off,len`, reads
 * one frame, checks length, offset and CRC; up to 8 attempts, each after 50 ms of silence. KW_OK; KW_ETIMEOUT;
 * KW_EINVAL: len is 0 or above 1024, or io has no getc. Thread; io->getc must block with a time-out in ticks. */
int kw_xfer_get(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len);

/* ---- include/kw/diag.h ---- */
/* Once, in main() after kw_kernel_init() and before kw_dev_init(0): ledger and recovery level
 * (kw_crash_boot()), log ring and start marker, run-time log level, shell commands of 3.2. Returns
 * kw_recovery_level() (0 without KW_CFG_RECOVERY). Boot context, core 0. Messages logged from here on are
 * stored; they are output once the kernel runs, the console is ready and the system work queue exists
 * (kw_sys_workq_start() comes before the kernel starts, foundation 7). Nothing is submitted before that, so the
 * order of kw_diag_init() and kw_sys_workq_start() does not matter. With every option 0 it is an empty inline
 * function. */
uint32_t kw_diag_init(void);

/* ---- include/kw/port.h: mark of an unfinished part of a port; 0 bytes in the image ---- */
/* Inside a function or at file scope: KW_PORT_TODO("soc.core_release");  The string (a contract id, or free
 * text) goes to the unloaded section .kw_todo; `kw port check` lists it as PLACEHOLDER. */
#if KW_CFG_SIM_BUS                  /* host: no ELF section names */
#define KW_PORT_TODO(id) _Static_assert(1, id)
#else
#define KW_PORT_TODO_(id, n) \
    static const char kw_port_todo_##n[] __attribute__((section(".kw_todo"), used)) = id
#define KW_PORT_TODO__(id, n) KW_PORT_TODO_(id, n)
#define KW_PORT_TODO(id) KW_PORT_TODO__(id, __COUNTER__)    /* not __LINE__: a header and the source that includes it
                                                               may hold marks on equal line numbers [X check, SY-30] */
#endif
```

### 3.2 Device commands and machine lines

Shell commands (`KW_CFG_DIAG_SHELL`; `xfer` with `KW_CFG_XFER`). Results are the shell's (`KW_OK` or a code).

```
version            one $KV line
status             $KV, $KS up, $KS boot (valid information block only), $KS core, $KS thr, $KS dev, $KS sup, $KS mem, $KN, $KS end
log                every record still in the ring as $KH lines
log <0..4>         run-time level
crash              the record as $KC lines; KW_ENOENT when there is none
crash clear        kw_crash_clear()
reset              kw_boot_reset(); without KW_CFG_BOOT kw_arch_reset()
xfer <command...>  runs <command>; the binary data it asks for comes in checked blocks (4.5)
```

Line = `$K` + type + fields + `*` + 4 hex digits + optional CR + LF (D14). Numbers are hex. A tool ignores unknown types
and extra fields. The commands of this area write each machine line with one `kw_shell_write()` (R-SH-2), without CR; a
line that goes through `kw_shell_puts()` gets the shell's CR before the LF, which the host accepts (4.1).

| Type | Fields after the type | Meaning |
|---|---|---|
| `V` | kw_version, image_version, id_hi, id_lo, source_id, flags, chip << 16 \| board, cpu, tick_hz | identity of the BUILD; id_hi and id_lo print as the first 16 hex digits of the build id. Chip and board are constants of the image: what the device is stands in `$KS,boot` (OP-09) |
| `L`, `H` | tick, core << 4 \| level, argument 0 .., format | log record. `L`: output as it happens, tick in full. `H`: from `log`, may repeat an `L`; its tick is the 23 stored bits only (the clock of a run before a reset is gone), records come in order and a start marker (format 2) begins each run. format = the string in quotes, or a number: dictionary address, 1 gone, 2 start marker |
| `O` | n | n records were overwritten before they were output |
| `S` | `up`, tick, cores online, fault count, abnormal starts in a row, crash record (0 none, 1 new, 2 saved), age of the record (0 this run, 1 the run before, .. 127), recovery level | one per `status` |
| `S` | `boot`, rom, medium << 24 \| reset << 16 \| cores << 8 \| flags, bl1_slot << 24 \| bl1_how << 16 \| fw_slot << 8 \| fw_how, reject[0..3] as one number, bl1_version, board id | information block (boot contract 5.2); `rom` = chip id << 16 \| ROM version. The last field is `kw_board_boot_id()`, what the updater compares; an image without `KW_CFG_UPDATE` leaves it out |
| `S` | `core`, n, online, switches, ready, idle_ticks | per core |
| `S` | `thr`, object, state << 16 \| prio << 8 \| cpu, stack size, stack never used, switches, run_ticks, "name" | per thread |
| `S` | `dev`, index in `kw_devices[]`, address of the device object, state, last error (two's complement) | per device (`KW_DEV_*`). The chip holds no device names (shared 11:20 point 4, the table of /dev names is gone): the host names the object by its ELF symbol `kw_dev_<label>` |
| `S` | `sup`, id, period, left, "name" | per supervised client |
| `S` | `mem`, kind (1 heap, 2 queue, 3 module arena), object, size, free or used now, least free or most used | one per mark that exists (R-KN-3, R-MS-3); none today |
| `S` | `end`, n | n = the `$KS` and `$KN` lines of this sample between `up` and `end`, both excluded; `$KV` and foreign `$KL` lines do not count. A tool accepts a sample only with a matching n |
| `N` | index, up to 8 counters | counters index .. index + 7 of `.bss.kw_cnt`; lines of zeros are left out |
| `C` | size, offset, up to 8 words | bytes offset .. offset + 31 of the crash record as little-endian words |
| `X` | offset, length | "send me this block"; `X`, bytes taken, 0, result ends a transfer. result: the error of the transport, else the result of the command's `write()` / `end()` (R-SH-1) |
| `T` | level, `pass` \| `fail` \| `skip`, code, "item" | conformance item; code: line of the failed check, or skip reason 1 option off, 2 hardware absent, 3 needs the operator, 4 no fixture |
| `T` | `board`, cores of the build, "board name" | first `$KT` of a conformance run: `KW_BOARD` of the build (the identity numbers of `$KV` may be shared by silicon revisions) |
| `T` | `end`, level reached, passed, failed, skipped | end of a conformance run |

### 3.3 Layouts

**Crash area** (A = `KW_CRASH_TOP` = base of data RAM + its size - 4096; all words little endian):

```
A - KW_CFG_CRASH_SIZE   struct kw_crash_head (52 bytes)
        + 52            registers: nregs words (Arm: r0 r1 r2 r3 r12 lr pc xpsr sp cfsr hfsr mmfar bfar exc_return)
        + 52 + 4*nregs  stack: nstack words read upwards from the stack pointer at the fault
        ...             zero
A - 16                  size (2) = KW_CFG_CRASH_SIZE - 4, format (1), arch (1)
A - 12                  crc: CRC-32 of [A - 4 - size, A - 12)
A - 8                   magic
A - 4                   ledger: count of abnormal starts, age of the record, check byte
A .. A + 4095           loader data area: rewritten by ROM and BL1 at every start (boot contract 6); for the running
                        firmware the second free region __kw_data_top_start .. __kw_data_top_end
```

**Transfer frame** (host to device): `02`, length n (2 bytes, little endian, 1..1024), offset (4 bytes), n data bytes,
CRC-32 of the 6 + n bytes after the `02` (4 bytes, little endian). The device accepts a frame only if length and offset
equal what it asked for and the CRC fits.

**Identity in a raw image**: `struct kw_image_info` (magic `4B 57 49 49`, size 28) at a multiple of 4, directly followed by
`04 00 00 00 14 00 00 00 03 00 00 00 47 4E 55 00` and the 20 id bytes. `kw version FILE` searches a `.bin` or the payload
of a `.img` for exactly this; in an ELF it reads `.kw_info` and the note.

**Linker template** (`arch/common/image.ld.in`, for the integrator). The complete changed part, as it was linked for
Cortex-M0 with the objects of the sketch and `--orphan-handling=error --fatal-warnings` [X e4]: 2 cores, 1 core, a separate
`SHARED` region, crash record off, and a data RAM that is full. Results: `.kw_shared` stays where it is today
(0x20000750 with two cores), `__kw_data_free_start` 0x20000760, `__kw_data_free_end` 0x2000EF00, `__kw_data_top_start`
0x2000F000; with the record off both ends are 0x20010000 as today; the full RAM stops the link with the `ASSERT`. The
first version put the crash section BEFORE `.kw_shared` and left a negative free area on every board of the tree
[X check, SY-01]; the ORDER below is the point.

```
    /* behind .rodata, in the load region: */
#if KW_CFG_IMAGE_INFO
    .kw_info : ALIGN(4) { KEEP(*(.kw_info)) } > LOAD
    .note.gnu.build-id : { __kw_build_note = .; KEEP(*(.note.gnu.build-id)) } > LOAD
    __kw_build_id = __kw_build_note + 16;
#endif
    /* inside .bss, before *(.bss .bss.*): */  __kw_cnt_start = .; *(SORT(.bss.kw_cnt.*)) __kw_cnt_end = .;

    /* .kw_noinit as today; the old line  __kw_data_free_end = ORIGIN(DATA) + LENGTH(DATA);  goes. Then: */
    __kw_data_free_start = .;
    .kw_shared (NOLOAD) : ALIGN(4) { /* as today */ } > SHARED
#ifndef KW_DT_SHARED_RAM_BASE
    __kw_data_free_start = .;
#endif
    /* AFTER both assignments of __kw_data_free_start. Constants only: the location counter is not used. */
    __kw_data_top_end = ORIGIN(DATA) + LENGTH(DATA);
#if KW_CFG_CRASH_RECORD
    __kw_data_top_start = __kw_data_top_end - 4096;             /* the loader data area */
    __kw_data_free_end = __kw_data_top_start - KW_CFG_CRASH_SIZE;
    .kw_crash __kw_data_free_end (NOLOAD) : { . += KW_CFG_CRASH_SIZE; } > DATA
#else
    __kw_data_top_start = __kw_data_top_end;                    /* empty second region: one piece, as today */
    __kw_data_free_end = __kw_data_top_end;
#endif
    ASSERT(__kw_data_free_start <= __kw_data_free_end, "data RAM is full: the sections reach the crash area or the end of data RAM")

    /* not loaded, no address in any memory region: */
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_LOG_TEXT
    .kw_logstr KW_CFG_LOG_DICT_BASE (INFO) : { LONG(0) LONG(0) LONG(0) LONG(0) *(.kw_logstr) }
#endif
    .kw_todo 0 (INFO) : { KEEP(*(.kw_todo)) }
```

The dictionary base is the option `KW_CFG_LOG_DICT_BASE` because the template is preprocessed with `kw_autoconf.h` only:
a macro of `kw/log.h` or of `kw_soc.h` never reaches it, and a `u` suffix is a syntax error for ld [X check, SY-02]. The
regions are called `LOAD`, `DATA`, `SHARED`. `kw/linker.h` declares `__kw_data_top_start` / `_end` beside the other
free-area symbols. `kwcheck.py discarded` lets ld collect `.kw_logstr` of an object whose logging functions are all
unused; without that the map gate refuses ordinary images [X check, SY-18]. `kwsize.py` accounts `.kw_crash`, `.kw_info`
and the note without an input object, else an image with the identity loses its per-object table [X check, SY-41].

Link flag: `-Wl,--build-id=sha1` with `KW_CFG_IMAGE_INFO`, `-Wl,--build-id=none` without. `gen/kw_build_info.h` (made by
`cmake/script/source_id.cmake` in every build, rewritten only when its text changes) defines `KW_SOURCE_ID`,
`KW_SOURCE_FLAGS`, nothing else; only `kw_ident.c` includes it. Chip and board id of the block are `KW_BOOT_CHIP_ID` and `KW_BOOT_BOARD_ID`
of `kw_autoconf.h` (OP-04; boot-firmware 5), 0 when the chain sets none.

### 3.4 CMake: application outside the tree, runners, fixtures

```cmake
# CMakeLists.txt of an application outside the tree: the whole file
cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})   # before project(): needs -DKW_BOARD=<target board>, chooses the toolchain
project(hello LANGUAGES C ASM)
kw_add_image(hello COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c)
```

`cmake/KwRtosConfig.cmake`: `set(KW_ROOT <its parent directory>)`; stops with `KwRtos: set KW_BOARD to a target board
(-DKW_BOARD=<board>); the default board sim builds host tests only` when `KW_BOARD` is missing or `sim` (the file above
therefore needs `-DKW_BOARD`, which `kw --app DIR build BOARD` passes); `include(kw_pre.cmake)` (board, chains, CPU,
toolchain file); `project(kw_rtos LANGUAGES C ASM)`; `include(kw_tree.cmake)` (flags, options, the components of `arch lib
kernel subsys drivers`, each added with a binary directory `kw/<dir>`); appends `CMAKE_SOURCE_DIR` to `KW_EXTRA_ROOTS` when
it holds `boards/`, `soc/`, `dts/bindings/` or `drivers/`; `cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL
kw_finish)`. Samples and tests of the tree are not added: `tests/port` and every other test directory are named in the
tree's `CMakeLists.txt` only.

Changes of the build core that the split alone does not give (found by building it [X check, SY-22]):
- `kw_chain.cmake` (two places), `kw_dts.cmake` (one) and `kw_forbid_static_libraries()` of `kw_image.cmake` name
  `DIRECTORY ${KW_ROOT}`, which is no processed directory in an application: all use `${CMAKE_SOURCE_DIR}` (in the tree
  the same path).
- `-ffile-prefix-map=${CMAKE_SOURCE_DIR}=app` is always passed when `CMAKE_SOURCE_DIR` is not `KW_ROOT`, whether or not the
  application is an extra root; without it the ELF holds the application's path and the build id depends on the directory.
- `KW_FIRMWARE_COMPONENTS` is no written list: `kw_tree.cmake` sets it at its end from `KW_COMPONENTS`, every component
  the five directories registered (`fmt`, `posix_headers` and `user` are among them); each is empty unless its option is on.
- An application that loads modules passes the export arguments of `kw_add_image()` exactly as an image of the tree does
  (foundation 15); nothing differs outside the tree.

Trees: `<application>/build/<board>[-make]`. Budgets: the board's `budgets.conf`, then `<application>/budgets.conf`. A
module outside the tree needs no tree at all, only an SDK directory (`kw_add_module(... SDK <dir>)`, foundation 13.2);
`kw new module` writes that form.

```cmake
# boards/<board>/board.cmake: runners, all optional, inherited value by value
set(KW_RUNNER_FLASH   "<program and arguments> {img}")
set(KW_RUNNER_DEBUG   "<program and arguments> {elf}")
set(KW_RUNNER_CONSOLE "<program and arguments> {port} {baud}")
set(KW_RUNNER_RUN     kwemu)        # the one built-in value: python3 scripts/kwemu {elf} --dt {dt}
```

Placeholders: `{elf} {bin} {img} {map} {dt} {image} {board} {build} {root} {port} {baud} {python}`; an unknown one is an
error. The text is split by shell rules and run without a shell. The tree holds no value for a real probe.

```dts
/* a board that keeps crash records over a power loss (KW_CFG_CRASH_SAVE): any free kw,index, label "crash" */
partition@1f0000 { label = "crash"; kw,index = <9>; reg = <0x001F0000 KB(4)>; };
```

```c
/* boards/<board>/port_fixture.h: what the board offers the driver conformance tests; every line optional,
 * found along the board chain; devices are named through /aliases */
#define PORT_FIX_UART_LOOPBACK  KW_DT_ALIAS_TEST_UART   /* a serial device whose TX is wired to its RX */
#define PORT_FIX_I2C_BUS        KW_DT_ALIAS_TEST_I2C
#define PORT_FIX_I2C_ADDR       0x50u                   /* a device that answers */
#define PORT_FIX_I2C_REG        0x00u
#define PORT_FIX_I2C_VALUE      0xA5u                   /* expected content; leave out if unknown */
#define PORT_FIX_SCRATCH_INDEX  8u                      /* kw,index of a partition the tests may erase */
#define PORT_FIX_NOR_JEDEC      0xEF4018u
#define PORT_FIX_WDT_MAY_RESET  1                       /* the operator accepts a watchdog reset */
/* boards/<board>/port_fixture.dtsi (optional, found the same way): the node of the conformance test device,
 * compatible "kw,port-irq", whose `interrupts` are two lines no device of the board uses, the first more urgent (4.10) */
```

### 3.5 The front end: every command

`kw [-C DIR] [--app DIR] [--root DIR]... [-n] [-q] <command>`. `-C`: the kw-rtos tree (default: the one the script lies in).
`--app DIR` (or the environment variable `KW_APP`): an application outside the tree; EVERY command then works on it:
source directory DIR, trees `DIR/build/<board>[-make]`, the images and budgets of the application, `KW_ROOT` = the tree.
`--root DIR` (repeatable): an extra root with boards, SoCs, bindings or drivers, passed as `KW_EXTRA_ROOTS` to every
command that configures. `build/<x>` in the table stands for `build/<x>-make` where Ninja is missing (D2): every command
uses the tree that `kw build` wrote.
Exit status of every command: 0 good; 1 the thing examined or built is wrong; 2 usage, or a tool is missing. LINK =
`--port DEVICE [--baud N]` | `--cmd 'COMMAND'` (a program whose standard input and output are the console) | `--emu BOARD`.

| Command | Arguments | What it runs and prints | Files it writes |
|---|---|---|---|
| `doctor` | `[--json] [--require BOARD,...]` | table: tool, version, path, needed for; boards that cannot be built and why. 1: host tests or a required board cannot be built | none |
| `list` | `boards [--tree] [--json]` \| `socs` \| `samples` \| `options [PATTERN]` \| `tests` | names; `--tree`: families by `KW_BOARD_BASE` with SoC and CPU; options with type, default, help | none |
| `show` | `board NAME [--image I] [--json]` | configures the tree; every option (value, layer, FILE), fact, device (`reg`, interrupt, FILE:line), budget, identity, runner | `build/NAME` |
| `diff` | `board A B [--json]` | one line per value that differs, with both origins. 1 when they differ | both trees |
| `affected` | `[--since REV]` \| `FILE...` | boards that the changed files select, one per line | none |
| `build` | `[BOARD...] [--all] [--since REV] [-t TARGET]... [-D N=V]... [-j N] [--make] [--keep-going]` | `kwbuild.py ...`; its table | `build/<board>[-make]`, `build/summary.json` |
| `test` | `[-L LABEL]... [-R REGEX] [--list] [--make]` | `cmake -S . -B build/host`, `cmake --build build/host --target <tests>`, `ctest --test-dir build/host ...` | `build/host` |
| `check` | `[--quick]` | `cmake -S . -B build/host` (a clean copy has no tree), then `cmake --build build/host --target check-all` (`check` with `--quick`) | all trees |
| `run` | `BOARD [IMAGE] [--timeout S] [-- ARGS]` | the board's `KW_RUNNER_RUN`; 2 when the board has none (`sim` has none: host programs are tests, `kw test` runs them). Status of the program; 124 at the limit | none |
| `size` | `[BOARD...] [--all] [--md] [-o FILE]` | `kwsize.py report ...` | FILE |
| `config` | `BOARD [NAME...] [--image I] [--json]` | effective value, type, range, layer and FILE of each option (all without NAME). 1: unknown name, nearest printed | `build/BOARD` |
| `compdb` | `BOARD` | copies `build/BOARD/compile_commands.json` to the root | that file |
| `clean` | `[BOARD...] [--all]` | removes trees below `build/` that this tree configured; prints each | removes |
| `flash` `debug` `console` | `BOARD [IMAGE] [--port P] [--baud N] [--log FILE]` | the board's runner template. 2: the board has none | `--log` |
| `new` | `board\|soc NAME [--from BASE] [--soc S] [--cpu K] [--chip-id N] [--board-id N] [--same-identity]`; `driver NAME --class C [--compatible S]`; `arch NAME`; `app\|module NAME [--dir DIR] [--kind driver\|app]`; all: `[--dry]`. With the global `--root DIR` board, SoC and driver are written there | the files it writes. 1: a file exists, the base is unknown, or the identity is taken | new files only |
| `port check` | `BOARD [--strict] [--json]` | `kwbuild.py --boards BOARD --target port_conf`, `kwcheck.py port ...`; one line per rule | `build/BOARD/port-check.json` |
| `port report` | `[LOG...] [-o FILE]` | status table from `doc/porting/evidence/` (and LOG); 1: a log is damaged or claims an item the contract does not know | `doc/porting/STATUS.md` |
| `port doc` | `[--check]` | contract as Markdown | `doc/porting/CONTRACT.md` |
| `version` | `[FILE...]` | version of kw-rtos; for an ELF, `.img` or `.bin` its identity. 1: no identity found | none |
| `release` | `BOARD...` \| `--family BASE`; `--image-version N [--image NAME]... [-o DIR] [--notes FILE] [--allow-dirty] [--allow-placeholder] [--skip-tests] [--once] [--sign-cmd CMD --sig-size N] [-j N] [--dry]` | 4.7. Images: every `--image`; without it all images of the application (`--app`). 2: in the tree without `--image`, or no `--image-version` | the release directory |
| `send` | `LINK FILE -- COMMAND...` | `xfer COMMAND` on the device, serves the blocks, prints the result | none |
| `update` | `LINK IMAGE [--type fw\|bl1] [--downgrade] [--force] [--trial SEC] [--confirm] [--mirror] [--raw]` | 4.6 | none |
| `log` | `LINK \| --file F; [--elf E]... [--release DIR]... [--history] [--json]` | formatted records; with a LINK it sends `version` first (the `$KV` names the ELF), `--history` then sends `log` | none |
| `status` | `LINK [--watch SEC] [--elf E] [--json]` | tables; with `--watch` load per core and thread | none |
| `crash` | `LINK \| --file F \| --area F; [--elf E]... [--release DIR]... [--clear] [--json]` | 4.8. 1: no record, damaged, or no ELF with its build id | none |
| `doc` | `[--check]` | regenerates the generated documents; `--check`: 1 when one is stale | `doc/...` |
| `help` | `[COMMAND]` | from the command table | none |

### 3.6 Other command lines

```
kwcheck.py port --build DIR --image NAME --contract FILE [--base-build DIR] [--strict] [-o port-check.json]
kwcheck.py port-probe --contract FILE --autoconf kw_autoconf.h --arch NAME -o probe.c --map probe.map
kwbuild.py ... [--source DIR]       # an application: cmake -S DIR, trees DIR/build/<board>[-make]
python3 scripts/kwemu ELF --dt devicetree_generated.json [--cores N] [--steps N] [--warm-resets N] [--fill 0xA5] [--chip-id N] [--no-bootinfo]
        # before every start bootstub.py writes the information block (reset reason 1, after a reset of the firmware 4) and treats the
        # request as the ROM does; --chip-id: chip id of the block (default 0x4B7F); --no-bootinfo: the fill pattern stays ("no loader")
        # console of the emulated chip (data, receive and status register, R-AL-1) <-> standard input / output. Status: the exit code the firmware wrote; 124 step limit; 125 emulator error
python3 release/kwrelease.py assemble -o OUT --fw DIR... [--bl1 FILE|DIR]... [--rom FILE|DIR] [--rom-version N]
        [--chip FILE.json] [--gate 'COMMAND']... [--name NAME]
python3 release/kwrelease.py verify DIR         # hashes again, contract checks again
python3 release/kwrelease.py info FILE|DIR      # header fields of an image, or the manifest as a table
```

`--gate`: a command with `{rom} {bl1} {fw}`, run after the checks; command line, status and SHA-256 of its output go into
the manifest; a status other than 0 fails the release. Intended: `--gate "python3 chain-test/run.py --rom {rom} --bl1
{bl1} --fw {fw}"`.

### 3.7 The porting contract: `scripts/kwcli/data/port_contract.json`

```json
{"format": 1, "items": [
 {"id": "arch.busy_wait", "layer": "arch", "kind": "function", "name": "kw_arch_busy_wait",
  "decl": "void kw_arch_busy_wait(uint32_t us)", "header": "kw/kw_arch.h", "when": [], "level": 1,
  "stub": "(void)us;", "tests": ["time.busy_wait"], "doc": "Waits at least us microseconds. Any context."},
 {"id": "soc.ipi_send", "layer": "soc", "kind": "call", "name": "kw_soc_ipi_send", "probe": "kw_soc_ipi_send(0u);",
  "header": "kw_soc.h", "when": ["arch=arm", "KW_CFG_NUM_CORES>1"], "level": 3, "stub": "#define kw_soc_ipi_send(core) ((void)(core))",
  "tests": ["smp.ipi"], "doc": "Latches the IPI line of core."},
 {"id": "rule.mem.overlap", "layer": "board", "kind": "rule", "name": "mem.overlap", "when": [], "level": 0,
  "doc": "ROM, code RAM, data RAM, shared RAM and every device register block are disjoint."}
]}
```

| Key | Meaning (any other key is an error) |
|---|---|
| `id` | unique; what `KW_PORT_TODO()` and the result lists name |
| `layer` | `arch`, `soc` or `board`: who provides it, and which generator writes its stub |
| `kind` | `function` (linked symbol), `inline` (function in a header), `call` (macro used like a function), `macro` (must be defined), `asm` (assembly macro), `file` (in the directory of the layer or of a base), `dt` (devicetree path or fact), `start` (start-up rule, proven by a conformance item), `rule` (static rule of 4.9) |
| `name`, `decl`, `header` | the symbol; its C declaration (`function`, `inline`); where it is declared |
| `probe` | C statement that uses the item; default for `function` / `inline`: a pointer of the declared type takes its address |
| `when` | terms that must ALL hold for the item to apply: `NAME`, `!NAME`, `NAME=V`, `NAME>V` over the options and facts of the image, `arch=<name>`. Not applicable = `SKIP` |
| `level` | port level that needs it: 0 builds, 1 boots, 2 one core, 3 all cores, 4 drivers and boot chain |
| `stub` | what a generator writes (body of a function, or a whole `#define`); always followed by `KW_PORT_TODO("<id>")` |
| `tests` | conformance items that exercise it; every name must exist in `tests/port`, and vice versa |
| `any_of` | list of ids: this item is `DONE` when one of them is (alternatives, as `kw_soc_core_id()` or `KW_SOC_CORE_ID_FROM_MSP`); the listed items report `SKIP` instead of `MISSING` |
| `optional` | `true`: absent is `SKIP`, never `MISSING` (`KW_ARCH_SWITCH_HOOK`, `port_fixture.h`, runners) |
| `doc` | one or two sentences for `CONTRACT.md` |

First content (names as the foundations fix them; package P3 copies the remaining rows of arch-locks 3.1 and 3.5, and test
PC-2 fails for every `kw_arch_*`, `kw_soc_*`, `kw_board_*`, `KW_ARCH_*`, `KW_SOC_HAS_*` name of the headers that the table
lacks, and for every devicetree name of the table that the generator's list of properties and facts does not hold):

| Layer | Items |
|---|---|
| arch | `kw_arch_irq_save` `_irq_restore` `KW_ARCH_KEY_UNMASKED` `kw_arch_core_id` `_in_isr` `_pend_switch` `_ipi` (cores > 1) `_cpu_relax` `_mb` `kw_arch_load` `_store` `_cycles_local` `_cycles_to_us` `_clock_ticks` `_alarm_set` (tickless) `_clock_skip` `_idle` `_busy_wait` `_time_us` `_stack_init` `_start` `_start_secondaries` `_irq_enable` `_irq_disable` `_irq_sync` `_code_sync` `_dcache_clean` `_dcache_invalidate` `_reset`; `KW_ARCH_STACK_ALIGN` `_STACK_MIN_WORDS` `_CACHE_LINE` `_BUSY_CYCLES_MIN`; optional `KW_ARCH_SWITCH_HOOK`; start rules: vector word 0 / 1, entry with interrupts masked, `.data` copied, `.bss` and `.kw_shared` cleared, `.kw_noinit` and the crash area untouched, relay table on a CPU without vector base register |
| soc | files `soc.cmake` `kw_soc.h` `soc.dtsi`; `kw_soc_core_id()` or `KW_SOC_CORE_ID_FROM_MSP`; `kw_soc_core_id_asm`; `kw_soc_ipi_send` `_ipi_ack` (Arm, cores > 1); `kw_soc_synclock_try` `_release` (SYNCLOCK); `KW_SOC_HAS_GLOBAL_MONITOR` `_MPU` `_SHARED_COUNTER`; `kw_soc_clock_ticks` `kw_soc_alarm_set` (tickless on Arm); optional `kw_soc_clock_start` (arch-locks 4.7; INT-02); `kw_soc_early_init` `kw_soc_core_init` `kw_soc_core_release` `kw_soc_vector_remap` (REMAP) `kw_soc_irq`; `kw_soc_rollback_get` `_raise` (`KW_CFG_BOOT_ROLLBACK`); errata, as `KW_SOC_ERRATUM_*` macros with the revisions they apply to or as `kw,erratum-*` devicetree flags; devicetree: `/cpus`, `/chosen` `kw,rom` `kw,code-ram` `kw,data-ram` `kw,irq-lines` `kw,loader-ram-size` (fact `KW_DT_LOADER_RAM_SIZE`, shared 10:55 point 1); with `KW_CFG_BOOT`: `KW_BOARD_BOOT_CHIP_ID`, optional `KW_BOARD_BOOT_CPU_ACCEPT` (kind names; default the kind of the build) |
| board | files `board.cmake` `board.dts` `budgets.conf`; `KW_SOC` `KW_CPU_DEFAULT`; `/chosen/stdout-path` (level 1); `kw_board_clock_init` (`KW_CFG_BOARD_CLOCK_INIT`); `KW_BOARD_BOOT_BOARD_ID`, `kw_board_boot_id`; with `KW_CFG_UPDATE`: partitions with `kw,index` 3 and 4, and 1 and 2 where the BL1 is updated, at the places of boot contract 3 (level 4; the compiler checks the places); optional `port_fixture.h`, runners |
| rules | section 4.9 |

### 3.8 Port results

`build/<board>/port-check.json`: `{"format": 1, "board": .., "chain": [..], "soc_chain": [..], "cpu": .., "placeholder":
true|false, "results": [{"id": .., "status": "DONE|MISSING|PLACEHOLDER|SKIP", "detail": ..}], "counts": {..}}`.
Evidence: `doc/porting/evidence/<board>/port-check.json`, `port_conf.log`, `port_drv.log` (console text as captured, with
its `$KV` and `$KT` lines), committed by whoever ran the port. `doc/porting/STATUS.md` (generated): one row per board with
base, SoC chain, CPU, level reached, items failed, items skipped, placeholders, build id of the log, "emulated" or
"placeholder hardware" where the identity line says so.

### 3.9 Release manifests

`manifest.json` of `kw release` (UTF-8, keys sorted, one space of indent, LF at the end, no absolute path, no user or
host name, no time but `epoch`):

```json
{"format": 1, "project": "kw-rtos", "kw_version": "0.1.0-dev", "command": "kw --app . release ref_m3 --image-version 7",
 "source": {"commit": "<40 hex>", "describe": "<git describe>", "dirty": false, "epoch": 1766540000},
 "toolchain": {"cc": "<first line of --version>", "cc_sha256": "<of the compiler proper>", "ld": "<version line>",
               "cmake": "3.30.1", "python": "3.12.4"},
 "checks": {"host_tests": "passed 412 of 412 | skipped", "reproducible": true, "port_check": {"ref_m3": "DONE 41, PLACEHOLDER 7"}},
 "boards": [{"board": "ref_m3", "chain": ["ref_m3"], "soc_chain": ["kwref_arm"], "cpu": "cortex-m3", "placeholder": true,
   "images": [{"name": "firmware", "version": 7, "build_id": "<40 hex>", "cpu_kind": 3, "min_bl1": 0, "min_rom": 0,
     "runs_on": [{"chip": "0x4b01", "board": "0x0001"}], "load": {"addr": "0x10000000", "bytes": 51234},
     "sizes": {"code": 0, "rodata": 0, "data": 0, "bss": 0, "stacks": 0, "noinit": 0},
     "files": {"img": "ref_m3/firmware.img", "bin": "ref_m3/firmware.bin", "elf": "ref_m3/firmware.elf",
               "map": "ref_m3/firmware.map", "config": "ref_m3/firmware.autoconf.h",
               "devicetree": "ref_m3/firmware.devicetree.json", "sdk": "ref_m3/firmware-sdk.tar.gz"}}],
   "modules": [{"name": "hello_drv", "file": "ref_m3/modules/hello_drv.kwm", "cpu_kind": 3}]}],
 "files": {"<path>": {"sha256": "<64 hex>", "bytes": 0}}}
```

Beside it: `SHA256SUMS` (`sha256sum -c` form, every file but itself), `SIZES.md`, `NOTES.md` (`--notes`, else the commit
subjects since the last tag `kw-rtos-*`), `<board>/port-check.json`. Directory name: `<board or family>-v<image
version>-kw<version>[-dirty]`. `manifest.json` of `release/kwrelease.py`: `{"format": 1, "project": "product", "name": ..,
"components": {"rom": [..], "bl1": [..], "firmware": [..]}` (per file: role, path, sha256, bytes, and for an image its
header fields), `"matrix": [{"firmware": .., "bl1": .., "chip": .., "board": .., "verdict": "fits | <reason>"}], "gates":
[{"command": .., "status": 0, "output_sha256": ..}], "files": {..}}`.

### 3.10 `ci/github/kw-rtos.yml` (written, not enabled)

```yaml
# NOT ACTIVE: GitHub reads workflows only from .github/workflows/ at the top of the repository. To enable, on the
# owner's word: copy this file there and replace every PIN-ME (tests/tools/test_ci_file.py lists them).
name: kw-rtos
on:
  push: {paths: ['kw-rtos/**']}
  pull_request: {paths: ['kw-rtos/**']}
permissions: {contents: read}
concurrency: {group: 'kw-rtos-${{ github.ref }}', cancel-in-progress: true}
defaults: {run: {working-directory: kw-rtos}}
env: {CMAKE_BUILD_PARALLEL_LEVEL: 2}
jobs:
  check:
    runs-on: ubuntu-24.04
    timeout-minutes: 60
    steps:
      - uses: actions/checkout@PIN-ME-40-hex-commit-id   # the release tag in a comment
        with: {fetch-depth: 0}
      - run: ./ci/github/toolchain.sh        # fetches the Arm GNU toolchain archive, checks its SHA-256 (PIN-ME), adds it to PATH
      - run: python3 scripts/kw doctor --require emu_m0,ref_m0,ref_m3,ref_m4f,ref_m7f
      - run: python3 scripts/kw check --quick
      - run: python3 scripts/kw build --all --keep-going
      - run: python3 scripts/kw size --all --md -o build/SIZES.md
      - run: python3 scripts/kw doc --check
      - run: python3 scripts/kw release emu_m0 --image smp_demo --image-version 1 --allow-placeholder --skip-tests -o build/release
      - uses: actions/upload-artifact@PIN-ME-40-hex-commit-id
        with:
          name: kw-rtos
          if-no-files-found: error
          path: |
            kw-rtos/build/SIZES.md
            kw-rtos/build/summary.json
            kw-rtos/build/release
```

`release/ci/product.yml` (also not enabled) downloads the three artifacts, runs `chain-test/run.py` and
`release/kwrelease.py assemble`; it builds nothing. `ci/github/toolchain.sh` (file list, package P16) is the one step that
is no command of the table; test CI knows this single exception and demands that the file exists. The upload paths stand
one per line (the action takes a string with spaces as ONE path and only warns).

### 3.11 Runbook: symptom table (`doc/ops/RUNBOOK.md`)

The hand-written part of the runbook; its decode tables are generated (D22). LINK as in 3.5.

| Symptom | Commands | What the fields say | Action |
|---|---|---|---|
| The device resets once, seconds after an update was confirmed | `kw status`: reset reason watchdog, no record | supervision was started before the confirmation and got `KW_EPERM`: nobody took the watchdog of the trial over | confirm first, then `kw_sup_start()` |
| The device resets again and again | `kw status LINK`, `kw crash LINK --release DIR` between two resets | `$KS,up`: abnormal starts n, recovery level; a record of age 1 is the crash of the run before | repair by the record. n >= 3: modules were left out; n >= 6: the next failure halts. The count ends with `kw_crash_healthy()`, a power cycle or a clean reset |
| A watchdog reset and no record of the run before | `kw status` (`$KS,boot` reset reason, `$KS,up` record 0 or age above 1); `kw log --history` with `KW_CFG_LOG_KEEP` | interrupts were masked too long or the tick died (D18); nobody could write a record | the last log lines of that run show where; look for a masked section, not for a longer time-out |
| A reset by supervision | `kw crash`: cause 5, name = the client | the client did not check in within its time-out | `$KS,thr` of that thread (state, priority, run ticks from `--watch`): blocked, starved or dead |
| The console answers but the application stands (halt at the last level) | `kw status`: recovery level 2, n >= 6 | escalation ended in a halt; the record is in RAM | `kw crash`; after the repair `crash clear`, then `reset` or a power cycle |
| A module vanished | `kw crash`: cause 2, action 2 (unloaded) or 3 (reset); `kw log` | fault in module code; `KW_CRASH_F_LATER` on a newer record says an earlier one was replaced | the record's `pc` with the module's ELF; action 3 means the fault was in a firmware thread or under a mutex |
| An update is refused | text of `kw update`; `kw status`: `$KS,boot` reject codes of the four slots | reject code by the generated table (boot contract 2.3; 0x17 = built for another chip or board); `KW_EPROT`: the slot is write-protected in the flash chip | `kw version FILE` against chip and board id of `$KS,boot` (not of `$KV`, which names the build); open the range (boot-firmware 4.2) |
| A trial came back | `kw update --trial` ends with status 1; `kw crash` | the old build id (or old `bl1_slot`) runs again; a record with `KW_CRASH_F_TRIAL` is the crash of the NEW image | decode with the release directory of the new image |
| A transfer does not finish | text of `kw send` / `kw update`; the last `$KX,n,0,r` | r = `KW_ETIMEOUT`: the line loses bytes (the block fell to 16); another r: the command refused the data | lower baud rate, an 8-bit clean path; `--raw` for a firmware without `xfer` |
| The log shows numbers or `<string gone>` | `kw log --release DIR` | no ELF with the build id of the `$KV` or start marker before the record; 1: the module was unloaded | give the release directory of that build id |
| `--- n records lost ---` | `kw log` | the ring was overwritten before it was output | larger `KW_CFG_LOG_RING`, lower level (`log 2`), faster console |
| A thread is close to its stack end | `kw status`: `$KS,thr` stack never used | bytes that were never written since the start | raise the stack; under 64 bytes left is urgent |
| High load, a thread never runs | `kw status --watch 2` | load per core and thread from two samples | priorities, a loop without a wait |
| A device is not ready | `kw status --elf E`: `$KS,dev` state and last error by name | the probe failed with that code | devicetree of the board (`kw show board`), clock, `kw log` of the start |
| `kw crash` ends with status 1 | its message | no record; a damaged one (CRC); no ELF with the record's build id | `--area FILE` for a dump; find the release by `kw version FILE` |
| A status sample is rejected | `kw status` | `$KS,end` count does not fit: lines were lost on the link | the tool asks three times; then check the link |

### 3.12 Numbers that exist three times (`docs/PORTING.md`)

The three projects share no file, so a porter writes these numbers once per project. In kw-rom and kw-bl1 the place is
the header of `chips/<chip>/` or `boards/<board>/` of that project (their own designs name the macros); this table names
the place in kw-rtos and what catches a difference.

| Number (boot contract) | In kw-rtos | A difference is caught by |
|---|---|---|
| chip id, CPU kinds the chip accepts | `KW_BOARD_BOOT_CHIP_ID`, `KW_BOARD_BOOT_CPU_ACCEPT` (SoC layer); in C `KW_BOOT_CHIP_ID`, `KW_BOOT_CPU_ACCEPT` | `release/kwrelease.py assemble` (matrix), reject code 0x17 in the chain test |
| board id | `KW_BOARD_BOOT_BOARD_ID` (board layer) | the same |
| ROM base and size | `/chosen` `kw,rom` in `soc.dtsi` | `mem.overlap`; chain test |
| code RAM base and size, loader area at its end | `kw,code-ram`, `kw,loader-ram-size` | `mem.loader`, the `ASSERT` of the linker template; chain test |
| data RAM base and size, shared block at its base, loader data area (last 4096 bytes) | `kw,data-ram`; the constants of the start code and of 3.3 | `mem.share`, `mem.retain`; `boot.info` and `crash.retain` of the conformance run |
| number of cores | `/cpus` | `smp.online`; `chain.info` |
| places of the four slots on the boot medium | partitions with `kw,index` 1 to 4 in `board.dts` | the static assertions of `kw_update.c` in an image with `KW_CFG_UPDATE`; `chain.slots`; chain test |
| clock the loaders leave behind | `kw_board_clock_init()`, which runs at every start; a board without it: `KW_CFG_CPU_HZ` against `clk_hz` of the block (fatal 6) | `tick.rate`, `time.busy_wait` |
| watchdog that guards a trial (`wdt_s`, boot-firmware 3.3) | devicetree node of the watchdog; nothing feeds it before the confirmation (boot-firmware F13) | `wdt.feed`; chain test |


Order for a new chip: (1) fix the numbers of the boot contract for the chip; (2) kw-rom: `chips/<chip>/`, its tests,
`tools/freeze.py`; (3) kw-bl1: `chips/<chip>/`, `boards/<board>/`, its tests; (4) kw-rtos: `kw new soc`, `kw new board`,
`kw port check` (level 0), `port_conf` (levels 1 to 3); (5) `chain-test/` with the three finished files; (6) `port_drv`
(level 4); (7) `kw release`, then `release/kwrelease.py assemble --gate` with the chain test. A derived chip or board
repeats only the steps whose numbers changed; a silicon revision that changes no number of the table repeats (4) only.

## 4. Algorithms

The C of 4.1 to 4.5 is the sketch that was compiled for Cortex-M0 and Cortex-M3 without warnings [X sk]; stand-ins
replaced the headers of other areas, so names of theirs are as their documents print them.

### 4.1 Machine line

`kw_mline_begin`: `$`, `K`, type. Every append goes through `put()`, which refuses a character once `len` reaches
`KW_MLINE_MAX - 7` and sets `cut`: the six characters of the end and the NUL always fit. `kw_mline_str` stops 12
characters before the end (room for one escape, the quote and `~`). `kw_mline_end`: `crc = kw_crc32(0, buf + 1, len - 1)`,
append `*`, the four hex digits of `crc & 0xFFFF` (most significant first), LF, NUL. Host (`kwcli/mline.py`): for
every line end `\*[0-9a-f]{4}\r?\n` in the stream, try the `$K[A-Z],` starts of that line from the LAST one backwards and
take the first whose CRC (`zlib.crc32`) fits; a line with starts of which none fits is dropped and counted. So the CR that
`kw_shell_puts()` puts before every LF hides nothing (with `\n` alone the host saw no line of any shell command [X check,
SY-03]), and a log line that landed inside another line is still read while the outer one counts as damaged [SY-39].
Then: split at commas outside quotes; undo `\xx`. The device model of the tool tests sends both line ends.

### 4.2 Log

Record = `uintptr_t` words in a ring of `KW_CFG_LOG_RING / sizeof(uintptr_t)` words (a power of two): word 0 = core << 28
| arguments << 25 | (level - 1) << 23 | tick & 0x7FFFFF; word 1 = format (address of the string, or a number below 16);
then the arguments. Indices `head`, `tail`, `oldest` are free-running 16-bit word counts, used modulo the ring size.

```c
struct kw_log_ctl { uint32_t magic, build; uint16_t head, tail, oldest, lost; uintptr_t ring[KW_LOG_WORDS]; };
#define KW_LOG_LEN(w0) (2u + (((uint32_t)(w0) >> 25) & 7u))
#define KW_LOG_IS_ID(p) ((uintptr_t)(p) - KW_LOG_DICT_BASE < 0x100000u || (uintptr_t)(p) < 16u)

static void log_put(struct kw_log_ctl *c, const uintptr_t *rec, uint32_t need)        /* lock held */
{
    uint32_t i;
    while ((uint32_t)(uint16_t)(c->head - c->oldest) + need > KW_LOG_WORDS) {         /* drop whole records */
        uint32_t n = KW_LOG_LEN(c->ring[c->oldest & KW_LOG_MASK]);
        if (c->oldest == c->tail) {                                                   /* it was never output */
            c->tail = (uint16_t)(c->tail + n);
            if (c->lost != 0xFFFFu) { c->lost++; }
        }
        c->oldest = (uint16_t)(c->oldest + n);
    }
    for (i = 0; i < need; i++) { c->ring[(c->head + i) & KW_LOG_MASK] = rec[i]; }
    c->head = (uint16_t)(c->head + need);       /* LAST store: a reset before it leaves a whole ring */
}
static uint32_t log_take(struct kw_log_ctl *c, uint16_t *pos, uintptr_t *rec)         /* lock held; 0: none */
{
    uint32_t n, i;
    if ((uint16_t)(c->head - *pos) > (uint16_t)(c->head - c->oldest)) { *pos = c->oldest; }   /* overwritten */
    if (*pos == c->head) { return 0u; }
    n = KW_LOG_LEN(c->ring[*pos & KW_LOG_MASK]);
    for (i = 0; i < n; i++) { rec[i] = c->ring[(*pos + i) & KW_LOG_MASK]; }
    *pos = (uint16_t)(*pos + n);
    return n;
}
void kw_log_write(const char *fmt, uint32_t meta, ...)
{
    uintptr_t rec[9];
    uint32_t level = meta >> 4, nargs = meta & 7u, i, key;
    va_list ap;
    if (level > kw_log_level) { return; }
    va_start(ap, meta);
    for (i = 0; i < nargs; i++) { rec[2u + i] = va_arg(ap, uintptr_t); }
    va_end(ap);
    rec[1] = (uintptr_t)fmt;
    rec[0] = (nargs << 25) | ((level - 1u) << 23) | ((uint32_t)kw_tick_get() & 0x7FFFFFu);   /* before the lock */
    key = kw_spin_lock(&kw_log_lock);
    rec[0] |= kw_core_id() << 28;
    log_put(&kw_log_ctl, rec, 2u + nargs);
    kw_log_pending = 1;                         /* a plain byte; only a flush that finds the ring empty clears it */
    kw_spin_unlock(&kw_log_lock, key);
#if KW_CFG_LOG_SYNC
    if (kw_drv_can_block()) { (void)kw_log_flush(); }       /* a thread with nothing masked; else as deferred [R] */
#endif
}
void kw_log_kick(void)                          /* [R] called by the kernel: tick handler of every core, idle loop */
{
#if KW_CFG_WORKQ
    if (kw_log_pending && !kw_log_kicked && kw_log_can_output()) {
        kw_log_kicked = 1;
        (void)kw_work_submit(&kw_sys_workq, &kw_log_work);  /* its handler: kw_log_kicked = 0; kw_log_flush(); */
    }
#endif
}
uint32_t kw_log_flush(void)
{
    struct kw_log_ctl *c = &kw_log_ctl;
    struct kw_mline *m = &kw_log_line;          /* static: one flush at a time */
    uintptr_t rec[9];
    uint32_t key, lost, got, done = 0;
    if (!kw_log_can_output()) { return 0u; }    /* nothing consumed, kw_log_pending stays set: the next kick tries again */
    key = kw_spin_lock(&kw_log_lock);
    got = kw_log_drainer != NULL;               /* (OP-08) who outputs: its thread, in boot context the control block */
    if (!got) { kw_log_drainer = kw_thread_self() != NULL ? (const void *)kw_thread_self() : (const void *)c; }
    kw_spin_unlock(&kw_log_lock, key);
    if (got) { return 0u; }
    for (;;) {
        key = kw_spin_lock(&kw_log_lock);
        lost = c->lost;
        c->lost = 0;
        got = log_take(c, &c->tail, rec);
        if (got == 0u) { kw_log_pending = 0; kw_log_drainer = NULL; }   /* in the same critical section */
        kw_spin_unlock(&kw_log_lock, key);
        if (lost != 0u) { kw_mline_begin(m, 'O'); kw_mline_hex(m, lost); kw_log_output(m->buf, kw_mline_end(m)); }
        if (got == 0u) { return done; }
        kw_log_output(m->buf, log_line(m, 'L', rec));
        kw_log_drained++;                       /* a byte: the string of this record is not read any more */
        done++;
    }
}
void kw_log_purge_range(uintptr_t lo, uintptr_t hi)     /* step 6 of an unload: no thread of the range is left (OP-08) */
{
    uint32_t key = kw_spin_lock(&kw_log_lock);
    uint8_t seen = kw_log_drained;
    (void)log_walk(&kw_log_ctl, lo, hi, 0);     /* format strings of the range -> KW_LOG_FMT_GONE */
    if ((uintptr_t)kw_log_drainer - lo < hi - lo) { kw_log_drainer = NULL; }    /* a thread of the module that was ended while
                                                 * it output (KW_CFG_LOG_SYNC): nobody else would ever output again */
    kw_spin_unlock(&kw_log_lock, key);
    while (kw_log_drainer != NULL && kw_log_drained == seen) { (void)kw_thread_sleep(1); }
}   /* the record a flush had taken before the marks is out; every later one is marked. One line at most, also under a full load */
static uint32_t log_line(struct kw_mline *m, char type, const uintptr_t *rec)
{
    uint32_t w0 = (uint32_t)rec[0], n = (w0 >> 25) & 7u, i, now = (uint32_t)kw_tick_get();
    kw_mline_begin(m, type);
    kw_mline_hex(m, type == 'H' ? (w0 & 0x7FFFFFu)              /* history: the stored bits, maybe of the run before */
                                : now - ((now - w0) & 0x7FFFFFu));   /* the full tick of a record younger than 2^23 ticks */
    kw_mline_hex(m, ((w0 >> 28) << 4) | (((w0 >> 23) & 3u) + 1u));
    for (i = 0; i < n; i++) { kw_mline_hex(m, (uint32_t)rec[2u + i]); }
    if (KW_LOG_IS_ID(rec[1])) { kw_mline_hex(m, (uint32_t)rec[1]); } else { kw_mline_str(m, (const char *)rec[1], 0xFFFFu); }
    return kw_mline_end(m);
}
```

`kw_log_dump()`: a cursor that starts at `oldest`; per record lock, `log_take(c, &cursor, rec)`, unlock, `log_line(&own, 'H',
rec)` with a line buffer on its own stack. `log_walk(c, lo, hi, keep_inside)` goes from `oldest` to `head`: it returns 0
if a length passes `head`, if more than the ring is used or if `tail` is no start of a record; a format that is no number
and lies inside [lo, hi) (purge) or outside it (start) becomes `KW_LOG_FMT_GONE`. `kw_log_init(build, reason)`:
with `KW_CFG_LOG_KEEP` the ring is kept only when `c->magic == KW_LOG_MAGIC && c->build == build && log_walk(c, KW_DT_CODE_RAM_BASE,
(uintptr_t)__kw_code_free_start, 1)`; else all four indices become 0 (OP-21: the ring of another image is not at this address, and one
that is there by chance has dictionary numbers of another ELF). Then `magic`, `build`,
the work item, and the start marker `{2 << 25 | 2 << 23, KW_LOG_FMT_BOOT, build, reason}` through `log_put()`.
`kw_diag_init()` sets `kw_log_level` afterwards; until then every call returns at its first test. Every store of
`log_put()` is written as `KW_LOG_STORE(lvalue, value)`, a plain assignment unless a test defines it (LG5 resets after
each store). Data cache: with `KW_CFG_LOG_KEEP`, `kw_log_sync()` (internal: `kw_arch_dcache_clean()` over the control
block, no lock) is called at every crash seal. A reset the firmware makes needs no call: `kw_arch_reset()` cleans the whole data
cache (R-AL-1, OP-22), also for `kw_boot_reset()`, `kw_update_trial()` and the command `reset`, which know nothing of the log. A reset the
firmware does not make (hardware watchdog, reset pin) keeps only what the cache had written back, and a ring that `log_walk` then
refuses is emptied.

Invariants. (1) Every change of the ring happens under `kw_log_lock` with interrupts masked; the lock is a leaf: nothing
is called while it is held except `kw_core_id()`. (2) `oldest`, `tail`, `head` are starts of records and
`oldest <= tail <= head` in ring order; `log_put` moves `oldest` (and `tail` with it) only over whole records. (3) The
loop of `log_put` ends: a record has at most 9 words, the ring at least 32. (4) Dropped: the oldest records; `lost` counts
those that were never output, saturating at 65535, and `$KO` reports it before the next record. (5) A reset at any
instruction leaves a ring that `log_walk` accepts, because `head` is stored last and `oldest` / `tail` only ever move to
record starts. (6) Output always starts again. `kw_log_pending` is set by every stored record and cleared only in the critical section
of a flush that finds the ring empty; a flush that cannot output returns before it touches anything. `kw_log_kick()` runs
in every tick and before every idle sleep, reads three bytes and submits at most one item per flush. It cannot run before
the kernel does, and the system work queue is started before the kernel, so no item enters a queue that is not
initialised. Both dead states of the first version (console not ready when the item ran; item submitted before
`kw_sys_workq_start()`: 0 of 10 messages output in each case [X check, SY-04]) cannot occur; LG7 holds both. Latency: at
most one tick while a core is busy, none when a core goes idle. (7) Time: 23 bits of ticks. An `L` line carries the full
tick, restored for a record younger than 2^23 ticks (2.3 h at 1 kHz; an older one shows a time too late by a multiple).
An `H` line carries the 23 bits as stored, because its record may be of the run before the reset, whose clock is gone
(rebuilt with the new clock a tick of 500000 became 49.6 days [X check, SY-40]); the host orders `H` records by position
and starts a time base at each start marker. (8) The call takes `kw_log_lock` only; the kernel lock is taken by
`kw_work_submit()` inside `kw_log_kick()`, in the kernel's own tick and idle contexts (the first version submitted from
the call itself, which takes the kernel lock whenever the worker waits [SY-19]).

### 4.3 Crash record

```c
#define TAIL ((struct kw_crash_tail *)(KW_CRASH_TOP - 16u))
#define AREA ((uint8_t *)(KW_CRASH_TOP - KW_CFG_CRASH_SIZE))
#define ROOM ((KW_CFG_CRASH_SIZE - 16u - sizeof(struct kw_crash_head)) / 4u)          /* words for registers and stack */
#define LEDGER_OK(v) (((v) >> 24) == 0x4Bu && ((((v) >> 16) + ((v) >> 8) + (v)) & 0xFFu) == 0xFFu)
#define LEDGER_AGE(v) (LEDGER_OK(v) ? ((v) >> 16) & 0x7Fu : 127u)
#define BARRIER()    __asm__ volatile("" ::: "memory")              /* the compiler emits every store before it */
#define SYNC()       kw_arch_dcache_clean(AREA, KW_CFG_CRASH_SIZE)  /* to RAM; nothing on a CPU without data cache */
static volatile uint8_t kw_crash_claim[KW_CFG_NUM_CORES];   /* .bss: 1 while this core claims or owns the area */
static volatile uint8_t kw_crash_verdict[KW_CFG_NUM_CORES]; /* 0 undecided, 1 lost, 2 owner */
static uint8_t kw_crash_sealed;                 /* .bss: this run has sealed a record */
static uint8_t kw_crash_counted;                /* .bss: this run stands in the ledger as an abnormal one */

const struct kw_crash_head *kw_crash_get(uint32_t *size)
{
    const struct kw_crash_tail *t = TAIL;
    uint32_t n = t->size;
    const uint8_t *start;
    if ((t->magic != KW_CRASH_NEW && t->magic != KW_CRASH_SAVED) || t->format != 1u ||
        n < KW_CRASH_MIN || n > KW_CRASH_MAX || (n & 3u) != 0u) { return NULL; }
    start = (const uint8_t *)(KW_CRASH_TOP - 4u - n);
    if (kw_crc32(0u, start, n - 8u) != t->crc) { return NULL; }
    if (size != NULL) { *size = n; }
    return (const struct kw_crash_head *)(const void *)start;
}
static void ledger_set(uint32_t n, uint32_t counted, uint32_t age)          /* [R] */
{
    uint32_t mid;
    if (n > 255u) { n = 255u; }
    if (age > 127u) { age = 127u; }
    mid = (counted << 7) | age;
    TAIL->ledger = 0x4B000000u | (mid << 16) | (n << 8) | (~(mid + n) & 0xFFu);
    SYNC();
}
static void seal(uint32_t magic)
{
    struct kw_crash_tail *t = TAIL;
    t->size = (uint16_t)(KW_CFG_CRASH_SIZE - 4u);  t->format = 1u;  t->arch = KW_CRASH_ARCH;
    t->crc = kw_crc32(0u, AREA, KW_CFG_CRASH_SIZE - 12u);
    BARRIER();
    t->magic = magic;                           /* the last store */
    BARRIER();
    SYNC();                                     /* in RAM before anything can reset */
    kw_crash_sealed = 1;
}
/* 1: this core owns the area. Plain loads and stores and one barrier; no lock, no atomic operation. [X e4 as a model] */
static int crash_claim(void)
{
    uint32_t me = kw_core_id(), j, spin;
    if (kw_crash_claim[me]) { return 0; }       /* a fault inside the capture, or this core's final record stands */
    kw_crash_verdict[me] = 0u;
    kw_crash_claim[me] = 1u;
    kw_arch_mb();                               /* my claim is visible before I look at the others */
    for (j = 0; j < me; j++) {                  /* a lower core claims or owns: it goes first, I give up */
        if (kw_crash_claim[j]) { kw_crash_verdict[me] = 1u; kw_crash_claim[me] = 0u; return 0; }
    }
    for (j = me + 1u; j < KW_CFG_NUM_CORES; j++) {      /* a higher core that looked before my claim may own */
        if (!kw_crash_claim[j]) { continue; }
        for (spin = 0; kw_crash_verdict[j] == 0u && spin < 1000u; spin++) { kw_arch_cpu_relax(); }
        if (kw_crash_verdict[j] == 2u) { kw_crash_verdict[me] = 1u; kw_crash_claim[me] = 0u; return 0; }
    }
    kw_crash_verdict[me] = 2u;
    return 1;
}
static struct kw_crash_head *crash_open(uint32_t cause, uint32_t code, const kw_thread_t *t, const char *name)
{
    struct kw_crash_head *h = (struct kw_crash_head *)(void *)AREA;
    const struct kw_boot_info *b = kw_boot_info();
    uint32_t i;
    if (!crash_claim()) { return NULL; }        /* another core writes, or a record that ends the run stands */
    TAIL->magic = 0u;                           /* no record until seal() */
    memset(h, 0, KW_CFG_CRASH_SIZE - 16u);
    memcpy(h->build_id, kw_build_id(), 8);
    h->kw_version = KW_VERSION_NUMBER;  h->image_version = KW_CFG_BOOT_VERSION;
    h->time = (uint32_t)(kw_arch_time_us() >> 10);      /* takes no kernel lock (arch contract) */
    h->thread = (uint32_t)(uintptr_t)t;
    if (name == NULL && t != NULL) { name = t->name; }
    for (i = 0; name != NULL && i < 11u && name[i] != '\0'; i++) { h->name[i] = name[i]; }
    h->cause = (uint8_t)cause;  h->code = (uint8_t)code;  h->core = (uint8_t)kw_core_id();
    h->flags = (uint8_t)((b != NULL && (b->fw_how == KW_BOOT_HOW_TRIAL || b->bl1_how == KW_BOOT_HOW_TRIAL) ?     /* OP-23 */
                          KW_CRASH_F_TRIAL : 0u) |                      /* b: NULL without KW_CFG_BOOT */
                         (kw_crash_sealed ? KW_CRASH_F_LATER : 0u));
    h->action = 0xFFu;
    h->resets = (uint8_t)(kw_crash_resets() - kw_crash_counted);    /* a run counts once, however many records */
    kw_crash_counted = 1;
    ledger_set(h->resets + 1u, 1u, 0u);         /* counted now: the next start must not count it again; age 0 */
    return h;
}
void kw_crash_capture_fault(const kw_fault_info_t *f)
{
    uint32_t cause = !f->recoverable ? KW_CRASH_FAULT_FATAL : KW_CRASH_FAULT, n = 0, sp = f->sp;
    struct kw_crash_head *h;
    uint32_t *w;
#if KW_CFG_MODULES
    if (f->recoverable && f->frame_valid && kw_mod_base((const void *)(uintptr_t)f->pc) != NULL) { cause = KW_CRASH_FAULT_MODULE; }
#endif
    h = crash_open(cause, f->vector, f->thread, NULL);
    if (h == NULL) { return; }
    h->flags |= (uint8_t)((f->frame_valid ? KW_CRASH_F_FRAME : 0u) | (f->from_thread ? KW_CRASH_F_THREAD : 0u) |
                          (f->stack_overflow ? KW_CRASH_F_OVERFLOW : 0u) | (f->recoverable ? KW_CRASH_F_RECOVER : 0u));
    w = (uint32_t *)(void *)(h + 1);
    memcpy(w, f, 56);                           /* _Static_assert(offsetof(kw_fault_info_t, thread) == 56) */
    h->nregs = 14u;
    if (f->frame_valid && !f->stack_overflow && (sp & 3u) == 0u) {      /* never read below an overflowed stack */
        while (n < ROOM - 14u && sp - KW_DT_DATA_RAM_BASE < KW_DT_DATA_RAM_SIZE - 3u) {
            w[14u + n++] = *(const uint32_t *)(uintptr_t)sp;
            sp += 4u;
        }
    }
    h->nstack = (uint8_t)n;
    seal(KW_CRASH_NEW);
}
```

`kw_crash_capture()`: `crash_open()`, `aux`, `seal(KW_CRASH_NEW)`. `kw_crash_set_action(a)` [R]: only when this run sealed
a record, its magic is `KW_CRASH_NEW`, and either this core owns the area (`kw_crash_verdict[me] == 2` with its claim set)
or no core claims it (a survived record; the work item that escalates a failed unload uses this); it stores the action and
seals again; a final action on a record whose run is not counted (the escalation of a failed unload) counts the run
first. If `a` is `KW_RECOVER_KILL` or `KW_RECOVER_UNLOAD` the crash was survived: the run takes itself out of the
ledger (`ledger_set(h->resets, 0, 0)`, `kw_crash_counted = 0`) and the owner releases the area (`kw_crash_claim[me] = 0`,
last), so a later crash writes a new record with `KW_CRASH_F_LATER` and counts the run again. With any other action
(`RESET`, `HALT`, or none because no recovery is configured) the claim stays for the rest of the run: every later capture
on any core returns at `crash_claim()` and can touch neither record nor action (in the first version a later fatal fault
left the old module record and overwrote its action with RESET: a wrong diagnosis [X check, SY-11]). A core that lost
has cleared its own claim byte and returns without one store into the area; its `kw_crash_set_action()` fails the owner
test.

Why the claim holds. A higher core that owns can only have looked before the lower core's claim became visible, so the
lower core sees the higher claim and waits for its verdict; two cores that claim at the same instant see each other and
the higher one gives way, as the owner's rule for simultaneous acquisition asks. The wait is bounded (1000 rounds; a core
that dies between its two stores counts as having lost). Model: two host threads that claim, write and release without
pause, as cores 0-1, 0-2 and 1-2 of three, two seconds each: 9.4 million owners, never two at once [X e4]. Without a
claim 20,000 double faults left 2,078 mixed records with a valid CRC [X check, SY-10].

`kw_crash_resets()`: `LEDGER_OK(v) ? (v >> 8) & 0xFF : 0`. `kw_crash_boot(abnormal)`: `n = kw_crash_resets()`; if the
ledger is valid and its `counted` bit is set: keep `n`; else if `abnormal`: `n + 1`; else 0. Age: a valid record with a
valid ledger: `LEDGER_AGE + 1`; a valid record without: 127; no record: 0. Then `ledger_set(n, 0, age)`.
`kw_crash_healthy()`: `ledger_set(0, 0, age as it is)`, `kw_crash_counted = 0`. `kw_crash_sync()`:
`p = kw_part_find(KW_DT_PART_CRASH_INDEX)`; geometry; `KW_CFG_CRASH_SIZE % unit != 0` is `KW_EINVAL`; magic `NEW` and
`kw_crash_get()`: set the magic to `SAVED`, erase (`erase_units != 0`: the erase blocks that hold the area), write the
whole area, sync; on failure the magic goes back to `NEW`. No valid record in RAM: keep the ledger word, read the area,
put the ledger back, accept only what `kw_crash_get()` accepts (else magic 0). `kw_crash_clear()`: magic 0, age 0 and, with
`KW_CFG_CRASH_SAVE`, the area is stored once more (the result of that write is the result of the function). RISC-V and the host fill the registers from their own
`kw_fault_info_t` (words before `thread`) with `arch` 2 / 127 (`KW_CRASH_ARCH`, chosen by the compiler's architecture
macros); the decoder has one name table per `arch`.

Where the record is taken (change request R-KN-1, section 8). CPU faults: in `kw_fault_handle()`,
`kw_crash_capture_fault(info)` directly before `kw_fault_hook(info)`. Fatal errors: INSIDE `kw_fatal_hook()`, not at its
call sites. The callers are spread over `kernel/`, `arch/common`, `drivers/timer`, `subsys/boot` and SoC code, and more
come with every area; codes 5 and 6 never pass through `kernel/`, the first version recorded none of them, and a wrong
clock became 1000 resets without record or count [X check, SY-08]. So the kernel's WEAK default gets one line before it
stops the core: `kw_crash_capture(KW_CRASH_FATAL, (uint32_t)code, thread, NULL,
(uint32_t)(uintptr_t)__builtin_return_address(0), 0u)`, inside `#if KW_CFG_CRASH_RECORD`; the strong hook of
`KW_CFG_RECOVERY` does the same itself (4.4); both leave out code 4 (the fault path has written its record).
`kw_crash_capture()` works before `kw_diag_init()`: it needs the area, the ledger in RAM and the build id only.

Invariants. (1) The area lies between the last section and the loader data area; the linker reserves it,
`__kw_data_free_end` is its first byte and the link stops when `__kw_data_free_start` lies above that (3.3), so heap and
module arena never reach it. (2) A record is valid only with magic, size and CRC; power-on garbage, a torn write (magic
cleared first and stored last, a compiler barrier on both sides of the last store), a flip of any single bit (the two
magics differ in all 32 bits) and the area of an image without the option all read as "no record". (3) Nothing in the
capture path blocks, takes a lock or uses an atomic operation (allowed in a fault handler with every lock backend);
`kw_mod_base()`, which takes the registry lock, is called only for a fault that was found recoverable (arch-locks 3.4
rule 4). (4) One writer: only the core whose verdict is 2 stores into the area or changes the action. (5) Data cache
(a one-core Cortex-M7 with `KW_CFG_ARM_DCACHE`): every seal and every ledger change ends with `kw_arch_dcache_clean()`
over the area, so record and count are in RAM before any reset and the start code's invalidate loses nothing; the first
version left them in the write-back cache [SY-12]. Cleaning needs no alignment of the area (a cleaned line that also
holds foreign bytes loses nothing). (6) Survival: warm reset only if the chip keeps RAM (chip fact, as the boot request);
power loss only with `KW_CFG_CRASH_SAVE`, and then only after one more start reached `kw_crash_sync()`.

### 4.4 Supervision and recovery

```c
struct kw_sup_client { const char *name; uint8_t period, left; volatile uint8_t seen; uint8_t pad; };    /* 8 bytes */
static void sup_tick(void *arg)                 /* kernel timer, every period [R] */
{
    uint32_t i, key, miss = KW_CFG_SUP_CLIENTS;
    const char *name = NULL;
    (void)arg;
    if (kw_sup_tripped) { return; }             /* from the first miss on nobody feeds */
    key = kw_spin_lock(&kw_sup_lock);           /* against register, unregister and purge on another core */
    for (i = 0; i < KW_CFG_SUP_CLIENTS && miss == KW_CFG_SUP_CLIENTS; i++) {
        struct kw_sup_client *c = &kw_sup_tab[i];
        if (c->name == NULL) { continue; }
        if (c->seen) { c->seen = 0; c->left = c->period; }
        else if (c->left == 0u || --c->left == 0u) { miss = i; name = c->name; }
    }
    if (miss != KW_CFG_SUP_CLIENTS) { kw_sup_tripped = 1; }
    kw_spin_unlock(&kw_sup_lock, key);
    if (miss != KW_CFG_SUP_CLIENTS) {
        kw_crash_capture(KW_CRASH_SUPERVISION, miss, NULL, name, (uint32_t)(uintptr_t)name, 0u);
        kw_sup_miss_hook((int)miss, name);
        return;
    }
    if (kw_sup_wdt != NULL) { (void)kw_wdt_feed(kw_sup_wdt); }
}
void kw_sup_checkin(int id)
{
    if ((uint32_t)id < KW_CFG_SUP_CLIENTS) { kw_sup_tab[id].seen = 1; }     /* an unchecked error code stores nothing */
}
```

`left` is written by the timer only and `seen` is a byte of its own, so no read-modify-write is shared: a check-in is
never lost. `kw_sup_register()` takes `kw_sup_lock`, finds a free entry and stores `period`, `left = period`, `seen = 1`
and the name. With `seen = 1` the first timer run, however soon it comes, only starts the count: a client is declared
missing between `period` and `period + 1` timer runs after its registration or its last check-in, never earlier. (The
first version registered with `seen = 0` and reported a client with a time-out of one period after 1 ms [X check, SY-14];
without the lock two threads got the same entry in 19,980 of 20,000 simultaneous registrations, and a check-in with
`KW_ENOSPC` as id wrote in front of the table [X check, SY-15].) `kw_sup_unregister()` and `kw_sup_purge_range()` clear the
name under the same lock. `kw_sup_start()`: `wdt != NULL && kw_wdt_trial_hold()` -> `KW_EPERM` and nothing started (OP-10; the watchdog
class asks `kw_boot_trial_pending()` and flag 2 of the block); the other checks; unless the recovery level is `KW_RECOVERY_LAST`: `kw_wdt_start(wdt)`
and `kw_sup_wdt = wdt`; then `kw_timer_init()` + `kw_timer_start(&t, KW_MS(period_ms), KW_MS(period_ms))`.

```c
static uint32_t level_now(void)                 /* [R: the whole block] before kw_diag_init(): from the ledger in RAM */
{
    uint32_t n;
    if (kw_recovery_ready) { return kw_recovery_lvl; }
    n = kw_crash_resets();
    return n >= KW_CFG_RECOVERY_HALT_AFTER ? KW_RECOVERY_LAST :
           n >= KW_CFG_RECOVERY_SAFE_AFTER ? KW_RECOVERY_SAFE : KW_RECOVERY_NORMAL;
}
/* THE one place that decides. can_kill: a recoverable CPU fault in a thread that holds no mutex (for module code:
 * the module's own thread). own_module: code and thread belong to one module and no unload is pending. Level last. */
static uint32_t final_action(uint32_t cause, uint32_t can_kill, uint32_t own_module)
{
    const struct kw_recovery_rule *r = kw_recovery_rules;
    uint32_t a;
    while (r->cause != 0u && r->cause != cause) { r++; }
    a = r->action;
    if (a == KW_RECOVER_UNLOAD && !own_module) { a = KW_RECOVER_KILL; }
    if (a == KW_RECOVER_KILL && !can_kill) { a = KW_RECOVER_RESET; }
    if (a == KW_RECOVER_UNLOAD && !can_kill) { a = KW_RECOVER_RESET; }
    if (a == KW_RECOVER_RESET && level_now() == KW_RECOVERY_LAST) { a = KW_RECOVER_HALT; }
    return a;
}
static void halt(void)                          /* does not return; calls nothing of the kernel */
{
    (void)kw_arch_irq_save();
    for (;;) { kw_arch_cpu_relax(); }
}
static void do_reset(uint32_t sync)             /* does not return */
{
#if KW_CFG_BOOT
    if (sync && kw_drv_can_block()) { kw_boot_reset(); }        /* only kw_recovery_panic() from a thread */
#else
    (void)sync;
#endif
    kw_arch_reset();                            /* cleans the data cache (R-AL-1): the kept log is in RAM */
}
static void finish(uint32_t a, uint32_t sync)   /* a is RESET or HALT; does not return */
{
    kw_crash_set_action(a);
    if (a == KW_RECOVER_RESET) { do_reset(sync); }
    halt();
}
void kw_recovery_act(uint32_t cause) { finish(final_action(cause, 0u, 0u), 0u); }
void kw_recovery_panic(const char *reason, uint32_t value)
{
    kw_crash_capture(KW_CRASH_PANIC, 0u, NULL, reason, value, (uint32_t)(uintptr_t)__builtin_return_address(0));
    finish(final_action(KW_CRASH_PANIC, 0u, 0u), 1u);
}
int kw_fault_hook(const kw_fault_info_t *info)                  /* strong definition with KW_CFG_RECOVERY */
{
    uint32_t cause = KW_CRASH_FAULT_FATAL, a, can_kill = 0u, own = 0u;
    const void *base = NULL;
    if (info->recoverable && info->frame_valid) {       /* only now a lock may be taken (arch-locks 3.4 rule 4) */
        cause = KW_CRASH_FAULT;
        can_kill = info->thread != NULL && !kw_thread_holds_mutex(info->thread);        /* R-KN-5 */
#if KW_CFG_MODULES
        base = kw_mod_base((const void *)(uintptr_t)info->pc);
        if (base != NULL) {
            cause = KW_CRASH_FAULT_MODULE;
            own = can_kill && kw_mod_thread_base(info->thread) == base && kw_recovery_victim == NULL;      /* IP-3 */
            can_kill = own;                     /* module code in a thread of the firmware: never killed */
        }
#endif
    }
    a = final_action(cause, can_kill, own);
#if KW_CFG_MODULES                              /* the pin keeps the block until the work item has run (IP-3) */
    if (a == KW_RECOVER_UNLOAD && kw_mod_ref(base, 1) != KW_OK) { a = final_action(cause, 0u, 0u); }     /* starting or going */
#endif
    kw_crash_set_action(a);                     /* KILL, UNLOAD: survived, the record may be replaced later */
    if (a == KW_RECOVER_RESET) { do_reset(0u); }
    if (a == KW_RECOVER_HALT) { return KW_FAULT_HALT; }         /* the port then calls kw_fatal_hook(4): it stops */
#if KW_CFG_MODULES
    if (a == KW_RECOVER_UNLOAD) { kw_recovery_victim = base; (void)kw_work_submit(&kw_sys_workq, &kw_recovery_work); }
#endif
    return KW_FAULT_KILL_THREAD;
}
#if KW_CFG_USERSPACE
void kw_user_fault_hook(const kw_fault_info_t *info, uint32_t slot)     /* strong definition, fault handler (IP-3) */
{
    (void)slot;                                 /* the program ends by itself (posix-isolation D29): no policy, no work item */
    kw_crash_capture_fault(info);               /* cause KW_CRASH_FAULT_MODULE; KW_CRASH_FAULT if pc lies outside every module */
    kw_crash_set_action(KW_RECOVER_KILL);       /* survived: the run leaves the ledger, as after an unload */
}
#endif
void kw_fatal_hook(int code, kw_thread_t *thread)       /* any context, the kernel lock may be held: no kernel call */
{
    if (code != 4) {                            /* 4: kw_fault_hook() has decided and noted; only stop */
        kw_crash_capture(KW_CRASH_FATAL, (uint32_t)code, thread, NULL,
                         (uint32_t)(uintptr_t)__builtin_return_address(0), 0u);
        finish(final_action(KW_CRASH_FATAL, 0u, 0u), 0u);
    }
    halt();
}
```

The work item calls `r = kw_mod_unload_base(kw_recovery_victim)` (request R-MS-1; modules-symbols 3.1, 4.4): the faulting thread, the module's own,
was killed by the kernel on return from the hook and held no mutex, so no lock stays with a dead thread. The hook has pinned the module and this call gives the pin back:
without the pin the block could be gone before the item runs (the shell's `run`, which waits for the program, or the next prompt releases a program whose main thread is dead), or hold another module
by then. The call also ends a program that somebody waits for: the waiter gets -128 (IP-3). The unload closes files in this work item, so the stack of the system work queue
follows the rule of section 5. `r` other than `KW_OK` (`KW_EBUSY`, `KW_ETIMEOUT`, a module still in `init()`): a
half-dead module cannot stay; the item calls `finish(final_action(KW_CRASH_FAULT_FATAL, 0, 0), 0)`, which notes RESET
(HALT at the last level) in the record of the module fault. It does not sync storage (OP-16): the stack of the system work queue
is not made for it, and a half-dead module may hold what a sync waits for. The unload itself runs there, too, and closes the files of
the module: section 5 has the least stack (IP-3). Then `kw_recovery_victim = NULL`. A second module fault while
a victim is pending resets (`own` is 0): one pointer is enough.

What each caller may do. `kw_fault_hook()`, `kw_fatal_hook()`, `kw_recovery_act()` and the supervision timer reset with
`kw_arch_reset()` only, and so does the work item; storage is synced only by `kw_recovery_panic()`, where `kw_drv_can_block()` is 1.
The first version called `kw_boot_reset()`, which waits for storage mutexes, from `kw_fatal_hook()` with the kernel lock
held and hung instead of resetting [X check, SY-05]; it called `kw_mod_base()` for every fault, which waits for itself
when the fault hit inside the lock guard [SY-06]. A reset without sync may leave an eMMC in a fast mode: section 10
question 14.

| Cause and state | Policy says | Final action |
|---|---|---|
| CPU fault, not recoverable | KILL, UNLOAD or RESET | RESET |
| CPU fault in firmware code, the thread holds no mutex | KILL or UNLOAD | KILL |
| CPU fault in firmware code, the thread holds a mutex | KILL or UNLOAD | RESET |
| CPU fault in module code, the module's own thread (`main()` of a program, its pthreads and a thread that it created included: IP-3), no mutex, no unload pending | UNLOAD / KILL | UNLOAD / KILL |
| fault of an isolated program (`KW_CFG_USERSPACE`) | not asked | the program ends (posix-isolation D29); record with KILL (IP-3) |
| CPU fault in module code, any other state | KILL or UNLOAD | RESET |
| fatal error, supervision miss, panic | KILL or UNLOAD | RESET |
| any | HALT | HALT: the core stops with interrupts masked, also for the fatal codes 1 to 3 (the hook never returns into a kernel whose stack overflowed), and a later `kw_fatal_hook(4)` changes nothing |
| any | RESET at level `LAST` | HALT |

The first version applied the level before it replaced KILL and UNLOAD, overwrote a HALT with the rule for fatal errors
and returned from HALT [X check, SY-07]. `kw_diag_init()`: `n = kw_crash_boot(reset reason is KW_BOOT_RESET_WATCHDOG or
KW_BOOT_RESET_LOCKUP)` (a normal reason without `KW_CFG_BOOT`); level = `LAST` if `n >= KW_CFG_RECOVERY_HALT_AFTER`,
`SAFE` if `n >= KW_CFG_RECOVERY_SAFE_AFTER`, else `NORMAL`; `kw_recovery_ready = 1`.

Escalation as it runs: crash 1, 2: record, reset. Third abnormal start in a row: level `SAFE`; the loader skips its start list,
because it asks `kw_recovery_level()` (OP-20: also after three resets of the hardware watchdog, where nobody could have written a request);
the application leaves out what it can. Sixth: level `LAST`: the next failure halts the failing core with the record in RAM; `kw_sup_start()` has not started the
hardware watchdog in this run, so the halt lasts, and the console stays alive where the fault allows (other cores and
their threads go on). On a chip whose watchdog runs from reset or was started by a loader the halt lasts one watchdog
time-out and the loop goes on at that pace, each start counted (section 10 question 15). A fatal error BEFORE
`kw_diag_init()` (a wrong clock, a missing tick core, a ROM that reports more cores) is recorded and counted like any
other, and the level comes from the ledger: such a device halts at the sixth start instead of resetting for ever. A start after power-on, a reset pin,
a software reset without a crash, or `kw_crash_healthy()` sets the count to 0. An image on trial needs none of this: the
first reset returns to the confirmed image (boot contract 4.3), whose `status` then shows the record with
`KW_CRASH_F_TRIAL`.

### 4.5 Transfer

```c
#define KW_XFER_WAIT  KW_MS(500)    /* first byte of a frame */
#define KW_XFER_GAP   KW_MS(100)    /* between two bytes */
#define KW_XFER_QUIET KW_MS(50)     /* silence that ends the clean-up after a bad frame */
static int frame(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len)
{
    uint8_t h[10];
    uint32_t i, crc;
    int c;
    for (i = 0; ; i++) {                        /* skip what is no frame start */
        c = io->getc(io->ctx, KW_XFER_WAIT);
        if (c < 0 || i > len + 16u) { return KW_ETIMEOUT; }
        if (c == 0x02) { break; }
    }
    for (i = 0; i < 6u + len + 4u; i++) {
        c = io->getc(io->ctx, KW_XFER_GAP);
        if (c < 0) { return KW_ETIMEOUT; }
        if (i < 6u) { h[i] = (uint8_t)c; } else if (i < 6u + len) { buf[i - 6u] = (uint8_t)c; } else { h[i - len] = (uint8_t)c; }
        if (i == 5u && (((uint32_t)h[1] << 8 | h[0]) != len ||
                        ((uint32_t)h[5] << 24 | (uint32_t)h[4] << 16 | (uint32_t)h[3] << 8 | h[2]) != off)) {
            return KW_EINVAL;                   /* not the block that was asked for: nothing of it is kept */
        }
    }
    crc = kw_crc32(kw_crc32(0u, h, 6u), buf, len);
    return crc == ((uint32_t)h[9] << 24 | (uint32_t)h[8] << 16 | (uint32_t)h[7] << 8 | h[6]) ? KW_OK : KW_EIO;
}
int kw_xfer_get(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len)
{
    struct kw_mline m;
    uint32_t n, i, tries;
    for (tries = 0; tries < 8u; tries++) {
        kw_mline_begin(&m, 'X');  kw_mline_hex(&m, off);  kw_mline_hex(&m, len);
        n = kw_mline_end(&m);
        if (io->write != NULL) { io->write(io->ctx, m.buf, n); }        /* one piece on the console (OP-07) */
        else { for (i = 0; i < n; i++) { io->putc(io->ctx, m.buf[i]); } }
        if (frame(io, off, buf, len) == KW_OK) { return KW_OK; }
        for (i = 0; i < 4096u && io->getc(io->ctx, KW_XFER_QUIET) >= 0; i++) { }      /* until the line is quiet */
    }
    return KW_ETIMEOUT;
}
```

`xfer <command>` (shell thread): joins its arguments into a line and calls `kw_shell_exec(sh, line)`. The command sets up
its receive as today (`kw_shell_receive()`), prints its prompts, returns. Then, while `left =
kw_shell_receive_pending(sh)` is not 0: `n = min(left, blk)`, `kw_xfer_get(&sh->io, off, buf, n)`; `KW_OK`: every byte
goes to `kw_shell_feed(sh, byte)` (which hands it to the command's `write()` and, at the last byte, to its `end()`),
`off += n`; failure: `blk` is halved if above 16 and the block asked again, else the loop ends, and the shell's own rule
(3 s of silence) ends the command's receive with `end(ctx, 0)`. A command that receives in two steps (`update put`: 512
bytes, then the rest) just makes `kw_shell_receive_pending()` non-zero twice; `off` counts on. Last line, one `kw_shell_write()`: `$KX,<off>,0,<result>`; result is the error of the transport if it gave up, else
`kw_shell_receive_result(sh)`, the last result of the command's `write()` or `end()` (R-SH-1: the shell printed and
dropped it, so `kw send` reported success for a module that was refused with `KW_EVERSION` [SY-27]). `blk` starts at `KW_CFG_XFER_BLOCK`; the buffer is on the shell thread's stack.

Host (`kwcli/xfer.py`): send `xfer <command>\r`; then for every valid `$KX,off,len` line with `len` > 0 and
`off + len <= size`, write the frame of exactly that block; text that is no machine line is shown; `$KX,n,0,r` ends
(status 0 iff `r` is 0 and `n` equals the file size; else status 1 with the name of `r`). Silence limit: 30 s plus 0.5 s
per 4 KB of the file without any line, then status 1: accepting the header of the largest firmware erases 112 sectors of
up to 400 ms each in silence (44.8 s, boot-firmware 4.6), for which the limit is 86 s [SY-26]. The host keeps no position.

Invariants. (1) A block enters the command only after length, offset and CRC-32 fitted: wrong data needs a CRC collision.
(2) The device never acts on a frame it did not ask for; a stale, doubled or late frame costs one round (reject, wait for
silence, ask again), never a wrong byte. (3) Blocks reach the command in order and once: `off` moves only after
`KW_OK`. (4) The device may be silent as long as it likes between two requests (NOR erase): the host has no time-out
between request and request other than the silence limit, which grows with the file. (5) Every loop is bounded: 8 attempts per size, sizes halve to 16, the
clean-up swallows at most 4096 bytes.

### 4.6 `kw update`

1. `version` and `status` on the device. `$KV` gives the build id that runs and nothing else: its chip and board are those of the BUILD,
   and a board that runs an image of a sister board would get files for the wrong board (OP-09). `$KS,boot` gives the device: chip id and
   ROM version from `rom`, board id from the last field, BL1 version from `bl1_version` when `bl1_slot` or `bl1_how` is not 0. Local check
   of the file with the functions of `scripts/kwimg.py`: `verify` for that chip and board, for a firmware on a device whose BL1 ran with
   `--bl1 V`, else with `--rom V` (a BL1 image is always loaded by the ROM); refuse before anything is sent. Without a `$KS,boot` line, or
   without its last field, what is missing is not checked: the device decides.
2. `xfer update put fw|bl1 <size> [down] [force]` (`--downgrade`, `--force`: the flags of `kw_update_begin()`, OP-13); serve the blocks; the result
   line of `update put` and `$KX,n,0,r`. `--raw`: the two-prompt upload of the boot area (`kwimg.py send`) for a firmware without `KW_CFG_XFER`.
3. Without `--trial`: done; the image is installed; behind a BL1 the next reset tries a firmware without a watchdog, which the tool says, else nothing starts it (boot-firmware F6, changed 2026-12-26); print `update status`. With `--trial SEC`
   (1..255): read `update status`, take the slot of the type that does not run and holds the version of the file, send `update trial
   <slot> SEC` (OP-14); the device resets. Send `version` and `status` once per second for at most SEC + 30 s (a trial image that hangs
   comes back only after its SEC seconds).
4. "The new image runs" means, for `--type fw`: the build id of `$KV` equals the image's (read from the file, 3.3). For
   `--type bl1`: a BL1 image has no identity block (another project) and `$KV` is the firmware's, so the verdict comes
   from `$KS,boot`: `bl1_version` equals the `version` field of the file's header, `bl1_how` is 2 (trial) and `bl1_slot`
   is the other one than before the update [SY-25]. With `--confirm`: send `update confirm` and report; without: report
   "on trial, not confirmed" (the application confirms itself).
5. The old build id (fw), or the old `bl1_slot` with `bl1_how` not 2 (bl1): the trial came back. Print `status` (reject
   codes of the slots), fetch the crash record (4.8), status 1. No answer within the limit: status 1 with "no answer
   after the trial: outcome unknown"; nothing more is sent.
6. `--type bl1 --mirror`: after a confirmed BL1, `update mirror` (boot-firmware F15).

Nothing here decides a slot or writes a state word: the device's update API does (boot-firmware 3.3).

### 4.7 `kw release`

1. Refuse: uncommitted changes below the tree or the application (`--app`; `git status --porcelain`) unless
   `--allow-dirty`; a missing `--image-version`; no image named (3.5); later, per board: placeholder hardware unless
   `--allow-placeholder`.
2. Export the commit twice: `git archive HEAD <tree>` (and the application) unpacked into `<tmp>/a/` and
   `<tmp>/a-second-with-a-longer-name/` (`--allow-dirty`: the tracked files of the work tree are copied instead).
   Environment: `LC_ALL=C`, `TZ=UTC`, `SOURCE_DATE_EPOCH` = commit time, `KW_SOURCE_ID` from the commit and
   `KW_SOURCE_FLAGS` (the export has no `.git`; with `--allow-dirty` the flag `KW_IMAGE_F_DIRTY` travels here, so a dirty
   release never carries images marked clean [SY-42]).
3. In each copy: `python3 scripts/kwbuild.py --boards <list> --require-all --target <image>... -D KW_CFG_BOOT_VERSION=<n>
   -D KW_CFG_IMAGE_INFO=1` (a released image always has its identity, whatever the board sets: 64 B, and the size gate
   judges the image so built); in the first also `--target port_conf`, `kwcheck.py port`, and the host tests (`check`)
   unless `--skip-tests`.
4. Compare the two builds: every `.img`, `.bin`, `.kwm`, `.elf`, `size.json`, `kw_autoconf.h` byte for byte. A difference
   fails the release and names the file and the first differing offset. `size.json` is comparable only because
   `kwsize.py` writes the path of the budget file relative to the tree (R-TB-2; with today's absolute path the two copies
   always differ [X check, SY-24]). `--once` skips the second build and writes `"reproducible": null`.
5. `--sign-cmd 'COMMAND {signed} {sig}' --sig-size N` (a hook; no scheme is defined): the image is packed first with the
   final `sig_size` N and an empty signature; `{signed}` is a file with exactly the bytes every scheme of the contract
   covers (header bytes 0..123, then the payload: contract 2.4); the hook writes N bytes to `{sig}`; the image is
   packed again with `--sig` (R-BF-2).
6. Copy the files of 3.9 into the release directory; SDK as a tar file with sorted names, owner 0, time = epoch, gzip
   header time 0; write `manifest.json`, then `SHA256SUMS`. Search every text file of the directory for the two temporary
   paths and the home directory: a hit fails the release.
7. `--family BASE`: the boards are BASE and every board whose chain holds BASE. Images of two boards with the same
   SHA-256 are listed once per board and stored once.

Why the bytes repeat [X e1]: flags fixed by the tree, `-ffile-prefix-map` for root, build directory and application, `-Werror=date-time`,
no archive, sources listed without globbing order, the build id derived from the content, the source id from the commit.

### 4.8 Host decoders

**Build id of a file.** ELF: section `.note.gnu.build-id`. `.img`: payload from offset 0x1000 with `payload_size` of
the header. `.bin` / payload: the pattern of 3.3. **Finding the ELF**: every `--elf`, and every `*.elf` of a `--release`
directory (through its manifest); the first whose id starts with the wanted bytes.

**`kw crash`.** Collect `$KC` lines (after sending `crash`, up to three times while offsets are missing, the answers merged by offset; or from a file; `--area`: a raw dump of the area or of the
partition), order by offset, require all offsets 0 .. size - 1, rebuild the bytes, check format, size and CRC-32 as
`kw_crash_get()` does. Print: cause, code, action and flags by the tables of `kwcli/tables.py`; thread, core, time,
versions, build id, age of the record (from `$KS,up`: this run, the run before, older), `KW_CRASH_F_LATER`; registers by name. With the ELF: `<prefix>addr2line -f -i -p -e ELF` for `pc` as it is, and for `lr` and every stack
word that points into an executable section and (Arm) has bit 0 set, looked up at that address with bit 0 cleared MINUS 2
(a return address points behind the call: taken as it is it names the next line, or the next function after a call at
the end of one): a stack SCAN, printed as "possible callers", not an
unwind (the images carry no unwind tables). Without ELF: the same without names, status 1. `--clear` sends `crash clear`
only after a complete, checked fetch.

**`kw log`.** With a LINK the tool sends `version` when it attaches, so a `$KV` stands before the first record also of a
device that has been running for days. For `L` / `H` lines: a quoted format is used as it is; a number at or above `KW_LOG_DICT_BASE` is looked up
in section `.kw_logstr` of the ELF whose build id fits the last identity (`$KV`) or start marker (format 2, argument 0)
seen before it; 1 prints `<string gone>`. Formatting on the host: `%d %i %u %x %X %c %p %%` with flags and width from the
arguments as 32-bit values; `%s`: the string at that address in a loaded section of the ELF, else `<0x...>`. Output:
`[seconds.millis] <err|wrn|inf|dbg> c<core> text`, seconds = tick / `tick_hz` of `$KV`; `H` records (23-bit ticks) keep their order and show the time since the start
marker of their run, with `~` in front when no start marker of that run is in the ring. `$KO`: `--- n records lost ---`.

**`kw status`.** One sample = the lines from `$KS,up` to a `$KS,end` with the right count (3.2); an incomplete sample is
asked for again, three times at most, then status 1. A device is named by the ELF symbol at its object address
(`kw_dev_<label>`), by its index without an ELF. `--watch`: load of a core =
1 - d(idle_ticks) / d(tick); of a thread = d(run_ticks) / d(tick); stack use = size - never used. Counters: word i of
`$KN` is the ELF symbol at `__kw_cnt_start + 4 i` (name and source file).

### 4.9 `kwcheck.py port`: the rules

Inputs: the board's build tree (`images/port_conf/`: ELF, map, `kw_autoconf.h`, `gen/devicetree_generated.json`,
`gen/devicetree_facts.h`, `size.json`, `lint.txt`, `probe.map`), the contract, the chain directories, optionally the
base's tree. An item whose `when` fails is `SKIP`. An id named in `.kw_todo` of the ELF is `PLACEHOLDER`.

| Rule | DONE when |
|---|---|
| `contract.<id>` (function, inline, call, macro, asm) | the probe compiled (the image exists) and, for `function`, the ELF defines the symbol. A failed build is mapped to ids through `probe.map` (line of `probe.c` -> id) and reported as `MISSING` |
| `files.<id>` | the file exists in the directory of the layer or of a base |
| `files.alone` | no `#include`, `include()` or source path of the chain leaves the roots of the build |
| `dt.<id>` | the path or fact exists in the generated JSON |
| `dt.placeholder` | `PLACEHOLDER` while the root has `kw,placeholder` |
| `mem.overlap` | ROM, code RAM, data RAM, shared RAM, every `reg` block: pairwise disjoint |
| `mem.loader` | the load image ends at or below code RAM end - `KW_DT_LOADER_RAM_SIZE` |
| `mem.share` | no section starts below data RAM base + 48 + 12 x (CPUs - 1), rounded up to 8 |
| `mem.retain` | with the crash record: `.kw_crash` ends exactly at data RAM end - 4096, no section overlaps it and `__kw_data_free_end` is its start; with `KW_CFG_LOG_KEEP`: `.kw_noinit` ends at or below data RAM end - 4096. The last 4096 bytes themselves are free for the running firmware (contract 6): sections and free memory may lie there |
| `irq.range` | every interrupt line < `KW_DT_IRQ_LINES`, every level < `KW_DT_IRQ_PRIO_LEVELS`; no line twice; the IPI line is the least urgent |
| `stack.size` | handler and idle stack sizes are multiples of `KW_ARCH_STACK_ALIGN` and satisfy the `#error` limits of `kw_config.h` (values read from `kw_autoconf.cmake`). The rule adds no limit of its own |
| `vector.entry` | word 0 of the table: a multiple of 8 inside data RAM; word 1: inside the image, bit 0 set (Arm); the table is word aligned and, with a vector base register, aligned to its size rounded up to a power of two (128 at least) |
| `budget.lines` | every image has a budget line; `size.json` exists (the size gate passed) |
| `budget.ram` | `size.json` reports both region checks of `kwsize.py` as passed (`load` against code RAM minus the loader area, `ram` against the data RAM an image may use). The rule computes nothing itself, so it cannot disagree with the size gate |
| `isa.lint` | `lint.txt` exists (the instruction check passed for the CPU kind) |
| `identity.set` (`when`: `KW_CFG_BOOT`; level 4) | `kw_autoconf.h` holds `KW_BOOT_CHIP_ID` 1..0xFFFE, `KW_BOOT_BOARD_ID` 0..0xFFFE and `KW_BOOT_CPU_ACCEPT` with the bit of the CPU kind of the build. Board id 0 is a value of the contract (2.2) and is printed as "every board of the chip" (OP-25) |
| `identity.unique` | no other board of the roots has the same (chip id, board id); board id 0 counts as equal to every board id of the same chip id, so a second board of that chip needs numbers of its own; except a board that declares it: `set(KW_BOARD_SAME_IDENTITY <board>)` in `board.cmake`, accepted only when the two boards lie on one chain and their SoCs lie on one chain. That is a new silicon revision on an unchanged board, which by the boot contract is NO identity: an invented board id would make BL1 and the updater refuse the image (code 0x17) |
| `options.known` | every name in `KW_BOARD_CONFIG` / `KW_SOC_CONFIG` is an option (`kwconf.py check`) |
| `derive.dangling` | no enabled node of the derivative refers to a node its own files deleted or disabled |
| `derive.budget` | no budget of the derivative exceeds the memory of ITS chip (a value inherited from the base counts) |
| `derive.erratum` | every erratum the derivative switches is known to its base chain: a `KW_SOC_ERRATUM_*` macro that the base chain defines, with `/* revisions: ... */` beside each definition (package P3 adds the comment to the `kw_soc.h` files that lack it), or a `kw,erratum-*` devicetree flag that a binding of the chain declares |
| `derive.identity` | the derivative's (chip id, board id) differs from every base of its chain (board id 0 as in `identity.unique`), or it declares `KW_BOARD_SAME_IDENTITY`; `kw show board` and the port report then print "identity shared with <board>" |
| `todo.list` | `PLACEHOLDER` with every string of `.kw_todo` that names no contract id |

The first version of `budget.ram`, `stack.size`, `derive.erratum` and of the two identity rules failed on correct boards
of the tree (all nine for `budget.ram`; `ref_m4f` and `ref_m7f` with their accepted 256-byte idle stack; `ref_m3_r2`)
[X check, SY-28, SY-29]. The texts above take their numbers from the gates that already judge the boards; package P3 is
done only when `kw port check` reports no `MISSING` on EVERY board of the tree (PC-3).

### 4.10 Conformance items and levels

`tests/port/port.h`: `PORT_TEST(level, "name", fn)` puts a row into a table; `port_main.c` runs the rows in order, prints
`$KV` and `$KT,board` first, one `$KT` per row (`PORT_CHECK(cond)` records the line of the first failure, `PORT_SKIP(code)`
skips), `$KT,end` last, then idles. The names are those of the contract's `tests`.

Pins of the two images (`PIN` of `kw_add_image()`): `KW_CFG_IMAGE_INFO=1` (for `$KV`), `KW_CFG_RECOVERY=0` and
`KW_CFG_SUPERVISE=0` (the images define their own `kw_fault_hook()`, which kills the thread of `fault.report`; a board
with `KW_PROFILE_FIELD` would bring the strong one), `KW_CFG_LOG_LEVEL=0`. `port_drv` leaves `KW_CFG_CRASH_RECORD` as the
board has it; `crash.retain` skips with code 1 without it. Both print their `$KT` lines with `kw_serial_write_atomic()`, and both list the components
`boot` and `crc`.

Interrupt items need a handler on a line that no device uses, but every external vector goes to `kw_irq_dispatch()`,
which masks and counts a line without a device. So the items use a test DEVICE: `tests/port/irqdev/` holds a binding
(`compatible = "kw,port-irq"`, two interrupts), a driver that registers both handlers through the driver core like any
driver, and the overlay that includes `port_fixture.dtsi` of the board chain, where the two lines and their priorities
stand (3.4). `port_conf` is built with that overlay (`DT_OVERLAYS`) when the fixture exists. Without it `irq.mask`,
`irq.nest` and `irq.enable` skip with code 4 and nothing is pended (a board without devices has no external entry in its
vector table). The options `KW_CFG_PORT_IRQ_A` / `_B` of the first version are gone.

Items that reset the chip (`wdt.reset`, `chain.request`, `crash.retain`) continue through a resume record in `.kw_noinit`
(magic, index of the item, phase, and one result byte per finished item): the item stores it and resets; `port_main`
finds it at the next start, prints the `$KT` lines of the finished items again from the result bytes and enters the item
in its second phase. If the information block reports a reset by software or watchdog and there is no valid resume
record, RAM was not kept: the three items report `fail` and are not started again, so a run can never loop. Without an
information block they skip with code 2.

| Level | Items |
|---|---|
| 1 boots | `boot.entry` (first line appears), `boot.data` (initialised variables), `boot.bss` (zero; RAM is pre-filled on the emulator), `boot.stack` (alignment, inside data RAM), `boot.vectors` (an SVC or software interrupt reaches its handler through the table or the relay), `boot.info` (information block valid and plausible; skip 2 without a loader), `boot.regions` (first and last word of both free areas can be written and read), `time.busy_wait` (`kw_arch_busy_wait(1000)` against `kw_arch_time_us()`: not shorter, at most 3 times longer), `console.out` |
| 2 one core | `tick.rate` (100 ticks against `kw_arch_time_us()` within 2 %), `tick.tickless` (a 500 ms sleep wakes within 2 ticks; with the option), `irq.mask` (a pended line runs only after the unmask), `irq.nest` (the more urgent of the two lines of the test device runs first and interrupts the other), `irq.enable` (`kw_arch_irq_enable` / `_disable` / `_sync`), `ctx.callee` (two threads swap 1000 times with patterns in all callee-saved registers), `ctx.fpu` (the same with the FPU registers; with an FPU), `ctx.stack` (never-used stack shrinks by what a known call chain needs), `sync.basic` (mutex, semaphore, time-out), `idle.wake` (the idle thread runs and an interrupt ends it), `atomic.one` (every operation of `kw_atomic.h`), `fault.report` (an undefined instruction in a thread: vector, `pc` inside the test function, the thread is killed, the system goes on), `fault.stack` (stack guard; with the option) |
| 3 all cores | `smp.online` (`kw_cores_online()` = cores of the build; without an information block only core 0 runs and the item fails, so the emulator writes one: boot-firmware F14), `smp.run` (a pinned thread runs on every core), `smp.ipi` (a wake-up from core 0 reaches a thread pinned to each other core within 2 ticks), `smp.atomic` (every core adds 10000 times: exact sum), `smp.spin`, `smp.mutex` (the same under a spinlock and a mutex), `smp.lockstep` (all cores start the same lock loop at one tick: it ends), `smp.migrate`, `smp.tick` (per-core switch counters move) |
| 4 drivers, boot chain (`port_drv`) | one group per enabled class (`serial.loopback`, `i2c.probe`, `i2c.read`, `spi.nor_id`, `flash.rw`, `block.rw`, `mmc.cid`, `mmc.rw`, `spmi.read`, `clock.rates`, `timer.alarm`, `wdt.feed`, `wdt.reset`, `dma.copy`), each skipping with code 4 without its fixture; `chain.info`, `chain.slots` (`when: [KW_CFG_UPDATE]`: `kw_update_init()` = `KW_OK`), `chain.request` (a firmware-owned request bit survives `reset`), `crash.retain` (a record survives `reset`) |

`kw port report`: a log counts for the board that its `$KT,board` line names (the identity of its `$KV` is printed beside
it and must be that board's); its lines must pass the CRC and end
with `$KT,end`. Level 0 = `port-check.json` without `MISSING`. Level n (1..3; 4 from `port_drv.log`) = level n - 1 and
every item of level n whose contract condition holds for the board is `pass`; `skip` is accepted only with code 2 or 3, or
with code 1 / 4 when the condition does not hold. Unknown item names and missing items are listed and stop the level.

### 4.11 Smaller algorithms

- **`kw list boards --tree`, `kw affected`**: `board.cmake` and `soc.cmake` hold only `set()` (the chain check enforces it),
  so one regular expression reads `KW_BOARD_BASE`, `KW_SOC`, `KW_SOC_BASE`, `KW_CPU_DEFAULT`. `affected`: a path below
  `boards/<b>/` selects b and every board with b in its chain; below `soc/<s>/` every board whose SoC chain holds s;
  `arch/<a>/` the boards of that architecture; `tests/tools/`, `doc/`, `ci/` none; anything else all boards. `--since REV`:
  the paths of `git diff --name-only REV`.
- **`kw show board`**: `cmake -S . -B build/<b> -DKW_BOARD=<b>` (printed), then: options from `kw_autoconf.cmake` (ALL options
  with their values; `kw_autoconf.h` holds only those a layer set [SY-46]), origin from the comment that `kwconf.py resolve`
  writes into `kw_autoconf.h` for a value a layer set, `kw_config.h:<line>` of the option's block for a default, facts and devices from the generated JSON (origin `file:line` per
  property: request R-DT-1), budgets from `kwsize.py limits`, identity and runners from the cache. `diff` = two `show
  --json`, compared key by key.
- **`kw doctor`**: for each of `python3` (>= 3.12), `cmake` (>= 3.21), `ninja`, `make`, `cc`, `arm-none-eabi-gcc`,
  `arm-none-eabi-addr2line`, the RISC-V prefixes of `cmake/toolchain/riscv.cmake`, `clang`, `git`: `shutil.which`, first
  line of `--version`. Consequences from a fixed table (no Ninja: `-make` trees; no Arm compiler: every `cortex-*` board
  NOT BUILT; no RISC-V compiler: `ref_rv32` FRONT END ONLY with clang, else NOT BUILT; no git: no source id, no release).
- **`cmake/script/source_id.cmake`**: `KW_SOURCE_ID` with `KW_SOURCE_FLAGS` of the environment wins; else `git -C <root> rev-parse HEAD` and
  `git status --porcelain -- <roots>`; else 0 with `KW_IMAGE_F_NO_SOURCE`. The file is written through a temporary name
  and replaced only when its text differs, so an unchanged commit relinks nothing.
- **Generators**: read the template directory of the kind, replace `@NAME@`, `@BASE@`, `@SOC@`, `@CPU@`, `@CLASS@`,
  `@COMPATIBLE@`, `@CHIP_ID@`, `@BOARD_ID@`. Identity: `--chip-id` / `--board-id` when given (refused when another board
  of the roots has the pair); `new soc` without `--chip-id`: the next free TEST chip id 0x4B70..0x4B7F; `new board`
  without `--board-id`: the chip id of its SoC and the lowest board id no board of that chip uses; `--same-identity` with
  `--from`: no numbers but `set(KW_BOARD_SAME_IDENTITY <base>)` (4.9). For `soc` and `arch` append one stub per contract
  item of the layer (`decl` + `{ stub; KW_PORT_TODO("id"); }` or the `#define`; of an `any_of` group the first
  alternative); refuse when a target file exists; `--dry` prints names. `new driver` takes
  `templates/driver/<class>.c.in`, written for the calls of shared 11:20: the class's operations table with every
  mandatory operation, reached from the device as `dev->api`; the device init function (probe) with `<driver>_hw_init`;
  suspend and resume; remove for a loadable driver; the interrupt handler. No file callbacks, no `ioctl`, no device name
  [SY-21]. With it: a binding with `compatible`, a model, a test by the skeleton of foundation 12 that calls the class
  functions, and an overlay for `boards/sim`.
- **Running commands** (`kwcli/run.py`): print, `subprocess.Popen(..., start_new_session=True)`; at a time limit or
  Ctrl-C `os.killpg(pid, SIGTERM)`, 2 s later `SIGKILL`; never a shell.

## 5. Configuration

Blocks in `include/kw/kw_config.h` under `/* ==== systems ==== */`, in the tagged form. Every option is 0 by default and
costs 0 B when off (proof: 6.3 ZC). Costs: Cortex-M0 / Cortex-M3, code and constants unless RAM is named [X sk].

| Option | Type | Default | Effect | Cost when on |
|---|---|---|---|---|
| `KW_CFG_IMAGE_INFO` | bool | 0 | identity block and build-id note; link with `--build-id=sha1` | 64 / 64 |
| `KW_CFG_LOG_LEVEL` | int 0..4 | 0 | highest level compiled in; 0: no log code at all | 788 / 766 + `mline` 367 / 381; per call site 15 with one argument, 4 per further one; RAM 165 + ring; in the kernel one call per tick and per idle entry (R-KN-4, about 12 B [E]) |
| `KW_CFG_LOG_RING` | int 128..4096 | 512 | bytes of the ring, a power of two | RAM: the value |
| `KW_CFG_LOG_TEXT` | bool | 0 | format strings in the image; lines readable without the ELF | the strings, about 25 per call site |
| `KW_CFG_LOG_DICT_BASE` | int | 0xFFF00000 | address of the unloaded string section, a multiple of 1 MiB, written without suffix (the linker template reads it); a SoC with memory there sets a free megabyte in `KW_SOC_CONFIG` | 0 |
| `KW_CFG_LOG_KEEP` | bool | 0 | ring in `.kw_noinit`, checked at start, survives a warm reset; kept for the same image only: what a trial image logged is not readable by the image that follows, its crash record is (D17) | + about 110 / 115 |
| `KW_CFG_LOG_SYNC` | bool | 0 | output in the caller's context where `kw_drv_can_block()` is 1 (bring-up); elsewhere deferred as without it | about 12 [E] |
| `KW_CFG_COUNTERS` | bool | 0 | `KW_COUNTER()`, `KW_COUNT()`, `$KN` lines | RAM 4 per counter; about 8 per `KW_COUNT` [E]; 60 in `status` [E] |
| `KW_CFG_CRASH_RECORD` | bool | 0 | crash area and capture | 868 / 818 + about 130 [E]; RAM: `KW_CFG_CRASH_SIZE` + 2 + 2 per core; the main free area ends 4,096 B earlier (they become the second free region, D17) |
| `KW_CFG_CRASH_SIZE` | int 128..1024 | 256 | bytes of the area, a multiple of 4 (of 512 to save on eMMC) | RAM: the value |
| `KW_CFG_CRASH_SAVE` | bool | 0 | `kw_crash_sync()`: copy in the partition `crash` | + 316 / 292 |
| `KW_CFG_SUPERVISE` | bool | 0 | supervision | 414 / 386 + about 40 [E]; RAM 43 + 8 per client |
| `KW_CFG_SUP_CLIENTS` | int 1..16 | 4 | size of the client table | RAM 8 each |
| `KW_CFG_RECOVERY` | bool | 0 | policy table; the component defines both hooks, with `KW_CFG_USERSPACE` also `kw_user_fault_hook()` (IP-3) | 350 / 326 (274 / 256 without modules) + about 80 [E], with modules 142 more in the loader (modules-symbols 7); RAM 18; with modules the stack of the system work queue is at least 1,024, with modules and files 2,304 (the small profile has 512) |
| `KW_CFG_RECOVERY_SAFE_AFTER` | int 1..255 | 3 | abnormal starts in a row before the safe level | 0 |
| `KW_CFG_RECOVERY_HALT_AFTER` | int 2..255 | 6 | ... before a failure halts instead of resetting | 0 |
| `KW_CFG_DIAG_SHELL` | bool | 0 | commands `version status log crash reset` | 1,150 / 1,150 measured with four commands, without `reset`, `$KS,sup`, `$KS,mem` and `$KN`: about 1,300 complete [E] (of it `status` 544 / 568); with the log + `kw_log_dump()` 108; RAM 80 |
| `KW_CFG_XFER` | bool | 0 | command `xfer` | 524 / 530; RAM 16; shell stack: block + 416 (`-fstack-usage` [X check, SY-41]) |
| `KW_CFG_XFER_BLOCK` | int 16..1024 | 128 | first block size | stack |
| (none) | | | the two interrupt lines of the conformance tests are devicetree data of the board: `port_fixture.dtsi` (4.10) | 0 |

`#error` rules: ring size no power of two; `KW_CFG_CRASH_SIZE % 4`; `KW_CFG_LOG_DICT_BASE` no multiple of 1 MiB;
`KW_CFG_CRASH_RECORD` without `KW_CFG_IMAGE_INFO`; `KW_CFG_RECOVERY` without `KW_CFG_CRASH_RECORD`; `KW_CFG_RECOVERY &&
KW_CFG_MODULES` without `KW_CFG_WORKQ` (the unload runs there), and with `KW_CFG_FS` and `KW_CFG_SYS_WORKQ_STACK_SIZE < 2304` (the unload closes files of the module there, POSIX descriptors
or a `kw_file_t` of its own: posix-isolation D13; IP-3), without `KW_CFG_FS` `KW_CFG_SYS_WORKQ_STACK_SIZE < 1024` (OP-16; the small profile has 512; [E] like the other number: package P10 measures
the high-water mark of that thread in test EC and replaces both by the measurement + 64, rounded up to 32); `KW_CFG_CRASH_SAVE` without `KW_CFG_STORAGE` (and, in
`kw_crash.c`, without `KW_DT_PART_CRASH_INDEX`); `_HALT_AFTER <= _SAFE_AFTER`; `KW_CFG_DIAG_SHELL` or `KW_CFG_XFER` without
`KW_CFG_SHELL`; `KW_CFG_DIAG_SHELL` without `KW_CFG_IMAGE_INFO` (`$KV` reads the block); `KW_CFG_LOG_KEEP` without
`KW_CFG_IMAGE_INFO` (the kept ring is tied to its image by the build word); `KW_CFG_LOG_LEVEL > 0 && !KW_CFG_LOG_TEXT`
without `KW_CFG_IMAGE_INFO` (a dictionary log cannot be matched with its ELF); `KW_CFG_SUPERVISE && KW_CFG_WDT_SERVICE`.
`KW_CFG_BOOT` is NOT demanded by crash record, recovery and shell commands: without it `kw_boot_info()` is NULL and so the trial flag 0,
the storage sync is left out by `#if KW_CFG_BOOT`, the command `reset` is `kw_arch_reset()` (OP-23), and every start counts as normal
unless a record says otherwise. `tests/build/diag` compiles `KW_CFG_DIAG_SHELL` with `KW_CFG_BOOT=0`, all options on with
`KW_CFG_USERSPACE=1` (OP-24: `kwgate.py` finds every exported name in one gates file), and every option alone with exactly what these rules demand, every pair, and all
together [SY-37]. No option is a pin or part of `KW_PROFILE_SMALL`. `KW_PROFILE_FIELD`
(`cmake/profile/field.cmake`) = `KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=2 KW_CFG_CRASH_RECORD=1 KW_CFG_RECOVERY=1
KW_CFG_DIAG_SHELL=1 KW_CFG_XFER=1`: measured parts 4,219 / 4,143 B, about 4.6 KB with what the revision added [E], + call
sites; RAM about 1,060 B, and the main free area 4,096 B shorter (section 7); a board adds it to `KW_BOARD_CONFIG` itself.
Board variables: `KW_RUNNER_FLASH`, `_DEBUG`, `_CONSOLE`, `_RUN` (3.4), `KW_BOARD_SAME_IDENTITY` (4.9). Environment:
`KW_ROOT`, `KW_APP`, `KW_SOURCE_ID`, `KW_SOURCE_FLAGS`, `SOURCE_DATE_EPOCH`, `CMAKE_BUILD_PARALLEL_LEVEL`.

Derivatives (FRAME 8a): a derived SoC with other RAM moves the crash area with its own `KW_DT_DATA_RAM_*`; a board without
watchdog passes NULL to `kw_sup_start()`; a board without the `crash` partition cannot switch `KW_CFG_CRASH_SAVE` on (build
error, not a run-time surprise); runners, fixtures, budgets and port levels follow the chain rules; identity numbers are
the derivative's own (a board id of 0 says "every board of the chip" and excludes a second board), except for a new silicon revision on an unchanged board, which declares the identity of its base
(4.9; tested by PC-3 with `ref_m3_r2`); a SoC with memory at the dictionary address sets `KW_CFG_LOG_DICT_BASE` in its
`soc.cmake`; a chip with a data cache changes nothing here (the clean calls are empty elsewhere). Nothing in `subsys/diag` asks for a name.

## 6. Test plan

Every test that starts a process limits its time and kills the process group (tool tests through `kwcli/run.py`, host
tests through `kwtest.py`); tool tests build with two jobs.

### 6.1 Models

| Block | Model | Faults it can inject |
|---|---|---|
| RAM kept over a warm reset | host: `KW_CRASH_TOP` points into a test array; "reset" = `.bss` flags cleared, `kw_diag_init()` again. Emulator: `kwemu --warm-resets` keeps RAM, a power cycle refills it with 0xA5; `bootstub.py` writes the information block with the reset reason before each start and leaves the request as the ROM does | garbage, a write torn after any store, a record of another size |
| Console | C: `chan.c`, two byte queues behind `kw_shell_io_t`, virtual time. Python: `FaultyLink` around any LINK | per direction: lose, flip, double a byte, a line or a frame; delay a frame; garbage with `02` in it; line ends LF and CR LF; a log line inside another line |
| Device, for host tools | `tests/tools/devmodel.py` (the algorithms of 4.2 to 4.5 in Python), and the real code as a host program on standard input / output (`--cmd`) | as the console |
| Watchdog, storage | `xwdt_model`, `spi_nor_model`, block model of the bus area | expiry is recorded; power cut at the n-th storage call |

### 6.2 Host tests (`tests/subsys/diag`, simulation architecture)

| Test | Cases | Expected |
|---|---|---|
| ML | every append at every remaining length; all 256 byte values in a string; CRC against a table made with zlib | never more than 127 characters; cut strings end with `"~`; parser of the tests reads them back |
| LG1 | 0 to 7 arguments, levels, run-time level, file limit | records and lines as 3.2; filtered calls store nothing |
| LG2 | ring of 128 B filled 1,000 times with random sizes, drain at random points | every line is a record that was stored, in order; lost count = stored - output - still inside |
| LG3 | 4 cores write 10,000 records each while one drains; `c02-swlock`, `c04-swlock` variants | per core the sequence numbers in the arguments rise; no torn record |
| LG4 | handler context, interrupts masked, spinlock held; `uint32_t`, `int32_t`, `uint8_t` and pointer arguments with `%x %u %d %p` (the same source is in `tests/build/diag` for the target) | stored, nothing blocks (`kw_stub_isr_count`), the call never enters `kw_lock()` (counter of the simulation); the source compiles for host and target |
| LG5 | KEEP: reset after every single store of `log_put` (`kw_log.c` compiled with `KW_LOG_STORE` as the test's hook; `kw_sim_at_access` sees register accesses only) | `kw_log_init()` accepts the ring and `log` shows only whole records |
| LG6 | KEEP: garbage, wrong magic, a length past `head`, `tail` inside a record, a whole ring with another build word (text and dictionary) | ring emptied in every case; `log` shows the start marker only |
| LG7 | module strings, `kw_log_purge_range()`; 10 messages while `kw_log_can_output()` is 0, then ready; 10 messages between `kw_diag_init()` and `kw_sys_workq_start()`; a kernel that never idles and one that only idles; work queue off | `$KH` shows 1; nothing consumed before the console is ready; 10 of 10 output in both start cases without a flush by hand; at most one tick of delay; `kw_log_flush()` by hand works |
| LG8 | (OP-08) a module with a supervised thread (time-out 20 ms) that logs in a loop, on 1 and 2 cores: `kw_mod_unload()` 200 times, also with `KW_CFG_LOG_SYNC`, and while firmware threads log faster than the console takes | no supervision record and no reset; its records read `<string gone>`; the ring holds no address of the freed block, and no line is read from it (the block is overwritten at once); the unload ends; the log goes on afterwards |
| LG9 | (OP-07) two threads on the serial model with a transmit ring of 16: 1,000 `$KL` lines through the log and 1,000 `$KS` lines through the shell stream, a third writes `$KX` requests | every line passes its CRC, none is lost |
| CR1 | fault record with frame / without / stack overflow / sp at the last word of RAM / sp unaligned | fields as 3.1; no read outside data RAM (bus violation counter 0) |
| CR2 | every BIT of a valid area (record and tail; magic `NEW` and `SAVED`) flipped in turn; sizes 60, 64, 1024, 1028, 66 | `kw_crash_get()` NULL for every case but a flip inside the ledger word, where `kw_crash_resets()` gives 0 instead (its own check byte) |
| CR3 | image A writes with size 512, image B (256) reads; and the reverse | found both ways |
| CR4 | second crash in one run after a final action, and after a survived one (KILL, UNLOAD); crash in the next run; two host threads as two cores that fault at the same instant, 20,000 times; starts with an old record | first stays; replaced, `KW_CRASH_F_LATER` set, the run counted once; newer run replaces; every time exactly one valid record whose core, registers and action belong to ONE fault; age 1, 2, .. in `$KS,up` |
| CR5 | ledger: crash + reset x 7; watchdog reset without record; power-on; `kw_crash_healthy()`; garbage; `kw_fatal_hook(5)` before `kw_diag_init()` at every start | counts 1..7, level NORMAL, SAFE at 3, LAST at 6; + 1; 0; 0; 0; recorded and counted each time, HALT at the sixth start |
| CR6 | save on NOR and on 512-byte blocks; power cut at each storage call; restore after "power loss"; clear | `SAVED`; a cut leaves `NEW` in RAM and no valid copy or the whole copy; restored record equals the saved one, ledger untouched; both gone |
| CR7 | data cache: the simulation's `kw_arch_dcache_clean()` records its calls | every seal and every ledger change is followed by a clean that covers the area, before the reset call; on the model of the cache a log record written before `kw_boot_reset()` is in RAM afterwards, because `kw_arch_reset()` cleans (OP-22) |
| SV | check-ins early, on time, one period late; two clients; register / unregister while running; registration one tick before a timer run with time-outs of 1, 2, 3 periods; two threads that register at the same instant; a check-in with `KW_ENOSPC` as id; level `LAST`; watchdog model with 3 periods; a trial start with flag 2 of the block, before and after `kw_update_confirm()` (OP-10) | no trip; never a trip earlier than the time-out after the registration; two different ids; nothing is written; the watchdog is not started; trip names the right client between `period` and `period` + 1 runs; feeds stop at the trip; the model records the expiry; `KW_EINVAL` for a time-out below 3 periods; `KW_EPERM` and no access to the watchdog, then `KW_OK` |
| RC | each cause x each action x each level against the table of 4.4; a fault that is not recoverable (the registry stub aborts when `kw_mod_base()` is called for it); module code in a firmware thread; a fault in `main()` of a program, detached and while a thread waits in `kw_mod_wait()`, and in a pthread of it (IP-3); a thread that holds a mutex; a second module fault while an unload is pending; an unload that fails; `kw_fatal_hook(2)` with the kernel lock held while another thread owns the storage mutex; codes 1 to 3 with HALT; code 4 after a fault with HALT; three watchdog resets in a row without a record | final action as the table, in the record; no call; RESET; UNLOAD each time, the block is free, the waiter gets -128, no reset, and a module loaded meanwhile is untouched; RESET; RESET; RESET, in the record of the module fault; reset within the test's limit; the hook does not return; the record keeps HALT and the core stops; level SAFE and the start list is not loaded (OP-20); recovery never writes a boot request |
| XF1 | clean transfer of 1, 127, 128, 129, 5,000 bytes; inner command in two steps | data equal; offsets continue; `$KX,n,0,0` |
| XF2 | each fault of 6.1 alone at every position of a 600-byte transfer, then random mixes (1,000 seeds) | completed transfers are bit-exact; never a byte fed twice or out of order |
| XF3 | host silent; host answers always the wrong offset; receiver that loses every 40th byte | `KW_ETIMEOUT` after the bounded attempts and the command ends with `end(ctx, 0)`; block size falls to 16 and the transfer completes |
| XF4 | an inner command whose `end()` fails (`KW_EIO`), whose `write()` fails at the second block; `len` 0 and 1025; a console that ends lines with CR LF | `$KX,n,0,r` carries that result; `KW_EINVAL`; the lines are found |
| ST | `status` with 3 threads, 2 cores, 4 devices, a client, counters (the harness array); a log line written between two status lines | line count of `end` fits (the `$KL` line does not count and destroys no line); each field equals the kernel's value |
| PT | `port_conf` sources as host test `port`, 1 / 2 / 4 cores, with and without the test device; a reset item with RAM kept and with RAM cleared | every item `pass` or a legal `skip`; both reset cases end with `$KT,end` (no loop) |

### 6.3 Tool tests (`tests/tools`, label `tool`)

| Test | What | Expected |
|---|---|---|
| CLI | every command of the table with `-n` and, from a clean copy of the tree, for real (`doctor list show diff affected build test run size config compdb clean new port version doc help`; `check --quick` in a copy without `build/`; `show size config port check` again with `--app` and `--root`) | status and files as 3.5; every printed command line runs unchanged when pasted; `doc --check` passes |
| DOC | the argument parser against the table against `doc/COMMANDS.md` | identical |
| NEW | `new board` (plain, `--from`), `new soc` (plain, `--from`), `new driver` for EVERY class, `new app`, `new module`, in the tree and in a root outside | each builds at once (`kwbuild.py`, driver: its generated host test passes); a second call: status 1, nothing changed; derived forms hold `board.cmake` / `soc.cmake` only; `new arch`: stubs pass `-fsyntax-only`; a generated `kw_soc.h` and `soc.c` with marks on equal line numbers compile; a taken `--chip-id` / `--board-id`: status 1; `--same-identity` passes `identity.unique`; a generated driver holds no file callback |
| OUT | `tests/tools/data/app_outside` + `root_outside` (board derived from `ref_m3`, SoC, binding, driver) copied outside the tree | configures with `KW_ROOT` and `-DKW_BOARD`, builds; without `KW_BOARD`: the message of 3.4; the ELF holds no path of the application, and copies in two directories of different length give identical ELF files; `kw --app` `size`, `show`, `port check`, `release` work on it; nothing is written into the tree; the tree's own files are byte-identical afterwards |
| PC-1 | one case per rule of 4.9: a small port in `data/port_cases/<rule>/` broken in exactly that way; for the identity rules also: board id 0 alone (passes), board id 0 beside a second board of the chip, a derivative of a board with id 0 | that rule is not `DONE`, every other rule is; plus the unbroken port: all `DONE` or `PLACEHOLDER` |
| PC-2 | contract against headers; devicetree names of the contract against the generator's list; contract `tests` against `PORT_TEST` names; every rule id has a function and a case | no difference |
| PC-3 | EVERY board of the tree, among them the derivatives `ref_m3_s`, `ref_m3_r2` (a silicon revision: `KW_BOARD_SAME_IDENTITY`), `emu_m0_s`, and the outside board (`--root`), through `port check` | no `MISSING` on any board; `derive.*` DONE; a planted budget above the smaller RAM fails `derive.budget`; a board that takes the identity of an unrelated board fails `identity.unique` |
| PR | `port report` with a good log, a line with a bad CRC, a log of the base given for a derivative, an illegal skip | level computed; line dropped and counted; not counted for the derivative; level stops |
| INC | the cases of D5 on a copy of the tree, both generators where present | counts of rebuilt objects as stated; a null build rebuilds nothing |
| ZC | image with and without component `diag`; then each option on | equal `.bin`; no symbol `kw_log_* kw_crash_* kw_sup_* kw_recovery_* kw_mline_* kw_xfer_*` and no section `.kw_info` in the first; growth <= the number of section 5 + 3 % |
| MAP | an image with an object whose only logging function is unused (dictionary mode); images with the crash record for 1 core, 2 cores and a `SHARED` region; a data RAM filled to the last byte | `kwcheck.py discarded` passes; `__kw_data_free_start` <= `__kw_data_free_end` and `.kw_shared` at its place of today; the link stops with the `ASSERT`; `size.json` keeps its object table |
| HX | `kwcli/xfer.py` against `devmodel.py` through `FaultyLink`, and against the host program | as XF2; status 1 with a clear message when the device gives up, and when the command's `end()` failed |
| UPD | `kw update` against `devmodel.py`, fw and bl1 each: the trial runs; it comes back; the device stays silent after the trial; the header erase is silent for 45 s of model time; `--confirm`; `--mirror`; `--downgrade`; a device whose image was built for another board of its chip (OP-09); no `$KS,boot` line | fw judged by the build id, bl1 by `bl1_version` / `bl1_slot` / `bl1_how` of `$KS,boot`; `update confirm` only for a running trial; status 1 and the message for silence; no time-out during the erase; `update mirror` only after the confirmed BL1; the word `down` goes with `update put`; the file for the board of `$KS,boot` is sent, the one for the board of `$KV` refused; sent without a local check |
| LD | dictionary and text logs of a built `emu_m0` image; lost notice; records of two builds in one stream; `%s`, `%d` negative, `%x` | text equals the source strings with values; each stretch resolved with its own ELF; `<string gone>` for 1 |
| CD | records made by the host test (file), `--area` dumps, a record with one flipped bit, an ELF with another build id | decoded fields; a return address behind the last call of a function names that function, not the next one; status 1 for the damaged one and for the missing ELF |
| REL | `kw release emu_m0 --image smp_demo --image-version 1 --allow-placeholder --skip-tests` twice from different work directories; a dirty tree; the same with `--allow-dirty`; a planted absolute path; no `--image-version`; `--sign-cmd` with a hook that checks the length of `{signed}` | the two directories are byte-identical (`diff -r`); refused; `kw version` of the image shows the dirty flag; refused; status 2; 124 + payload bytes, and the image verifies with the signature in place |
| PRD | `release/selftest.py`: contract vectors E1..E8; `assemble` with a firmware that needs a newer BL1, with a foreign chip id, with a failing gate | verdicts of the contract; refused with the reason; refused |
| CI | `ci/github/kw-rtos.yml`: YAML shape by a line parser, every `run:` is a command of the table with arguments the table accepts (one exception: `./ci/github/toolchain.sh`, which must exist), the upload paths stand one per line, `PIN-ME` listed | passes; pins reported as "to do before enabling" |

### 6.4 Emulator tests (label `emu`, board `emu_m0`, real Cortex-M0 code)

| Test | What | Expected |
|---|---|---|
| EC | `tests/target/crash`: a thread executes an undefined instruction; recovery resets; `kwemu --warm-resets 1`; the second run prints `crash` and `$KS,boot` with the reset reason; then a module with an open file on the NOR model faults and is unloaded; then `kw crash --file <console> --elf <image>` | cause 1, `pc` = the address of the instruction (from the ELF), `addr2line` names the test function and its line; build id of the record = build id of the ELF; the high-water mark of the system work queue thread, which sets the rules of section 5 (OP-16); after a power cycle: no record |
| EP | `port_conf` on `emu_m0` (2 cores), `emu_m0_s` (1 core) | levels 1 to 3 reached / level 2 with `smp.*` skipped by code 2; `kw port report` shows both, each under its own identity |
| EL | a firmware that logs from a thread and from a handler on both cores, dictionary mode, and counts with two `KW_COUNTER`s; `kw log --emu`, `kw status --emu` | `kw log` prints the expected texts; the image holds no format string (`strings` on the `.bin`); the `$KN` words carry the names of their symbols |
| EX | `kw send --emu emu_m0` of a 3,000-byte file into a test command (through the console input of the emulator, package P0b) | file received bit-exact |

### 6.5 Transfer model, run for this document [X `xfer_sim.py`]

300 transfers of 3,000 bytes per row, block 128 (24 requests when nothing fails).

| Channel | Completed | Wrong data | Requests per transfer |
|---|---|---|---|
| clean | 300 | 0 | 24.0 |
| 0.2 % of the bytes lost / damaged | 300 / 300 | 0 | 32.5 / 32.9 |
| 20 % of lines and frames doubled | 300 | 0 | 32.3 |
| 20 % of frames lost / late | 300 / 300 | 0 | 30.0 / 30.0 |
| garbage before 30 % of the frames | 300 | 0 | 24.1 |
| all of it at once | 300 | 0 | 42.1 |
| 1 % of the bytes lost | 300 | 0 | 126.7 (blocks halved) |
| 10 % of the bytes lost | 0 | 0 | gives up |

### 6.6 Cross-compilation; what cannot be verified here

`tests/build/diag`: every source of `subsys/diag` and `lib/utils/kw_mline.c` with all options on and with each alone, for
Cortex-M0, M3, M4F, M7F (`kwlint.py` included); RISC-V: front end only, reported as not compiled. Not verifiable without
hardware: that RAM really survives a warm reset and which reset reasons the chip reports; the fault status registers of
Cortex-M3 / M4 / M7 in a real record (no emulator for them: the layout is tested on the host only); an 8-bit clean
console path and real UART timing against the time-outs of 4.5; the hardware watchdog; that a cleaned crash area survives the reset of a Cortex-M7 with its data cache on; `flash` / `debug` runners; the
accuracy items of the conformance image; every level above 0 for a real board.

## 7. Size estimates

Measured on the sketch [X sk], objects at `-Os`, BEFORE the revision after the check: the claim, age and replace rules of
the crash record, the table lock of supervision, the final-action function and `kw_log_kick()` are not in the numbers
(together about + 300 B [E]), the complete shell commands neither. Final numbers replace them through test ZC, whose
limits are set from the first real build, not from this table.

| Part | Cortex-M0 | Cortex-M3 | RAM |
|---|---|---|---|
| `mline` | 367 | 381 | 130 per line being built (stack or static) |
| log core (write, flush, line, init) | 788 | 766 | 164 + ring (512) |
| log history `kw_log_dump` / purge / KEEP | 108 / 132 / 120 | 108 / 116 / 124 | - |
| identity | 64 | 64 | 0 |
| crash record / + save | 868 / 316 | 818 / 292 | area (256) + 2 + 2 per core; main free area 4,096 shorter (second free region) |
| supervision | 414 | 386 | 71 with 4 clients |
| recovery | 350 | 326 | 17 |
| shell commands (four of them; complete about 1,300 [E]) | 1,150 | 1,150 | 80 |
| transfer | 524 | 530 | 16; shell stack block + 416 |
| `KW_PROFILE_FIELD`: the rows it switches on, with `kw_log_dump` (purge + 132 / 116 with modules) | 4,219 | 4,143 | about 1,060; 4,352 out of the main free area |

Images: ROM code and BL1: 0 (nothing of this area reaches them). Firmware: 0 by default; the field profile is about 4 % of the
114,688-byte load budget and takes 4,352 B out of the main free data RAM (6.6 % of 64 KB), of which 4,096 B remain as the
second free region. Module: 15 B per log call + its strings; nothing else. `port_conf`: kernel + about 8 KB [E],
inside every board's budget; `port_drv`: about 1 KB per class group [E].

## 8. Requires from other areas / change requests

To the integrator of the build core (tree-build):
- **R-TB-1** split of `CMakeLists.txt` into `cmake/kw_pre.cmake` / `kw_tree.cmake`; `cmake/KwRtosConfig.cmake` with the
  `KW_BOARD` message; `${CMAKE_SOURCE_DIR}` instead of `${KW_ROOT}` as directory scope in `kw_chain.cmake`, `kw_dts.cmake`,
  `kw_image.cmake`; the prefix map of the application directory; `KW_FIRMWARE_COMPONENTS` made from `KW_COMPONENTS`;
  `tests/port` added in the tree's `CMakeLists.txt` (3.4). **R-TB-2** the linker template part and the link flag of 3.3,
  `__kw_data_top_*` in `kw/linker.h`; `kwsize.py`: categories, `.kw_crash` / `.kw_info` / the note accounted without an
  input object, paths in `size.json` relative to the tree; `kwcheck.py discarded`: `.kw_logstr` may be collected.
  **R-TB-3** `kwbuild.py --source` and the `kwbuild: $` lines; `compile_commands.json` exported in every tree. **R-TB-4**
  `KW_RUNNER_*` and `KW_BOARD_SAME_IDENTITY` accepted by the chain check. **R-TB-5** `kwconf.py resolve` keeps writing the
  origin FILE of every value a layer set into `kw_autoconf.h` and ALL values into `kw_autoconf.cmake`; `kwconf.py` gives
  the line of each option block (`show` and `config` print origin or default place). **R-TB-6** `mline`, `diag` in
  `KW_TEST_COMPONENTS`; `tests/harness` supplies `__kw_build_id` and the counter array of host tests.

To the kernel and architecture owners:
- **R-KN-1** two lines inside `#if KW_CFG_CRASH_RECORD`: `kw_crash_capture_fault(info)` in `kw_fault_handle()` before the
  hook, and `kw_crash_capture(KW_CRASH_FATAL, ...)` in the WEAK default `kw_fatal_hook()` before it stops the core (4.3).
  No line at the call sites of the hook. **R-KN-2**
  `int kw_thread_info_nth(uint32_t n, kw_thread_info_t *info)` (the n-th live thread, `KW_ENOENT` past the last), so that
  `status` needs no buffer for all threads; until then it uses `kw_thread_list()` with `KW_CFG_SHELL_THREADS` entries.
  **R-KN-3** (optional) `uint32_t min_free` in `kw_heap_t` and a high-water count in queues behind one option, reported by
  `status` when present. **R-KN-4** `kw_log_kick()` called in the tick handler of every core and in the idle loop, inside the window in
  which the kernel decides to sleep (a core must not sleep on a record it could hand over), both inside
  `#if KW_CFG_LOG_LEVEL > 0`: this keeps the kernel lock out of the log call, as the brief demands. **R-KN-5**
  `int kw_thread_holds_mutex(const kw_thread_t *t)` (the kernel counts held mutexes, shared 10:50 point 11): one field, usable in a fault handler
  (`kw_thread_entry()` is no longer requested: `kw_mod_thread_base()` of the loader answers the question; IP-3).
  **R-AL-1** (OP-22) `kw_arch_reset()` cleans the whole data cache by set and way before it asks for the reset on a CPU built with
  `KW_CFG_ARM_DCACHE` (nothing on other CPUs; as built it ends with a barrier only, which leaves written data in the cache), so request, kept log and
  crash area are in RAM whoever calls it. `kw_arch_reset()`, `kw_arch_time_us()`, `kw_arch_mb()`, `kw_arch_cpu_relax()`, `kw_arch_irq_save()` and
  `kw_arch_dcache_clean()` usable in a fault handler and with the kernel lock held; the names of the
  RISC-V fault registers for the decoder; `kwemu`: the start procedure of `tests/emu/harness.py` as a function that
  `scripts/kwemu/__main__.py` can call, a system reset request that keeps RAM, and console INPUT: a receive data register and a status register beside the
  data register of the emulator's console (`scripts/kwemu/devices.py`; their places are chosen by its owner clear of the
  addresses that the board description takes from the virtual chip, shared 10:55 point 5), with the serial class driver
  `drivers/serial/kw_emu_console.c` that the binding names (package P0b, together with that owner). The emulated console
  is no hardware: no fact is invented. Today the console can only be written and has no driver, so `emu_m0` has no
  `KW_DT_CONSOLE`, and neither log output nor a shell exist there [X check, SY-32].

To the shell owner: **R-SH-1** `uint32_t kw_shell_receive_pending(const kw_shell_t *sh)` (bytes the running receive still
expects, 0 = none); `int kw_shell_receive_result(const kw_shell_t *sh)` (the last result of the receiving command's
`write()` or `end()`, which the shell prints and drops today); `kw_shell_exec()` callable from a command handler with a
line of the caller; `kw_shell_feed()` usable by a handler while a receive is pending. **R-SH-2**
`void kw_shell_write(kw_shell_t *sh, const char *text, uint32_t len)`: the bytes as they are (no CR added), with ONE call
of the stream's write function where `kw_shell_io_t` has one (a new optional last member `void (*write)(void *ctx, const char *text,
uint32_t len)`; the console stream maps it to one `kw_serial_write_atomic()`: bus-class 3.4), else byte by byte. Every output that the check inventory pins stays as it is (CR-SH-1).

To the modules area: **R-MS-1** `int kw_mod_unload_base(const void *base)` (unload by `kw_mod_base()` value, of a module that the caller has pinned once; results of
`kw_mod_unload()`) and `const void *kw_mod_thread_base(const kw_thread_t *t)` (both designed in modules-symbols 3.1 and 4.4: IP-3). **R-MS-2** (OP-08) the unload calls `kw_sup_purge_range(lo, hi)` first in step 4 and again in step 6, and
`kw_log_purge_range(lo, hi)` last in step 6 before the block is freed (`decisions/shared.md` 16; with their options). Earlier the log purge
would miss what a dying thread still logs; later than step 4 the supervision would report the ended thread and reset the system during an
ordinary unload. The loader skips its start list from the safe level on (modules-symbols 4.7; OP-20). **R-MS-3** (optional, brief C5) the high-water mark of the module arena (size, free, least free),
printed as `$KS,mem` kind 3 when present. The four functions this area gives to modules carry the export line beside
their definition (shared 11:20 point 6), and a `deny` line each in `subsys/diag/diag.gates` (13:25 point 8); there is no `diag.exp`.

To the devicetree generator: **R-DT-1** `devicetree_generated.json` holds, per property of an enabled node, the file and
line that set it. A partition labelled `crash` gives `KW_DT_PART_CRASH_INDEX` as every partition does. **R-DT-2** the device
objects keep their ELF symbols `kw_dev_<label>` (the host names `$KS,dev` lines by them), and the generator's list of
known properties and facts can be read by a tool (PC-2).

To the boot area: **R-BF-1** `kwimg.py medium` handles files of two projects (BL1 and firmware images): by the rule that
such a tool stands outside the projects it should move to `release/kwrelease.py` (own contract reader) or be limited to
slots 3 and 4; until decided both exist and the documents name `release/`. **R-BF-2** `kwimg.py` keeps `verify` and `send`
as importable functions (`kw update` calls them); `KW_CFG_BOOT_VERSION` is also the `image_version` of the identity
block; `pack` takes a signature size and writes the bytes to be signed (4.7 step 5). **R-BF-3** withdrawn (OP-20):
recovery writes no boot request, `kw_boot_request()` stays "thread or boot context". **R-BF-4** a reset from a handler cannot call `kw_boot_reset()` and so skips the
step that takes an eMMC out of HS200 / HS400, which the contract demands before a reset the firmware asks for: section
10 question 14; if the answer is no, the boot area supplies a polled function without locks that recovery calls before
`kw_arch_reset()`. Nothing changes in the boot contract: the crash area is firmware-private RAM that no loader writes (contract 6).

To the bus area (OP-07, OP-10): `kw_serial_write_atomic()`, the member `write` in `kw_shell_serial_io()`, `kw_wdt_trial_hold()`. Used as
declared: `kw_wdt_*`, `kw_part_*`, the models. Its feeder
(`KW_CFG_WDT_SERVICE`) and this supervision exclude each other by `#error`.

kw-rom, kw-bl1, chain-test: nothing. `release/` reads their finished files only.

## 9. Work packages

| WP | Content | After | Owns (nobody else edits) |
|---|---|---|---|
| P0 | integrator: R-TB-1..6, option blocks, `field.cmake`, `kw_version.h`, linker template; MAP | F2 | `CMakeLists.txt`, `cmake/*`, `kw_config.h`, `image.ld.in`, `kwbuild.py`, `kwsize.py`, `kwcheck.py discarded` (ONE integrator) |
| P1 | `scripts/kw`, `kwcli/commands.py` with EVERY row of 3.5 (a command whose package is not merged answers "not built yet", status 2), `run.py doctor.py boards.py tables.py`, `doc/COMMANDS.md`; CLI, DOC | - | `commands.py`, `tables.py`, `doc/COMMANDS.md`: a later package adds a handler module of its own, never a row |
| P0b | skeleton of the device side and of the links: component `mline` and `kwcli/mline.py` (ML); `kwcli/link.py`; `tests/tools/devmodel.py` with `FaultyLink`; `scripts/kwemu/__main__.py` with `bootstub.py` (boot-firmware W1b), console input and `kw_emu_console.c` (R-AL-1); the EMPTY component `diag`: `subsys/diag/CMakeLists.txt` with every `SOURCES_IF` line, `kw_diag.c` and `diag.h` calling one init function per part (an empty inline while its option is 0), `kw_diag_shell.c` with the command table and one handler slot per command, the headers of 3.1 with their option-0 forms, `port.h`, `tests/build/diag`, `test_zero_cost.py` | P0, P1, R-SH-1, R-SH-2 | `subsys/diag/CMakeLists.txt`, `kw_diag.c`, `diag.h`, the frame of `kw_diag_shell.c`, the headers, `tests/build/diag`, `test_zero_cost.py`: a later package adds its own source and test files only |
| P2 | application outside the tree; OUT, INC | P0 | - |
| P3 | contract JSON, `kwcheck.py port`, `port-probe`, `kwcli/port.py`, the `revisions:` comments; PC-1..3, PR | P1 | `kwcheck.py port` (with the owner of the script) |
| P4 | generators and templates; NEW | P1, P3, the driver form of shared 11:20 | - |
| P5 | `tests/port` (levels 1 to 3), test device, resume record; PT, EP | P3, P0b, P8, F4 | - |
| P6 | `tests/port/drv`, fixtures | P5, bus packages | - |
| P7 | `kw_log.c`, `kwcli/logdec.py`; LG, LD, EL | P0b, P8, R-KN-4 | - |
| P8 | identity (`kw_ident.c`), `source_id.cmake`, `kw version` | P0b | - |
| P9 | crash record, `kwcli/crash.py`; CR, CD | P0b, P8, R-KN-1 | - |
| P10 | supervision, recovery; SV, RC; then `tests/target/crash` and EC (needs P9, P10 and the runner of P0b), which measures the least stack of the system work queue | P9, watchdog class, R-KN-5 | - |
| P11 | `status`, counters, `kwcli/status.py`; ST | P0b, P8 | - |
| P12 | `kw_xfer.c`, `kwcli/xfer.py` (send, update); XF, HX, UPD, EX | P0b, R-SH-1 | - |
| P13 | `kw release`; REL | P1, P8 | - |
| P14 | `release/` at the top of the repository; PRD | boot contract | none of a project |
| P15 | runner templates of the boards (`KW_RUNNER_*`), `kw flash debug console run` | P1, P0b | - |
| P16 | CI file, `toolchain.sh`, `test_ci_file.py` | P1, P13 | - |
| P17 | guides, runbook (3.11), `docs/PORTING.md` (3.12), `kw doc`, the final `doc/COMMANDS.md` | all | - |

P1 and P14 start at once; P0 after F2; P0b after P0 and P1. Then three lines run side by side: P3 to P6 (porting); P8,
then P7, P9, P11, P12 in parallel (after P0b they touch disjoint files) and P10 after P9; P13 and P16 (release). There is
no cycle: every `kw` command with a LINK needs `link.py` and `mline.py` of P0b and no later package, `$KT` and `$KV` of
P5 need P0b and P8, and EC is the last test of P10 [SY-33]. ZC closes P7 to P12.

## 10. Needs confirmation

| # | Question | Default taken |
|---|---|---|
| 1 | Is "operating system" the system that operates devices (release, update, observation, recovery)? | yes [A] |
| 2 | Does data RAM survive a warm reset, and which reset reasons does the chip report? | assumed kept; without it crash record, kept log and ledger are empty after every reset, nothing else breaks |
| 3 | Probe, flash and debug method | none: runner templates stay empty |
| 4 | Console path 8-bit clean, baud rate, depth of the UART receive FIFO | yes, 115200; `xfer` adapts its block down to 16 bytes |
| 5 | First version number of kw-rtos | 0.1.0-dev |
| 6 | Log default: dictionary (needs the ELF to read) or text | dictionary |
| 7 | Policy defaults: reset on every failure but a module's; safe level after 3, halt after 6 abnormal starts | as stated |
| 8 | Watchdog time-out and supervision period | from the devicetree; period chosen by the application, at most a third |
| 9 | May the firmware reserve the bytes below the loader data area on every chip (crash area)? | yes; the price is a main free area 4,096 B shorter (D17) |
| 10 | Is memory at 0xFFF00000 free of RAM on every chip (dictionary numbers)? | yes; a chip with memory there sets `KW_CFG_LOG_DICT_BASE` in its `soc.cmake` |
| 11 | CI: pinned action commits, toolchain archive and its SHA-256; when to enable | `PIN-ME`; not enabled |
| 12 | Signing of releases | hook only (`--sign-cmd`), integrity by CRC and SHA-256 |
| 13 | Hosts for the serial commands | Linux and macOS; elsewhere `--cmd` |
| 14 | Does the ROM bring an eMMC back from HS200 / HS400 after a reset that sent no CMD0 (a crash reset from a handler cannot sync storage)? | assumed yes [A], as the boot contract assumes for CMD0; if not: R-BF-4 |
| 15 | Does a hardware watchdog run from reset, can a loader leave it running, can it be stopped? | assumed: only the firmware starts it; else the halt of the last recovery level lasts one watchdog time-out |
| 16 | Is the data cache of a one-core Cortex-M7 chip on in products (`KW_CFG_ARM_DCACHE`)? | assumed possible: crash area and ledger are cleaned at every write, `kw_arch_reset()` cleans the rest; a kept log survives a reset by the hardware only as far as the cache had written it back |
