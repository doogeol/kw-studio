# kw-rom: the ROM code (BL0)

The first program a chip runs after reset. It lives in 16 KiB of mask ROM and can never be changed after tape-out. It
finds a BL1 or, without one, the firmware in eMMC or SPI NOR, loads it to RAM, checks it and jumps to it. With nothing to
start it takes an image over a UART. It never writes to storage.

The check is a CRC-32: it finds damage, not an attacker. This is not secure boot.

## The rule of separation

The ROM code, the BL1 and the firmware are three separate projects that share nothing: no source, header, build file,
script or test, and no path of this folder leads out of it. The only connection is the written boot contract, version
1.0: image format, places in storage, shared block in RAM, state at the jump. `include/kw/boot_share.h` holds this project's own
copy of its numbers. `scripts/check_alone.py` checks the rule and is one of the tests.

"Contract n.m" in the sources and documents is a clause of that text. It belongs to none of the three projects and is
therefore not in this folder: it is the document "Boot contract 1.0: ROM code, BL1, firmware", file `boot-contract.md` in the
`docs` folder of the repository. Nothing needs it to build or test, but nobody can review or port the ROM without it:
**whoever hands this folder on hands over the contract with it.**

## Build and test

Needed: CMake 3.21 or later, make or Ninja, Python 3.8 or later, `arm-none-eabi-gcc` 13.3.1, and a C compiler of this
computer for the host tests. Nothing is downloaded or installed.

    cmake --preset ref_m0-make              # configure for the reference board
    cmake --build --preset ref_m0-make      # build/ref_m0-make/rom.bin: exactly the size of the ROM, all checks passed
    ctest --preset ref_m0-make              # the machine code on an emulator, and tests of the build checks
    cmake --preset host-make && cmake --build --preset host-make
    ctest --preset host-make                # the C code on this computer, freezing, and the folder built alone

These presets use make. The same names without `-make` use Ninja. The tests of a Cortex-M0 preset take about 20 s of CPU time
(`ref_m0_t` 30 s), those of `host` about a minute and a second one for `tools.alone`, which builds a copy of the folder:
`ctest --preset host-make -LE alone` leaves that one out.

A preset has the name of its board, a directory of `boards/`; the board names its SoC.

| Preset | SoC | Tests |
|---|---|---|
| `ref_m0`, `ref_m0_h` | Cortex-M0 with each of the two eMMC hosts | emulator |
| `ref_m0_s` | a derived chip on the reference board: one core, less RAM, DWC_mshc at another address | emulator, also against its base |
| `ref_m0_n` | the reference chip on a derived board (SPI NOR only) | emulator, also on the base of the board |
| `ref_m0_s_n` | the derived chip on the derived board | emulator, also against both bases |
| `ref_m0_r2` | a silicon revision with an erratum | emulator, also against its base |
| `ref_m0_t` | a test chip with hooks and another reset clock, on a board with straps | emulator, also against both bases |
| `ref_m3`, `ref_m4f`, `ref_m7f` | Cortex-M3, M4, M7 | build checks only: the emulator is a Cortex-M0 |
| `ref_rv32` | RISC-V draft | none: reports "not built" without a RISC-V compiler |
| `host` | - | C tests, all devicetrees, tools |

## How it is built up

    include/kw/rom.h     boot flow          subsys/boot, subsys/stream
                             |  names roles: KW_DEV_BOOT_FLASH, KW_DEV_RECOVERY_UART, ...
    include/kw/drivers/  classes            mmc, spi, flash, serial, watchdog: a table of functions each
                             |
                         drivers            drivers/<class>/<driver>.c, chosen by the devicetree
                             |  numbers of the device: addresses, dividers, errata
                         devicetree         soc/<soc>/soc.dtsi + boards/<board>/board.dts -> scripts/kwdtgen.py

A chip or board is described, not programmed: its devicetree says which devices there are and with which numbers, and the build
compiles the drivers of these devices only. What cannot be said by a number is a hook, a function that the chip or the board
supplies. The ROM itself contains no name and no `if` about a chip.

## Size

