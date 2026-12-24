# Documentation plan: wiki, `doc/`, main page

Area `docs`, 2026-12-24. Pass conditions: `WIKI-STANDARD.md` (cited as S3.n). Wins over the file names for documents in the area designs
(section 11, request 4). Tags: [X] run for this plan in `design/tmp-docs/proto/`, [V] seen in the tree, [A] assumed. Paths without a project
are relative to `kw-rtos/`.

## 0. Result

1. **The repository is the only source.** Every page is a Markdown file that GitHub renders where it lies (`kw-rtos/doc/`, `kw-rom/doc/`,
   `kw-bl1/doc/`, top `docs/`). The wiki is an EXPORT of those files (flat names, links rewritten, sidebar generated); nobody edits it.
   If the owner's GitHub plan has no wiki for a private repository, the same pages are already readable in the repository browser.
2. **A fact has one home** (section 2). Code, output, numbers and tables are never typed into a page: they stand between markers and a
   tool fills them from a sample that is built and run, a header, a table of a tool or a measurement. A stale block fails `kw doc --check`.
3. **Three projects, three sets of documents.** Each project owns its pages and its own small checker. The top-level folder `wiki/`
   belongs to none of them (like `release/` and `chain-test/`), takes the document folders as arguments and builds the wiki. What the
   sides agree on is a written data format (`docs/DOC-FORMAT.md`: one header line and five markers), not a shared script.
4. **Korean prose, English reference.** Hand-written pages are Korean; everything generated from code (API, options, commands, sizes,
   paths, exports, contract tables) and the boot contract stay English (section 6).
5. **A page is done in four states**: `stub` -> `draft` -> `checked` (against the code) -> `reviewed` (Zephyr comparison, newcomer trial).
   A release of the documentation needs every page `reviewed` and the ten checks of section 8 green.
6. Size: about 105 hand-written pages in kw-rtos, 7 each in kw-rom and kw-bl1, 9 at the top, about 45 generated; ten work packages, six
   of them for writers side by side (section 10).

## 1. Readers and their paths

`docs/index.md` (wiki `Home`) is this table with links; every path ends in something the reader has built or decided.

| Reader | Wants | Path (wiki names) | Ends with |
|---|---|---|---|
| evaluates | does it fit my chip, how proven is it | Intro-Overview, Intro-Scope, Intro-Status, Ref-Sizes, Drivers-Call-Paths, Intro-Compare | a yes or no in 15 minutes, with the list of what was never run on a chip |
| starts | first run | Start-Install, Start-First-Build, Start-Run-Host, Start-Run-Emulator | `smp_demo` output on the host and on `emu_m0` |
| writes an application | kernel and devices | Start-First-App, Kernel-* (threads first), Dev-* of the device used, Build-App-Outside, Build-Config, Ref-API | an application outside the tree |
| writes a driver | driver model | Start-First-Driver, Drivers-Model, Drivers-Devicetree, Drivers-Writing, the Dev-* page of the class, Test-Adding | a driver with binding, model and test |
| writes a module | loadable code | Start-First-Module, Modules-Overview, Modules-Program or Modules-Driver, Modules-Symbols, Modules-POSIX | a module loaded from the shell |
| ports | new chip or board | Porting-New-Chip (top, all three projects), ROM-Porting, BL1-Porting, Porting-Guide, Porting-Derivatives, Porting-Contract, Test-Chain | `kw port check` green, chain test green |
| operates | devices in the field | Ops-Operating, Ops-Release, Ops-Update, Ops-Runbook, Boot-Update, Release-Product | a release, an update, a decoded crash |
| maintains | change the system | Build-Tree, Ref-Contributing, Test-Host, Test-Emulator, Drivers-Call-Paths, `docs/design/` (history, not exported) | a change that passes `check-all` and `kw doc --check` |

## 2. One home for each fact

