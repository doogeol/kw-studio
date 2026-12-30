# The devicetree of kw-rom

Every fact about hardware stands in a devicetree: `soc/<soc>/soc.dtsi` for the chip, `boards/<board>/board.dts` for the board. When a
build is configured, `cmake/kw_dts.cmake` lets the C preprocessor join the files and `scripts/kwdtgen.py` turn the result into C. The
ROM itself never reads a devicetree: it sees constants.

| File in `build/<preset>/gen/` | Content |
|---|---|
| `devicetree_facts.h` | one `#define KW_DT_...` per number, for C, assembly and the linker script |
| `devicetree_generated.h`, `.c` | configuration structures, checked API declarations, typed slots, one object per enabled device and roles `KW_DEV_...` |
| `devicetree_generated.cmake` | the driver sources of these devices, the files that were read, numbers the build needs |
| `commands.txt` | the two commands that made them |
| `kw_levels.h` | the files of SoC, board and their bases, as comments: a new one builds every object again |

Each enabled driver node has a slot from 1 to 255. Slot zero denotes absence. Upper-case labels form the
names accepted by KW_HANDLE alongside BOOT_MMC, BOOT_FLASH, RECOVERY_UART and WATCHDOG. Keep these names
unique after conversion to upper case. ABSENT is reserved. A slot applies to the current build only.

A device that the board does not enable has no object, and its driver is not compiled. How the code uses the objects:
[drivers.md](drivers.md). How to describe a new chip or board: [GUIDE.md](GUIDE.md), section 5.

## Notation

A subset of the usual devicetree source, after the preprocessor, so `#include`, `#define`, `#if` and comments work.

- `/ { ... };` any number of times, `[label:] name[@unit] { ... };`, and `&label { ... };` at the top level. They are merged; for a
  property the later text wins.
- `name;` (true), `name = <c c ...>;`, `name = "text";`, `name = &label;`. A cell is a number (decimal or 0x), `&label`, or an
  expression in parentheses with `+ - * / << >> | & ~`, as in C; a division of or by a negative number is refused.
- `/delete-node/ &label;` at the top level; `/delete-node/ name;` and `/delete-property/ name;` inside a node.
- `status = "okay"` or `"disabled"`; without it a device is enabled. SoC files disable every device, the board enables its own.
- `reg` is `<base size>` below `soc`, `<n>` for a cpu and for a device on a bus. The name of the node ends in `@` and the first number of
  `reg`, in hexadecimal without `0x`: a device that moves is deleted and written again.
- `/dts-v1/;`, `model`, `device_type`, `ranges`, `#address-cells` and `#size-cells` are accepted and mean nothing here.

## Properties that belong to no device

| Where | Property | Written as |
|---|---|---|
| root | `kw,chip-id`, `kw,rom-version`, `kw,cpu-accept`, `kw,board-id` | `KW_DT_CHIP_ID`, `KW_DT_ROM_VERSION`, `KW_DT_CPU_ACCEPT`, `KW_DT_BOARD_ID` |
| chosen | `kw,rom`, `kw,code-ram`, `kw,data-ram` = the node of the region | `KW_DT_ROM_BASE`, `_SIZE`, `KW_DT_CODE_RAM_...`, `KW_DT_DATA_RAM_...` |
| cpus | the `cpu@n` nodes; `compatible` is `"arm,<KW_CPU>"` or `"riscv"` | `KW_DT_NUM_CPUS` |
| cpus | `kw,vector-relay` (from `dts/common/`) | `KW_DT_VECTOR_RELAY` 0 or 1 |
| cpus | `kw,reset-hz`, `kw,poll-cycles`, `kw,loop-cycles`; optional `kw,coreid-reg` | `KW_DT_RESET_HZ`, `KW_DT_POLL_CYCLES`, `KW_DT_LOOP_CYCLES`, `KW_DT_COREID_REG` |
| chosen | `kw,boot-media`: 1 eMMC boot areas, 2 eMMC user area, 3 SPI NOR, in the order of the ROM | `KW_DT_BOOT_MEDIA`, first in bits 7:0; `KW_DT_BOOT_EMMC` 0, 1, 2; `KW_DT_BOOT_NOR` 0, 1 |
| chosen | roles: `kw,boot-mmc`, `kw,boot-flash`, `kw,recovery-uart`, `kw,watchdog` = the device | `KW_DEV_BOOT_MMC`, `KW_DEV_BOOT_FLASH`, `KW_DEV_RECOVERY_UART`, `KW_DEV_WATCHDOG`; `KW_DT_BOOT_STREAM`, `KW_DT_HAS_WATCHDOG` 0, 1 |

Every labelled device also gives `KW_DT_<LABEL>_<MEMBER>` for each number of its configuration, enabled or not. These are for the
hooks of SoC and board and for the tests: a driver takes its numbers from the device it is given, and `scripts/check_names.py` refuses
them in common code. Every driver in the build gives `KW_DT_HAS_<DRIVER>`.

## Bindings

`dts/bindings/<class>/<driver>.json` says which driver serves a `compatible` and which properties the device has:

| Key | Meaning |
|---|---|
| `compatible`, `class`, `driver`, `source` | the source is a path from the folder of the project |
| `cfg` | members of `struct <driver>_cfg`: `name`, `type` (`u8`, `u16`, `u32`, `dev`) and where the value comes from: `"prop"`, `"reg": 0` (the address), or, for a `dev`, `"parent"`: the class of the bus the device must stand on. Optional: `default`, `min`, `max`, `enum` |
| `defines` | errata (a property name, 0 or 1) and numbers (`prop`, `default`), written as `KW_DT_<DRIVER>_<PROPERTY>`; they take no room in the ROM. `kw,input-hz` of the eMMC hosts is the clock that their dividers divide, where it is not `kw,reset-hz`: the tests compute the card clock with it |

`dts/bindings/classes.json` holds what the drivers of a class share: the type of their function table, its header, common sources
and common members. Class `none` is for registers that only a hook uses: the node gives its address, `KW_DT_<LABEL>_BASE`, has no
driver and no `status`.

## Errors

`file:line: error: Enn: text`; the configuration stops. The line is one of the files above.

| | |
|---|---|
| E01 | syntax, or a construct outside the notation |
| E02 | `&label` that no node has |
| E03 | one label on two nodes |
| E04 | a cell is no integer of 32 bits |
| E05 | no binding knows the `compatible` of an enabled device, or a device has none |
| E06 | a property or a node that has no meaning at this place; on disabled devices too |
| E07 | something required is missing: a property, or the label of an enabled device |
| E08 | a value of the wrong kind or outside the range of the binding |
| E09 | a memory region of `chosen` is missing or has no `reg` |
| E10 | a role names a device that is not enabled or of another class |
| E11 | two enabled devices for one driver: a driver keeps its state in static variables |
| E12 | an enabled device that no role and no other device uses |
| E13 | an enabled device whose bus is not enabled, or a device on the wrong kind of bus, or on a bus although it belongs to the CPU |
| E14 | `kw,boot-media` and the roles do not fit together, or a medium is named twice |
| E15 | a memory region or an enabled device is empty, not aligned to 4, goes beyond 32 bits or overlaps another; the name of a node says another address than its `reg` |
| E16 | no cpu, wrong numbers, or a cpu that is not the one `soc.cmake` tells the compiler; `kw,cpu-accept` without the kind of this cpu or with one it cannot execute; a Cortex-M0 without `kw,vector-relay` |
| E17 | something to delete does not exist |
| E18 | invalid binding or class, duplicate name, reserved label or more than 255 enabled devices |