Bytes, `arm-none-eabi-gcc` 13.3.1, SPI controller and UART still placeholders. `rom.bin` has always 16,384 bytes; "used" is
what is not filler, with the 16 bytes of the end record. RAM: 532 bytes of `.bss`, no `.data`; the deepest stack seen in the
emulator is 528 bytes of the 1,024 guaranteed.

| Part | Budget | `ref_m0` | `ref_m0_h` | `ref_m0_r2` | `ref_m0_s` | `ref_m0_n` | `ref_m0_s_n` | `ref_m0_t` | `ref_m3` | `ref_m4f` | `ref_m7f` |
|---|---|---|---|---|---|---|---|---|---|---|---|
| vector table | 192 | 192 | 192 | 192 | 192 | 192 | 192 | 192 | 64 | 64 | 64 |
| reset, parking, relay, jump | 256 | 164 | 164 | 164 | 92 | 164 | 92 | 164 | 140 | 140 | 140 |
| main flow, end record | 512 | 372 | 372 | 372 | 372 | 344 | 340 | 388 | 336 | 336 | 336 |
| images: checks, order, load, start | 1,024 | 792 | 800 | 792 | 792 | 792 | 792 | 800 | 808 | 824 | 820 |
| CRC-32, delay, memcpy | 256 | 172 | 172 | 172 | 172 | 172 | 172 | 174 | 172 | 172 | 172 |
| medium layer | 352 | 320 | 320 | 320 | 320 | 228 | 228 | 320 | 332 | 332 | 332 |
| eMMC device | 640 | 560 | 560 | 560 | 560 | 0 | 0 | 560 | 552 | 552 | 552 |
| eMMC host | 896 | 466 | 498 | 482 | 498 | 0 | 0 | 474 | 444 | 456 | 444 |
| SPI NOR | 320 | 304 | 304 | 304 | 304 | 304 | 304 | 304 | 316 | 318 | 316 |
| SPI controller (placeholder) | 512 | 90 | 90 | 90 | 90 | 90 | 90 | 90 | 78 | 78 | 78 |
| UART (placeholder) | 512 | 154 | 154 | 154 | 154 | 154 | 154 | 154 | 126 | 126 | 126 |
| stream | 192 | 128 | 128 | 128 | 128 | 128 | 128 | 128 | 132 | 132 | 132 |
| device objects and their numbers | 128 | 60 | 60 | 60 | 60 | 40 | 40 | 60 | 60 | 60 | 60 |
| hooks | 1,024 | 0 | 0 | 0 | 0 | 0 | 0 | 84 | 0 | 0 | 0 |
| padding | - | 6 | 2 | 6 | 2 | 4 | 4 | 8 | 0 | 2 | 0 |
| **used** | 6,816 | **3,780** | **3,816** | **3,796** | **3,736** | **2,612** | **2,536** | **3,900** | **3,560** | **3,592** | **3,572** |

The budgets are in `scripts/budget.txt`; `scripts/check_size.py` fails the build over any of them, or above 8,192 bytes in all.

## The guards of a storage access

No single mistake may let a number from a header reach a wrong place of a medium or of RAM. Between the header and the wires there
are four checks, in four functions, each with a limit of its own; none of them trusts the one before.

| Guard | Where | Checks | Refused as |
|---|---|---|---|
| R1 header | `hdr_check()` | sizes, load address and entry against the slot and the code RAM | 0x18 |
| R2 window | `medium_read()` | the slot number, and the blocks of the request against the length of the slot | failed read: 0x10, 0x20 |
| R3 end | `kw_mmc_read()`, `kw_flash_read()` | the area, and the address against the end of the last slot (`KW_ROM_LBA_CEIL`, `KW_ROM_NOR_CEIL`) | failed read: 0x10, 0x20 |
| R4 RAM | `load()` | the destination against the code RAM, and the entry against the payload, once more, just before RAM is written | 0x18 |

What the driver of the eMMC knows about the device (sector or byte addresses, the area selected last) gives an address its meaning
behind these guards. It lies in RAM twice, once inverted; when the two do not fit, the driver sends no address and identifies the
device again. The limits themselves are constants in the ROM: there is no limit in RAM that a stray write could move.

