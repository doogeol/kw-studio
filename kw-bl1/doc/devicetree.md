# The devicetree of a board

The hardware facts of BL1 are devicetree text. A chip describes itself in `soc/<soc>/soc.dtsi`, a board in
`boards/<board>/board.dts`; `scripts/kwdtgen.py` turns the two into C while the project is configured. This page is the reference:
the notation, every property, the bindings, the output, the errors. "Contract n" is a section of `doc/boot-contract.md`.

## From the board to C

1. `cmake/kw_chain.cmake` follows `boards/<board>/board.cmake` to the chip and both to their bases.
2. `cmake/kw_dts.cmake` runs the C preprocessor over `#include <board.dts>`. The include path holds the directories of the chip,
   `soc/`, those of the board, `boards/`, `dts/common/`, derived before base. So `#include <soc.dtsi>` in a board file finds the file
   of the board's own chip, and `#define`, `#if` and comments work as in C.
3. `scripts/kwdtgen.py` checks the tree against the bindings in `dts/bindings/` and writes into `<build>/gen/`:

| File | Content |
|---|---|
| `devicetree_facts.h` | one `#define KW_DT_...` per line, numbers without suffix: for C, assembly and the linker script |
| `devicetree_generated.h`, `.c` | a configuration structure per driver, a device object per enabled device, table declarations, `KW_DEV_<ROLE>` and typed handle constants |
| `devicetree_generated.cmake` | the driver sources of the build, the files that were read |

A change of any file that was read configures the build again by itself, and so does a new header or devicetree file in a directory of the
chain, which may take the place of an inherited one. `<build>/gen/commands.txt` has the two command lines.

A driver takes the numbers of its device from the device object; the rest of the code takes facts about CPU, memory and media.
`doc/drivers.md` describes objects and drivers.

## Notation

A small subset of devicetree source:

- `/ { ... };` any number of times (merged). A node is `label: name@address { ... };`, extended anywhere with `&label { ... };`.
  Later text wins, property by property; that is how a derived file changes its base. Inside one pair of braces a name stands once.
  A node has at most one label.
- A property is `name;` (true), `name = <1 0x20 (1 << 4)>;`, `name = "text";` or `name = &label;`. An expression stands in
  parentheses and knows `+ - * / << >> | & ~`.
- `/delete-node/ &label;`, and inside a node `/delete-node/ name;` and `/delete-property/ name;`. A node is named after its address:
  the number behind `@` is the one `reg` begins with. So a device that moves is deleted and written again.
- `status = "disabled"` or `"okay"`. A chip declares its devices disabled, a board enables those it uses.
- `/dts-v1/;`, `model`, `device_type`, `ranges`, `#address-cells`, `#size-cells` are accepted and ignored.

Everything else is an error, never a warning.

## Properties outside of devices

| Property | Where | Meaning | Fact `KW_DT_...` |
|---|---|---|---|
| `kw,chip-id` | root | chip id (contract 9.2) | `CHIP_ID` |
| `kw,cpu-accept` | root | bit n: firmware of CPU kind n runs here | `CPU_ACCEPT` |
| `kw,board-id` | root, in `board.dts` | board id; 0 = built for every board of the chip | `BOARD_ID` |
| `kw,code-ram`, `kw,data-ram` | `chosen` | `&node` of the memory, two different ones; data RAM holds at least the first 48 bytes of the shared block and the 4096 bytes of the loader data area (contract 5, 6) | `CODE_RAM_BASE`, `_SIZE`, `DATA_RAM_BASE`, `_SIZE` |
| `kw,loader-ram-size` | `chosen` | loader area at the end of code RAM, smaller than code RAM | `LOADER_RAM_SIZE` |
| `kw,boot-media` | `chosen` | media with firmware slots, the one searched first at the front: 1 eMMC boot areas, 2 eMMC user area, 3 SPI NOR | `BOOT_MEDIA`, `BOOT_EMMC` (0, 1, 2), `BOOT_NOR` |
| `kw,boot-mmc`, `kw,boot-flash` | `chosen` | the devices of these media | `KW_DEV_BOOT_MMC`, `KW_DEV_BOOT_FLASH` |
| `kw,recovery-uart` | `chosen` | BL1 has a stream of its own on this UART | `BOOT_STREAM`, `KW_DEV_RECOVERY_UART` |
| `kw,watchdog`, `kw,clock` | `chosen` | watchdog, clock controller that BL1 uses | `HAS_WATCHDOG`, `HAS_CLOCK`, `KW_DEV_WATCHDOG`, `KW_DEV_CLOCK` |
| `kw,vector-relay` | `cpus` | the CPU has no vector base register (contract 5.5); `dts/common/armv6-m.dtsi` sets it | `VECTOR_RELAY` |
| `kw,clock-hz` | `cpus` | highest CPU clock BL1 runs with, at least 1000 | `CLOCK_HZ` |
| `kw,poll-cycles`, `kw,loop-cycles` | `cpus` | fewest CPU cycles of one turn of a poll loop, of the delay loop, at least 1 | `POLL_CYCLES`, `LOOP_CYCLES` |
| `kw,cpu-kind` | `cpus` | CPU kind in the header of this BL1 (contract 9.1) | `CPU_KIND` |

