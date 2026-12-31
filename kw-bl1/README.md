# kw-bl1

BL1 is an optional second boot stage of a small microcontroller. A product can start firmware directly from its ROM. The ROM code loads it from storage into the end of code RAM and
jumps to it. BL1 chooses a firmware image, checks it, loads it below itself and jumps to it. There are two copies of it in
storage, so it can be replaced in the field; that is why it carries what a ROM must not: clock set-up, work-arounds for bugs
of the ROM, and the bookkeeping of firmware trials (a new firmware that does not confirm itself is not started again).

The Cortex-M0 reference build with eMMC and SPI NOR uses [4,540 bytes](#sizes) with GCC 13.3.1.
BL1 checks CRC-32 and provides a hook for signature verification. CRC-32 alone cannot authenticate firmware.

## Porting an existing product

The [product guide in Korean](doc/product-boot.ko.md) covers a board-owned [entry](boards/custom_m0/main.c),
[image decoder and selection](boards/custom_m0/boot.c), lock handling and recovery. The board selects `KW_BOARD_MAIN`
and `board_boot_policy` independently. The [product API](include/kw/boot_policy.h) accepts unaligned media records.

    cmake --preset custom_m0
    cmake --build --preset custom_m0 -j2
    ctest --preset custom_m0 -j1 --output-on-failure
    python3 -B tests/tools/test_board_main.py -v

## A project of its own

ROM code, BL1 and firmware are three separate projects. They share no source, header, driver, build file, script, test or
tool; only the written boot contract (version 1.0: image format, slots, information block, request, state at the jump)
connects them. `doc/boot-contract.md` is this project's copy of it, unchanged. Nothing here refers to a path outside this
folder, and the folder builds when it is copied alone; `scripts/check_alone.py` proves both.

## Build and test

Needed: CMake 3.21 or later, make or Ninja, Python 3.8 or later (standard library only), a C compiler for the tests of the build
machine and `arm-none-eabi-gcc` 10.3 or later (see [Compilers](#compilers)) for a target. `qemu-system-arm` is wanted for the tests
of the Cortex-M3, M4 and M7; without it ctest reports them as skipped. Nothing is downloaded or installed.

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
| `ref_m3` | reference Cortex-M3 (`kwref_arm_m3`), DW MSHC and SPI NOR. QEMU runs the C tests. The separate chain test runs the image between ROM and firmware |
| `ref_m3_n`, `ref_m3_rec` | derived boards with SPI NOR only and with UART recovery, respectively. The NOR-only preset has tool tests. The chain test runs both images |
| `ref_m4f`, `ref_m7f` | test chips with QEMU C tests for Cortex-M4 and Cortex-M7. The chain test does not cover those two chips |
| `ref_rv32` | RV32IMC draft. The ELF links, but five part sizes and two entry instructions fail the checks. See [RISC-V](doc/GUIDE.md#10-risc-v) |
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

## Compilers

`arm-none-eabi-gcc` from 10.3 (2021) to 15.3 is supported. The configuration stops with a message for an older one. The compiler is
the `arm-none-eabi-gcc` that comes first in `PATH` when a build directory is configured; another one needs a new directory.

```
python3 scripts/toolchains.py --work <dir> <toolchain> <toolchain> ...
```

builds and tests every board with each of these toolchains, directories with `bin/arm-none-eabi-gcc`, and prints a line for each.
`--host` adds the test that builds changed copies of the project; `--help` tells the rest.

Bytes per ARM board in the 2026-12-30 build. Every combination passed its suite. The 84 board builds ran
1,380 CTest entries. Six further `tools.variants` runs used the toolchain of the corresponding row.

| image with GCC | `ref_m0` | `ref_m0_r2` | `ref_m0_s` | `ref_m0_n` | `ref_m0_s_n` | `ref_m0_rec` | `ref_m0_s_rec` | `ref_m0_user` | `ref_m0_v` | `ref_m3` | `ref_m3_n` | `ref_m3_rec` | `ref_m4f` | `ref_m7f` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 10.3.1 | 4,524 | 4,524 | 4,504 | 2,672 | 2,672 | 4,988 | 4,968 | 4,248 | 4,352 | 4,456 | 2,644 | 4,876 | 4,452 | 4,464 |
| 11.3.1 | 4,556 | 4,556 | 4,536 | 2,712 | 2,712 | 5,008 | 4,988 | 4,292 | 4,396 | 4,444 | 2,640 | 4,872 | 4,440 | 4,452 |
| 12.3.1 | 4,608 | 4,608 | 4,592 | 2,764 | 2,764 | 5,032 | 5,016 | 4,328 | 4,432 | 4,536 | 2,716 | 4,924 | 4,540 | 4,556 |
| 13.3.1 | 4,540 | 4,540 | 4,536 | 2,720 | 2,720 | 4,992 | 4,988 | 4,276 | 4,380 | 4,448 | 2,664 | 4,872 | 4,460 | 4,472 |
| 14.2.1 | 4,520 | 4,520 | 4,520 | 2,700 | 2,700 | 4,976 | 4,976 | 4,256 | 4,360 | 4,424 | 2,648 | 4,840 | 4,412 | 4,420 |
| 15.2.1 | 4,524 | 4,524 | 4,508 | 2,708 | 2,708 | 4,972 | 4,956 | 4,260 | 4,364 | 4,420 | 2,652 | 4,824 | 4,392 | 4,416 |

- **Every ARM build met the part budgets and the 8,192-byte gate.** The [size table](#sizes) shows measurements for GCC 13.3.1.
- For each M0 board, `sim.start` checked the recorded register accesses in `tests/emu/bus_golden.txt` with all six compilers.
- The waits are counted turns of a loop. `sim.waits` measures them with every version on a Cortex-M0. The fastest loop on a Cortex-M3,
  counted by hand in the listings of all six, takes 7 cycles or more; `kw,poll-cycles` says 6.
- The linker script names the segments of `bl1.elf` itself: GNU ld up to 2.38 (GCC 10 and 11) put the headers of the file into the first one,
  below the loader area. The option against the warning about writable and executable segments is given to the linkers that know it.

## Where to look

| Place | Content |
|---|---|
| `doc/GUIDE.md` | a walk through the sources; new chip, silicon revision or board, with complete examples; work-arounds; clock; release and field update |
| `doc/devicetree.md` | the notation, every property, the bindings and the errors of the devicetree |
| `doc/drivers.md` | device objects, the classes of drivers, a new driver, what checks it |
| `doc/boot-contract.md` | the boot contract 1.0: every "contract n" in the comments is a section of it |
| `include/kw/bl1.h`, `driver.h` | boot policy and driver environment |
| `include/kw/class.h`, `typed.h` | [device identity and one-byte handles](doc/drivers.md#checked-handles) |
| `include/kw/device.h`, `include/kw/drivers/` | the device object; the functions of each class of drivers |
| `include/kw/boot_share.h`, `reg.h`, `layout.h`, `kw_config.h` | numbers of the contract; register access and time bounds; where the image lies; software options |
| `subsys/boot/` | the flow (`bl1_main.c`), choice and start of an image (`bl1_image.c`) |
| `subsys/storage/`, `subsys/emmc/` | firmware slots and trial records, eMMC command protocol |
| `subsys/stream/`, `lib/utils/`, `lib/libc/` | the recovery stream; CRC-32, delay; copy |
| `drivers/<class>/` | one source per IP: `mmc` (two eMMC hosts), `flash`, `spi`, `serial`, `clock`; `spi`, `serial` and `clock` drive invented hardware |
| `arch/<arch>/` | start code, linker script, reset request |
| `soc/<soc>/`, `boards/<board>/` | devicetree, build facts, options and hook functions; a derived one includes its base and holds the difference |
| `dts/`, `scripts/kwdtgen.py` | bindings of the drivers; the generator that turns the devicetree into C |
| `cmake/kw_chain.cmake`, `cmake/kw_dts.cmake` | how a derived chip or board finds its base; how the build runs the generator |
| `tests/harness/`, `models/`, `drivers/`, `subsys/` | the sources, compiled for the build machine, against device models with faults and power cuts |
| `tests/emu/`, `scripts/kwemu/` | the machine code of `bl1.elf` on this project's own Cortex-M0 emulator |
| `tests/devicetree/`, `tests/tools/` | the facts of every board; the scripts, the build checks, the products of a build |

## The guards of a storage access

No single mistake may let a number from a header reach a wrong place of a medium or of RAM. The checks lie in different functions,
each with a limit of its own; none of them trusts the one before. A refused request causes no access at all.

| Guard | Where | Checks |
|---|---|---|
| device | class headers, `kw_*_bind()` | registered object and class before dispatch, exact role when binding a pointer |
| R1 header | `hdr_check()` | sizes, load address and entry against the slot and the RAM below BL1: reject code 0x18 |
| I image layer | `examine()`, `bl1_boot_pair()` | slot 3, 4 or the stream, before the medium layer is asked; at most two slots |
| R2 window | `medium_read()` | open medium, slot 3 or 4 for storage and 0 for stream, and the blocks of the request against the length of the slot |
| R3 driver | `kw_mmc_read()`, `kw_flash_read()`, `stream_read()` | the area; the first block of the slot and the block inside it, each by itself, against the slots on the medium (`KW_BL1_LBA_FLOOR`, `KW_BL1_LBA_CEIL`, `KW_BL1_NOR_CEIL`), so no sum can wrap; on the stream the largest file |
| R4 RAM | `load()` | the destination against the RAM below BL1, and the entry against the payload, once more, just before RAM is written: 0x18 |
| W1 word | `mark()`, `medium_mark()` | the number of the word, before the block in RAM is changed; slot 3 or 4, and one of the four tried words |
| W2 list | `kw_mmc_write()`, `kw_flash_program()` | the only places BL1 writes: one tried word in the state records of slot 3 and 4. An eMMC takes whole blocks: its driver reads the record again itself and takes this one word from the caller |

Three things give an address its meaning behind these guards, and each is checked by itself:

- **What lies in RAM**: the medium that is open, and what the driver of the eMMC knows about the device (sector or byte addresses,
  the area selected last). Each is kept twice, once inverted. When the two do not fit there is no medium; or the driver sends no
  address, identifies the device again and refuses a write. The limits are constants of the image.
- **What an eMMC says about its addresses**, in an answer without a CRC. "Byte" is believed when the device refuses a block at an
  address that is no multiple of 512, and says it a second time; a device that delivers the block counts sectors and is not used.
  "Sector" is tested before every block whose number is a multiple of 512, a legal byte address: the block behind it is read first.
- **The size of a SPI NOR.** One that is smaller than the slots repeats its contents. After a valid header the block 0x80000 further
  on is read; the same header there means 512 KiB or less, and the slot is refused with 0x10.

The last two read a few blocks more than the images need, as contract 3.1 and 3.2 describe it for ROM and BL1. They use no other
command.

`scripts/check_names.py` reads from the sources that the way to a write is `mark()`, `medium_mark()`, then one of the two
functions with the list, and that nothing can erase. The tests T15 and T16 (`tests/subsys/test_guard.c`) ask every guard directly
and run whole starts with numbers from the edge of every field; `tools.guard_mutants` takes each guard out of the sources in turn:
a test must notice it, and the others must still hold.

**Where one layer is left.** BL1 does not ask a medium for its capacity. An eMMC that is too small answers with an error. Against an
eMMC that says the wrong kind of address every time, and against a NOR that is too small, the test above is the only thing that
prevents the wrong access; the checks of the header and the CRC only contain a read. The tests rely on two assumptions about the
parts: a device with byte addresses refuses a read that crosses a block (READ_BLK_MISALIGN = 0; one that delivers it is not used),
and a serial flash ignores the address bits above its size. The value of the tried word is not checked by the driver: a wrong one
counts as "not set", and `mark()` reads it back before a trial starts.

## Sizes

Bytes, measured with `arm-none-eabi-gcc` 13.3.1 (`bl1.map`); the budget is in `scripts/budget.txt`, the gate for the whole image 8192,
the loader area 16384. The variables are followed by the stack in the same 4096 bytes of data RAM.

| Part | Budget | `ref_m0` | `ref_m0_s` | `ref_m0_s_n` | `ref_m0_r2` | `ref_m0_rec` | `ref_m0_v` | `ref_m3` | `ref_m3_rec` | `ref_m4f` | `ref_m7f` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| vectors, entry, jump | 192 | 140 | 140 | 140 | 140 | 140 | 156 | 156 | 156 | 156 | 156 |
| main flow | 448 | 360 | 360 | 336 | 360 | 384 | 388 | 322 | 334 | 326 | 326 |
| checks, choice, start | 1,152 | 992 | 992 | 996 | 992 | 1,008 | 992 | 1,000 | 1,024 | 1,016 | 1,016 |
| CRC-32, delay, copy | 256 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 | 172 |
| medium layer | 608 | 540 | 540 | 396 | 540 | 576 | 552 | 528 | 564 | 528 | 528 |
| eMMC device | 1,088 | 1,044 | 1,044 | 0 | 1,044 | 1,044 | 768 | 1,034 | 1,034 | 1,034 | 1,034 |
| eMMC host | 896 | 590 | 586 | 0 | 590 | 590 | 590 | 552 | 552 | 540 | 552 |
| SPI NOR | 544 | 530 | 530 | 530 | 530 | 530 | 530 | 532 | 532 | 532 | 532 |
| SPI controller | 512 | 114 | 114 | 114 | 114 | 114 | 114 | 98 | 98 | 98 | 98 |
| UART | 512 | 0 | 0 | 0 | 0 | 180 | 0 | 0 | 146 | 0 | 0 |
| clock controller | 256 | 0 | 0 | 0 | 0 | 0 | 48 | 0 | 0 | 0 | 0 |
| device objects | 128 | 48 | 48 | 28 | 48 | 64 | 60 | 48 | 64 | 48 | 48 |
| stream | 192 | 0 | 0 | 0 | 0 | 180 | 0 | 0 | 188 | 0 | 0 |
| hooks of chip and board | 1,280 | 2 | 2 | 2 | 2 | 2 | 2 | 0 | 0 | 2 | 2 |
| padding | | 8 | 8 | 6 | 8 | 8 | 8 | 6 | 8 | 8 | 8 |
| **image** | 8,192 | **4,540** | **4,536** | **2,720** | **4,540** | **4,992** | **4,380** | **4,448** | **4,872** | **4,460** | **4,472** |
| variables in RAM | | 592 | 592 | 584 | 592 | 596 | 596 | 596 | 600 | 596 | 596 |

Across the six toolchains the emulator measured a peak stack of 552 bytes with DW MSHC and 564 bytes with
DWC_mshc. `sim.start` rejects more than 600 bytes.
The fastest poll loop takes 9 cycles on a Cortex-M0: the wait for the end of a byte in the UART and for the
end of busy of the DW MSHC. That is `kw,poll-cycles` in `soc/kwref_arm/soc.dtsi`; `sim.waits` shows how long each wait really lasts.

## State

All chips and boards here are PLACEHOLDERS: their addresses, clocks, SPI controller, UART and PLL are invented until real
parts are known. Nothing has run on hardware. The RISC-V draft has no passing image. The last section of
`doc/GUIDE.md` lists what still needs a physical board.