A refused request causes no access at all. `_Static_assert` in `rom_medium.c` ties R2 and R3 to the same slots.

The ROM does not ask a medium for its capacity: contract 3.1 and 3.2 have no command for it. An eMMC that is too small answers the
read with an error, and the slot is unusable. A SPI NOR that is too small gives no error, it repeats its contents: a board needs
one of at least 1 MiB (contract 3), and only the checks of the header and the CRC of the image stand between a wrong part and a start. The same holds for an eMMC that
says "byte addresses" in both identifications although it counts sectors: the ROM reads wrong blocks, and nothing starts from them.

The tests T12 and T13 (`tests/subsys/test_guard.c`) ask every guard directly and run whole starts with numbers from the edge of
every field. `tools.guard_mutants` takes each guard out of the sources in turn: a test must notice it, and the others must
still hold. There is no switch in the sources that does this. Two places have one guard: a slot number that does not exist, and a
first block so large that its address wraps, are seen by R2 alone; the ROM asks for slots 0 to 4 and begins at blocks 0, 1 and 8.

**Before any tape-out:** these guards cannot be added to a mask later. A ROM without them (built before 2026-12-25) must not be frozen.

## Where things are

| Folder | Content |
|---|---|
| `subsys/boot/` | the boot flow; begin with `include/kw/rom.h`, then `rom_main.c` |
| `subsys/stream/`, `lib/` | the recovery stream; CRC, delay, memcpy |
| `drivers/<class>/` | one driver per IP, behind the functions of its class; `drivers/mmc/mmc_core.c` is the eMMC device on any host |
| `arch/<arch>/` | start code, linker script, and what else depends on the CPU |
| `include/kw/` | the headers of all of these; `drivers/<class>.h`: what a driver of each class promises; `boot_share.h`: the numbers of the contract |
| `soc/<soc>/`, `boards/<board>/` | numbers (`soc.dtsi`, `board.dts`) and hooks of each chip and board; a derived one holds only what differs from its base |
| `dts/` | `bindings/`: which driver serves a device and which properties it has; `common/`: what CPUs of one kind share |
| `cmake/` | `kw_chain.cmake`: from a board to its SoC, include path and sources; `kw_dts.cmake`: runs the devicetree generator; `toolchain/` |
| `scripts/` | `kwdtgen.py`, the devicetree generator; checks (`check_*.py`, `budget.txt`); `romfix.py` finishes `rom.bin`; `freeze.py` makes the ROM for a mask; `send_image.py` is the other end of the recovery stream; `kwemu/`, the Cortex-M0 emulator |
| `tests/` | `subsys`, `drivers` (C on this computer, with `harness` and `models`), `emu` (machine code on the emulator), `devicetree`, `tools` (tests of the scripts) |
| `doc/` | below |
| `release/<soc>-v<ROM version>/` | does not exist yet: `freeze.py make` creates one for every frozen ROM: `rom.bin`, `rom.elf`, `rom.map`, `rom.lst`, `gen/`, `MANIFEST.txt`. Never changed afterwards |

- [doc/GUIDE.md](doc/GUIDE.md): the ROM in an hour; porting to a chip, a derived chip, a silicon revision, a board; freezing.
- [doc/devicetree.md](doc/devicetree.md): how hardware is described, the bindings, the errors of the generator.
- [doc/drivers.md](doc/drivers.md): device classes, rules for drivers, a new driver step by step.
- [doc/contract-notes.md](doc/contract-notes.md): which function implements which clause of the contract; the end record.
- [doc/FROZEN.md](doc/FROZEN.md): the register of all frozen ROMs.
- [scripts/kwemu/README.md](scripts/kwemu/README.md): the emulator.

## State

- No real chip exists yet. Every address, clock, divider and pin in `soc/` and `boards/`, the SPI controller
  (`drivers/spi/xspi.c`) and the UART (`drivers/serial/xuart.c`) are PLACEHOLDERS. Nothing has run on hardware, and nothing is frozen.
- RISC-V (`arch/riscv/`, `soc/kwref_rv32/`, `cmake/toolchain/riscv.cmake`) is a draft that was never assembled or run.
