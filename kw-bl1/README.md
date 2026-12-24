# kw-bl1

BL1 is the second boot stage of a small microcontroller. The ROM code loads it from storage into the end of code RAM and
jumps to it. BL1 chooses a firmware image, checks it, loads it below itself and jumps to it. There are two copies of it in
storage, so it can be replaced in the field; that is why it carries what a ROM must not: clock set-up, work-arounds for bugs
of the ROM, and the bookkeeping of firmware trials (a new firmware that does not confirm itself is not started again).

It is about 3.3 KB of code on a Cortex-M0 with eMMC and SPI NOR ([sizes](#sizes)). The checks are CRC-32 and a hook for a
signature check. That is integrity, not secure boot.

## A project of its own

ROM code, BL1 and firmware are three separate projects. They share no source, header, driver, build file, script, test or
tool; only the written boot contract (version 1.0: image format, slots, information block, request, state at the jump)
connects them. `docs/boot-contract.md` is this project's copy of it, unchanged. Nothing here refers to a path outside this
folder, and the folder builds when it is copied alone; `tools/check_alone.py` proves both.

## Build and test

Needed: CMake 3.21 or later, make or Ninja, Python 3.8 or later (standard library only), a C compiler for the tests of the build
machine and `arm-none-eabi-gcc` (tested with 13.3.1) for a target. Nothing is downloaded or installed.

BL1 for the reference chip, and its machine code on the simulator:

```
cmake --preset m0-dw-make
cmake --build --preset m0-dw-make
ctest --preset m0-dw-make
```

The sources against models of the storage devices, on the build machine:

```
cmake --preset host-make
cmake --build --preset host-make
ctest --preset host-make -LE alone
```

Without `-LE alone` the last line also copies the folder to a temporary directory and builds and tests both presets there,
which takes longer than everything else together. The same check by hand, and only its quick part, which looks for paths
that leave the folder:

```
python3 tools/check_alone.py
python3 tools/check_alone.py --static
```

The presets ending in `-make` use Unix Makefiles; the same names without the ending use Ninja. `cmake --list-presets` shows
all of them:

| Preset | BL1 for |
|---|---|
| `m0-dw`, `m0-sdhci` | reference chip (Cortex-M0, eMMC host DW MSHC); derived chip (less RAM, eMMC host DWC_mshc) |
| `m0-derived`, `m0-r1` | derived chip on a derived board with SPI NOR only; silicon revision of the reference chip |
| `m0-recovery` | reference chip, derived board: a BL1 that can receive a firmware on its own UART |
| `m0-vtor` | test chip and test board: vector base register, PLL, slots in the user area of the eMMC |
| `m3-dw`, `m4-sdhci`, `m7-dw` | test chips with the other Cortex-M CPUs: built and checked, not simulated |
| `rv32` | test chip with RV32IMC: a draft that was never assembled; reports "not built" without a compiler |
| `host` | the tests on the build machine |

Any other pair of chip and board:

```
cmake -S . -B build/x -G "Unix Makefiles" -DKW_CHIP=kwc1s -DKW_BOARD=kwb1n -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
cmake --build build/x
ctest --test-dir build/x
```

The result is `bl1.img` in the build directory, the file for slot 1 and slot 2. It is written only after the checks of the
build passed: size of every part (`tools/check_size.py`, `tools/budget.txt`), forbidden instructions (`tools/check_insn.py`),
rules of the sources (`tools/check_names.py`). What is in it:

```
python3 tools/bl1img.py info build/m0-dw-make/bl1.img
python3 tools/bl1img.py verify build/m0-dw-make/bl1.img --chip 0x4B01 --board 0x0001 --rom 1
```

## Where to look

| Place | Content |
|---|---|
| `docs/GUIDE.md` | a walk through the sources; new chip or board; work-arounds; clock; release and field update |
| `docs/boot-contract.md` | the boot contract 1.0: every "contract n" in the comments is a section of it |
| `src/bl1.h` | the contract's numbers, register access, defaults of the hooks, every internal function |
| `src/bl1_main.c`, `src/bl1_image.c` | the flow: information block, rounds, choice and start of an image |
| `src/bl1_dev.c`, `src/emmc_*.c`, `src/nor.c`, `src/stream.c` | the media |
| `src/ph_spi.c`, `src/ph_uart.c` | drivers of the placeholder SPI controller and UART; a chip names its own in `chip.cmake` |
| `chips/<chip>/`, `boards/<board>/` | numbers, options and hook functions; a derived one includes its base and holds the difference |
| `cmake/chain.cmake` | how a derived chip or board finds its base |
| `tests/host/` | the sources, compiled for the build machine, against device models with faults and power cuts |
| `tests/sim/`, `tests/m0sim/` | the machine code of `bl1.elf` on this project's own Cortex-M0 simulator |
| `tests/tools/` | the packing script against the examples of the contract, the build checks, the products of a build |

## Sizes

Bytes, measured with `arm-none-eabi-gcc` 13.3.1 (`bl1.map`); the budget is in `tools/budget.txt`, the gate for the whole image 8192,
the loader area 16384. The variables are followed by the stack in the same 4096 bytes of data RAM.

| Part | Budget | `m0-dw` | `m0-sdhci` | `m0-derived` | `m0-r1` | `m0-recovery` | `m0-vtor` | `m3-dw` | `m4-sdhci` | `m7-dw` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| vectors, entry, jump | 192 | 140 | 140 | 140 | 140 | 140 | 156 | 156 | 156 | 156 |
| main flow | 384 | 332 | 332 | 308 | 332 | 368 | 348 | 294 | 294 | 294 |
| checks, choice, start | 1,152 | 892 | 892 | 896 | 892 | 892 | 892 | 892 | 896 | 892 |
| CRC-32, delay, copy | 256 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 |
| medium layer | 384 | 274 | 274 | 172 | 274 | 314 | 266 | 286 | 286 | 286 |
| eMMC device | 768 | 566 | 570 | 0 | 566 | 566 | 362 | 536 | 554 | 536 |
| eMMC host | 1,024 | 620 | 540 | 0 | 620 | 620 | 620 | 480 | 460 | 480 |
| SPI NOR | 384 | 260 | 260 | 260 | 260 | 260 | 260 | 262 | 262 | 262 |
| SPI controller | 512 | 76 | 76 | 76 | 76 | 76 | 76 | 64 | 64 | 64 |
| UART | 512 | 0 | 0 | 0 | 0 | 116 | 0 | 0 | 0 | 0 |
| stream | 192 | 0 | 0 | 0 | 0 | 104 | 0 | 0 | 0 | 0 |
| chip and board | 1,536 | 2 | 2 | 2 | 2 | 2 | 54 | 2 | 2 | 2 |
| padding | | 2 | 2 | 2 | 2 | 2 | 6 | 8 | 6 | 8 |
| **image** | 8,192 | **3,336** | **3,260** | **2,028** | **3,336** | **3,632** | **3,212** | **3,152** | **3,152** | **3,152** |
| variables in RAM | | 580 | 580 | 580 | 580 | 584 | 584 | 584 | 584 | 584 |

The deepest stack seen on the simulator is 484 bytes with the DW MSHC and 528 with the DWC_mshc; `sim.start` fails above 600.

## State

All chips and boards here are PLACEHOLDERS: their addresses, clocks, SPI controller, UART and PLL are invented until real
parts are known. Nothing has run on hardware. The RISC-V files (`src/riscv/`) are drafts that were never assembled. What only
hardware can show is listed at the end of `docs/GUIDE.md`.
