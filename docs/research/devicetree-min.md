# Minimal devicetree for kw-rtos: DTS subset and a build-time generator of plain const C

Phase "Research", topic `devicetree-min`. Written 2026-12-23.
Reader: engineers/agents who will design and implement the kw-rtos devicetree tooling without redoing this work.

## 0. How to read these notes

| Tag | Meaning |
|---|---|
| **[V Sx]** | Read in a fetched primary source during this session (raw text fetched with `curl` to standard output, nothing stored on disk). `Sx` is the source key of section 1. |
| **[V*]** | Read through the summarising fetch tool (lower fidelity). |
| **[M]** | From memory, not confirmed in a source this session. Treat as unverified. |
| **[P]** | Observed this session by running something on this machine: the prototype in `devicetree-min-probe/`, `arm-none-eabi-gcc` 13.3, Apple clang 21.0.0, cmake 3.30.1, python 3.12.4. |
| **[D]** | Design proposal of these notes. Not a fact about devicetree, Zephyr or Linux, and not a user decision. |
| **[N file]** | Taken from a sibling note in `` (not re-verified here). |
| **[R]** | Read in the kw-rtos repository (branch `feature/kw-rtos-restructure`, baseline `b9f68d3`). |

Rules followed: no GPL source text is reproduced (dtc and Linux, including the Linux binding files, which carry GPL-2.0 or dual GPL/BSD licence lines, were read for grammar facts, names, value ranges and constants only; every description is in my own words). All DTS, JSON, C and Python shown here is my own, written for these notes.

**Everything SoC-specific in the examples is a PLACEHOLDER**: register addresses, interrupt numbers, clock ids, memory sizes of the example board, and every compatible string that starts with `kw,placeholder-` (the UART / I2C / SPI / watchdog / SPMI / clock controller IPs of the real chip are not known, design frame section 0 [N design/FRAME.md]).

**Result in five lines.**
1. The Devicetree Specification defines less of the source syntax than people assume: `/bits/`, extending a node with `&label { ... };`, character literals and `#include` are dtc / Zephyr practice, not specification text (2.1). The subset below is therefore defined against the dtc grammar.
2. A working prototype exists: `research/devicetree-min-probe/kwdtgen.py` (1,731 lines, Python standard library only; 12 bindings in 175 lines of JSON). It parses the subset, matches nodes to bindings, orders devices by dependency and writes readable C. [P]
3. For the example board (11 devices: clock controller, timer, UART, I2C + one slave, SPI + NOR with 4 partitions, PL080, one of two Synopsys eMMC hosts, watchdog, one device for a loadable driver) the generated tables are **582 bytes of rodata + 16 bytes of initialised data + 98 bytes of zero data**, identical for Cortex-M0 and Cortex-M3. A flattened devicetree blob of the same tree would be 4,096 to 4,408 bytes before any parser code. The boot loader variant (3 devices) is 132 bytes. [P]
4. The same generator run on a "test board" also writes the address map of a simulated register bus; a host test built this way (generated tables + toy drivers + toy IP models) passes. [P]
5. Three traps need a decision: designated initialisers hide a struct member the binding forgot (2.7.2); a clock/DMA reference stored as a bare number is only valid with one provider per board (3.5.4); the compatible-id function is frozen binary interface like the symbol-id function (3.7).

## 1. Sources actually fetched

All fetched on 2026-12-23.

| Key | What | Where | Read |
|---|---|---|---|
| S1 | **Devicetree Specification, Release v0.4**: the reStructuredText sources at git tag `v0.4` (commit `112f53cc`), chapters 2 "The Devicetree", 3 "Device Node Requirements", 5 (the flattened binary format), 6 "Devicetree Source (DTS) Format (version 1)". Licence line of the files: Apache-2.0. | `https://raw.githubusercontent.com/devicetree-org/devicetree-specification/v0.4/source/chapter{2-devicetree-basics,3-devicenodes,5-flattened-format,6-source-language}.rst` | Chapter 6 completely (258 lines); chapter 2 sections on node names, path names, property names/values, standard properties, interrupts, `#<specifier>-cells`; chapter 3 root, `/aliases`, `/memory`, `/chosen`; chapter 5 header, reservation block and token definitions. Chapter 6 on branch `main` is byte-identical to tag `v0.4` (compared with `diff`). |
| S2 | devicetree.org release list | `https://www.devicetree.org/specifications/` | [V*] v0.4 released 2023-06-28 and marked latest. The tag list of the repository (`git ls-remote --tags`) has nothing newer than `v0.4` [V]. |
| S3 | **dtc** (the reference compiler), branch head `81891f1e`, newest tag seen `v1.8.1`. Licence GPL-2.0-or-later. | `https://git.kernel.org/pub/scm/utils/dtc/dtc.git/plain/` + `Documentation/dts-format.txt`, `dtc-lexer.l`, `dtc-parser.y`, `livetree.c`, `checks.c` | The format document completely; the lexer and grammar completely; the comments of the node-merge function; the list of checks and their levels. |
| S4 | **Zephyr v4.5.1** (newest `v4.*` release tag on 2026-12-23) | `https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/v4.5.1/` + `doc/build/dts/{intro-scope-purpose,intro-syntax-structure,intro-input-output,design,bindings-intro,bindings-syntax,api-usage,howtos}.rst`, `doc/build/dts/macros.bnf`, `doc/build/dts/api/api.rst`, `doc/kernel/drivers/index.rst`, `doc/services/storage/flash_map/flash_map.rst`, `include/zephyr/device.h`, `scripts/dts/python-devicetree/src/devicetree/{dtlib,edtlib}.py`, `scripts/dts/gen_driver_kconfig_dts.py`, `scripts/build/gen_device_deps.py`, `cmake/modules/{dts,extensions}.cmake` | The short pages completely; the long ones by section (headings and the passages summarised below); the scripts for their header comments, imports, token patterns and the dependency-graph code. |
| S5 | **Linux**, master branch (top `Makefile`: VERSION 7, PATCHLEVEL 4, SUBLEVEL 0, no extra version) | `https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/plain/` + `include/linux/device-id/of.h`, `include/linux/of.h`, `drivers/of/base.c`, `drivers/of/device.c`, and under `Documentation/devicetree/bindings/`: `mtd/partitions/{fixed-partitions,partition}.yaml`, `mmc/{synopsys-dw-mshc,synopsys-dw-mshc-common,snps,dwcmshc-sdhci,mmc-controller-common,mmc-card}.yaml`, `dma/{arm-pl08x,arm,pl330,arm,dma-350,dma-common,dma-controller}.yaml`, `mtd/jedec,spi-nor.yaml`, `clock/fixed-clock.yaml`, `spmi/spmi.yaml`, `watchdog/watchdog.yaml`, `timer/{arm,armv7m-systick,sifive,clint}.yaml`, `interrupt-controller/arm,nvic.yaml`, `spi/{spi-controller,spi-peripheral-props}.yaml`; `https://docs.kernel.org/devicetree/usage-model.html` | Match structure and the comment that explains match scoring; binding files for compatible strings, property names, allowed values and examples. |
| S6 | **dt-schema**, branch `main` | `https://raw.githubusercontent.com/devicetree-org/dt-schema/main/dtschema/schemas/{clock/clock.yaml,bootph.yaml,i2c/i2c-controller.yaml}` | clock consumer/provider description; boot-phase tags; I2C `clock-frequency` range. |
| S7 | **RFC 9923**, "The FNV Non-Cryptographic Hash Algorithm", February 2026 | `https://www.rfc-editor.org/rfc/rfc9923.txt` | FNV-1a pseudocode and the 32-bit constants. |

Not fetched: the released PDF of the specification (its tagged sources were read instead, so PDF section numbers are not quoted, only chapter and section titles); the dtc manual; the rendered Zephyr HTML pages (the `.rst` sources of the same release were read). `dtc` is not installed on this machine, so nothing in these notes was checked by running dtc.

Sibling notes used: `design/FRAME.md`, `research/linux-driver-model.md` (structure layout of its section 3.2.1), `research/zephyr-structure.md` (its section 3.4 on ids), `research/emmc-jedec.md` (partition numbering).

## 2. Findings

### 2.1 The DTS source format: what the specification says and what only dtc says

Chapter 6 of the specification is short (258 lines of source text) and states itself that it is not a formal syntax definition [V S1]. The complete language is what dtc accepts. Column "dtlib" is Zephyr's pure-Python parser, shown because it is a second independent implementation.

| Construct | Specification v0.4, chapter 6 [V S1] | dtc [V S3] | Zephyr dtlib [V S4] |
|---|---|---|---|
| `/dts-v1/;` | required | required; may be repeated, but only before the first node; all repeats must agree | required; several allowed at the start |
| `/include/ "file"` | yes; included files should end in `.dtsi` and may include others | yes | yes |
| C preprocessor (`#include`, `#define`) | not mentioned | not done by dtc; dtc understands the line markers a preprocessor leaves (`# 12 "file"` and `#line 12 "file"`) | same: the build runs the preprocessor first |
| comments `/* */` and `//` | yes | yes | yes |
| label on a node (`name:`) | yes: 1 to 31 characters from `0-9 a-z A-Z _`, not starting with a digit | C-identifier shape; several labels allowed | yes |
| label on a property, or inside a value | yes | yes | yes |
| node `name@unit-address { ... };` | yes | yes | yes |
| properties before child nodes | "shall" | enforced: a property after a child node is a syntax error | - |
| `/delete-node/ name;`, `/delete-node/ &label;`, `/delete-property/ name;` | yes | yes; inside a node `/delete-property/` counts as a property and `/delete-node/` as a child, so the order rule applies to them too | yes |
| cells `<...>` of C-style integers | yes | decimal or `0x` hexadecimal, optional suffix `U`, `L`, `UL`, `LL`, `ULL`; converted with base auto-detection, so **a leading 0 means octal** | same (octal when the first digit is 0) |
| expression in parentheses inside cells | yes: arithmetic, bitwise, logical, relational, ternary operators | same operators; see 2.2 | - |
| 64-bit value as two cells | yes | yes | yes |
| `/bits/ N <...>` with N = 8, 16, 32 or 64 | **not in the specification** | yes; references only in 32-bit arrays | yes |
| character literal `'a'` as a number | **not in the specification** | yes | yes |
| string `"..."` | yes (value includes the terminating zero byte); escapes not described | escape sequences are processed (the exact set was not read) | `\a \b \t \n \v \f \r`, octal, `\x` hexadecimal, any other character taken as is |
| byte string `[00 11 22]`, spaces optional | yes | yes | yes |
| components joined with commas, mixed kinds | yes | yes | yes |
| `&label` or `&{/path}` inside cells = phandle of that node | yes | yes | yes |
| `&label` outside cells = full path of that node as a string | yes | yes (also `&{/path}`) | yes |
| `&label { ... };` at file level (extend or override an existing node) | **not in the specification** | yes; also `&{/path} { ... };`; a new label may be put in front | yes (file-level label and reference tokens are handled) |
| several `/ { ... };` blocks | layout shows one | yes, merged | yes |
| `/memreserve/ address length;` | yes | yes | yes |
| `/plugin/;` (overlay object files) | no | yes | rejected with an error |
| `/omit-if-no-ref/` | no | yes | yes |
| `/incbin/("file"[, offset, length])` | no | yes | yes |

Consequences: (a) "we support the DTS of the specification" would leave out `&label { ... };`, which every board file needs; (b) a subset must be stated as a list of constructs, as in 3.2; (c) there are two reference implementations to compare a new parser against, and one of them (dtlib, 82 KB, BSD-3-Clause, imports only the Python standard library [V S4]) could be vendored if writing a parser is not wanted (3.1).

### 2.2 Grammar facts taken from dtc [V S3]

- **Name characters.** Node and property names are lexed from one character set: letters, digits and `, . _ + * # ? @ -`. The specification is narrower [V S1]: node name 1 to 31 characters from letters, digits and `, . _ + -`, starting with a letter; unit address one or more characters of the same set; property name 1 to 31 characters from letters, digits and `, . _ + ? # -`. dtc checks characters with error-level checks (`node_name_chars`, `node_name_format`, `property_name_chars`); it does not enforce the 31-character limit in the files read [V S3 `checks.c` list; absence of a length check is [M]].
- **File layout.** One or more `/dts-v1/;` headers, then memory reservations, then any number of: `/ { ... };`, `[label:] &ref { ... };`, `/delete-node/ &ref;`, `/omit-if-no-ref/ &ref;`.
- **Node body.** Properties (including `/delete-property/ name;`), then children (including `/delete-node/ name;`). Each block ends with `};`.
- **Property value.** Comma-separated components: string, `<...>` (optionally after `/bits/ N`), `[...]`, a bare reference, or `/incbin/(...)`.
- **Cell items.** An integer literal, a character literal, a parenthesised expression, or a reference. **A bare minus sign or operator is not allowed: `<-1>` is a syntax error, `<(-1)>` is correct.** A value that does not fit the element size produces only a warning and is truncated, unless it is a negative number in two's complement.
- **Expressions.** Evaluated in unsigned 64-bit arithmetic. Precedence from lowest to highest: `?:`, `||`, `&&`, `|`, `^`, `&`, `== !=`, `< > <= >=`, `<< >>`, `+ -`, `* / %`, unary `- ~ !`. A shift by 64 or more gives 0. Division or modulo by zero is an error. Because the arithmetic is unsigned, `(-1 < 0)` is false and `(-1 > 0)` is true.
- **Merging.** When a node is defined again (a second `/ { ... };` block or `&label { ... };`): labels are added; a property with the same name replaces the old value, a new one is added; children with the same name are merged the same way, new ones are added; a delete marker removes the named property or child.
- **Checks.** Error level: duplicate node names, duplicate property names (inside one block), bad name characters, duplicate labels, explicit phandle conflicts, unresolved references. Warning level only: unit address present without `reg` or the reverse (`unit_address_vs_reg`), unit address format, `reg` / `ranges` length, relying on default `#address-cells` / `#size-cells`, duplicate unit addresses, interrupt property problems.

