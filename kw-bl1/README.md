# kw-bl1

BL1 is the second boot stage of a small microcontroller. The ROM code loads it from storage into the end of code RAM and
jumps to it. BL1 chooses a firmware image, checks it, loads it below itself and jumps to it. There are two copies of it in
storage, so it can be replaced in the field; that is why it carries what a ROM must not: clock set-up, work-arounds for bugs
of the ROM, and the bookkeeping of firmware trials (a new firmware that does not confirm itself is not started again).

It is about 3.7 KB of code on a Cortex-M0 with eMMC and SPI NOR ([sizes](#sizes)). The checks are CRC-32 and a hook for a
signature check. That is integrity, not secure boot.

## A project of its own

ROM code, BL1 and firmware are three separate projects. They share no source, header, driver, build file, script, test or
tool; only the written boot contract (version 1.0: image format, slots, information block, request, state at the jump)
connects them. `doc/boot-contract.md` is this project's copy of it, unchanged. Nothing here refers to a path outside this
folder, and the folder builds when it is copied alone; `scripts/check_alone.py` proves both.

## Build and test

Needed: CMake 3.21 or later, make or Ninja, Python 3.8 or later (standard library only), a C compiler for the tests of the build
machine and `arm-none-eabi-gcc` (tested with 13.3.1) for a target. Nothing is downloaded or installed.

BL1 for the reference board, and its machine code on the emulator:

```
cmake --preset ref_m0-make
cmake --build --preset ref_m0-make
ctest --preset ref_m0-make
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
python3 scripts/check_alone.py
python3 scripts/check_alone.py --static
```

The presets ending in `-make` use Unix Makefiles; the same names without the ending use Ninja. `cmake --list-presets` shows
all of them:

| Preset = board | BL1 for |
|---|---|
| `ref_m0` | reference board and chip: Cortex-M0, eMMC host DW MSHC, SPI NOR |
| `ref_m0_r2`, `ref_m0_s` | the same board with a silicon revision of the chip; with a derived chip (less RAM, eMMC host DWC_mshc) |
| `ref_m0_n`, `ref_m0_s_n` | derived board with SPI NOR only; the same with the derived chip |
| `ref_m0_rec`, `ref_m0_s_rec` | derived board: a BL1 that can receive a firmware on its own UART; the same with the derived chip |
| `ref_m0_user`, `ref_m0_v` | test board: slots in the user area of the eMMC; the same with a test chip: vector base register, PLL |
| `ref_m3`, `ref_m4f`, `ref_m7f` | test chips with the other Cortex-M CPUs: built and checked, not emulated |
| `ref_rv32` | test chip with RV32IMC: a draft that was never assembled; reports "not built" without a compiler |
| `host` | the tests on the build machine |

A board names its chip, so a build is chosen by the board alone. Without a preset:

```
cmake -S . -B build/x -G "Unix Makefiles" -DKW_BOARD=ref_m0_s_n -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/x
ctest --test-dir build/x
```

The result is `bl1.img` in the build directory, the file for slot 1 and slot 2. It is written only after the checks of the
build passed: size of every part (`scripts/check_size.py`, `scripts/budget.txt`), forbidden instructions (`scripts/check_insn.py`),
rules of the sources (`scripts/check_names.py`). What is in it:

```
python3 scripts/bl1img.py info build/ref_m0-make/bl1.img
python3 scripts/bl1img.py verify build/ref_m0-make/bl1.img --chip 0x4B01 --board 0x0001 --rom 1
```

## Where to look

| Place | Content |
|---|---|
| `doc/GUIDE.md` | a walk through the sources; new chip, silicon revision or board, with complete examples; work-arounds; clock; release and field update |
| `doc/devicetree.md` | the notation, every property, the bindings and the errors of the devicetree |
| `doc/drivers.md` | device objects, the classes of drivers, a new driver, what checks it |
| `doc/boot-contract.md` | the boot contract 1.0: every "contract n" in the comments is a section of it |
| `include/kw/bl1.h` | the header of every source file: defaults of the hooks, every internal function outside of drivers |
| `include/kw/device.h`, `include/kw/drivers/` | the device object; the functions of each class of drivers |
| `include/kw/boot_share.h`, `reg.h`, `layout.h`, `kw_config.h` | numbers of the contract; register access and time bounds; where the image lies; software options |
| `subsys/boot/` | the flow (`bl1_main.c`), choice and start of an image (`bl1_image.c`), the medium layer (`bl1_medium.c`) |
| `subsys/stream/`, `lib/utils/`, `lib/libc/` | the recovery stream; CRC-32, delay; copy |
| `drivers/<class>/` | one source per IP: `mmc` (eMMC device and two hosts), `flash`, `spi`, `serial`, `clock`; `spi`, `serial` and `clock` drive invented hardware |
| `arch/<arch>/` | start code, linker script, reset request |
| `soc/<soc>/`, `boards/<board>/` | devicetree, build facts, options and hook functions; a derived one includes its base and holds the difference |
| `dts/`, `scripts/kwdtgen.py` | bindings of the drivers; the generator that turns the devicetree into C |
| `cmake/kw_chain.cmake`, `cmake/kw_dts.cmake` | how a derived chip or board finds its base; how the build runs the generator |
| `tests/harness/`, `models/`, `drivers/`, `subsys/` | the sources, compiled for the build machine, against device models with faults and power cuts |
| `tests/emu/`, `scripts/kwemu/` | the machine code of `bl1.elf` on this project's own Cortex-M0 emulator |
| `tests/devicetree/`, `tests/tools/` | the facts of every board; the scripts, the build checks, the products of a build |

## Sizes

Bytes, measured with `arm-none-eabi-gcc` 13.3.1 (`bl1.map`); the budget is in `scripts/budget.txt`, the gate for the whole image 8192,
the loader area 16384. The variables are followed by the stack in the same 4096 bytes of data RAM.

| Part | Budget | `ref_m0` | `ref_m0_s` | `ref_m0_s_n` | `ref_m0_r2` | `ref_m0_rec` | `ref_m0_v` | `ref_m3` | `ref_m4f` | `ref_m7f` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| vectors, entry, jump | 192 | 140 | 140 | 140 | 140 | 140 | 156 | 156 | 156 | 156 |
| main flow | 448 | 336 | 336 | 312 | 336 | 408 | 364 | 302 | 302 | 302 |
| checks, choice, start | 1,152 | 900 | 900 | 904 | 900 | 900 | 900 | 896 | 908 | 908 |
| CRC-32, delay, copy | 256 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 |
| medium layer | 448 | 330 | 330 | 200 | 330 | 382 | 326 | 338 | 338 | 338 |
| eMMC device | 768 | 680 | 680 | 0 | 680 | 680 | 452 | 682 | 682 | 682 |
| eMMC host | 1,024 | 590 | 586 | 0 | 590 | 590 | 590 | 552 | 540 | 552 |
| SPI NOR | 448 | 444 | 444 | 444 | 444 | 444 | 444 | 436 | 436 | 434 |
| SPI controller | 512 | 86 | 86 | 86 | 86 | 86 | 86 | 78 | 78 | 78 |
| UART | 512 | 0 | 0 | 0 | 0 | 156 | 0 | 0 | 0 | 0 |
| clock controller | 256 | 0 | 0 | 0 | 0 | 0 | 48 | 0 | 0 | 0 |
| device objects | 128 | 44 | 44 | 24 | 44 | 60 | 56 | 44 | 44 | 44 |
| stream | 192 | 0 | 0 | 0 | 0 | 128 | 0 | 0 | 0 | 0 |
| hooks of chip and board | 1,536 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 |
| padding | | 4 | 4 | 4 | 4 | 4 | 4 | 6 | 6 | 4 |
| **image** | 8,192 | **3,728** | **3,724** | **2,288** | **3,728** | **4,152** | **3,600** | **3,664** | **3,664** | **3,672** |
| variables in RAM | | 580 | 580 | 580 | 580 | 588 | 584 | 584 | 584 | 584 |

The deepest stack seen on the emulator is 504 bytes with the DW MSHC and 520 with the DWC_mshc, both in a BL1 with a stream; `sim.start` fails above 600.
The fastest poll loop takes 9 cycles on a Cortex-M0: the wait for the end of a byte in the UART and for the
end of busy of the DW MSHC. That is `kw,poll-cycles` in `soc/kwref_arm/soc.dtsi`; `sim.waits` shows how long each wait really lasts.

## State

All chips and boards here are PLACEHOLDERS: their addresses, clocks, SPI controller, UART and PLL are invented until real
parts are known. Nothing has run on hardware. The RISC-V files (`arch/riscv/`) are drafts that were never assembled. What only
hardware can show is listed at the end of `doc/GUIDE.md`.