| Fact | Home (only place it is written) | How a page shows it |
|---|---|---|
| declaration, contract, call context of an API | header comment in `include/kw/**` with the tag line (request 1) | `api` block: table made by `kwdoc.py api` |
| option: type, range, default, meaning | option block in `kw_config.h` | `doc/OPTIONS.md` (`kwconf.py doc`, exists [V]); `api` block lists the options of the page |
| `kw` commands | `scripts/kwcli/commands.py` | `doc/COMMANDS.md` (`kw doc`, exists [V]) |
| sizes of images, bytes per feature | the build (`kwsize.py`) | `doc/SIZES.md`; single numbers through `value` blocks |
| cycles, jumps, locks per path | `tests/emu/paths/budgets.tsv` and the run | `doc/generated/paths.md` (target `doc-paths`, thin-layers 10) |
| exported symbols, groups | `KW_EXPORT` lines | `doc/generated/exports.md` (`kwsize.py exports --md`) |
| error codes | `kw_err.h` | `doc/generated/errors.md` |
| bindings and properties | `dts/bindings/` | `doc/generated/bindings.md` |
| boards, SoCs, bases, memory, devices | `boards/`, `soc/` (through `kw show board --json`, `kw list boards --tree --json`) | `doc/generated/boards.md`, `doc/generated/boards/<board>.md`, `img/<board>-mem.svg` |
| shell commands | the `help` output of the host image with every shell option | `doc/generated/shell.md` |
| POSIX names and tiers | export group `posix`, `exports.json` | `doc/generated/posix.md` |
| porting contract, port status | `port_contract.json`, `doc/porting/evidence/` | `doc/porting/CONTRACT.md`, `STATUS.md` (`kw port doc`, `kw port report`) |
| reset reasons, reject codes, crash causes | decode tables of `kwcli` | generated tables inside `doc/ops/RUNBOOK.md` (systems D22) |
| tests: number, labels, what ran where | `ctest -N`, `tests/check-inventory.tsv`, evidence | `doc/generated/status.md`, `tests.md` |
| example code and its output | `samples/*`, `tests/doc/snip/*.c`, `*.out` | `code` and `output` blocks |
| image format, slots, information block, state at the jump | `docs/boot-contract.md` (English, normative) | Korean pages include its tables through `region` blocks, never retype a number |
| numbers a porter writes three times | `docs/PORTING.md` (systems 3.12) | linked; not repeated in the projects |
| a term and its Korean form | `doc/glossary.d/<area>.tsv` of each project | `Ref-Glossary`, made by the wiki tool; the same term with two Korean forms is an error |
| design history, research with sources | `docs/design/`, `docs/research/` | linked from `Ref-Contributing` and cited by hardware statements; not exported |

`doc/generated.tsv` lists every generated file: path, command, inputs, owner. `kw doc` runs the rows; nothing else decides what is generated.
Existing names stay (`doc/COMMANDS.md`, `OPTIONS.md`, `SIZES.md`, `doc/porting/*`); every new generated file lies in `doc/generated/`.
A hand-written page that repeats a generated table is refused by the check `dup` (a table whose first column equals that of a generated one).

## 3. Mechanics

**Header line** (line 1 of every page, an HTML comment, invisible when rendered):
`<!-- kwdoc: wiki=Kernel-Mutex group=kernel order=50 title="뮤텍스" sum="소유자가 있는 잠금" needs=TL2 state=draft hw=none -->`
`wiki` = page name in the wiki (ASCII, unique over all roots, stable URL); `group` = bundle of the sidebar; `sum` = the line of the group
index; `needs` = packages that must be merged before the page may leave `stub`; `hw` = `none | spec | model | placeholder` (section 7).

**Blocks** (`<!-- kwdoc:KIND ARG -->` ... `<!-- kwdoc:end -->`; the content between is written by the tool and committed):

| Kind | Argument | Content |
|---|---|---|
| `code` | `FILE#region` | the lines between `/* doc:begin region */` and `/* doc:end region */` of a file that a test builds and runs |
| `output` | `FILE.out` | the expected output that the test of that program compares |
| `value` | key of `doc/generated/values.tsv` | one number, inside a sentence |
| `api` | name patterns (`kw_mutex_*`) | table: function, arguments, returns, errors, context, blocks; then the options of the page |
| `region` | `FILE#name` | a marked part of another document of the SAME root (in `docs/`: of the boot contract) |
| `cmd` | `id=.. [norun=REASON]` | commands; `kwdoc.py run` executes them in order in a clean copy and compares the `expect` lines that follow |
| `verified` | none | the last lines of the page: what was checked where (section 5) |

**`scripts/kwdoc.py`** (kw-rtos, standard library, about 900 lines [A]): `gen` (rows of `generated.tsv`), `api` (extract and lint the tag
lines), `sync` (fill the blocks), `check [--page P] [--release]` (rules of section 8, builds nothing), `run [--page P]` (commands, in
`git archive` of the project unpacked alone; `-j 2`; a time-out kills the process group), `boards [--root DIR] [-o DIR]`.
`kw doc` = `gen` + `sync`; `kw doc --check` = both without writing + `check`; `kw doc --run` = `run`. Snippets are ordinary tests (label `doc`).