### 2.3 Standard properties [V S1 unless tagged]

| Property | Value | Rules worth enforcing |
|---|---|---|
| `compatible` | list of strings, most specific first | Recommended form `"manufacturer,model"`; lowercase letters, digits and dashes, starting with a letter; one comma after the vendor prefix; no underscores. Used to select the driver. |
| `status` | one string | Absent means `"okay"`. Defined values: `"okay"`, `"disabled"`, `"reserved"`, `"fail"`, `"fail-sss"`. |
| `#address-cells`, `#size-cells` | one cell each | Describe the `reg` of the **children**. Not inherited. Must be given explicitly; a reader that finds them missing assumes 2 and 1. |
| `reg` | (address, length) pairs | Cell counts come from the parent. With `#size-cells = <0>` the length is left out. Addresses under the root are CPU addresses; elsewhere they are addresses on the parent bus (I2C address, chip select, offset in a flash). |
| unit address | the part after `@` | Must equal the first address in `reg`; no `reg` means no unit address. A bus binding may define its own format. |
| `ranges` | empty, or (child address, parent address, length) triplets | Empty: child and parent addresses are the same. Absent: the children are not memory mapped through this node. |
| `interrupts` | list of interrupt specifiers | Specifier length = `#interrupt-cells` of the interrupt parent. |
| `interrupt-parent` | one phandle | If missing, the interrupt parent is the devicetree parent (in practice the property is placed once on a bus node [M]). |
| `interrupts-extended` | phandle + specifier, repeated | For a device wired to several controllers; takes precedence over `interrupts`. |
| `interrupt-controller`, `#interrupt-cells` | empty / one cell | Mark a node as controller and give its specifier length. |
| `#<name>-cells` | one cell | Specifier length of a provider for the consumer property family `<name>s` (clock, dma, reset, ...). |
| `phandle` | one cell | Numeric node id. Normally not written in DTS: dtc creates it for every referenced node. |
| `/aliases` | one property per alias | Name: 1 to 31 characters from `0-9 a-z -`. Value: the full path of a node, as a string. |
| `/chosen` | `bootargs`, `stdout-path`, `stdin-path` | `stdout-path`: a node path; a `:` ends the path (options may follow); the value may be an alias name. |
| root node | `#address-cells`, `#size-cells`, `model`, `compatible` are listed as required | A specification-conformant tree also has `/cpus` and at least one `/memory` node (`device_type = "memory"`, `reg`). |
| `clocks`, `clock-names`, `#clock-cells` | phandle + specifier pairs; names; one cell | From dt-schema, not from the specification: the specifier length is the provider's `#clock-cells` [V S6]; `clock-names` gives one name per entry (the schema's example shows it; the rule itself is [M]). |
| `dmas`, `dma-names`, `#dma-cells` | same pattern | `#dma-cells` 1 to 255; providers may also carry `dma-channels`, `dma-requests` [V S5 `dma-common.yaml`]. |
| `reg-names`, `interrupt-names` | list of strings | Same naming pattern for `reg` and `interrupts` [M: used throughout Linux and Zephyr bindings; the dt-schema files `reg.yaml` and `interrupts.yaml` exist but were not read]. |

Flattened format, for the size comparison in 3.6 [V S1 chapter 5]: header of ten 32-bit fields (40 bytes, magic `0xd00dfeed`); memory reservation block of (64-bit address, 64-bit size) entries ended by an all-zero entry; structure block of 32-bit-aligned tokens `FDT_BEGIN_NODE` = 1 (followed by the zero-terminated name), `FDT_END_NODE` = 2, `FDT_PROP` = 3 (followed by length, name offset, value), `FDT_NOP` = 4, `FDT_END` = 9; strings block with the property names.

### 2.4 Binding facts for the IP blocks in scope [V S5 unless tagged]

| Hardware | compatible | Properties defined upstream |
|---|---|---|
| DesignWare Mobile Storage Host | `snps,dw-mshc` | `reg`, one interrupt, two clocks named `biu` (bus interface) and `ciu` (card interface); `fifo-depth`, `data-addr`, `card-detect-delay`, `fifo-watermark-aligned`, `clock-frequency` (wanted `ciu` rate), one `dmas` entry named `rx-tx`, `resets` named `reset`; plus the common MMC properties |
| DWC_mshc, SDHCI-compatible | `snps,dwcmshc-sdhci` (and vendor-specific strings) | `reg`, one interrupt, 1 to 5 clocks, 1 to 5 resets |
| common MMC host properties | - | `bus-width` (1, 4 or 8; default 1), `max-frequency`, `non-removable`, `cap-mmc-highspeed`, `no-sd`, `no-sdio`, `no-mmc`, `cap-mmc-hw-reset`, `mmc-hs400-enhanced-strobe`, and about 30 more |
| eMMC device under the host | `mmc-card`, `reg = <0>` | Child nodes named `partitions`, `partitions-boot1`, `partitions-boot2` (and general-purpose areas) each with compatible `fixed-partitions`. The name pattern in the file allows the suffixes `-boot1`, `-boot2` and, as written (`-gp[14]`), only `-gp1` and `-gp4`, although the description speaks of four general-purpose areas. |
| fixed partition table | `fixed-partitions` | Node named `partitions`; `#address-cells` and `#size-cells` required, each 1 or 2; children `name@offset` with `reg = <offset size>`, optional `label` (default: node name without unit address), `read-only` |
| PL080 / PL081 | `arm,pl080` or `arm,pl081`, then `arm,primecell` | `reg`, `interrupts`, `clocks`, `clock-names` (the examples use `apb_pclk`), `#dma-cells` required (both examples use 2); flags `lli-bus-interface-ahb1/2`, `mem-bus-interface-ahb1/2`; `memcpy-burst-size` (1, 4, 8, 16, 32, 64, 128, 256), `memcpy-bus-width` (8, 16, 32, 64) |
| DMA-330 (PL330) | `arm,pl330`, `arm,primecell` | `#dma-cells = <1>` (request number); 1 to 32 interrupts; quirks `arm,pl330-broken-no-flushp`, `arm,pl330-periph-burst` |
| DMA-350 | `arm,dma-350` | `#dma-cells = <1>` (trigger input number); up to 8 channel interrupts. No binding for DMA-250 was found [N research/dma250.md]. |
| SPI NOR flash | `jedec,spi-nor` (optionally after a chip-specific string) | `reg` (chip select), `spi-max-frequency`; `m25p,fast-read`, `broken-flash-reset`, `no-wp` |
| SPI controller | - | `#address-cells` 0 or 1, `#size-cells = <0>` |
| I2C controller | - | `clock-frequency` 1 to 5,000,000 [V S6]; children: `#address-cells = <1>`, `#size-cells = <0>` [M] |
| SPMI controller | - | node name `spmi@...`; `#address-cells = <2>`, `#size-cells = <0>`; child `reg = <id 0>` with id 0 to 15 (second cell 0 = unique id, 1 reserved for group id); at most 16 children |
| fixed clock | `fixed-clock` | `#clock-cells = <0>`, `clock-frequency` required |
| watchdog | - | `timeout-sec` |
| SysTick | `arm,armv7m-systick` | `reg` (example `<0xe000e010 0x10>`); either `clocks` or `clock-frequency` |
| NVIC | `arm,v6m-nvic`, `arm,v7m-nvic`, `arm,v8m-nvic` | `reg` (example `<0xe000e100 0xc00>`), `interrupt-controller`, `#interrupt-cells` 1 or 2 (number, priority), `arm,num-irq-priority-bits` 1 to 8 |
| RISC-V CLINT | `sifive,clint0`, `riscv,clint0` (after a SoC-specific string) | `reg`, `interrupts-extended` required |
| boot-phase tags | - | flags `bootph-pre-sram`, `bootph-verify`, `bootph-pre-ram`, `bootph-some-ram`, `bootph-all` mark nodes needed by early boot stages; untagged nodes belong to the final stage only [V S6] |

Use: keep these property names in kw-rtos bindings where the IP is the same, so that a description written for Linux or Zephyr can be reused and reviewed against the upstream binding.

### 2.5 Zephyr: how it works, and what kw-rtos must not copy

How it works [V S4]:

1. **Inputs**: board `.dts`, SoC `.dtsi` includes, `.overlay` files, and bindings as YAML files under `dts/bindings`. The C preprocessor runs over every devicetree file; includes are normally `#include` although `/include/` exists. Overlays are applied by **concatenating** the files, overlays last.
2. **Preprocessing** happens at CMake configure time: the C compiler is called with `-x assembler-with-cpp -nostdinc`, a toolchain-specific flag variable (`NOSYSDEF_CFLAG`), `-D__DTS__`, `-E`, and optionally `-MD -MF <file>` for dependencies. Line markers are deliberately left in the output so that the Python parser can report the original file and line.
3. **Parsing**: `dtlib.py` (low level, DTS to tree) and `edtlib.py` (bindings, typed properties, buses, interrupts). `edtlib.py` needs the PyYAML package. `dtc`, if installed, is run only to get its warnings; its output is discarded.
4. **Bindings**: one YAML file per compatible. Keys: `title`, `description`, `compatible`, `include` (inheritance), `properties` (each with `type`, `required`, `default`, `enum`, `const`, `min`/`max`, `deprecated`, `specifier-space`, `dependency-mode`), `child-binding`, `bus`, `on-bus`, `class`, `<name>-cells` (names of specifier cells). Property types: `string`, `int`, `boolean`, `array`, `uint8-array`, `string-array`, `phandle`, `phandles`, `phandle-array`, `path`, `compound`. A node is matched by trying its compatible strings in order and taking the first that has a binding; the bus the node sits on takes part in the match.
5. **Output**: one header, `devicetree_generated.h`, full of macros: for every node an identifier built from its path (a node `/foo@123/bar-BAZ` becomes `DT_N_S_foo_123_S_bar_baz`) and macros per property, per `reg` entry, per interrupt, per child, per label, plus `FOREACH` helper macros. The grammar of the macro names alone is a 22.9 KB file with 111 production rules. C code never reads the header directly; it uses the `DT_*` macro API (`DT_NODELABEL`, `DT_PROP`, `DT_INST`, `DT_CHOSEN`...). A node identifier is not a value: it cannot be stored in a variable.
6. **Drivers** define `DT_DRV_COMPAT`, write one macro that declares the per-instance data, config and device, and hand that macro to `DT_INST_FOREACH_STATUS_OKAY(...)`, which expands it once per enabled node. Each device gets an initialisation level (`PRE_KERNEL_1`, `PRE_KERNEL_2`, `POST_KERNEL`) and a priority 0 to 999 chosen by the driver author.
7. **Device object**: `name`, `config`, `api`, `state`, `data`, `ops` (init, optional deinit), `flags`, optionally dependency handles, power-management and devicetree metadata pointers.
8. **Dependencies**: every node gets a "dependency ordinal" smaller than that of everything depending on it. Edges: child depends on parent; a node depends on every node referenced from its phandle-type properties and on its interrupt controller; a per-property `dependency-mode` (`normal`, `reverse`, `ignore`, `child-ignore`) exists to break cycles. The optional run-time dependency handles need a first link pass whose ELF is read by a script that writes replacement arrays for the final link.
9. **Driver selection**: a script turns every binding into a Kconfig symbol `DT_HAS_<COMPAT>_ENABLED`, true when the devicetree has an enabled node with that compatible; driver options are meant to depend on it [M for the driver side].
10. **Enabled** means `status` is `"okay"` or absent; every other value counts as disabled. A child of a disabled node is **not** implicitly disabled.
11. **Chosen** nodes select singletons: `zephyr,console`, `zephyr,sram`, `zephyr,flash`, `zephyr,code-partition`, `zephyr,system-timer`. Partitions use `fixed-partitions` nodes and are addressed from C by node label.

| Zephyr mechanism | For kw-rtos | Reason |
|---|---|---|
| YAML bindings with inheritance, child bindings, 11 property types | **do not copy**. One small JSON file per driver that says how each member of the driver's config struct is filled (3.4). | PyYAML is not available and nothing may be installed [N design/FRAME.md]; the generator needs "which C member gets which value", not a schema language. |
| Macro header + `DT_*` token-pasting API | **do not copy**. Generate the final C objects. | Decided by the owner; also unreadable for a beginner, and errors surface as failed macro expansions. |
| `DT_INST_FOREACH_STATUS_OKAY` instantiation macros in every driver | **do not copy**. The generator writes one config object, one data object and one device object per node. | Same; and the per-device RAM becomes visible in one generated file. |
| Init levels + numeric priorities chosen by hand | **replace** by: table order = dependency order, plus a two-value phase. | Hand-chosen priorities can contradict the hardware description; the order is computable. |
| Two-pass link for dependency handles | **do not copy** | The generator already knows every reference before compiling. |
| Kconfig symbols per compatible | **replace** by a generated CMake fragment listing the drivers the board needs. | No Kconfig in this project. |
| dtc run for warnings | not possible (no dtc); the generator makes the important dtc warnings into errors (3.3). | |
| Concatenating board file and overlays | **keep**: the generator takes several input files as one text. | Free with the merge rules; gives per-image and per-test variations. |
| Preprocessor invocation with line markers kept | **keep** (2.7.1). | Gives `#include` of headers shared with C and exact error locations. |
| First-compatible-with-a-binding rule; bus-aware matching (`bus` / `on-bus`) | **keep, reduced** to one `on-bus` check. | Catches a slave device placed under the wrong controller. |
| Dependency ordinals | **keep the idea**: order from parent links and from the references a binding actually uses. | Removes deferred probe. |
| "Child of a disabled node stays enabled" | **change**: a node is used only if it and all its ancestors are enabled. | A device on a disabled bus cannot work; Linux does not create such devices either [M]. |
| `/chosen` for singletons, `/aliases` for stable names | **keep**: console, system timer, boot device, memory regions; aliases become `/dev` names. | Standard devicetree concepts, no strings needed on the target except the `/dev` names. |

