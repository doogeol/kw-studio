# kw-rom: the ROM code (BL0)

The first program a chip runs after reset. It lives in 16 KiB of mask ROM and can never be changed after tape-out. It
finds a BL1 or, without one, the firmware in eMMC or SPI NOR, loads it to RAM, checks it and jumps to it. With nothing to
start it takes an image over a UART. It never writes to storage.

The check is a CRC-32: it finds damage, not an attacker. This is not secure boot.

## Porting an existing product

Use `direct_m0` for a firmware-only product. It never starts a BL1, even on a request or UART recovery.
`custom_m0` can start the same firmware directly or use a requested loader for one reset.
Both presets build from this folder alone.

Define `rom_main()` in [your board's main.c](boards/custom_m0/main.c) and select it with
`set(KW_BOARD_MAIN main.c)` in `board.cmake`. The reset code calls this entry directly.
[제품별 진입점과 잠금 정책](doc/board-main.ko.md) covers startup, lock handling, media, recovery and retries.

Keep the factory header, parameters and search order in the board directory.
[양산 이미지와 부팅 순서 포팅 가이드](doc/custom-boot.ko.md) walks through the
[custom_m0 example](boards/custom_m0/) and the [policy interface](include/kw/boot_policy.h).
The per-medium `board_boot_policy` is independent of the entry point. Standard boards retain the KIMG contract.
The example owns its storage format. Standard updaters must be adapted before they may write its product slot.

    cmake --preset custom_m0
    cmake --build --preset custom_m0 -j2
    ctest --preset custom_m0 -R '^sim.product$' -V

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

Needed: CMake 3.21 or later, make or Ninja, Python 3.8 or later, `arm-none-eabi-gcc` 10.3 or later (see [Compilers](#compilers)), and
a C compiler of this computer for the host tests. `qemu-system-arm` is wanted for the tests of the Cortex-M3, M4 and M7; without it
ctest reports them as skipped. Nothing is downloaded or installed.

    cmake --preset ref_m0-make              # configure for the reference board
    cmake --build --preset ref_m0-make      # build/ref_m0-make/rom.bin: exactly the size of the ROM, all checks passed
    ctest --preset ref_m0-make              # the machine code on an emulator, and tests of the build checks
    cmake --preset host-make && cmake --build --preset host-make
    ctest --preset host-make                # the C code on this computer, freezing, and the folder built alone

These presets use make. The same names without `-make` use Ninja. The tests of a Cortex-M0 preset take about 20 s of CPU time
(`ref_m0_t` 30 s), those of a Cortex-M3 or M7 about three minutes, those of `host` about a minute and a second one for `tools.alone`, which builds a copy of the folder:
`ctest --preset host-make -LE alone` leaves that one out.

A preset has the name of its board, a directory of `boards/`; the board names its SoC.

| Preset | SoC | Tests |
|---|---|---|
| `ref_m0`, `ref_m0_h` | Cortex-M0 with each of the two eMMC hosts | emulator |
| `ref_m0_s` | a derived chip on the reference board: one core, less RAM, DWC_mshc at another address | emulator, also against its base |
| `ref_m0_n` | the reference chip on a derived board (SPI NOR only) | emulator, also on the base of the board |
| `direct_m0` | PRD1 and firmware KIMG only, including recovery | emulator with both BL1 slots populated |
| `custom_m0` | same hardware as `ref_m0_n`, product-defined PRD1 header, factory fallback, KIMG recovery | emulator, including the product packer |
| `ref_m0_s_n` | the derived chip on the derived board | emulator, also against both bases |
| `ref_m0_r2` | a silicon revision with an erratum | emulator, also against its base |
| `ref_m0_t` | a test chip with hooks and another reset clock, on a board with straps | emulator, also against both bases |
| `ref_m3` | `kwref_arm_m3`, the reference chip with two Cortex-M3 | the C files on QEMU, not the finished ROM: `kwemu` is a Cortex-M0 |
| `ref_m4f`, `ref_m7f` | test chips derived from it, with a Cortex-M4F and a Cortex-M7 | the same |
| `ref_rv32` | RISC-V draft | none: reports "not built" without a RISC-V compiler |
| `host` | - | C tests, all devicetrees, tools |

## Compilers

`arm-none-eabi-gcc` from 10.3 (2021) to 15.3 is supported. The configuration stops with a message for an older one. The compiler is
the `arm-none-eabi-gcc` that comes first in `PATH` when a build directory is configured; another one needs a new directory.

    python3 scripts/toolchains.py --work <dir> <toolchain> <toolchain> ...

builds and tests every board with each of these toolchains, directories with `bin/arm-none-eabi-gcc`, and prints a line for each.
`--host` adds the tests that build and freeze ROMs of their own; `--help` tells the rest.

Used bytes for the ten standard Cortex-M boards on 2026-12-30. Each column uses the same devicetree across all six compiler versions.

| "used" with GCC | `ref_m0` | `ref_m0_h` | `ref_m0_r2` | `ref_m0_s` | `ref_m0_n` | `ref_m0_s_n` | `ref_m0_t` | `ref_m3` | `ref_m4f` | `ref_m7f` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 10.3.1 | 4,260 | 4,272 | 4,276 | 4,196 | 2,872 | 2,796 | 4,376 | 3,992 | 4,012 | 4,000 |
| 11.3.1 | 4,272 | 4,288 | 4,288 | 4,208 | 2,880 | 2,804 | 4,400 | 3,980 | 3,996 | 3,988 |
| 12.3.1 | 4,384 | 4,408 | 4,400 | 4,328 | 3,004 | 2,928 | 4,504 | 4,084 | 4,104 | 4,100 |
| 13.3.1 | 4,208 | 4,244 | 4,224 | 4,164 | 2,844 | 2,768 | 4,328 | 3,956 | 3,984 | 3,972 |
| 14.2.1 | 4,260 | 4,296 | 4,276 | 4,216 | 2,892 | 2,820 | 4,376 | 3,964 | 3,980 | 3,968 |
| 15.2.1 | 4,248 | 4,276 | 4,264 | 4,196 | 2,884 | 2,812 | 4,364 | 3,944 | 3,948 | 3,948 |

The changes to device selection, storage and the recovery stream cost 20 to 56 bytes of ROM.
The ten boards use the same static RAM as before. The largest image uses 4,504 of the 8,192 bytes allowed.
The storage layer reaches 508 of its 512 bytes with GCC 12.3.1.
The recovery stream reaches 188 of 192 bytes and the eMMC protocol 760 of 768. Check each part when adding a board or
compiler. None of the limits was raised.

- **The budgets, the 8,192 bytes and the size of the ROM hold for every version.** No measured number is a limit of a build or a test;
  the table of the next section shows what 13.3.1 makes.
- The bytes differ from version to version. What the ROM does to its devices does not: `tests/emu/bus_golden.txt` has one hash for all.
- The waits are counted turns of a loop, so a compiler that made a faster loop would shorten them. `sim.time` measures them with every
  version on a Cortex-M0. The fastest loop on a Cortex-M3, counted by hand in the listings of all six, takes 7 clocks or more; `kw,poll-cycles` says 5.
- GCC before 13 does not hand `-ffile-prefix-map` to the assembler. The build also gives the older option, or `rom.elf` would contain
  the path of the build directory and `freeze.py` would refuse it.
- **A mask is made with one version**, whose archive is kept (`freeze.py make --toolchain-archive`).

## How it is built up

| Layer | Interface | Responsibility |
|---|---|---|
| Boot policy | `kw/rom.h`, optional `kw/boot_policy.h` | Choose and check an image, then transfer control |
| Storage | `kw/storage.h` | Open one medium, map a slot to blocks, close the medium |
| eMMC and recovery | `kw/emmc.h`, `kw/stream.h` | Card protocol and the serial request and reply sequence |
| Device classes | `kw/typed.h`, `kw/drivers/*.h` | Check the class and device before calling an operation |
| Controller drivers | `kw/driver.h`, `drivers/<class>/` | Register access, timing, clock hooks and watchdog service |

The [driver guide](doc/drivers.md) shows how to bind a device to a role. The ROM uses the device and subsystem
structure of kw-rtos with its own headers and source. The generator fixes the set of devices at build time. The
single boot core polls them on demand. This needs no allocator, scheduler, runtime registration or RAM for handles
that are constants. No handle becomes part of the boot contract.

## Size

Bytes, `arm-none-eabi-gcc` 13.3.1, SPI controller and UART still placeholders. `rom.bin` has always 16,384 bytes; "used" is
what is not filler, with the 16 bytes of the end record. The NOR-only boards use 528 bytes of `.bss` and the others use 536.
All have zero bytes of `.data`. With this compiler, S7 measured 424 to 536 bytes of stack across the seven
Cortex-M0 variants. This is a high-water mark for the simulated boots within the 1,024-byte allocation.

| Part | Budget | `ref_m0` | `ref_m0_h` | `ref_m0_r2` | `ref_m0_s` | `ref_m0_n` | `ref_m0_s_n` | `ref_m0_t` | `ref_m3` | `ref_m4f` | `ref_m7f` |
|---|---|---|---|---|---|---|---|---|---|---|---|
| vector table | 192 | 192 | 192 | 192 | 192 | 192 | 192 | 192 | 64 | 64 | 64 |
| reset, parking, relay, jump | 256 | 164 | 164 | 164 | 92 | 164 | 92 | 164 | 140 | 140 | 140 |
| main flow, end record | 512 | 348 | 348 | 348 | 348 | 320 | 316 | 364 | 316 | 316 | 316 |
| images: checks, order, load, start | 1,024 | 828 | 836 | 828 | 828 | 828 | 828 | 836 | 836 | 852 | 848 |
| CRC-32, delay, memcpy | 256 | 172 | 172 | 172 | 172 | 172 | 172 | 174 | 172 | 172 | 172 |
| medium layer | 512 | 480 | 480 | 480 | 480 | 364 | 364 | 480 | 460 | 460 | 464 |
| eMMC device | 768 | 732 | 732 | 732 | 732 | 0 | 0 | 732 | 744 | 744 | 744 |
| eMMC host | 896 | 466 | 498 | 482 | 498 | 0 | 0 | 474 | 444 | 456 | 444 |
| SPI NOR | 320 | 292 | 292 | 292 | 292 | 292 | 292 | 292 | 296 | 296 | 296 |
| SPI controller (placeholder) | 512 | 118 | 118 | 118 | 118 | 118 | 118 | 118 | 98 | 98 | 98 |
| UART (placeholder) | 512 | 168 | 168 | 168 | 168 | 168 | 168 | 168 | 130 | 130 | 130 |
| stream | 192 | 180 | 180 | 180 | 180 | 180 | 180 | 180 | 188 | 188 | 188 |
| device objects and their numbers | 128 | 64 | 64 | 64 | 64 | 44 | 44 | 64 | 64 | 64 | 64 |
| hooks | 1,024 | 0 | 0 | 0 | 0 | 0 | 0 | 84 | 0 | 0 | 0 |
| padding | - | 4 | 0 | 4 | 0 | 2 | 2 | 6 | 4 | 4 | 4 |
| **used** | 7,104 | **4,208** | **4,244** | **4,224** | **4,164** | **2,844** | **2,768** | **4,328** | **3,956** | **3,984** | **3,972** |

The budgets are in `scripts/budget.txt`; `scripts/check_size.py` fails the build over any of them, or above 8,192 bytes in all.

## The guards of a storage access

No single mistake may let a number from a header reach a wrong place of a medium or of RAM. Between the header and the wires lie
several checks, in different functions, each with a limit of its own; none of them trusts the one before.

| Guard | Where | Checks | Refused as |
|---|---|---|---|
| R1 header | `hdr_check()` | sizes, load address and entry against the slot and the code RAM | 0x18 |
| I image layer | `examine()`, `rom_boot_pair()` | slot 0 to 4, before the medium layer is asked; at most two slots | 0x00: nothing was asked |
| R2 window | `medium_read()` | the slot number, and the blocks of the request against the length of the slot | failed read: 0x10, 0x20 |
| R3 driver | `kw_mmc_read()`, `kw_flash_read()`, `stream_read()` | the area; the first block of the slot and the block inside it, each by itself, against the slots on the medium (`KW_ROM_LBA_FLOOR`, `KW_ROM_LBA_CEIL`, `KW_ROM_NOR_CEIL`), so no sum can wrap; on the stream the largest file | failed read: 0x10, 0x20 |
| R4 RAM | `load()` | the destination against the code RAM, and the entry against the payload, once more, just before RAM is written | 0x18 |

Three things give an address its meaning behind these guards, and each is checked by itself:

- **What lies in RAM**: the medium that is open, and what the driver of the eMMC knows about the device (sector or byte addresses,
  the area selected last). Each is kept twice, once inverted. When the two do not fit there is no medium, or the driver sends no
  address and identifies the device again. The limits themselves are constants in the ROM: no stray write can move one.
- **What an eMMC says about its addresses**, in an answer without a CRC. "Byte" is believed when the device refuses a block at an
  address that is no multiple of 512, and says it a second time; a device that delivers the block counts sectors and is not used.
  "Sector" is tested before every block whose number is a multiple of 512, a legal byte address: the second block behind
  it is read first (the next one may be a state block, which need not be readable).
- **The size of a SPI NOR.** One that is smaller than the slots repeats its contents. After a valid header the block 0x80000 further
  on is read; the same header there means 512 KiB or less, and the slot is refused with 0x10.

A refused request causes no access at all. `_Static_assert` in `rom_medium.c` ties R2 and R3 to the same slots.

**Where one layer is left.** The ROM does not ask a medium for its capacity: contract 3.1 and 3.2 have no command for it. Against an
eMMC that says the wrong kind of address every time, the test of its behaviour is the only thing that prevents the read of a foreign
block; the checks of the header and the CRC of the image only keep it from starting. The test relies on two assumptions about the
parts, to be confirmed before a mask: a device with byte addresses refuses a read that crosses a block (READ_BLK_MISALIGN = 0; one
that delivers it is not used as a boot medium), and a serial flash ignores the address bits above its size. A flash that answers
0xFF there instead is not found by its size; it brings no foreign data, and the CRC refuses the image.

The tests T12 and T13 (`tests/subsys/test_guard.c`) ask every guard directly and run whole starts with numbers from the edge of
every field. `tools.guard_mutants` takes each guard out of the sources in turn: a test must notice it, and the others must
still hold; for the two tests of an eMMC, which have no other behind them, it wants to see the foreign read. There is no switch in
the sources that does this.

T14 tries every one-byte slot and verifies that rejected devices leave the bus and buffer untouched. T15
checks slot ownership and the lifetime of an open medium. It checks that a rejected read has no side effects,
including a watchdog service. Run them with the compile-time checks in a host build.

    ctest --preset host-make -R 'T14|T15|tools.handles' --output-on-failure

**Before any tape-out:** these guards cannot be added to a mask later. A ROM without them (built before 2026-12-25) must not be frozen.

## Where things are

| Folder | Content |
|---|---|
| `subsys/boot/` | the boot flow; begin with `include/kw/rom.h`, then `rom_main.c` |
| `subsys/storage/`, `subsys/emmc/` | slot mapping, medium lifetime and the eMMC protocol |
| `subsys/stream/`, `lib/` | the recovery stream; CRC, delay, memcpy |
| `drivers/<class>/` | one driver per IP, behind the functions of its class |
| `arch/<arch>/` | start code, linker script, and what else depends on the CPU |
| `include/kw/` | the headers of all of these; `drivers/<class>.h`: what a driver of each class promises; `boot_share.h`: the numbers of the contract |
| `soc/<soc>/`, `boards/<board>/` | numbers (`soc.dtsi`, `board.dts`) and hooks of each chip and board; a derived one holds only what differs from its base |
| `dts/` | `bindings/`: which driver serves a device and which properties it has; `common/`: what CPUs of one kind share |
| `cmake/` | `kw_chain.cmake`: from a board to its SoC, include path and sources; `kw_dts.cmake`: runs the devicetree generator; `toolchain/` |
| `scripts/` | `kwdtgen.py`, the devicetree generator; checks (`check_*.py`, `budget.txt`); `romfix.py` finishes `rom.bin`; `freeze.py` makes the ROM for a mask; `send_image.py` is the other end of the recovery stream; `toolchains.py` builds and tests with several compilers; `kwemu/`, the Cortex-M0 emulator |
| `tests/` | `subsys`, `drivers` (C on this computer, with `harness` and `models`), `emu` (machine code on the emulator), `qemu` (the C tests for the other CPUs, on QEMU), `devicetree`, `tools` (tests of the scripts) |
| `doc/` | below |
| `release/<soc>-v<ROM version>/` | does not exist yet: `freeze.py make` creates one for every frozen ROM: `rom.bin`, `rom.elf`, `rom.map`, `rom.lst`, `gen/`, `MANIFEST.txt`. Never changed afterwards |

- [doc/GUIDE.md](doc/GUIDE.md): the ROM in an hour; porting to a chip, a derived chip, a silicon revision, a board; freezing.
- [doc/devicetree.md](doc/devicetree.md): how hardware is described, the bindings, the errors of the generator.
- [doc/drivers.md](doc/drivers.md): device classes, rules for drivers, a new driver step by step.
- [doc/contract-notes.md](doc/contract-notes.md): which function implements which clause of the contract; the end record.
- [doc/FROZEN.md](doc/FROZEN.md): the register of all frozen ROMs.
- [scripts/kwemu/README.md](scripts/kwemu/README.md): the emulator.

## State

- The finished ROM of the Cortex-M3 chip is not run by a test of this project. The chain test of the repository runs it, with a BL1 and a
  firmware behind it, on a simulated chip.
- No real chip exists yet. Every address, clock, divider and pin in `soc/` and `boards/`, the SPI controller
  (`drivers/spi/xspi.c`) and the UART (`drivers/serial/xuart.c`) are PLACEHOLDERS. Nothing has run on hardware, and nothing is frozen.
- RISC-V (`arch/riscv/`, `soc/kwref_rv32/`, `cmake/toolchain/riscv.cmake`) is a draft. It links with xPack GCC 15.2.0 for
  RV32, but exceeds several section budgets and has no boot test on a RISC-V core. See [the porting status](doc/GUIDE.md#8-risc-v).