**Wiki tool** `wiki/` at the top of the repository: `build.py --root rtos=DIR --root rom=DIR --root bl1=DIR --root top=DIR --root chain=DIR
--root release=DIR -o OUT` reads the header lines, writes `OUT/<wiki>.md` with links rewritten to wiki names, copies the images, and
generates `Home` (from `docs/index.md`), `_Sidebar.md` (groups of S1 in `<details>`, pages by `order`), `_Footer.md` (source path of the
page, "generated, do not edit here", previous and next page), one index page per group from the `sum` lines, `Ref-Glossary`, `Ref-API`
(index of every name) and `Ref-Troubleshooting` (index of the "문제 해결" sections of all pages and of the runbook). `check.py OUT`: dead
links, anchors, duplicate names, pages nobody links, images. `verify.py OUT CLONE` compares a clone of the wiki with a fresh export (an edit
made in the browser shows). It has its own copy of the reader of the format; no project runs it and it reads only its arguments.
[X] A prototype of 90 lines did header, `code` and `value` blocks, staleness, link and anchor check, flat export and sidebar on three pages;
the extracted snippet compiled for Cortex-M3 with the project's warning flags and ran on the host.

**Links.** Relative Markdown links between files of one root. A fragment names an explicit anchor (`<a id="when"></a>` on the line before
the heading), never a heading text: the anchors GitHub derives from Korean headings are not relied on. A project page never links out of its
folder (SEPARATION 1.2); it names the other document in words, and `wiki/xref.tsv` (phrase -> wiki page, e.g. "부트 계약 1.0") makes the first
occurrence per page a link in the export only. Pages of `docs/` may link into every project.

## 4. Pages

Columns: file; purpose; G = generated blocks beyond `api`, `code`, `verified`; needs = what must be finished (packages as the area designs
name them: TL thin-layers, W bus-class, A-I dma, E emmc, PX posix-isolation, MS modules-symbols, BF boot-firmware, P systems; AL arch-locks,
DT dt-driver-model, TB tree-build). Wiki name = group prefix + file name unless given. "split" = made from an existing text [V].

### 4.1 Top of the repository (root `top`, writer package D8)

| File | Purpose | Needs |
|---|---|---|
| `README.md` | main page, at most 6 KB: what the three projects are, status table (synced from the three status files given as arguments), five-minute start (run-checked), picture ROM -> BL1 -> firmware, reader paths, layout, what was never run on a chip | D7 pages exist |
| `docs/index.md` (`Home`) | section 1 as links | all stubs |
| `docs/boot/overview.md` (`Boot-Overview`) | the chain in one sequence diagram; who owns which RAM when; tables by `region` from the contract | contract 1.0 |
| `docs/boot-contract.md` (`Boot-Contract`) | normative text, unchanged; gets region marks (request 7) | - |
| `docs/boot/update.md` (`Boot-Update`) | slot choice, trial, confirmation, power cut, seen over all stages; state diagram | BF W3, W4; kw-bl1 L3 |
| `docs/PORTING.md` (`Porting-New-Chip`) | a new chip through all three; the numbers that exist three times (systems 3.12) | P17 |
| `chain-test/README.md` (`Test-Chain`), `release/README.md` (`Release-Product`) | as today [V], with header line and page form | C3, P14 |
| `docs/DOC-FORMAT.md` | the header line and the markers, with test vectors (three pages and their export) | D0 |

### 4.2 kw-rom and kw-bl1 (roots `rom`, `bl1`; writers: the implementers of boot-structure S5; prefixes `ROM-`, `BL1-`)