### 2.6 Linux: matching with `of_device_id`, as a concept [V S5]

- A driver carries a table of match entries. One entry is three fixed-size character arrays, `name[32]`, `type[32]`, `compatible[128]`, and a `data` pointer: 196 bytes per entry on a 32-bit target. The table ends with an entry whose three strings are empty (that is the loop condition of the matching function).
- At run time a node is compared against the entries of a driver's table; the bus code does this for each candidate driver [N research/linux-driver-model.md 2.1.2]. The comparison of compatible strings is a case-insensitive string comparison.
- Each entry gets a score. A match on a compatible string that is earlier in the node's list (more specific) scores higher; matching `type` and `name` add smaller amounts. The documented order is: specific compatible with type and name, specific with type, specific with name, specific alone, then the same four for a general compatible. The best-scoring entry wins.
- The `data` pointer of the winning entry is how one driver distinguishes hardware variants (`of_device_get_match_data()` exists for that).
- What is worth keeping is only the idea: **the node lists what it is compatible with, most specific first; the first one somebody can drive wins.** The table, the strings and the run-time comparison are what kw-rtos avoids: the generator does the same selection on the build host (3.5.1), and the only run-time case left, a loadable driver, compares one 32-bit number (3.7).

### 2.7 Things measured on this machine [P]

#### 2.7.1 Running the C preprocessor over devicetree files

Command tried: `arm-none-eabi-gcc -E -x assembler-with-cpp -nostdinc -undef -D__DTS__ -I<dir> -MD -MF <dep file> -MT <target> -o <out> board.dts` (and the same with Apple clang as `cc`).

| Observation | Consequence |
|---|---|
| With `-x assembler-with-cpp`, lines such as `#address-cells = <1>;` pass through untouched. With `-x c` the same line is `error: invalid preprocessing directive #address`. | The language flag is mandatory. |
| Without `-undef`, target macros are replaced: a property named `__arm__` came out as `1`. With `-undef` nothing was replaced. | `-undef` is mandatory. Macro names in DTS headers must be UPPER_CASE so that they can never collide with node or property names. |
| An undefined macro is left as a bare identifier (`<UNDEFINED_THING 1>`). | The parser must report "unexpected identifier ... undefined macro or missing #include?" (it does, 3.2). |
| Output starts with `# 0 "board.dts"`, `# 0 "<built-in>"`, `# 0 "<command-line>"` (GCC) or `# 1 "board.dts"`, `# 1 "<built-in>" 1` ... (clang); included files are bracketed by `# 1 "soc.dtsi" 1` ... `# 4 "board.dts" 2`. | Line markers with line number 0, with pseudo file names in `<...>` and with trailing flag numbers must all be accepted. |
| Comments are removed; leading tabs are replaced by spaces. | Harmless. |
| `-MD -MF` writes a make-style dependency file listing the `.dts`, every `.dtsi` and every header. | Usable to re-run the generator when any input changes (3.8). |
| `#define KB(n) ((n) * 1024)` then `reg = <0 KB(64)>;` expands to a parenthesised expression. | Function-like macros work as long as their body is parenthesised. |

#### 2.7.2 Designated initialisers do not report a forgotten member

Test: a config struct with members `res`, `baud`, `flags`, `forgotten`; one object initialised with designators that leave `forgotten` (and `res.rst`) out, one with positional values that leave them out. Compilers: `arm-none-eabi-gcc` 13.3 and Apple clang 21, both with `-Wall -Wextra`.

| Initialiser style | Missing member | Value too large for the member (`.clk = 256` into `uint8_t`) |
|---|---|---|
| designated (`.baud = 4, .flags = 5`) | **no warning** from either compiler; the member is silently zero | warning (`-Woverflow` / `-Wconstant-conversion`), an error with `-Werror` |
| positional (`{ ..., 4, 5 }`) | warning `-Wmissing-field-initializers` from both | same |

So a member added to a driver's config struct but not to its binding is not caught by the compiler. A size comparison (`_Static_assert(sizeof(struct x_cfg) == sizeof(struct { <members listed in the binding> }), ...)`) caught the test case on the 32-bit target but **not** on the 64-bit host, where the extra member fitted into padding. See 3.4.3.

#### 2.7.3 CMake recipe

The configure-time recipe of 3.8 was run with cmake 3.30.1 and the "Unix Makefiles" generator (Ninja is not installed): first build generated and compiled; a second build did nothing; touching the SoC `.dtsi` re-ran the configure step and rebuilt; changing `status` of the watchdog to `"disabled"` in the board file removed its driver from the generated driver list.

## 3. Recommendations for kw-rtos

Everything in this section is [D] unless tagged. The prototype that backs the [P] statements is in `research/devicetree-min-probe/` (index in 3.11). It is scratch code for these notes, not project code; structure names follow `research/linux-driver-model.md` section 3.2.1 so that both notes describe the same objects.

### 3.1 Decisions proposed

| # | Decision | Alternatives and cost |
|---|---|---|
| 1 | **Write a small parser for a stated subset** (3.2) instead of full DTS. Prototype: 511 lines for the parser, 93 for include/line-marker handling, 102 for the tree. Rule: *every file the tool accepts must also be valid for dtc* (subset, never extension), so that anybody with dtc installed can get a second opinion. | Vendor Zephyr's `dtlib.py` (82 KB, BSD-3-Clause, standard library only [V S4]): complete syntax, but its tree keeps values in the blob's byte form with type markers, so the typed layer (cells, references, source positions per value) has to be rebuilt on top; Zephyr's own typed layer, `edtlib.py`, needs PyYAML. And it is third-party code to carry. Keep as fallback. |
| 2 | **Preprocess with the C compiler** already used for the build, flags of 2.7.1, line markers kept. The tool additionally understands `/include/` itself, so that a `.dts` without `#` directives needs no preprocessor (used by host tests of the tool). | A preprocessor written in Python: more code and a second, slightly different macro language. |
| 3 | **Bindings are JSON, one file per driver**, mapping members of a hand-written C config struct to devicetree properties (3.4). | A Python table: allows comments, but the frame names JSON; a `"doc"` key covers comments. Generating the struct declaration from the binding: removes trap 2.7.2 completely, see 3.4.3. |
| 4 | **Outputs are final C objects** (3.5.3): per device a const config, a zero-initialised data object and a device object; tables for probe order, drivers, interrupts, `/dev` names, waiting devices, partitions; a header with counts, memory map and `/chosen` picks; a CMake fragment; a linker `MEMORY` fragment. No macro that takes arguments anywhere in the output. | - |
| 5 | **A node is used** iff it has a `compatible` with a binding, its `status` and that of every ancestor is okay, and the binding's driver is part of the image (3.5.1). | Zephyr's rule (ancestors ignored) was rejected in 2.5. |
| 6 | **Table order = dependency order**, plus a phase (0 = before the scheduler, 1 = after) per binding (3.5.2). | Hand-written priorities. |
| 7 | **Loadable drivers** find their device through a 32-bit id of the compatible string (3.7); the id function is the one used for exported symbols. | A registry of small integers: 16-bit ids, but a central file that every out-of-tree driver must be entered in. |
| 8 | **Generation at CMake configure time** (3.8), because the result decides which driver sources are compiled. | Generate at build time and put all drivers in a static library so that the linker pulls only referenced ones: simpler CMake, but every driver is compiled for every board and CPU. |

### 3.2 The DTS subset

#### 3.2.1 Accepted

```
file      := header+ item*
header    := "/dts-v1/" ";"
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
| Comments | `/* ... */` and `// ...` |
| `/include/ "file"` | Anywhere outside a comment or string. Looked up next to the including file, then in the `-I` directories. |
| Line markers | `# <line> "<file>" [numbers...]` and `#line <line> "<file>"` at the start of a line set the position used in messages. |
| NAME | Node: 1 to 31 characters from `A-Za-z0-9,._+-`, first a letter, optional `@unit-address`. Property: 1 to 31 characters from `A-Za-z0-9,._+?#-`. (The specification's sets; dtc's `*` is not accepted.) |
| LABEL | `[A-Za-z_][A-Za-z0-9_]*`, at most 31 characters; several per node; unique in the tree. |
| INT | Decimal, or `0x` hexadecimal, optional suffix `U`, `L`, `UL`, `LL`, `ULL` (ignored, so constants from C headers work). |
| expr | dtc's operators and precedence (2.2), unsigned 64-bit, same results as dtc for shifts and comparisons. |
| Cell range | 0 to 2^bits - 1. A negative result of an expression down to -2^(bits-1) is stored in two's complement. Anything else is an error (dtc: warning and truncation). |
| STRING | Printable ASCII on one line; escapes `\"` and `\\` only. |
| Merging | As dtc (2.2): later text wins, property by property; children merge by name. |
| Several input files | Read as one text in command-line order: board file first, then overlays. |

Checked by the prototype's self-test (`test_kwdtgen.py`, 12 tests) including 22 expression results chosen to pin the dtc behaviours of 2.2. [P]

#### 3.2.2 Rejected, with the message the prototype prints [P]

Each message is prefixed with `file:line: error: `.

| Construct | Message |
|---|---|
| no /dts-v1/ | `the file must start with '/dts-v1/;' (found '/')` |
| preprocessor directive left in the input | `C preprocessor directive '#include' found: run this file through the C preprocessor first (cc -E -x assembler-with-cpp -nostdinc -undef), or use /include/` |
| /memreserve/ | `/memreserve/ is not supported (no DTB is produced, so a memory reservation has no meaning here: describe the region as a node)` |
| /plugin/ | `/plugin/ is not supported (overlay plug-in files are not supported: use "&label { ... };" in a later file instead)` |
| /omit-if-no-ref/ | `/omit-if-no-ref/ is not supported (not needed: nodes without an enabled driver are left out anyway)` |
| /incbin/ | `/incbin/ is not supported (binary includes are not supported)` |
| property after a child node | `property 'a' comes after a child node: inside a node, properties must be written before child nodes` |
| label on a property | `labels on properties are not supported` |
| label inside a value | `labels inside property values are not supported` |
| character literal | `character literals are not supported: write the number` |
| octal-looking number | `number '010' has a leading zero (dtc reads that as octal): write it in decimal without the zero, or in hexadecimal with 0x` |
| negative number without parentheses | `a negative number or an operator must be inside parentheses: write <(-1)>` |
| undefined macro in cells | `unexpected 'CLK_UART0' in a cell list (an undefined macro, or a missing #include?)` |
| undefined macro in an expression | `unexpected 'BASE' in an expression (an undefined macro, or a missing #include?)` |
| value too large for a cell | `value 0x100000000 does not fit in 32 bits` |
| division by zero | `division by zero in an expression` |
| reference in a non-32-bit array | `a &reference is only allowed in a 32-bit cell list, not after /bits/ 16` |
| /bits/ with a bad width | `/bits/ must be 8, 16, 32 or 64` |
| string escape other than \" and \\ | `escape '\n' in a string is not supported (only \" and \\)` |
| unterminated string | `string is not closed on the same line` |
| odd byte string | `expected two hexadecimal digits or ']' in a byte string, found 'b'` |
| unknown label | `label 'uart1' is not defined (did you mean 'uart0'?)` |
| unknown path | `path '/sok/x' does not exist: / has no child 'sok' (did you mean 'soc'?)` |
| duplicate label | `label 'a' is already used by /x (t.dts:2)` |
| duplicate property in one block | `property 'a' is defined twice inside the same { } of /` |
| duplicate node in one block | `node 'n' is defined twice inside the same { } of /` |
| delete of a missing property | `/delete-property/ q: node /n has no such property` |
| delete of a missing node | `/delete-node/ q: node / has no such child` |
| bad node name | `bad node name '9n': 1 to 31 characters from [A-Za-z0-9,._+-], starting with a letter` |
| bad property name | `bad property name 'a*b': 1 to 31 characters from [A-Za-z0-9,._+?#-]` |
| missing semicolon | `expected ';' at the end of property 'a', found '}'` |
| missing closing brace | `missing '}' for node / opened at t.dts:1` |
| second /dts-v1/ after a node | `'/dts-v1/;' is only allowed before the first node` |
| unterminated comment | `comment opened with /* is never closed` |

Why reject instead of ignore: every one of these either has no meaning without a DTB (`/memreserve/`, `/plugin/`), hides a mistake (octal, truncation, undefined macro), or is a feature whose absence costs nothing (`/incbin/`, character literals, labels inside values). Accepting silently would produce a tree that differs from what dtc builds from the same text.

Deliberately stricter than dtc: unit-address problems, missing `#address-cells` / `#size-cells`, oversized values and deleting something that does not exist are errors here and warnings or silent in dtc.

### 3.3 Meaning given to the tree (checks made after parsing)

Checks made on the tree (first seven rows) and while nodes are matched to bindings (the rest), with the message the prototype prints [P]. Prefix as in 3.2.2.

