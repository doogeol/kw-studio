# kw-rom: the ROM code (BL0)

The first program a chip runs after reset. It lives in 16 KiB of mask ROM and can never be changed after tape-out. It
finds a BL1 or, without one, the firmware in eMMC or SPI NOR, loads it to RAM, checks it and jumps to it. With nothing to
start it takes an image over a UART. It never writes to storage.

The check is a CRC-32: it finds damage, not an attacker. This is not secure boot.

## The rule of separation

The ROM code, the BL1 and the firmware are three separate projects that share nothing: no source, header, build file,
script or test, and no path of this folder leads out of it. The only connection is the written boot contract, version
1.0: image format, places in storage, shared block in RAM, state at the jump. `src/rom.h` holds this project's own copy of
its numbers. `tools/check_alone.py` checks the rule and is one of the tests.

"Contract n.m" in the sources and documents is a clause of that text. It belongs to none of the three projects and is
therefore not in this folder: it is the document "Boot contract 1.0: ROM code, BL1, firmware", file `boot-contract.md` in the
`docs` folder of the repository. Nothing needs it to build or test, but nobody can review or port the ROM without it:
**whoever hands this folder on hands over the contract with it.**

## Build and test

Needed: CMake 3.21 or later, make or Ninja, Python 3.8 or later, `arm-none-eabi-gcc` 13.3.1, and a C compiler of this
computer for the host tests. Nothing is downloaded or installed.

    cmake --preset m0-dw-make               # configure for the reference chip
    cmake --build --preset m0-dw-make       # build/m0-dw-make/rom.bin: exactly the size of the ROM, all checks passed
    ctest --preset m0-dw-make               # the machine code on a simulator, and tests of the build checks
    cmake --preset host-make && cmake --build --preset host-make
    ctest --preset host-make                # the C code on this computer, freezing, and the folder built alone

These presets use make. The same names without `-make` use Ninja. The tests of a Cortex-M0 preset take about 20 s of CPU time
(`hooks` 30 s), those of `host` about 30 s and another minute for `tools.alone`, which builds a copy of the folder:
`ctest --preset host-make -LE alone` leaves that one out.

| Preset | Chip | Tests |
|---|---|---|
| `m0-dw`, `m0-sdhci` | Cortex-M0 with each of the two eMMC hosts | simulator |
| `derived` | a derived chip on a derived board (SPI NOR only) | simulator, also against its base |
| `derived-emmc` | the same chip on the reference board: one core, DWC_mshc at another address | simulator, also against its base |
| `rev` | a silicon revision with an erratum | simulator, also against its base |
| `hooks` | a test chip with hooks and another reset clock, on a board with straps | simulator, also against its base |
| `m3-dw`, `m4-sdhci`, `m7-dw` | Cortex-M3, M4, M7 | build checks only: the simulator is a Cortex-M0 |
| `rv32` | RISC-V draft | none: reports "not built" without a RISC-V compiler |
| `host` | - | C tests, tools |

## Size

Bytes, `arm-none-eabi-gcc` 13.3.1, SPI controller and UART still placeholders. `rom.bin` has always 16,384 bytes; "used" is
what is not filler, with the 16 bytes of the end record. RAM: 524 bytes of `.bss`, no `.data`; the deepest stack seen in the
simulator is 512 bytes of the 1,024 guaranteed.

| Part | Budget | `m0-dw` | `m0-sdhci` | `derived` | `derived-emmc` | `rev` | `hooks` | `m3-dw` | `m4-sdhci` | `m7-dw` |
|---|---|---|---|---|---|---|---|---|---|---|
| vector table | 192 | 192 | 192 | 192 | 192 | 192 | 192 | 64 | 64 | 64 |
| reset, parking, relay, jump | 256 | 160 | 160 | 92 | 92 | 160 | 160 | 136 | 136 | 136 |
| main flow, end record | 512 | 352 | 352 | 320 | 348 | 352 | 368 | 316 | 316 | 316 |
| images: checks, order, load, start | 1,024 | 736 | 740 | 736 | 736 | 736 | 740 | 740 | 752 | 752 |
| CRC-32, delay, memcpy | 256 | 172 | 172 | 172 | 172 | 172 | 174 | 172 | 172 | 172 |
| medium layer | 320 | 230 | 230 | 162 | 230 | 230 | 230 | 250 | 250 | 250 |
| eMMC device | 640 | 446 | 442 | 0 | 442 | 446 | 450 | 424 | 434 | 424 |
| eMMC host | 896 | 508 | 480 | 0 | 480 | 524 | 512 | 388 | 408 | 388 |
| SPI NOR | 256 | 194 | 194 | 194 | 194 | 194 | 194 | 190 | 190 | 190 |
| SPI controller (placeholder) | 512 | 84 | 84 | 84 | 84 | 84 | 84 | 68 | 68 | 68 |
| UART (placeholder) | 512 | 160 | 160 | 160 | 160 | 160 | 160 | 116 | 116 | 116 |
| stream | 192 | 104 | 104 | 104 | 104 | 104 | 104 | 100 | 100 | 100 |
| hooks | 1,024 | 0 | 0 | 0 | 0 | 0 | 84 | 0 | 0 | 0 |
| padding | - | 6 | 6 | 4 | 6 | 6 | 8 | 4 | 6 | 4 |
| **used** | 6,592 | **3,344** | **3,316** | **2,220** | **3,240** | **3,360** | **3,460** | **2,968** | **3,012** | **2,980** |

The budgets are in `tools/budget.txt`; `tools/check_size.py` fails the build over any of them, or above 8,192 bytes in all.

## Where things are

| Folder | Content |
|---|---|
| `src/` | the ROM; begin with `rom.h`, then `rom_main.c` |
| `chips/`, `boards/` | numbers and hooks of each chip and board; a derived one holds only what differs from its base |
| `cmake/` | toolchain files; `chain.cmake` turns a chip and a board into include path and source list |
| `tools/` | checks of the build (`check_*.py`, `budget.txt`), `romfix.py` finishes `rom.bin`, `freeze.py` makes the ROM for a mask, `send_image.py` is the other end of the recovery stream |
| `tests/` | `host` (C on this computer), `sim` (machine code on the simulator `m0sim`), `tools` (tests of the tools) |
| `docs/` | below |
| `release/<chip>-v<ROM version>/` | does not exist yet: `freeze.py make` creates one for every frozen ROM: `rom.bin`, `rom.elf`, `rom.map`, `rom.lst`, `MANIFEST.txt`. Never changed afterwards |

- [docs/GUIDE.md](docs/GUIDE.md): the ROM in an hour; porting to a real chip; freezing.
- [docs/contract-notes.md](docs/contract-notes.md): which function implements which clause of the contract; the end record.
- [docs/FROZEN.md](docs/FROZEN.md): the register of all frozen ROMs.
- [tests/m0sim/README.md](tests/m0sim/README.md): the simulator.

## State

- No real chip exists yet. Every address, clock, divider and pin in `chips/` and `boards/`, the SPI controller
  (`src/ph_spi.c`) and the UART (`src/ph_uart.c`) are PLACEHOLDERS. Nothing has run on hardware, and nothing is frozen.
- RISC-V (`src/riscv/`, `chips/kwcv/`, `cmake/riscv.cmake`) is a draft that was never assembled or run.