The node `cpu@0` names the CPU as `"arm,<KW_CPU>"`, or `"riscv"`; it has to agree with `KW_CPU` in `soc.cmake`, which the compiler
gets.

## Devices

| `compatible` | Driver | Properties besides `reg` |
|---|---|---|
| `snps,dw-mshc` | `drivers/mmc/dw_mshc.c` | `kw,fifo-offset` (0x100 or 0x200), and those of every eMMC host |
| `snps,dwcmshc-sdhci` | `drivers/mmc/dwcmshc.c` | `kw,power-byte`, and those of every eMMC host |
| every eMMC host | | `kw,div-id`, `kw,div-xfer` (dividers in the encoding of the IP: at most 400 kHz, at most 20 MHz), `kw,power-ms` (default 1), `kw,input-hz` (the clock they divide, where it is not `kw,clock-hz`: for the tests, the code does not use it) |
| `kw,placeholder-spi` | `drivers/spi/xspi.c` | `kw,divider` (value n of its register: input clock / (2 x (n + 1))) |
| `jedec,spi-nor` | `drivers/flash/spi_nor.c` | none; a child of the SPI controller with `reg = <0>` |
| `kw,placeholder-uart` | `drivers/serial/xuart.c` | `kw,divider` (input clock / baud) |
| `kw,placeholder-clkc` | `drivers/clock/clkc.c` | `kw,pll-hz` (target; 0 = not known yet, then no board can use the controller), `kw,erratum-pll-slow-lock` |
| `kw,placeholder-sys` | none | registers that only a hook of the chip or board uses; no `status` |

A labelled device gives `KW_DT_<LABEL>_<MEMBER>` for each of its numbers, whether it is enabled or not. The boards share the labels
`emmc0`, `spi0`, `nor0`, `uart0` and `clkc`. A driver in the build gives `KW_DT_HAS_<DRIVER>` and its errata and targets as
`KW_DT_<DRIVER>_<PROPERTY>`. The facts of a labelled device are for the hooks of chips and boards and for the tests:
`scripts/check_names.py` refuses them everywhere else, because code that uses one serves that one device only.

## Bindings

`dts/bindings/<class>/<driver>.json` describes a driver:

```json
{
  "compatible": "kw,placeholder-uart",
  "driver": "xuart",
  "class": "serial",
  "source": "drivers/serial/xuart.c",
  "cfg": [
    {"name": "base", "type": "u32", "reg": 0},
    {"name": "div", "type": "u32", "prop": "kw,divider", "min": 1, "max": 1048575}
  ]
}
```

- An entry of `cfg` is a member of `struct <driver>_cfg`. Its value is the address in `reg` (`"reg": 0`), a property (`"prop"`), or
  the device whose child the node is (`"parent": true`). `type` is `u8`, `u16`, `u32`, or `dev` for another device, whose class
  `"class"` names. A number may have `default`, `min`, `max`, `enum`; `"offset": true` says that it is the offset of a register, which
  has to lie inside `reg`.
- `"defines"` lists properties that become `#define`s instead: a text is a flag (an erratum), `{"prop", "default"}` a number.
- `dts/bindings/classes.json` lists the classes in the order in which their drivers are linked: the operations, the header, sources
  common to all drivers of the class, and the `cfg` entries that all of them have.
- A binding of the class `none` has only `compatible` and `class`.

### Handle generation

The order of enabled devices in the tree determines slots 1 through 255, with each bus preceding its
children. The existing class order still determines the link order. Use `KW_HANDLE(BOOT_FLASH)` with
`<kw/typed.h>` for a role. A role with no device gets slot zero of its own class. Generated
`KW_DT_CLASSES` and `KW_DT_DEVICES` expand into declarations and comparisons at compile time.
Class names match `[a-z][a-z0-9_]*`. The upper-case name of an enabled label must be unique and
distinct from every role and `ABSENT`. See [driver examples](drivers.md#checked-handles).

## Errors

One line `file:line: error: Enn: text`; the configuration stops.

| | |
|---|---|
| E01 | syntax, something outside the subset, or a name twice inside one pair of braces |
| E02, E03 | `&label` that no node has; a label on two nodes, or two on one |
| E04 | a cell is no integer or does not fit in 32 bits |
| E05 | an enabled device that no binding knows; a node below `soc` without `compatible` |
| E06, E07, E08 | a property that nobody knows; that is missing; of the wrong kind or outside its range |
| E09 | `kw,code-ram` or `kw,data-ram` is missing or names no memory |
| E10 | a role in `chosen` names a disabled device or one of another class |
| E11, E12 | two enabled devices of one driver; an enabled device that nothing uses |
| E13 | an enabled device on a disabled bus |
| E14 | `kw,boot-media` does not fit `kw,boot-mmc` and `kw,boot-flash`, or names a medium twice |
| E15 | a memory or the registers of a device: empty, no multiple of 4, not at the address in the name of the node, or overlapping (a disabled device may lie where another one is); code RAM and data RAM are one node; data RAM or code RAM is too small for BL1 |
| E16 | the `cpu` nodes do not fit `KW_CPU`, or are not numbered from 0 |
| E17 | something to delete does not exist |
| E18 | invalid binding, duplicate fact, ambiguous handle or more than 255 enabled devices |