| What is wrong | Message |
|---|---|
| bad status value | `status = "ok" in /n: must be "okay", "disabled", "reserved", "fail" or "fail-..."` |
| reg without unit address | `node /n has 'reg' but no unit address: name it n@0` |
| unit address without reg | `node /n@0 has a unit address but no 'reg' property` |
| unit address differs from reg | `unit address of /n@10 is 0x10 but the first address in 'reg' is 0x20` |
| unit address format | `unit address '@0x10' of /n@0x10 must be lowercase hexadecimal without '0x' and without leading zeros` |
| parent without #address-cells | `/n@0 has a 'reg' property, so its parent / must define #address-cells` |
| reg cell count | `'reg' of /n@0 has 3 cells; expected a multiple of 2 (#address-cells = 1 and #size-cells = 1 in /)` |
| misspelled property | `property 'curent-speed' of /soc/serial@40001000 is not known to the binding of "kw,placeholder-uart" (did you mean 'current-speed'?) (binding: bindings/xuart.json)` |
| value outside the allowed range | `field 'baud' of /soc/serial@40001000 (from bindings/xuart.json): value 5000000 is outside 1200..4000000` |
| value not in the allowed list | `field 'bus_hz' of /soc/i2c@40003000 (from bindings/xi2c.json): value 123 is not one of [100000, 400000, 1000000]` |
| flag written with a value | `property 'hw-flow-control' of /soc/serial@40001000 must be empty (a flag: write just "hw-flow-control;")` |
| required property missing | `/soc/spi@40004000/flash@0 (compatible "jedec,spi-nor") needs property 'spi-max-frequency' for field 'max_hz' (binding bindings/spi_nor.json)` |
| number where a string list is expected | `property 'status' of /soc/serial@40001000 must be one or more "strings"` |
| device needs a disabled node | `/soc/mmc@40005000 needs /soc/dma-controller@40007000 (property 'dmas'), but that node is not available: status = "disabled"` |
| device on the wrong kind of bus | `/soc/p@50000000 ("kw,placeholder-pmic") must be a child of an i2c bus controller` |
| address too large for the field | `field 'addr' of /soc/i2c@40003000/p@2dd (from bindings/xpmic.json): value 733 is outside 0..127` |
| provider without the matching `#...-cells` | `/soc/clock-controller@40000000 is used in 'dmas' of /soc/serial@40001000 but has no #dma-cells property` |
| wrong number of specifier cells | `entry 0 of 'clocks' in /soc/w@40008000: /soc/clock-controller@40000000 needs 1 number(s) after the reference (#clock-cells = <1>)` |
| names list of the wrong length | `'clock-names' of /soc/serial@40001000 has 2 name(s) but 'clocks' has 1 entry` |
| interrupt line used twice | `interrupt 1 is used by both /soc/serial@40001000 and /soc/i2c@40003000` |
| two devices with the same C name | `/soc/serial@40002000 and /soc/x/serial@40002000 would both be called 'serial_40002000' in C: give one of them a label` |
| alias name with a bad character | `alias name 'UART0': 1 to 31 characters from [0-9a-z-]` |
| alias written as a phandle | `alias 'uart0' must be a node path: write  uart0 = &label;  (no < >)` |
| two clock controllers, ids only | `'clocks' of /soc/w@40008000 names /soc/clock-controller@40010000, but 'clocks' of /soc/serial@40001000 names /soc/clock-controller@40000000: the drivers keep only the number after the reference, so a board may have only one provider for 'clocks'` |
| unknown /chosen property | `unknown property 'kw,consol' in /chosen` |
| partitions overlap | `partition "b" overlaps the previous partition (or is out of order)` |
| two partitions with one name | `two partitions are called "a"` |
| non-empty ranges | `non-empty 'ranges' in /soc/b is not supported: only 'ranges;' (child addresses = parent addresses)` |
| interrupts-extended | `'interrupts-extended' is not supported: use 'interrupts' and 'interrupt-parent'` |

Further rules without an error path:

- **Enabled** = `status` absent or `"okay"` on the node and on every ancestor. `"reserved"` and `"fail..."` are accepted as values and treated as not enabled. A disabled node, or a node under a disabled one, is left out and listed in the report with the reason. [P]
- **Address translation**: `reg` of a node is a CPU address only if every bus node between it and the root has `ranges;`. A bus without `ranges` (I2C, SPI, a partition table) makes the address local; a binding has to ask for it explicitly (`"local": true`). Non-empty `ranges` is rejected in the prototype; the arithmetic is simple (subtract child base, add parent base, check length) and can be added when a SoC needs it.
- **Interrupt parent**: the nearest `interrupt-parent` property on the node or an ancestor; otherwise the nearest ancestor that is an `interrupt-controller`. The first specifier cell is the line number, the second (if `#interrupt-cells` is 2) the priority.
- **Provider references**: a `<name>s` property is decoded with `#<name>-cells` of each referenced node. `clocks`, `dmas` and `resets` are decoded for every device even if its binding does not use them, so that a malformed entry never passes unnoticed; other properties of this kind are decoded when a binding uses them.
- **Structural nodes need no binding** and are never reported as "left out": the root, `/cpus/*`, interrupt controllers without a binding, and nodes whose compatible is `simple-bus`, `fixed-clock`, `fixed-partitions` or `mmc-card`.

### 3.4 Bindings

#### 3.4.1 File format

One JSON file per driver in `dts/bindings/`. Complete example (the eMMC host of the example board):

```json
{
  "compatible": "snps,dw-mshc",
  "driver": "dw_mshc",
  "header": "kw/drivers/dw_mshc.h",
  "sources": ["drivers/mmc/dw_mshc.c"],
  "cfg": "struct dw_mshc_cfg",
  "data": "struct dw_mshc_data",
  "isr": "dw_mshc_isr",
  "bus": "mmc",
  "partition-unit": 512,
  "res": "res",
  "fields": {
    "dma":        {"phandles": "dmas", "entry": "rx-tx", "get": "device", "default": "NULL"},
    "max_hz":     {"prop": "max-frequency", "default": 26000000, "max": 200000000},
    "fifo_depth": {"prop": "fifo-depth", "ctype": "u16", "default": 0},
    "clk_ciu":    {"phandles": "clocks", "entry": "ciu", "get": 0, "ctype": "u8"},
    "dma_req":    {"phandles": "dmas", "entry": "rx-tx", "get": 0, "ctype": "u8", "default": 0},
    "bus_width":  {"prop": "bus-width", "ctype": "u8", "default": 1, "enum": [1, 4, 8]},
    "flags":      {"flags": {"non-removable": "KW_MMC_F_NONREMOVABLE", "cap-mmc-highspeed": "KW_MMC_F_HS"}}
  },
  "ignore": ["no-sd", "no-sdio"]
}
```

| Key | Needed | Meaning |
|---|---|---|
| `compatible` | yes | One string or a list. The first one is the driver's primary compatible: its id is what a loadable build of the driver registers with. Two bindings for one string are an error. |
| `driver` | yes | Short name. The driver object is the C symbol `kw_drv_<driver>`; the same name appears in the generated CMake list. |
| `header` | yes | Header that declares the config struct, the data struct, the driver object and the interrupt handler. Included by the generated C file. |
| `sources` | no | Source files of the driver, copied into the CMake fragment when a board uses it. |
| `cfg` | yes | C type of the const configuration. |
| `data` | no | C type of the per-device RAM state. The generator defines one zero-initialised object per device, so drivers need no instance macros and no allocation. |
| `isr` | no | Interrupt handler `void f(const struct kw_device *dev)`. Gives one row per interrupt line in `kw_irq_table[]`. |
| `phase` | no | 0: probed before the scheduler starts. Default 1. |
| `bus` / `on-bus` | no | Kind of bus this node offers to its children / kind of bus the node must sit on. |
| `partition-unit` | no | Bytes per unit of `fixed-partitions` below this device (1 for NOR, 512 for eMMC). Offsets and sizes in the DTS stay in bytes, as in the upstream binding; the generator divides and checks. |
| `res` | no | Name of a `struct kw_res` member. Shorthand that fills `.base` from `reg` entry 0, `.irq` from `interrupts` entry 0 (or `KW_IRQ_NONE`), `.clk` from the number in `clocks` entry 0 (or `KW_CLK_NONE`), `.rst` from `resets` entry 0 (or `KW_RST_NONE`). Entries in `fields` with the same member name override it. |
| `fields` | yes | Member name (one level of nesting with a dot) to source, see below. Members are written in this order. |
| `ignore` | no | Properties a node may carry that this driver does not use. |
| `sim-model` | no | Symbol of the behavioural model for host tests (3.9). |

| Source in `fields` | Example | Value written |
|---|---|---|
| `reg` | `{"reg": 0}`, `{"reg": "ctrl"}` (by `reg-names`), `{"reg": 0, "part": "size"}`, `{"reg": 0, "local": true}` | translated address, size, or the untranslated bus address (I2C address, chip select) |
| `irq` | `{"irq": 0}`, `{"irq": "tx"}`, `{"irq": 0, "cell": 1}` | interrupt line (cell 0) or another specifier cell |
| `phandles` | `{"phandles": "dmas", "entry": "rx-tx", "get": "device"}` | `&kw_dev_<provider>`; the device then depends on the provider |
| | `{"phandles": "clocks", "entry": "ciu", "get": 0}` | the n-th number after the reference (still a dependency) |
| | `{"phandles": "clocks", "entry": 0, "get": "rate"}` | `clock-frequency` of a `fixed-clock` provider, folded into the config: no clock object, no dependency |
| `parent` | `{"parent": true}` | `&kw_dev_<parent>` (the bus controller) |
| `prop` | `{"prop": "bus-width", "default": 1, "enum": [1, 4, 8]}`; also `min`, `max`, `scale` | one-cell property as a number |
| | `{"prop": "mode", "map": {"host": "X_MODE_HOST", "device": "X_MODE_DEV"}}` | a string property turned into a C constant: no string reaches the target |
| `flags` | `{"flags": {"non-removable": "KW_MMC_F_NONREMOVABLE"}}` | the listed constants of all flag properties that are present, joined with the C "or" operator: many booleans in one byte |
| `const` | `{"const": "KW_IRQ_NONE"}` | the text as is |

Options on any numeric source: `"ctype"` = `u8`, `u16`, `u32` (default), `i8`, `i16`, `i32` for the range check; `"hex": true` for the notation; `"default"` (number or C text) when the property or entry may be absent. Without a default the property is required.

#### 3.4.2 What the generator checks with a binding [P]

A property in a node that is neither standard nor named by the binding is an error with a spelling suggestion (the typical devicetree mistake is a misspelled property that is silently ignored). Values are checked against `ctype`, `min`/`max`, `enum`; flags must be empty; a required property must exist; a referenced provider must itself be a device of the image.

#### 3.4.3 Who declares the config struct

Recommended for the first version: **the driver's header declares the struct by hand; the binding only maps members.** A beginner finds the struct next to the driver, and the generated initialiser names every member (`.max_hz = 52000000u`). The compiler then catches a member renamed or removed in only one place, and a value too large for its member (2.7.2).

What it does not catch: a member added to the struct but not to the binding is zero without any message (2.7.2). Options, in rising order of effort:

1. Document the rule "new member: struct, binding, done" and rely on review.
2. Let the generator write a size assertion per binding. Partial: missed on the host in the test of 2.7.2.
3. Generate the struct declarations from the bindings (member types and order come from `ctype` and the order in `fields`; the result depends only on the binding, not on the board, so it can also be shipped to module builds). Complete, and it lets the generator sort members by size, but the struct then lives in JSON and a generated header.

### 3.5 Generator design

#### 3.5.1 Pipeline and selection

```
board.dts + soc.dtsi + shared .h      ->  C preprocessor (line markers kept)  ->  board.dts.pre
board.dts.pre [+ overlay files]       ->  parse subset, merge                 ->  tree
tree                                  ->  validate every node (status, reg, unit address)
tree + bindings + image options       ->  select devices
devices                               ->  fill config members, collect dependencies, check
devices                               ->  order (phase, then dependencies, then source order)
tree                                  ->  /aliases, /chosen, fixed-partitions, memory regions
all of it                             ->  C, header, CMake fragment, linker fragment, report
```

Selection, per node with a `compatible`, in this order [P]:

1. not enabled (own status or an ancestor's): left out, reason recorded;
2. none of its compatible strings has a binding: left out ("no binding for ...");
3. take the **first** string in the node's list whose binding's driver is in this image (most specific first, the Linux and Zephyr rule);
4. none: left out ("driver ... is not part of this image").

"Part of this image" comes from two options: `--drivers a,b,c` (drivers linked into the image; default: every driver that has a binding) and `--modules x,y` (drivers that exist as loadable modules). This gives both directions the frame asks for: for the firmware the devicetree decides which drivers are compiled (no `--drivers`, the generated CMake fragment lists what is needed); for a boot loader the image decides which nodes exist (`--drivers` lists the two or three drivers it links).

Only two things enable a node: the board file (status) and the build (driver present). Nothing else, in particular no source-level `#if`.

#### 3.5.2 Order

- A device depends on: its parent device if a member asks for it (`"parent"`), and every provider referenced through a `phandles` source, whether the pointer or only a number is taken. A `"rate"` source creates no dependency.
- Devices of loadable drivers come last; within built-in devices phase 0 comes before phase 1; inside a group the order is a stable topological sort that keeps source order where nothing forces a change.
- Errors: a dependency loop (message lists the loop), a phase-0 device that needs a phase-1 device, a built-in device that needs a device of a loadable driver, a needed node that is disabled or has no driver in the image.
- The header gives the split point: `KW_DT_NUM_EARLY_DEVICES`.

In the example the eMMC host is written before the DMA controller in the SoC file and is probed after it; in the host-test board the clock controller is written last and probed first. [P]

#### 3.5.3 Outputs

| File | Content |
|---|---|
| `devicetree_generated.h` | Memory map constants; number of CPUs; interrupt priority bits; device count and phase split; `extern` of every device object; driver, interrupt, name, waiting-device, storage and partition tables with their counts; `KW_DT_<CHOSEN>` and `KW_DT_ALIAS_<NAME>` as `(&kw_dev_x)`; partition and storage enumerations. Only object-like `#define`s. |
| `devicetree_generated.c` | Per device: `static const <cfg> x_cfg = { .member = value, ... };`, optional `static <data> x_data;`, `static struct kw_devstate x_state;`, `const struct kw_device kw_dev_x = { &kw_drv_d, &x_cfg, &x_data, &x_state };`. Then `kw_devices[]` (probe order, with a "needs:" comment per row), `kw_drivers[]`, `kw_irq_table[]`, `kw_devnames[]`, `kw_unbound[]`, `kw_storage[]`, `kw_partitions[]`. Each object is preceded by a comment with the node path, the source file and line, and the compatible that matched. |
| `devicetree_generated.cmake` | `KW_DT_DRIVERS`, `KW_DT_MODULE_DRIVERS`, `KW_DT_DRIVER_SOURCES`, memory map variables. |
| `devicetree_generated.ld` | A `MEMORY { ... }` block from the `/chosen` memory regions. |
| `devicetree_report.txt` | Devices in probe order with driver, phase and `/dev` names; every node that was left out, with the reason; partitions; notes (unused standard properties, aliases without a device). |
| `devicetree_sim.c` (option `--sim`) | Address ranges of the simulated register bus, one per memory-mapped device, with its model (3.9). |
| `kw_compat_ids.h` (option) | The id of every compatible that has a binding; board-independent, part of the module SDK. |

Names: the C identifier of a device is its first node label, otherwise the node name with `@` replaced; two devices with the same identifier are an error that asks for a label.

#### 3.5.4 References between devices

- A pointer to the other device's object where the consumer needs the object: bus controller of a slave device, DMA controller of a host (`.bus = &kw_dev_spi0`, `.dma = &kw_dev_dma0`).
- A bare number where the class has one provider per chip and the call is `kw_clk_enable(id)` [N research/linux-driver-model.md 3.8]: the clock id in `struct kw_res` costs 1 byte instead of a 4-byte pointer plus the id. **The generator must then enforce "one provider per board" for that property**; the prototype reports two clock controllers with id-only consumers as an error. [P]
- A fixed clock is not a device: its rate is copied into the consumer's config.

#### 3.5.5 `/dev` names, `/chosen`, memory map, partitions

- **Names**: an alias pointing at a device gives it the `/dev` name of the alias (`mmc0 = &emmc_dw;` makes `/dev/mmc0`). No alias, no name, no string. The alias also gives code a name that does not depend on which IP the board uses: `KW_DT_ALIAS_MMC0`. Aliases must be written as paths (`= &label;`, no angle brackets), as the specification requires.
- **Chosen**: `stdout-path` (standard; a path, a `&label`, or an alias name, options after `:` ignored) becomes `KW_DT_CONSOLE`; `kw,system-timer`, `kw,boot-device` likewise. An unknown property in `/chosen` is an error.
- **Memory map**: `kw,rom`, `kw,code-ram`, `kw,data-ram` in `/chosen` point at nodes with one `reg` entry; the generator checks that the regions do not overlap and writes `KW_DT_<REGION>_BASE` / `_SIZE`, CMake variables and the linker `MEMORY` block. The boot code checks an image's load address against the same constants.
- **Partitions**: `fixed-partitions` nodes named `partitions`, `partitions-boot1`, `partitions-boot2` below a storage device (for eMMC inside the `mmc-card` child, as upstream). Output: an enumeration made from the labels (`"bl1-a"` gives `KW_PART_BL1_A`) and `kw_partitions[]` rows of 12 bytes: start and count in the storage's unit, a storage index, the eMMC hardware area (0 user, 1 boot 1, 2 boot 2, the PARTITION_ACCESS values [N research/emmc-jedec.md]), a read-only flag. No partition name is stored; boot code uses the enumerators. Checked: one `reg` entry, multiples of the unit, ascending without overlap, unique labels, 32-bit block numbers.

#### 3.5.6 Interrupts

`interrupts` gives plain numbers in the config (`res.irq`). In addition the generator knows handler, line and device of every built-in device and writes `kw_irq_table[]`: one `{ handler, device }` row per line, const, indexed by line number, so the interrupt entry code needs no registration call and no RAM table. Two devices on one line are an error (shared lines would need a different table). Open: the interrupt of a device that waits for a loadable driver (section 4).

#### 3.5.7 Image modes

| Mode | For | Difference |
|---|---|---|
| `full` | firmware | everything above |
| `boot` | BL0, BL1 | The same config and data objects and the same `kw_dev_x` objects, but with `drv` and `state` set to NULL, and **no** `kw_devices[]`, `kw_drivers[]`, `kw_irq_table[]`, `kw_devnames[]`. Boot code calls a driver's hardware functions directly with the device object ([N research/linux-driver-model.md 3.7]: no driver model in BL0). Partition table, storage table, memory map and chosen picks are the same as in the firmware, which is what the shared slot-selection code needs. |

A boot image may also be given an overlay file after the board file (for example one that disables the DMA reference of the eMMC host so that the DMA driver is not needed).

### 3.6 Keeping rodata small

Rules built into the design:

1. Nothing is emitted for a node that is not used. No compatible string, node name, path or property name ever reaches the target. The only strings are the `/dev` names.
2. References are resolved at build time: a pointer, or a 1-byte id where one provider exists.
3. Booleans are packed into one flags member; string-valued properties become constants.
4. The binding states the width of each member and the generator checks the range, so `uint8_t` / `uint16_t` members are safe to use. Order members from wide to narrow by hand: the example eMMC config is 24 bytes as declared [P] and would be 36 if its five narrow members were 32-bit words, 44 if `struct kw_res` were widened too [P arithmetic].
5. Fixed clock rates are folded into the consumer.
6. One driver object and one class table per driver, shared by all its devices; a device costs 16 bytes plus its config, 4 bytes in `kw_devices[]` and 4 bytes of RAM.
7. Units are converted on the host (`timeout-sec` to milliseconds, byte offsets to 512-byte blocks).
8. Tables that an image does not reference are separate objects; with `-fdata-sections` and `--gc-sections` (the flags of today's build [R `Makefile`]) the linker drops them.

Measured for the example board, `arm-none-eabi-gcc -std=c11 -Os -Wall -Wextra -Werror -mthumb -ffreestanding -ffunction-sections -fdata-sections`, `-mcpu=cortex-m0` and `-mcpu=cortex-m3` (identical numbers) [P]:

| Part of `devicetree_generated.o`, firmware image | Bytes | Section |
|---|---|---|
| 11 config structs (8 to 24 bytes each) | 132 | rodata |
| 10 device objects of built-in drivers | 160 | rodata |
| `kw_devices[]`, 11 pointers | 44 | rodata |
| `kw_drivers[]`, 10 pointers | 40 | rodata |
| `kw_irq_table[]`, lines 0 to 7 | 64 | rodata |
| `kw_devnames[]`, 5 rows + 26 bytes of names | 66 | rodata |
| `kw_unbound[]`, 1 row | 8 | rodata |
| `kw_storage[]`, 2 pointers | 8 | rodata |
| `kw_partitions[]`, 5 rows | 60 | rodata |
| **rodata total** | **582** | |
| device object waiting for a loadable driver | 16 | data (RAM + load image) |
| 11 `kw_devstate` | 44 | bss |
| driver data objects (prototype placeholder sizes) | 54 | bss |

Boot image of the same board with drivers `clkc,xspi,spi_nor`: 132 bytes of rodata (3 configs 32, 3 device objects 48, storage table 4, 4 partitions 48), 8 bytes of bss. [P]

For comparison:

| Alternative | Cost for the same board |
|---|---|
| Flattened devicetree blob read at run time | 4,408 bytes for the whole tree, 4,096 with the two disabled nodes removed (structure block 3,504, strings 535, header and empty reservation block 56) [P: `fdt_size.py`, layout rules of chapter 5 [V S1]], plus a parser, plus code in every driver to look properties up by name. |
| Linux-style match tables | 196 bytes per entry [V S5]; one entry and one terminator per driver would be 3,920 bytes for the 10 built-in drivers [P arithmetic], before any device data. |

Further reductions the generator makes possible, not applied in the prototype:

| Idea | Saves | Costs |
|---|---|---|
| Names as `{ char name[7]; uint8_t device_index; }` | 26 bytes here (no separate strings, no pointers) | names limited to 6 characters |
| `kw_devices[]` as an array of device objects instead of pointers | 4 bytes per device | impossible as soon as one device waits for a loadable driver (it must be a RAM object) [N research/linux-driver-model.md 3.2.2 remark 9] |
| Sparse interrupt table (`{ line, handler, device }` for used lines only) | pays when the highest used line number is much larger than the number of users | a search or a second index in the interrupt entry |
| Direct calls instead of `kw_drivers[]` for the few drivers with a real `init` | the table | [N research/linux-driver-model.md 3.2.2 remark 8] |

### 3.7 Build-time matching and run-time matching

**Built-in drivers: matched by the generator.** The binding names the driver object; the generated device object holds `&kw_drv_<driver>`. The firmware contains no match table, no compatible string and no matching code. If two enabled nodes use one driver there are two device objects pointing at the same driver object.

**Loadable driver modules: matched by one 32-bit number.** As worked out with `research/linux-driver-model.md` 3.3 and implemented in the prototype [P]:

1. A node whose driver is given with `--modules` gets its const config as usual, but its device object is a **RAM object with `drv == NULL`** (16 bytes of initialised data), listed last in `kw_devices[]` and in `kw_unbound[]` as `{ id, &kw_dev_x }` (8 bytes).
2. `id` is computed on the build host from the binding's **first** compatible string. A driver that supports several strings therefore still has one id.
3. The module's driver object carries the same number, taken from the generated `kw_compat_ids.h`. `kw_driver_register()` walks `kw_unbound[]`, compares integers, and for every waiting device with that id sets `drv` and calls `probe`.
4. Nothing on the target ever hashes or compares a string.

Id function: use **the same function as for exported symbols** (one implementation in the Python tools, one decision). The prototype uses CRC-32 as computed by Python's `zlib.crc32`, because it is in the standard library and the firmware already needs CRC-32 for images [N design/FRAME.md]; SHA-256 cut to 32 bits (Zephyr's symbol ids [N research/zephyr-structure.md 2.9.3]) and FNV-1a (offset basis `0x811C9DC5`, prime `0x01000193`, xor then multiply per byte [V S7]) are equally easy on the host. All three give distinct ids for the 12 compatibles of the prototype [P]; the generator fails the build when two known compatibles collide. Once modules exist in the field the function cannot change.

Why a hash and not a small integer: a small integer needs a registry that is extended whenever anybody writes a driver, and firmware and module must agree on the registry version; the hash needs no shared state. Cost: 4 bytes instead of 1 or 2 per waiting device and per loadable driver.

Limits to state in the design document: a module can only drive a device that the firmware's devicetree described and for which the firmware build had the binding (it needs the config layout). A module for hardware unknown to the firmware would have to bring its own config and register a device object itself; nothing asks for that yet.

### 3.8 CMake integration

Recipe that was run (2.7.3) [P]; `PROBE` stands for the place of the tool, bindings and `.dtsi` files:

```cmake
# Configure-time recipe that was run with cmake 3.30.1 ("Unix Makefiles") for the research note.
# PROBE was a copy of this directory placed next to this file as ./probe.
cmake_minimum_required(VERSION 3.20)
project(dt_cmake_test C)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(PROBE     ${CMAKE_SOURCE_DIR}/probe)
set(BOARD_DTS ${PROBE}/boards/ref_m3/board.dts)
set(GEN_DIR   ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GEN_DIR})

# 1. C preprocessor (line markers kept), with a dependency file.
execute_process(
    COMMAND ${CMAKE_C_COMPILER} -E -x assembler-with-cpp -nostdinc -undef -D__DTS__
            -I${PROBE}/dts -MD -MF ${GEN_DIR}/board.dts.d -MT board.dts.pre
            -o ${GEN_DIR}/board.dts.pre ${BOARD_DTS}
    COMMAND_ERROR_IS_FATAL ANY)

# 2. Generator.
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${PROBE}/kwdtgen.py ${GEN_DIR}/board.dts.pre
            -b ${PROBE}/bindings -o ${GEN_DIR} --modules xspmi
    COMMAND_ERROR_IS_FATAL ANY)

# 3. Which drivers does this board need? (variables set by the generator)
include(${GEN_DIR}/devicetree_generated.cmake)
message(STATUS "devicetree drivers: ${KW_DT_DRIVERS}")
message(STATUS "devicetree module drivers: ${KW_DT_MODULE_DRIVERS}")
message(STATUS "code RAM: ${KW_DT_CODE_RAM_BASE} + ${KW_DT_CODE_RAM_SIZE}")

# 4. Configure again when any input changes: the files the preprocessor read,
#    the bindings and the generator itself.
file(READ ${GEN_DIR}/board.dts.d depfile)
string(REGEX REPLACE "^[^:]*:" "" depfile "${depfile}")
string(REGEX REPLACE "[ \t\r\n\\\\]+" ";" dep_list "${depfile}")
list(FILTER dep_list EXCLUDE REGEX "^$")
file(GLOB binding_files ${PROBE}/bindings/*.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${dep_list} ${binding_files} ${PROBE}/kwdtgen.py)

add_library(devicetree STATIC ${GEN_DIR}/devicetree_generated.c)
target_include_directories(devicetree PUBLIC ${GEN_DIR} ${PROBE}/include)
target_compile_options(devicetree PRIVATE -std=c11 -Wall -Wextra -Werror)
```

Notes:

- One generator run per image (BL0, BL1, firmware), each into its own directory and with its own options.
- The generator should write an output file only when its content changed (Zephyr's CMake makes its scripts write `.new` files [V S4], presumably to compare before replacing [M]); the prototype always rewrites, so touching an input recompiles the generated file.
- `-MT` must be given, otherwise the dependency file names an object file as target.
- The dependency file covers what the preprocessor read. Files read by the tool itself (`/include/` targets, overlays, bindings, the tool) must be added by hand as above.
- Build-time alternative (decision 8): `add_custom_command(OUTPUT ... DEPFILE ...)`; support of `DEPFILE` for Makefile generators depends on the CMake version [M].

### 3.9 Host unit tests with the same generator

Built and run in the prototype [P] (`boards/sim/board.dts`, `hosttest/`, step 4 of `run.sh`):

1. **A test board is an ordinary board file** whose `reg` values are addresses on the simulated register bus. Any numbers work (the test board uses `0x1000`, `0x2000`, `0x3000`); a test may also reuse the real board file to test the real description.
2. **The generator writes the bus map**: with `--sim` every memory-mapped device whose binding names a `sim-model` gets a row `{ base, size, &model, &device }`:

```c
/* GENERATED by kwdtgen.py from boards/sim/board.dts. Do not edit. */
#include "devicetree_generated.h"
#include "kw/sim_bus.h"

extern const struct kw_sim_model sim_clkc_model;
extern const struct kw_sim_model sim_xuart_model;

const struct kw_sim_region kw_sim_regions[] = {
    { 0x00003000u, 0x00000010u, &sim_clkc_model, &kw_dev_clkc },   /* /bus/clock-controller@3000 */
    { 0x00001000u, 0x00000010u, &sim_xuart_model, &kw_dev_uart0 },   /* /bus/serial@1000 */
    { 0x00002000u, 0x00000010u, &sim_xuart_model, &kw_dev_uart1 },   /* /bus/serial@2000 */
};
const unsigned kw_sim_num_regions = 3;
```

3. **Drivers are compiled unchanged.** They take the base address from their generated config and call `kw_reg_read32(base + OFFSET)`; on the host (`-DKW_SIM`) the same inline function calls the bus, which finds the row and calls the model. The model receives the device object, so it can look at the driver's config and check the driver (the toy UART model fails the test if a byte is sent while the UART's clock bit is off).
4. **Config addresses are integers, never host pointers.** `struct kw_res.base` is `uintptr_t` [N research/linux-driver-model.md]; on a 64-bit host it holds a bus address. Generated C contains no cast.
5. **One devicetree per test program.** A CMake helper (`kw_add_dts_test(name DTS file [OVERLAY file...] SOURCES ...)`) runs the generator into the test's own directory. Variants of one board (the other eMMC host, a missing optional device, a wrong clock) are overlays of a few lines.
6. **Tests of the tool itself** are plain Python `unittest`: accepted syntax, expression results, merge and delete, line markers, each standard-property decoder, one case per error message (63 cases in the prototype), and whole-board runs.
7. **Compile check for every board in the tree**: generate and compile `devicetree_generated.c` with `-Wall -Wextra -Werror` for each board as part of the host test target. This finds a binding that names a member the struct does not have, or a value too large for its member, for boards that have no test.

What the host test of the prototype shows: probe order differs from source order as required; a property value and a binding default both reach the "hardware"; `/dev` lookup by name; `stdout-path` given as an alias name; the interrupt table leads to the right handler and device. Output: `host test: all checks passed`.

### 3.10 Example

All files are in the probe directory. The generated files are the unedited output of the prototype.

#### 3.10.1 SoC file `dts/kwsoc-ref.dtsi` (placeholder SoC)

```dts
/*
 * Reference SoC description for the devicetree-min research probe.
 *
 * EVERYTHING HERE IS A PLACEHOLDER: the real SoC's addresses, interrupt
 * numbers, clock ids and the UART / I2C / SPI / watchdog / SPMI controller IPs
 * are not known. Compatibles that start with "kw,placeholder-" stand for those
 * unknown IPs. Every device is disabled here; a board enables what it uses.
 */
#include "kwsoc-ref-clocks.h"

/ {
	#address-cells = <1>;
	#size-cells = <1>;

	cpus {
		#address-cells = <1>;
		#size-cells = <0>;

		cpu@0 {
			device_type = "cpu";
			compatible = "arm,cortex-m3";
			reg = <0>;
		};

		cpu@1 {
			device_type = "cpu";
			compatible = "arm,cortex-m3";
			reg = <1>;
		};
	};

	/* Memory map used by the boot chain (picked in /chosen by the board). */
	rom: rom@0 {
		reg = <0x00000000 0x4000>;		/* 16 KB: BL0 */
	};

	code_ram: memory@10000000 {
		device_type = "memory";
		reg = <0x10000000 0x40000>;		/* 256 KB: code */
	};

	data_ram: memory@20000000 {
		device_type = "memory";
		reg = <0x20000000 0x20000>;		/* 128 KB: read-write data */
	};

	osc: clock-24000000 {
		compatible = "fixed-clock";
		#clock-cells = <0>;
		clock-frequency = <24000000>;
	};

	soc {
		compatible = "simple-bus";
		#address-cells = <1>;
		#size-cells = <1>;
		ranges;
		interrupt-parent = <&nvic>;

		nvic: interrupt-controller@e000e100 {
			compatible = "arm,v7m-nvic";
			reg = <0xe000e100 0xc00>;
			interrupt-controller;
			#interrupt-cells = <2>;		/* line, priority */
			arm,num-irq-priority-bits = <3>;
		};

		systick: timer@e000e010 {
			compatible = "arm,armv7m-systick";
			reg = <0xe000e010 0x10>;
			clocks = <&clkc KW_CLK_CPU>;
		};

		clkc: clock-controller@40000000 {
			compatible = "kw,placeholder-clkc";
			reg = <0x40000000 0x1000>;
			#clock-cells = <1>;
			clocks = <&osc>;
		};

		uart0: serial@40001000 {
			compatible = "kw,placeholder-uart";
			reg = <0x40001000 0x1000>;
			interrupts = <1 2>;
			clocks = <&clkc KW_CLK_UART0>;
			status = "disabled";
		};

		uart1: serial@40002000 {
			compatible = "kw,placeholder-uart";
			reg = <0x40002000 0x1000>;
			interrupts = <2 2>;
			clocks = <&clkc KW_CLK_UART1>;
			status = "disabled";
		};

		i2c0: i2c@40003000 {
			compatible = "kw,placeholder-i2c";
			reg = <0x40003000 0x1000>;
			interrupts = <3 2>;
			clocks = <&clkc KW_CLK_I2C0>;
			#address-cells = <1>;
			#size-cells = <0>;
			status = "disabled";
		};

		spi0: spi@40004000 {
			compatible = "kw,placeholder-spi";
			reg = <0x40004000 0x1000>;
			interrupts = <4 2>;
			clocks = <&clkc KW_CLK_SPI0>;
			#address-cells = <1>;
			#size-cells = <0>;
			status = "disabled";
		};

		/* Two alternative Synopsys eMMC hosts. A board enables ONE. */
		emmc_dw: mmc@40005000 {
			compatible = "snps,dw-mshc";
			reg = <0x40005000 0x1000>;
			interrupts = <5 1>;
			clocks = <&clkc KW_CLK_MMC_BIU>, <&clkc KW_CLK_MMC_CIU>;
			clock-names = "biu", "ciu";
			fifo-depth = <128>;
			#address-cells = <1>;
			#size-cells = <0>;
			status = "disabled";
		};

		emmc_sdhci: mmc@40006000 {
			compatible = "snps,dwcmshc-sdhci";
			reg = <0x40006000 0x1000>;
			interrupts = <6 1>;
			clocks = <&clkc KW_CLK_MMC_CIU>;
			#address-cells = <1>;
			#size-cells = <0>;
			status = "disabled";
		};

		dma0: dma-controller@40007000 {
			compatible = "arm,pl080", "arm,primecell";
			reg = <0x40007000 0x1000>;
			interrupts = <7 1>;
			clocks = <&clkc KW_CLK_DMA>;
			clock-names = "apb_pclk";
			#dma-cells = <2>;		/* request line, AHB master */
			lli-bus-interface-ahb1;
			mem-bus-interface-ahb1;
			status = "disabled";
		};

		wdt0: watchdog@40008000 {
			compatible = "kw,placeholder-wdt";
			reg = <0x40008000 0x1000>;
			clocks = <&clkc KW_CLK_WDT>;
			status = "disabled";
		};

		spmi0: spmi@40009000 {
			compatible = "kw,placeholder-spmi";
			reg = <0x40009000 0x1000>;
			interrupts = <9 2>;
			clocks = <&clkc KW_CLK_SPMI>;
			#address-cells = <2>;
			#size-cells = <0>;
			status = "disabled";
		};
	};
};
```

`kwsoc-ref-clocks.h` is a list of `#define KW_CLK_UART0 1` style constants, included by this file and by C code.

#### 3.10.2 Board file `boards/ref_m3/board.dts`

```dts
/*
 * Reference board (Cortex-M3) for the devicetree-min research probe.
 * PLACEHOLDER hardware: see dts/kwsoc-ref.dtsi.
 */
/dts-v1/;
#include "kwsoc-ref.dtsi"

#define KB(n) ((n) * 1024)

/ {
	model = "kw reference board (placeholder)";

	/* An alias gives a device its /dev name. */
	aliases {
		uart0 = &uart0;
		i2c0 = &i2c0;
		mmc0 = &emmc_dw;
		nor0 = &nor0;
		wdt0 = &wdt0;
	};

	chosen {
		stdout-path = &uart0;
		kw,system-timer = &systick;
		kw,boot-device = &nor0;
		kw,rom = &rom;
		kw,code-ram = &code_ram;
		kw,data-ram = &data_ram;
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
		spi-max-frequency = <50000000>;

		partitions {
			compatible = "fixed-partitions";
			#address-cells = <1>;
			#size-cells = <1>;

			partition@0 {
				label = "bl1-a";
				reg = <0x00000000 KB(64)>;
				read-only;
			};

			partition@10000 {
				label = "bl1-b";
				reg = <0x00010000 KB(64)>;
				read-only;
			};

			partition@20000 {
				label = "fw-a";
				reg = <0x00020000 KB(448)>;
			};

			partition@90000 {
				label = "fw-b";
				reg = <0x00090000 KB(448)>;
			};
		};
	};
};

&wdt0 {
	status = "okay";
	timeout-sec = <5>;
};

/* Driven by a loadable driver module, not by a built-in driver. */
&spmi0 {
	status = "okay";
};
```

#### 3.10.3 Report (firmware image)

```
devicetree report for out/ref_m3/board.dts.pre  (mode: full)

devices, in probe order:
   0  clkc      /soc/clock-controller@40000000           driver clkc         phase 0
   1  systick   /soc/timer@e000e010                      driver systick      phase 0
   2  uart0     /soc/serial@40001000                     driver xuart        phase 0  /dev/uart0
   3  i2c0      /soc/i2c@40003000                        driver xi2c         phase 1  /dev/i2c0
   4  pmic      /soc/i2c@40003000/pmic@2d                driver xpmic        phase 1
   5  spi0      /soc/spi@40004000                        driver xspi         phase 1
   6  nor0      /soc/spi@40004000/flash@0                driver spi_nor      phase 1  /dev/nor0
   7  dma0      /soc/dma-controller@40007000             driver pl080        phase 1
   8  emmc_dw   /soc/mmc@40005000                        driver dw_mshc      phase 1  /dev/mmc0
   9  wdt0      /soc/watchdog@40008000                   driver xwdt         phase 1  /dev/wdt0
  10  spmi0     /soc/spmi@40009000                       driver xspmi        phase 1  [loadable driver]

nodes with a compatible that were left out:
  /soc/serial@40002000                         status = "disabled"
  /soc/mmc@40006000                            status = "disabled"

partitions:
  bl1-a      on nor0   hw 0  start 0x00000000  count 0x00010000  read-only
  bl1-b      on nor0   hw 0  start 0x00010000  count 0x00010000  read-only
  fw-a       on nor0   hw 0  start 0x00020000  count 0x00070000
  fw-b       on nor0   hw 0  start 0x00090000  count 0x00070000
  fs         on emmc_dw hw 0  start 0x00000000  count 0x00800000

notes:
  (none)
```

#### 3.10.4 Generated header (firmware image)

```c
/* GENERATED by kwdtgen.py from out/ref_m3/board.dts.pre. Do not edit. */
#ifndef KW_DEVICETREE_GENERATED_H
#define KW_DEVICETREE_GENERATED_H

#include "kw/device.h"

/* Memory map (from /chosen). */
#define KW_DT_ROM_BASE 0x00000000u   /* /rom@0 */
#define KW_DT_ROM_SIZE 0x00004000u
#define KW_DT_CODE_RAM_BASE 0x10000000u   /* /memory@10000000 */
#define KW_DT_CODE_RAM_SIZE 0x00040000u
#define KW_DT_DATA_RAM_BASE 0x20000000u   /* /memory@20000000 */
#define KW_DT_DATA_RAM_SIZE 0x00020000u

#define KW_DT_NUM_CPUS 2

#define KW_DT_IRQ_PRIO_BITS 3   /* /soc/interrupt-controller@e000e100 */

/* Devices. kw_devices[] is in probe order: a device comes after everything it needs. */
#define KW_DT_NUM_DEVICES 11
#define KW_DT_NUM_EARLY_DEVICES 3   /* the first 3 are probed before the scheduler starts */
extern const struct kw_device kw_dev_clkc;   /* /soc/clock-controller@40000000 */
extern const struct kw_device kw_dev_systick;   /* /soc/timer@e000e010 */
extern const struct kw_device kw_dev_uart0;   /* /soc/serial@40001000 */
extern const struct kw_device kw_dev_i2c0;   /* /soc/i2c@40003000 */
extern const struct kw_device kw_dev_pmic;   /* /soc/i2c@40003000/pmic@2d */
extern const struct kw_device kw_dev_spi0;   /* /soc/spi@40004000 */
extern const struct kw_device kw_dev_nor0;   /* /soc/spi@40004000/flash@0 */
extern const struct kw_device kw_dev_dma0;   /* /soc/dma-controller@40007000 */
extern const struct kw_device kw_dev_emmc_dw;   /* /soc/mmc@40005000 */
extern const struct kw_device kw_dev_wdt0;   /* /soc/watchdog@40008000 */
extern struct kw_device kw_dev_spmi0;   /* /soc/spmi@40009000: waits for a loadable driver */
extern const struct kw_device *const kw_devices[KW_DT_NUM_DEVICES];

/* Built-in drivers that have at least one device on this board. */
#define KW_DT_NUM_DRIVERS 10
extern const struct kw_driver *const kw_drivers[KW_DT_NUM_DRIVERS];

/* Interrupt line -> handler and device. Lines without a device hold { NULL, NULL }. */
#define KW_DT_NUM_IRQS 8
extern const struct kw_irq_entry kw_irq_table[KW_DT_NUM_IRQS];

/* Devices picked in /chosen. */
#define KW_DT_CONSOLE (&kw_dev_uart0)
#define KW_DT_SYSTEM_TIMER (&kw_dev_systick)
#define KW_DT_BOOT_DEVICE (&kw_dev_nor0)

/* /dev names (from /aliases), sorted by name. */
#define KW_DT_NUM_DEVNAMES 5
extern const struct kw_devname kw_devnames[KW_DT_NUM_DEVNAMES];
#define KW_DT_ALIAS_I2C0 (&kw_dev_i2c0)
#define KW_DT_ALIAS_MMC0 (&kw_dev_emmc_dw)
#define KW_DT_ALIAS_NOR0 (&kw_dev_nor0)
#define KW_DT_ALIAS_UART0 (&kw_dev_uart0)
#define KW_DT_ALIAS_WDT0 (&kw_dev_wdt0)

/* Devices that wait for a loadable driver, with the id of their compatible string. */
#define KW_DT_NUM_UNBOUND 1
extern const struct kw_unbound kw_unbound[KW_DT_NUM_UNBOUND];

/* Storage devices that carry fixed partitions. */
enum kw_dt_storage {
    KW_STORAGE_NOR0,   /* /soc/spi@40004000/flash@0 */
    KW_STORAGE_EMMC_DW,   /* /soc/mmc@40005000 */
    KW_DT_NUM_STORAGE
};
extern const struct kw_device *const kw_storage[KW_DT_NUM_STORAGE];

/* Fixed partitions. The enumerator is the index into kw_partitions[]. */
enum kw_dt_partition {
    KW_PART_BL1_A,   /* "bl1-a" on nor0 */
    KW_PART_BL1_B,   /* "bl1-b" on nor0 */
    KW_PART_FW_A,   /* "fw-a" on nor0 */
    KW_PART_FW_B,   /* "fw-b" on nor0 */
    KW_PART_FS,   /* "fs" on emmc_dw */
    KW_DT_NUM_PARTITIONS
};
extern const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS];

#endif /* KW_DEVICETREE_GENERATED_H */
```

#### 3.10.5 Generated source (firmware image)

```c
/* GENERATED by kwdtgen.py from out/ref_m3/board.dts.pre. Do not edit. */
#include "devicetree_generated.h"
#include "kw/drivers/clkc.h"
#include "kw/drivers/systick.h"
#include "kw/drivers/xuart.h"
#include "kw/drivers/xi2c.h"
#include "kw/drivers/xpmic.h"
#include "kw/drivers/xspi.h"
#include "kw/drivers/spi_nor.h"
#include "kw/drivers/pl080.h"
#include "kw/drivers/dw_mshc.h"
#include "kw/drivers/xwdt.h"
#include "kw/drivers/xspmi.h"

/* /soc/clock-controller@40000000   (kwsoc-ref.dtsi:74)   "kw,placeholder-clkc" */
static const struct clkc_cfg clkc_cfg = {
    .res = { .base = 0x40000000u, .irq = KW_IRQ_NONE, .clk = KW_CLK_NONE, .rst = KW_RST_NONE },
    .osc_hz = 24000000u,
};
static struct kw_devstate clkc_state;
const struct kw_device kw_dev_clkc = { &kw_drv_clkc, &clkc_cfg, NULL, &clkc_state };

/* /soc/timer@e000e010   (kwsoc-ref.dtsi:68)   "arm,armv7m-systick" */
static const struct systick_cfg systick_cfg = {
    .res = { .base = 0xe000e010u, .irq = KW_IRQ_NONE, .clk = 0, .rst = KW_RST_NONE },
};
static struct kw_devstate systick_state;
const struct kw_device kw_dev_systick = { &kw_drv_systick, &systick_cfg, NULL, &systick_state };

/* /soc/serial@40001000   (kwsoc-ref.dtsi:81)   "kw,placeholder-uart" */
static const struct xuart_cfg uart0_cfg = {
    .res = { .base = 0x40001000u, .irq = 1, .clk = 1, .rst = KW_RST_NONE },
    .baud = 115200u,
    .flags = 0,
};
static struct xuart_data uart0_data;
static struct kw_devstate uart0_state;
const struct kw_device kw_dev_uart0 = { &kw_drv_xuart, &uart0_cfg, &uart0_data, &uart0_state };

/* /soc/i2c@40003000   (kwsoc-ref.dtsi:97)   "kw,placeholder-i2c" */
static const struct xi2c_cfg i2c0_cfg = {
    .res = { .base = 0x40003000u, .irq = 3, .clk = 3, .rst = KW_RST_NONE },
    .bus_hz = 400000u,
};
static struct xi2c_data i2c0_data;
static struct kw_devstate i2c0_state;
const struct kw_device kw_dev_i2c0 = { &kw_drv_xi2c, &i2c0_cfg, &i2c0_data, &i2c0_state };

/* /soc/i2c@40003000/pmic@2d   (board.dts:41)   "kw,placeholder-pmic" */
static const struct xpmic_cfg pmic_cfg = {
    .bus = &kw_dev_i2c0,
    .addr = 0x002d,
};
static struct kw_devstate pmic_state;
const struct kw_device kw_dev_pmic = { &kw_drv_xpmic, &pmic_cfg, NULL, &pmic_state };

/* /soc/spi@40004000   (kwsoc-ref.dtsi:107)   "kw,placeholder-spi" */
static const struct xspi_cfg spi0_cfg = {
    .res = { .base = 0x40004000u, .irq = 4, .clk = 4, .rst = KW_RST_NONE },
};
static struct xspi_data spi0_data;
static struct kw_devstate spi0_state;
const struct kw_device kw_dev_spi0 = { &kw_drv_xspi, &spi0_cfg, &spi0_data, &spi0_state };

/* /soc/spi@40004000/flash@0   (board.dts:83)   "jedec,spi-nor" */
static const struct spi_nor_cfg nor0_cfg = {
    .bus = &kw_dev_spi0,
    .max_hz = 50000000u,
    .cs = 0,
};
static struct spi_nor_data nor0_data;
static struct kw_devstate nor0_state;
const struct kw_device kw_dev_nor0 = { &kw_drv_spi_nor, &nor0_cfg, &nor0_data, &nor0_state };

/* /soc/dma-controller@40007000   (kwsoc-ref.dtsi:140)   "arm,pl080" */
static const struct pl080_cfg dma0_cfg = {
    .res = { .base = 0x40007000u, .irq = 7, .clk = 7, .rst = KW_RST_NONE },
    .memcpy_burst = 1,
    .memcpy_width = 32,
    .flags = PL080_F_LLI_AHB1 | PL080_F_MEM_AHB1,
};
static struct pl080_data dma0_data;
static struct kw_devstate dma0_state;
const struct kw_device kw_dev_dma0 = { &kw_drv_pl080, &dma0_cfg, &dma0_data, &dma0_state };

/* /soc/mmc@40005000   (kwsoc-ref.dtsi:118)   "snps,dw-mshc" */
static const struct dw_mshc_cfg emmc_dw_cfg = {
    .res = { .base = 0x40005000u, .irq = 5, .clk = 5, .rst = KW_RST_NONE },
    .dma = &kw_dev_dma0,
    .max_hz = 52000000u,
    .fifo_depth = 128,
    .clk_ciu = 6,
    .dma_req = 3,
    .bus_width = 8,
    .flags = KW_MMC_F_NONREMOVABLE | KW_MMC_F_HS,
};
static struct dw_mshc_data emmc_dw_data;
static struct kw_devstate emmc_dw_state;
const struct kw_device kw_dev_emmc_dw = { &kw_drv_dw_mshc, &emmc_dw_cfg, &emmc_dw_data, &emmc_dw_state };

/* /soc/watchdog@40008000   (kwsoc-ref.dtsi:152)   "kw,placeholder-wdt" */
static const struct xwdt_cfg wdt0_cfg = {
    .res = { .base = 0x40008000u, .irq = KW_IRQ_NONE, .clk = 8, .rst = KW_RST_NONE },
    .timeout_ms = 5000u,
};
static struct kw_devstate wdt0_state;
const struct kw_device kw_dev_wdt0 = { &kw_drv_xwdt, &wdt0_cfg, NULL, &wdt0_state };

/* /soc/spmi@40009000   (kwsoc-ref.dtsi:159)   "kw,placeholder-spmi" */
static const struct xspmi_cfg spmi0_cfg = {
    .res = { .base = 0x40009000u, .irq = 9, .clk = 9, .rst = KW_RST_NONE },
};
static struct kw_devstate spmi0_state;
struct kw_device kw_dev_spmi0 = { NULL, &spmi0_cfg, NULL, &spmi0_state };   /* in RAM: bound when its driver module loads */

/* Probe order. */
const struct kw_device *const kw_devices[KW_DT_NUM_DEVICES] = {
    &kw_dev_clkc,
    &kw_dev_systick,   /* needs: clkc */
    &kw_dev_uart0,   /* needs: clkc */
    &kw_dev_i2c0,   /* needs: clkc */
    &kw_dev_pmic,   /* needs: i2c0 */
    &kw_dev_spi0,   /* needs: clkc */
    &kw_dev_nor0,   /* needs: spi0 */
    &kw_dev_dma0,   /* needs: clkc */
    &kw_dev_emmc_dw,   /* needs: clkc, dma0 */
    &kw_dev_wdt0,   /* needs: clkc */
    &kw_dev_spmi0,   /* needs: clkc */
};

const struct kw_driver *const kw_drivers[KW_DT_NUM_DRIVERS] = {
    &kw_drv_clkc,
    &kw_drv_systick,
    &kw_drv_xuart,
    &kw_drv_xi2c,
    &kw_drv_xpmic,
    &kw_drv_xspi,
    &kw_drv_spi_nor,
    &kw_drv_pl080,
    &kw_drv_dw_mshc,
    &kw_drv_xwdt,
};

const struct kw_irq_entry kw_irq_table[KW_DT_NUM_IRQS] = {
    [1] = { xuart_isr, &kw_dev_uart0 },
    [3] = { xi2c_isr, &kw_dev_i2c0 },
    [4] = { xspi_isr, &kw_dev_spi0 },
    [5] = { dw_mshc_isr, &kw_dev_emmc_dw },
    [7] = { pl080_isr, &kw_dev_dma0 },
};

const struct kw_devname kw_devnames[KW_DT_NUM_DEVNAMES] = {
    { "i2c0", &kw_dev_i2c0 },
    { "mmc0", &kw_dev_emmc_dw },
    { "nor0", &kw_dev_nor0 },
    { "uart0", &kw_dev_uart0 },
    { "wdt0", &kw_dev_wdt0 },
};

const struct kw_unbound kw_unbound[KW_DT_NUM_UNBOUND] = {
    { 0x0947eb49u, &kw_dev_spmi0 },   /* "kw,placeholder-spmi" */
};

const struct kw_device *const kw_storage[KW_DT_NUM_STORAGE] = {
    [KW_STORAGE_NOR0] = &kw_dev_nor0,
    [KW_STORAGE_EMMC_DW] = &kw_dev_emmc_dw,
};

const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS] = {
    [KW_PART_BL1_A] = { .start = 0x00000000u, .count = 0x00010000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = KW_PART_RO },
    [KW_PART_BL1_B] = { .start = 0x00010000u, .count = 0x00010000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = KW_PART_RO },
    [KW_PART_FW_A] = { .start = 0x00020000u, .count = 0x00070000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = 0 },
    [KW_PART_FW_B] = { .start = 0x00090000u, .count = 0x00070000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = 0 },
    [KW_PART_FS] = { .start = 0x00000000u, .count = 0x00800000u, .storage = KW_STORAGE_EMMC_DW, .hw_part = 0, .flags = 0 },
};
```

#### 3.10.6 Generated source (boot loader image, drivers `clkc,xspi,spi_nor`)

```c
/* GENERATED by kwdtgen.py from out/ref_m3_bl0/board.dts.pre. Do not edit. */
#include "devicetree_generated.h"
#include "kw/drivers/clkc.h"
#include "kw/drivers/xspi.h"
#include "kw/drivers/spi_nor.h"

/* /soc/clock-controller@40000000   (kwsoc-ref.dtsi:74)   "kw,placeholder-clkc" */
static const struct clkc_cfg clkc_cfg = {
    .res = { .base = 0x40000000u, .irq = KW_IRQ_NONE, .clk = KW_CLK_NONE, .rst = KW_RST_NONE },
    .osc_hz = 24000000u,
};
const struct kw_device kw_dev_clkc = { NULL, &clkc_cfg, NULL, NULL };

/* /soc/spi@40004000   (kwsoc-ref.dtsi:107)   "kw,placeholder-spi" */
static const struct xspi_cfg spi0_cfg = {
    .res = { .base = 0x40004000u, .irq = 4, .clk = 4, .rst = KW_RST_NONE },
};
static struct xspi_data spi0_data;
const struct kw_device kw_dev_spi0 = { NULL, &spi0_cfg, &spi0_data, NULL };

/* /soc/spi@40004000/flash@0   (board.dts:83)   "jedec,spi-nor" */
static const struct spi_nor_cfg nor0_cfg = {
    .bus = &kw_dev_spi0,
    .max_hz = 50000000u,
    .cs = 0,
};
static struct spi_nor_data nor0_data;
const struct kw_device kw_dev_nor0 = { NULL, &nor0_cfg, &nor0_data, NULL };

const struct kw_device *const kw_storage[KW_DT_NUM_STORAGE] = {
    [KW_STORAGE_NOR0] = &kw_dev_nor0,
};

const struct kw_partition kw_partitions[KW_DT_NUM_PARTITIONS] = {
    [KW_PART_BL1_A] = { .start = 0x00000000u, .count = 0x00010000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = KW_PART_RO },
    [KW_PART_BL1_B] = { .start = 0x00010000u, .count = 0x00010000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = KW_PART_RO },
    [KW_PART_FW_A] = { .start = 0x00020000u, .count = 0x00070000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = 0 },
    [KW_PART_FW_B] = { .start = 0x00090000u, .count = 0x00070000u, .storage = KW_STORAGE_NOR0, .hw_part = 0, .flags = 0 },
};
```

#### 3.10.7 Other generated files (firmware image)

```cmake
# GENERATED by kwdtgen.py from out/ref_m3/board.dts.pre. Do not edit.
set(KW_DT_DRIVERS clkc systick xuart xi2c xpmic xspi spi_nor pl080 dw_mshc xwdt)
set(KW_DT_MODULE_DRIVERS xspmi)
set(KW_DT_DRIVER_SOURCES
    drivers/clock/clkc.c
    drivers/timer/systick.c
    drivers/serial/xuart.c
    drivers/i2c/xi2c.c
    drivers/misc/xpmic.c
    drivers/spi/xspi.c
    drivers/flash/spi_nor.c
    drivers/dma/pl080.c
    drivers/mmc/dw_mshc.c
    drivers/watchdog/xwdt.c
)
set(KW_DT_ROM_BASE 0x00000000)
set(KW_DT_ROM_SIZE 0x00004000)
set(KW_DT_CODE_RAM_BASE 0x10000000)
set(KW_DT_CODE_RAM_SIZE 0x00040000)
set(KW_DT_DATA_RAM_BASE 0x20000000)
set(KW_DT_DATA_RAM_SIZE 0x00020000)
```

```
/* GENERATED by kwdtgen.py from out/ref_m3/board.dts.pre. Do not edit. */
MEMORY
{
    ROM      (rx) : ORIGIN = 0x00000000, LENGTH = 0x00004000
    CODE_RAM (rwx) : ORIGIN = 0x10000000, LENGTH = 0x00040000
    DATA_RAM (rw) : ORIGIN = 0x20000000, LENGTH = 0x00020000
}
```

```c
/* GENERATED by kwdtgen.py: ids of all compatible strings that have a binding.
 * id = CRC-32 (zlib) of the string. A loadable driver puts its id in struct kw_driver. */
#ifndef KW_COMPAT_IDS_H
#define KW_COMPAT_IDS_H

#define KW_COMPAT_ARM_ARMV7M_SYSTICK           0x7465266fu   /* "arm,armv7m-systick" */
#define KW_COMPAT_ARM_PL080                    0x44643e7fu   /* "arm,pl080" */
#define KW_COMPAT_JEDEC_SPI_NOR                0x992225eeu   /* "jedec,spi-nor" */
#define KW_COMPAT_KW_PLACEHOLDER_CLKC          0xfaeda85au   /* "kw,placeholder-clkc" */
#define KW_COMPAT_KW_PLACEHOLDER_I2C           0xca8b3465u   /* "kw,placeholder-i2c" */
#define KW_COMPAT_KW_PLACEHOLDER_PMIC          0x8bb5589eu   /* "kw,placeholder-pmic" */
#define KW_COMPAT_KW_PLACEHOLDER_SPI           0xf9a0d65au   /* "kw,placeholder-spi" */
#define KW_COMPAT_KW_PLACEHOLDER_SPMI          0x0947eb49u   /* "kw,placeholder-spmi" */
#define KW_COMPAT_KW_PLACEHOLDER_UART          0x9f941f95u   /* "kw,placeholder-uart" */
#define KW_COMPAT_KW_PLACEHOLDER_WDT           0xb301c50au   /* "kw,placeholder-wdt" */
#define KW_COMPAT_SNPS_DW_MSHC                 0x0df6b364u   /* "snps,dw-mshc" */
#define KW_COMPAT_SNPS_DWCMSHC_SDHCI           0xd755e149u   /* "snps,dwcmshc-sdhci" */

#endif
```

#### 3.10.8 A driver's side

The config struct of the example UART and its binding:

```c
struct xuart_cfg {
    struct kw_res res;      /* base, irq, clk, rst */
    uint32_t baud;
    uint8_t  flags;         /* XUART_F_* */
};
```

```json
{
  "compatible": "kw,placeholder-uart",
  "driver": "xuart",
  "header": "kw/drivers/xuart.h",
  "sources": ["drivers/serial/xuart.c"],
  "cfg": "struct xuart_cfg",
  "data": "struct xuart_data",
  "isr": "xuart_isr",
  "phase": 0,
  "res": "res",
  "sim-model": "sim_xuart_model",
  "fields": {
    "baud":  {"prop": "current-speed", "default": 115200, "min": 1200, "max": 4000000},
    "flags": {"flags": {"hw-flow-control": "XUART_F_RTSCTS"}}
  }
}
```

The driver reads it without any devicetree API: `const struct xuart_cfg *cfg = dev->cfg;` then `kw_reg_write32(cfg->res.base + OFFSET, value)`.

### 3.11 Prototype inventory

Directory `research/devicetree-min-probe/` (outside the repository's tracked tree; `.snapshots/` is in `.git/info/exclude` [R]).

| Path | Content |
|---|---|
| `kwdtgen.py` | 1,731 lines: include and line-marker handling 93, tree 102, subset parser 511, standard-property helpers 181, bindings and ids 63, selection / member evaluation / ordering / aliases / chosen / partitions 424, C output and command line 314 |
| `test_kwdtgen.py` | self-test; `--list` prints every rejected construct with its message |
| `fdt_size.py` | size of the equivalent flattened blob |
| `bindings/*.json` | 12 bindings, 175 lines |
| `dts/`, `boards/ref_m3/`, `boards/sim/` | the example SoC and board, the host-test board |
| `include/kw/` | prototype headers: device model shapes of `linux-driver-model.md` 3.2.1, `kw_irq_entry`, `kw_partition`, register access, simulated bus |
| `hosttest/` | bus, two toy IP models, two toy drivers, test program. The toy register maps are invented for the test. |
| `out/` | generated files of the three runs |
| `cmake_recipe_CMakeLists.txt` | the recipe of 3.8 |
| `run.sh` | regenerates everything, compiles for Cortex-M0 and Cortex-M3, runs the host test and the self-test |

Command line of the prototype: `kwdtgen.py <board.dts.pre> [overlay ...] -b <bindings dir> [-I <dir>] [--drivers a,b] [--modules m] [--mode full|boot] [--sim] [--compat-ids <file>] -o <out dir>`.

Known gaps of the prototype (not design decisions): unknown keys in a binding file are not reported; outputs are always rewritten; non-empty `ranges`, `interrupts-extended`, array-valued members and byte-string members are not implemented; overlapping `reg` ranges of two devices are not detected; partitions are not checked against the size of the storage device.

### 3.12 Traps

1. **Preprocessor flags** (2.7.1): without `-x assembler-with-cpp` every `#address-cells` line is an error; without `-undef` identifiers such as `__arm__` are replaced inside the devicetree.
2. **A leading zero is octal in dtc** (`<010>` is 8). The subset rejects it; never "fix" the tool to read it as decimal, the same file would then mean something else to dtc.
3. **`<-1>` is a syntax error; negative values need parentheses**, are stored in two's complement, and comparisons inside expressions are unsigned.
4. **Order inside a node is fixed**: properties, then children; `/delete-property/` with the properties, `/delete-node/` with the children.
5. **`&label` means two things**: inside `< >` a reference to the node, outside a path string. `/aliases` wants the second form.
6. **`#address-cells` / `#size-cells` belong to the parent** and describe the children's `reg`. An I2C or SPI controller node needs `<1>` and `<0>` or its children are rejected.
7. **The unit address is hexadecimal without `0x`** and must repeat the first `reg` address: `pmic@2d` with `reg = <0x2d>`.
8. **A forgotten config member is silently zero** (2.7.2).
9. **Bare-number references need a single provider** (3.5.4).
10. **Partition enumerator values differ between images** when the images do not contain the same storage devices. Never pass a partition index from one image to another; pass storage, area and start, or the label's meaning.
11. **The compatible-id function is binary interface** between firmware and modules (3.7), like the layout of the config structs: a module built against an older binding must be refused. The symbol-id scheme with an ABI tag [N design/FRAME.md] should cover the config struct layout of the driver's binding as well.
12. **A boot-mode device object has `drv == NULL`**: code that goes through the driver model must not be linked into a boot loader.
13. **`reg` of a device on I2C / SPI / SPMI is not a memory address.** A binding that asks for a translated address there gets an error; it must say `"local": true`.
14. **Disabled parent, enabled child**: the child is left out (and reported), unlike in Zephyr. A board that enables a slave device but forgets its bus sees it only in the report; the design may prefer an error.
15. **Firmware that is linked without `--gc-sections`** (today's module host [R `Makefile`]) keeps every generated table, referenced or not.
16. **Placeholders**: nothing in the example describes real hardware.

## 4. Open questions / unverified items

### 4.1 Decisions for the design phase

1. Own subset parser (prototype) or vendored `dtlib.py` (decision 1).
2. Config structs declared by hand or generated from the bindings (3.4.3). This also decides how trap 8 is closed.
3. Generation at configure time or at build time (decision 8).
4. The id function shared with the exported-symbol table (3.7); owned jointly with the module-format design.
5. How a boot loader image states its drivers: a list in CMake (prototype), tags in the devicetree in the style of the upstream `bootph-*` flags (2.4), or a per-image overlay; and whether a boot image should carry device objects at all or only configs.
6. Interrupts of a device that waits for a loadable driver: the const interrupt table cannot hold a handler that does not exist at link time. Options: a small RAM table for exactly those lines, or a generated trampoline row that calls through a pointer set at probe.
7. Should phase 0 be a property of the driver (prototype) or follow from `/chosen` (only the console UART and the system timer are early)?
8. Error or silent skip for an enabled node under a disabled bus (trap 14).
9. Whether the firmware needs partition names at run time (shell, file system mount); the prototype stores none.
10. RISC-V: the upstream CLINT binding uses `interrupts-extended`, which the subset rejects; whether machine timer and software interrupts are described in the devicetree at all or belong to the architecture code is open, as is the interrupt controller (PLIC or CLIC) and its specifier format.
11. Whether `KW_CFG_NUM_CORES` and the CPU kind should come from `/cpus` (the prototype only counts enabled CPU nodes).

### 4.2 Not verified

| Item | Status |
|---|---|
| That dtc accepts every file the subset accepts, and computes the same expression values | Derived from reading dtc's grammar and lexer [V S3]; **not run**: dtc is not installed. The 22 expression results in the self-test are my reading of that grammar. |
| dtc's behaviour when `/delete-node/` or `/delete-property/` names something that does not exist | [M] believed silent; the subset makes it an error |
| That dtc does not enforce the 31-character limits; which escape sequences dtc accepts in strings | [M]; only the list of checks and the lexer patterns were read |
| Where `reg-names` and `interrupt-names` are defined | [M]; common practice, source not read |
| `interrupt-parent` being inherited from ancestors in Linux, and Linux not creating devices below a disabled bus | [M] |
| Children of an I2C controller use `#address-cells = <1>`, `#size-cells = <0>` | [M]; the dt-schema file was read only for `clock-frequency` |
| `DEPFILE` of `add_custom_command` with Makefile generators | [M] |
| Maximum interrupt line numbers (width of the `irq` member): 32 lines on ARMv6-M, up to 240 on ARMv7-M, larger on RISC-V controllers | [M]; `uint16_t` as in `struct kw_res` is safe either way |
| The value of Zephyr's `NOSYSDEF_CFLAG` variable | not read; the need for `-undef` was measured instead (2.7.1) |
| devicetree.org release list | [V*] summarising fetch; the tag list was checked directly |
| All sizes | [P] on prototype structures whose data members are placeholders; real config structs will differ by a few bytes per device |
| Real SoC: every address, interrupt number, clock id, memory size, the controller IPs behind the `kw,placeholder-*` strings | unknown; placeholders |
| The compatible string for DMA-250 | none found upstream [N research/dma250.md]; a project-local string is needed |
| RISC-V builds | no RISC-V compiler here; the generated C is plain C11 and was compiled only for Cortex-M0, Cortex-M3 and the host |