`README.md` (Overview, at most 6 KB), `doc/flow.md` (Boot-Flow: decision diagram, recovery stream, what is checked; BL1: trials, clock, ROM
work-arounds), `doc/GUIDE.md` (Porting: one `soc.dtsi`, one `board.dts`, the hooks; derivatives), `doc/devicetree.md`, `doc/drivers.md`,
`doc/SIZES.md` (G: by the project's own `check_size`), kw-rom `doc/FROZEN.md`, kw-bl1 `doc/image-tool.md` (`bl1img.py`). Each project
gets `scripts/check_doc.py` of its own (header line, links inside the folder, README commands run in the copy that `check_alone` already
builds). kw-bl1's copy of the contract is not exported; `wiki/check.py` demands it byte-equal to `docs/boot-contract.md`.

### 4.3 kw-rtos (root `rtos`)

| File under `doc/` | Purpose | G | Needs |
|---|---|---|---|
| `../README.md` (`RTOS-Overview`) | main page of the project, cut from 47 KB to 8 KB: what, status, start, map of `doc/` | status | D1 |
| `intro/overview.md` | goals, design principles (size and call paths first, no allocation) | - | TL done |
| `intro/scope.md` | CPUs, boards, memory classes; what does not exist (network, Bluetooth, SD/FAT) | boards, values | P0 |
| `intro/status.md` | what ran where: host, emulator, compiled only, never on a chip | status | D0 |
| `intro/compare.md` | differences to Zephyr and Linux, per topic, no copied text | - | all concept pages |
| `start/install.md` | tools, `kw doctor` | cmd | P1 |
| `start/first-build.md` | build `sim` and `ref_m3`, read the size table | cmd | P0, P1 |
| `start/run-host.md` | run and test on the host | cmd | P1 |
| `start/run-emulator.md` | the same image as Cortex-M0 code on kwemu | cmd | P0b, P15 |
| `start/on-chip.md` | flash, debug, console through runner templates; `hw=placeholder`, commands `norun` | - | P15 |
| `start/first-app.md` | thread, semaphore, console in an application outside the tree (`samples/hello`) | cmd | P2, P4 |
| `start/first-driver.md` | `kw new driver`, binding, node, model, test | cmd | P4, TL1, DT |
| `start/first-module.md` | a program and a driver module, loaded from the shell | cmd | MS 3, TL3b |
| `build/cmake.md`, `boards-presets.md`, `toolchains.md`, `targets-tests.md` | split of `BUILD.md`: structure, trees, layers, compilers, targets | cmd | TB, P0 |
| `build/config.md` | how an option gets its value (chain of layers), `kw config`, `kw diff` | - | P0 |
| `build/tree.md` | where what lies and who may include what | - | TB |
| `build/sizes.md` | budgets, `kw size`, how to find what costs bytes | values | P0 |
| `build/app-outside.md` | application and extra roots outside the tree | cmd | P2 |
| `build/images.md` | firmware image file, identity, `kwimg.py` | - | BF W2b, P8 |
| `kernel/threads.md`, `scheduler-smp.md`, `time.md`, `sem.md`, `mutex.md`, `msgq.md`, `event.md`, `poll.md`, `work.md`, `memory.md`, `interrupts.md`, `errors.md`, `power.md` | one feature each, form of S2; a further page for every public header group that these do not cover (actors, publish and subscribe) | values, paths rows | AL, TL2, TL4 |
| `locks/kernel-lock.md`, `object-locks.md` | which lock protects what, order, cost | paths rows | AL |
| `locks/synclock.md` | the lock IP: class and host model only (`hw=model`) | - | AL |
| `locks/peterson.md` | the software lock: algorithm, what the model checker proved for 2 to 4 cores, limits | values | AL |
| `arch/cortex-m.md`, `cortex-m0.md`, `cortex-m3.md`, `cortex-m4-m7.md`, `riscv.md`, `context-switch.md`, `new-arch.md` | exceptions, start, switch per CPU; M3 first; each says what was executed and what only compiled (`hw=spec`) | status | AL |
| `drivers/model.md` | device, driver, life cycle, `dev->api->op`; says what replaced open, read, write, ioctl (split of `drivers.md`) | paths rows | TL1, DT |
| `drivers/devicetree.md`, `dt-reference.md` | guide and syntax (split of `devicetree.md`) | - | DT |
| `drivers/writing.md` | rules, a complete driver, waiting, locking, DMA buffers | - | TL1 |
| `drivers/call-paths.md` | what each call path costs and why (thin-layers 1 and 10) | paths | TL4 |
| `dev/clock.md`, `serial.md`, `i2c.md`, `spi.md`, `spmi.md`, `timer.md`, `watchdog.md` | class, consumer API, provider duties; controller = model IP (`hw=model`) | paths rows | W1 to W4, W7 to W9 |
| `dev/spi-port.md` | from the two example drivers to the driver of the real controller (spi-dma 5) | - | spi-dma S6 |
| `dev/flash-nor.md`, `block-partition.md` | SPI NOR (protection, quad, security registers), storage by partition (`hw=spec`) | - | W5, W6, nor-user |
| `dev/dma.md`, `dma-pl080.md`, `dma-330.md`, `dma-250.md` | class; one page per controller with its source documents (`hw=spec`) | - | A, B, C, D |
| `dev/emmc.md`, `emmc-hosts.md` | subsystem; DW MSHC and DWC_mshc (`hw=spec`) | values | E3 to E7 |
| `boot/start.md` | start of the firmware from the information block, cores, handler table in RAM | - | BF W1b |
| `boot/update.md` | update API, trial, confirmation, provisioning list | - | BF W3 to W5 |
| `modules/overview.md`, `driver.md`, `program.md` | kinds, loader, life and holds; a driver module; a program with and without POSIX | paths rows | MS 2 to 4, TL3b |
| `modules/symbols.md` | `KW_EXPORT`, groups, versions, what an image keeps | exports | TL3a |
| `modules/posix.md` | tiers, descriptors, what is missing on purpose | posix | PX 2 to 6 |
| `modules/isolation.md` | `KW_CFG_USERSPACE`: gates, cost, limits | values | PX 7a to 9 |
| `fs/fs.md`, `fs/shell.md` | file system wrapper; shell use and a new command | shell | TL5, PX 1 |
| `porting/GUIDE.md`, `new-soc.md`, `memory-layout.md` | new board, new SoC, memory placement (systems) | mem SVG | P3 to P6 |
| `porting/derivatives.md` | base chain, differences only, revisions and errata (FRAME 8a) | boards diff | P4 |
| `porting/boards.md` (`Ref-Boards`) | every board and SoC with base, CPU, memory, identity | all | P1 |
| `ops/OPERATING.md`, `RUNBOOK.md` | the operator's path; symptom table (systems 3.11) | decode tables | P17 |
| `ops/release.md`, `update.md`, `log.md`, `crash.md`, `supervision.md` | one page per function, API and tool together | cmd | P13, P12, P7, P9, P10 |
| `test/host.md`, `emulator.md`, `adding.md` | models and harness; kwemu and its limits; a new test and its label | cmd | TB, P0b |
| `reference/troubleshooting.md` | hand-written entries that belong to no page | - | D6 |
| `reference/hardware-open.md` | every open question about hardware, one list, with the default taken | - | D0 |
| `reference/contributing.md`, `../CHANGELOG.md` | code style, checks, rules for documents; changes per version | - | D0 |
| generated: `OPTIONS.md`, `COMMANDS.md`, `SIZES.md`, `porting/CONTRACT.md`, `porting/STATUS.md`, `generated/{paths,exports,errors,bindings,boards,shell,posix,status,tests}.md`, `generated/api/<header>.md` | section 2 | - | their tools |

`doc/BUILD.md`, `doc/devicetree.md` and `doc/drivers.md` end when their parts have moved; their names go into `tests/removed-names.txt`.
The list of kernel and device pages is closed by check 1: a public name that no `api` block shows fails, so a feature cannot lack a page.

## 5. Form of a page

Concept pages (kernel, locks, drivers, devices, modules) have these parts in this order; `doc/TEMPLATE.md` is the file to copy:

1. header line; `# 제목`; three lines at most: what it is, when to use it, when not.
2. **개념** with one diagram where the standard asks for one (states, sequence, memory, structure).
3. **쓰는 법**: `code` blocks from a program that runs, each followed by its `output`.
4. **언제 쓰고 언제 쓰지 않나**: a table against the neighbours (mutex or semaphore, work or thread).
5. **설정 값** and **API**: the `api` block (English, from the headers): arguments, return values, errors, callable in an interrupt
   handler, may block.
6. **크기와 비용**: `value` blocks and the rows of the path table; the conditions stand in the generated text (CPU, compiler, options).
7. **파생 칩과 보드에서**: what a derivative changes for this feature (property, option, absent device), never a board name in an example.
8. **주의할 점**, **문제 해결**, **관련 쪽**. 9. the `verified` block.

Task pages (start, build, porting, operation): goal, what is needed, numbered steps with `cmd` blocks and expected output, what went wrong
if not, next page. Reference pages are generated.

**Examples.** Complete programs live in `samples/` (shown in the start pages); short ones in `tests/doc/snip/<page>[-n].c`, registered by
`kw_doc_snippet()` (request 3): built and run on `sim` with its `.out` compared, compiled for `ref_m3` and for one derivative of it
(`ref_m3_s`), and run on `emu_m0` when marked `EMU`. Examples name devices by alias (`KW_DT_ALIAS_*`, `kw_dev_find("uart1")`), so one text
serves a family. A code fence of language `c` outside a `code` block is an error; fragments that cannot run (a devicetree excerpt, a linker
line) are regions of files that the build uses.

**Diagrams.** Mermaid in a fenced block (rendered by GitHub in the repository and, as far as known [A], in the wiki; check 10 looks): `flowchart`, `sequenceDiagram`,
`stateDiagram-v2`, `classDiagram` only; at most 25 nodes; a sentence before each says what it shows. Memory maps are SVG files written
by `kwdoc.py boards` from the board's facts (plain text, standard library). Register and frame layouts are generated tables. No drawn
boxes of characters, no decoration.

**The line that says what was verified.** `verified` is computed, not written: for each `code` block the test and where it ran
(host / emu_m0 / compiled for ...), for each `cmd` block "run in a clean copy" or the reason of `norun`, the `hw` class of the page, and
for chip evidence the file under `doc/porting/evidence/`. Example: `검증: 예제 3개 호스트 실행, 2개 emu_m0 실행, ref_m3 컴파일. 명령 4개 깨끗한 복사본에서
실행. 하드웨어: 모델 IP, 실제 칩에서 실행한 적 없음.` It holds no date and no commit, so it changes only when the facts change.

## 6. Language

| Text | Language | Why |
|---|---|---|
| hand-written pages of all roots, both README main pages, sidebar titles, diagram labels | Korean | the owner reads Korean (S: "한국어로 쓴다") |
| names of functions, options, commands, files, error codes; code and comments in examples | English, in code type | they are the code; rule of the tree |
| generated reference (API tables, options, commands, sizes, paths, exports, errors, port contract) | English | made from English sources; a translation would be a second copy that goes stale |
| `docs/boot-contract.md`, `docs/DOC-FORMAT.md`, `docs/design/`, `docs/research/` | English | normative text read beside three code bases; Korean pages explain it and include its tables |
| file and wiki page names, anchors | ASCII | stable URLs, tools, links typed by hand |

A term is Korean with the English word in brackets at its first use on a page (`뮤텍스(mutex)`); the glossary fixes the form, and the
check `terms` refuses a second Korean form. Sentences are short and state facts; no marketing words. An English edition is not planned;
the owner is asked when the manuscript is shown (S4). Default for kw-rom and kw-bl1: Korean guides too (confirmation 3).

## 7. Statements about hardware

The UART, I2C, SPI and SPMI controllers, the lock IP, the addresses of the SoC and the boot medium are unknown. Every page carries its
class in the header, and the tool writes the matching box under the title (a plain quote block with a bold label, which renders everywhere):

| `hw` | The page may say | It must show |
|---|---|---|
| `none` | nothing about hardware | - |
| `spec` | what a public document says (Arm manuals, PL080, DMA-330, DMA-250, DW MSHC, SDHCI, JEDEC eMMC, SPMI, a flash data sheet) | document, version and section per statement; the note in `docs/research/` that holds it with tag [V] |
| `model` | the behaviour of the model IP of this project (by the `compatible` of its binding, today `kw,placeholder-uart` [V]) and the duties of a real driver | box "모델 IP: 이 프로젝트가 시험용으로 만든 가상 장치다. 실제 컨트롤러가 아니다" |
| `placeholder` | values of the reference SoC and boards | box "임시 값"; addresses, interrupt numbers and sizes appear only in `region` and generated blocks of the board files, never typed |

Never written: a register map, a timing or a bug of the real controllers; "works on" a chip without an evidence file; a number of a chip
that comes from no file. A question the design depends on is a row of `reference/hardware-open.md` with the default taken, and the page
links to the row. The check `hw` fails on: an address `0x` + 8 digits or an interrupt number outside a block; a `spec` statement block
without a source line; the words 실제 칩, 실기, 검증됨 outside the `verified` block and the boxes.

## 8. Checks

| # | S3 | Check | Tool, when | Passes when |
|---|---|---|---|---|
| 1 | 1 | every public name of `include/kw/**` is in exactly one `api` block or in `doc/api-internal.tsv` with a reason; every declaration has `@ctx`, `@block`, `@ret` | `kwdoc.py api --lint`, `check`; in `check-tools` | 0 missing, 0 double |
| 2 | 2 | examples build and run; blocks equal their files | tests of label `doc` (in `check`); `kw doc --check` | all pass, 0 stale, 0 `c` fence outside a block |
| 3 | 3 | commands in the written order in a clean copy of the project alone | `kw doc --run` (label `doc-run`, not in `check --quick`); before a release of the documents | exit status and `expect` lines as written |
| 4 | 4 | numbers equal the generated ones | `value` blocks stale test; rule `numbers`: digits with a unit (B, KB, cycles, 개, ms) outside blocks must be a row of `doc/numbers.tsv` (requirement or cited constant, with source) | 0 findings. With another compiler than the recorded one, sizes and cycles are compared by rows and columns only (as thin-layers 10) |
| 5 | 5 | links, anchors, images, pages nobody links, Mermaid kind and balance, header line | `kwdoc.py check` per root; `wiki/check.py` over the export | 0 |
| 6 | 6, 7 | hardware rules of section 7 | rule `hw` | 0 |
| 7 | - | no generated table copied by hand; one Korean form per term; no stub | rules `dup`, `terms`, `--release` | 0 |
| 8 | 8 | an agent that sees only the export writes the first application, driver and module, and ports the derived board | D9; log in `doc/review/newcomer/` | done without help; every stop is a change of a page |
| 9 | 9 | comparison with the Zephyr page of the same topic, opened at review time | D9; `doc/review/zephyr.tsv`: page, topic, item, verdict | no row "뒤짐"; every concept page has rows or "no counterpart" |
| 10 | 10 | tables, diagrams, sidebar, phone width on GitHub | D9: a branch in the repository browser first, the wiki after the owner's word | list of pages seen, in `doc/review/render.md` |

**Derivative (FRAME 8a).** A derived chip, revision or board adds no hand-written page and edits none: `kwdoc.py boards` writes its
page (base, every value that differs with both origins as `kw diff board` gives them, memory map, devices absent or replaced) and its
row in `Ref-Boards`; notes of a board lie in `boards/<board>/doc.md` in the board's own folder. A board outside the tree gets its pages in
its own root (`kw doc --root DIR`). Test DER in `tests/tools/test_docs.py`: a derived board is added in a temporary root (the fixture
`root_outside` of systems); exactly one page and one row appear, no other generated file changes, the difference list equals the planted
differences, and every snippet still compiles for it. kw-rom and kw-bl1 generate the chip table of their README the same way with their
own script.

## 9. What exists today and what happens to it

`kw-rtos/README.md` 47 KB (Korean, holds build, status and hardware premises [V]): status becomes `generated/status.md`, premises go to
`reference/hardware-open.md` and the pages of the classes, the rest to `start/` and `build/`. `doc/BUILD.md` 33 KB, `devicetree.md` 60 KB,
`drivers.md` 38 KB: split as in 4.3, each part marked `state=stub` again until compared with the restructured code. `OPTIONS.md`,
`SIZES.md`, `COMMANDS.md`: stay. Top `README.md` (one line) is written new. `docs/PLAN.md` describes another product idea and is not part
of this documentation (confirmation 5).

## 10. Work packages

| WP | Content | After | Owns |
|---|---|---|---|
| D0 | `kwdoc.py`, `generated.tsv`, `TEMPLATE.md`, `numbers.tsv`, `tests/doc/` with `kw_doc_snippet()`, `test_docs.py` (with DER), `docs/DOC-FORMAT.md`, `wiki/`; a stub for EVERY page of section 4 with header line, outline and the questions the page must answer; `contributing.md`, `hardware-open.md`; the split of the three old documents | P1 (command table) | the tools, the stubs' header lines |
| D1 | start and build pages, `RTOS-Overview` | D0; P0 to P2, P4, P15 | `start/`, `build/`, `samples/hello` |
| D2 | kernel, locks, architecture | D0; AL, TL2, TL4 | `kernel/`, `locks/`, `arch/` |
| D3 | driver model, devicetree, buses, clock, timer, watchdog | D0; TL1, DT, W1 to W9 | `drivers/`, `dev/` of those classes |
| D4 | storage: flash, partitions, DMA, eMMC, file system | D0; W5, W6, A to I, E3 to E7, TL5 | their `dev/` pages, `fs/fs.md` |
| D5 | modules, symbols, POSIX, isolation, shell, firmware side of boot | D0; MS, PX, BF | `modules/`, `fs/shell.md`, `boot/` |
| D6 | porting, operation, test pages, troubleshooting (with P17 of systems, which keeps `GUIDE.md`, `OPERATING.md`, `RUNBOOK.md`) | D0; P3 to P13 | `porting/`, `ops/`, `test/`, `reference/` |
| D7 | kw-rom and kw-bl1: pages of 4.2 and `check_doc.py`, one writer per project | S5 of boot-structure | their `doc/` |
| D8 | top: `README.md`, `Home`, `Boot-*`, `PORTING.md`, intro pages, `compare.md`, glossary pass | D1 to D7 drafts | `docs/`, `intro/` |
| D9 | review: code comparison page by page (`checked`), Zephyr comparison, newcomer trials, rendering; then the export and, on the owner's word, the push | D1 to D8 | `doc/review/` |

D1 to D7 run side by side: a writer edits only the files of the package, adds terms in the package's own `glossary.d/<area>.tsv`, and
never a generated file. A page leaves `stub` when the packages of its `needs` are merged and their tests pass; a snippet is written with
the page, and the header tags come with the code (request 1). On this computer a writer runs `kwdoc.py check --page P` (no build) and
the tests of the own snippets with `-j 2`; the full `kw doc --check` and `--run` are run by one integrator, one at a time. The roles of S4
hold: the designer writes the stubs' outlines (D0) and reviews (D9), the implementers' model writes the pages.

## 11. Requests to other areas

1. **All areas with public headers:** every declaration comment in `include/kw/**` ends with a tag line
   `@ctx thread|isr|any|init  @block no|timeout|yes  @ret <codes or value>`; `kwdoc.py api --lint` is part of `check-tools`. The text of the
   comment stays as it is. Without the tags the API tables of S2 cannot be generated and check 1 cannot run.
2. **systems (P1, P17):** `kw doc` calls `scripts/kwdoc.py` (D0 owns it) and gets `--run`, `--page`, `--root`; `tests/tools/test_docs.py`
   belongs to D0; P17 writes its guides at the paths of 4.3 in the page form.
3. **tree-build (integrator):** `kw_doc_snippet(<page> <source> [EMU])` and the directory `tests/doc/`, label `doc`; the targets
   `doc-options`, `doc-sizes`, `doc-paths` stay and become rows of `doc/generated.tsv`; `kwsize.py` and `test_paths_m0.py` also write
   their numbers as key and value lines for `values.tsv`.
4. **Areas that name document files:** `doc/boot.md` -> `doc/boot/start.md`, `update.md`; `doc/posix.md` -> `doc/modules/posix.md`;
   `doc/drivers/mmc.md` -> `doc/dev/emmc.md`; `doc/drivers/spi-port.md` -> `doc/dev/spi-port.md`; `doc/DESIGN.md` -> no file, the text
   goes to the concept pages and the history stays in `docs/design/`.
5. **Every code package:** done means also: the tags of request 1, and one program in `tests/doc/snip/` per public header that runs.
6. **boot area (kw-rom, kw-bl1, S5):** pages of 4.2 with header line and page form, `doc/flow.md`, own `scripts/check_doc.py` and
   generated `doc/SIZES.md`; the chip table of the README generated from `soc/` and `boards/`.
7. **owner of the boot contract:** region marks (HTML comments) around its tables and an explicit anchor per clause; no change of text.
8. **shell (posix-isolation 1, systems P0b):** the host image with every shell option prints `help` in a fixed form (name, arguments, one
   line), which `kwdoc.py gen` captures.
9. **chain-test, release:** header line and page form in their README; nothing else.

## 12. Needs confirmation

| # | Question | Default taken |
|---|---|---|
| 1 | Does the GitHub plan of the owner give a wiki to a private repository? | unknown [A]; the export is built and checked either way, the pages are readable in the repository browser, the push waits for the owner |
| 2 | English edition | none; asked again with the manuscript (S4) |
| 3 | Language of the guides of kw-rom and kw-bl1 (English today) | Korean, as the rest; the contract stays English |
| 4 | Wiki page names: ASCII with a Korean title line and sidebar, or Korean names | ASCII |
| 5 | `docs/PLAN.md` (plan of a tool named kw-studio): keep beside this documentation, move or remove | kept, not linked from the main page |
| 6 | May the design and research papers (`docs/design/`, `docs/research/`, long, English) stay out of the wiki and be linked as history | yes |
