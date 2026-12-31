# Guide to kw-rom

For a person who has never seen the project: sections 1 to 3 take about an hour with the sources open. Section 5 is for
the port to a chip, a derived chip, a silicon revision and a board, section 7 for the tape-out. "Contract n.m" is a clause of the written boot contract, version 1.0;
[README.md](../README.md) says where that document is. Have it at hand.

For a product with its own image format or boot order, start with the
[board policy guide (Korean)](custom-boot.ko.md) and [custom_m0](../boards/custom_m0/).
The sequence below describes the standard policy. A board may replace step 4 after opening each medium.
To own the entire C flow from step 3, set `KW_BOARD_MAIN` in the board's CMake file.
The [entry guide](board-main.ko.md) shows how to select boot services and implement product lock handling.

## 1 What happens after a reset

1. **Every core** enters `rom_reset` in `arch/arm/kw_arm_start.S` with interrupts masked and reads its number. Core 0 goes on. The
   others wait in `rom_park`, with registers only, until the running firmware releases them.
2. **Core 0** clears the relay word (the first word of data RAM) and `.bss`, then calls `rom_main()`.
3. `rom_main()` fills the information block for the next stage and takes the *request*: three words that a firmware may
   have left in RAM before it reset, for example "start firmware slot 4 once". The bits that act are cleared before
   anything can hang, so a request acts in one start only.
4. For each storage medium of the board, `scan()` looks at the two BL1 slots, then at the two firmware slots: in a first
   pass for requested and confirmed images, in a second pass for any usable one. The first image that passes every check
   is loaded into RAM and started. A bad one gets a reject code in the information block, and the next one has its turn.
5. If nothing starts, the ROM asks with `?` for an image over the UART. If nobody answers, everything begins again, for ever.
6. The jump is `rom_jump` in `kw_arm_start.S`. From then on the ROM is only its vector table: on a CPU that cannot move its
   vectors (Cortex-M0) every exception still arrives there, and `rom_relay` hands it to the image.

Any exception inside the ROM itself ends in `rom_fault()`: signal, system reset.

## 2 Reading the sources

In this order; each file begins with what it is for.

| Minutes | File | Look for |
|---|---|---|
| 10 | `include/kw/rom.h` | boot policy and the hook contracts; `boot_share.h` beside it has the contract numbers and the two structures |
| 5 | `subsys/boot/rom_main.c` | the main loop; `request_take()`; the end record |
| 15 | `subsys/boot/rom_image.c` | `hdr_check()`: the checks in the order of their reject codes; `rom_boot_pair()`: order of the two copies; `start()` |
| 5 | `include/kw/block.h`, `subsys/storage/rom_medium.c` | which block of which medium a slot is |
| 5 | [drivers.md](drivers.md), "The model"; `include/kw/device.h`; `build/<preset>/gen/devicetree_generated.c` of any build | what a device is, and how a call finds its driver |
| 10 | `subsys/emmc/mmc_core.c`, then `drivers/mmc/dw_mshc.c` or `drivers/mmc/dwcmshc.c` | one recovery for every error; every wait has a bound |
| 5 | `drivers/flash/spi_nor.c`, `subsys/stream/stream.c` | the flash finds its bus in `dev->cfg`; the stream names a role, not a driver |
| 10 | `arch/arm/kw_arm_start.S`, `arch/arm/rom.ld.in` | parking, relay, the RAM the ROM may use |

Rules that hold everywhere, and what enforces them:

| Rule | Enforced by |
|---|---|
| Common code takes the numbers of a device from its `cfg` | `scripts/check_names.py` refuses `KW_DT_<LABEL>_<MEMBER>`. A number written as such is found by the tests `host.moved` and `host.moved_sdhci`: there every device has other numbers than on the reference chip |
| A device is called through its class; no slot of a function table is empty | `scripts/check_insn.py`, `tools.build_checks`; `scripts/check_names.py` |
| Only the storage commands of contract 3.1 and 3.2, none of which writes | `scripts/check_insn.py`, for every call through a class; every model of the tests, for what reaches the registers |
| Every wait ends, and serves the watchdog when it can last longer than 1 ms | `TMO()` in `include/kw/reg.h`; tests S9, S10 and `host` |
| RAM and registers only through `ram_ptr()`, `rd32()`, `wr32()` ... | the host tests do not run otherwise |
| A storage address or a place in RAM passes the guards R1 to R4 ([README.md](../README.md)) | tests T12, T13; `tools.guard_mutants` |
| No division, no 64-bit arithmetic, no library | the link has no library, so a helper of the compiler is an error |
| No initialised data | linker script, `scripts/check_insn.py` |
| No decision by the name, the id or the version of a chip or board | `scripts/check_names.py` |
| Every part has a size budget | `scripts/check_size.py`, `scripts/budget.txt` |

## 3 Chips and boards

A chip is a directory of `soc/`, its *SoC*:

| File | Content |
|---|---|
| `soc.dtsi` | the numbers: memory, cores, clock, devices. [devicetree.md](devicetree.md) describes the notation; `soc/kwref_arm/soc.dtsi` explains every number |
| `soc.cmake` | architecture and CPU for the compiler, the base, C files |
| `kw_soc.h` | the hooks that the SoC supplies |
| `kw_soc_asm.inc` | two assembly macros: number of the running core, RAM guard |

A board is a directory of `boards/`: `board.cmake` names the SoC, `board.dts` enables the devices the ROM uses and gives the order of
the media, `kw_board.h` names hooks. Since a ROM is frozen with its chip, a "board" is what the ROM assumes about every board that
will ever carry the chip; whatever differs between boards must be read from a strap. A build is chosen by the board alone.

**A hook** is named in `kw_soc.h` by a macro of its own name, `#define soc_early_init() mychip_early_init()`, and defined in a C file
that `soc.cmake` lists in `KW_SOC_SOURCES`. A hook that is not named gets the default in `include/kw/driver.h` or `include/kw/rom.h`. A board does the same in
`kw_board.h` and `KW_BOARD_SOURCES`.

**`sim.py`** beside the hooks tells the emulator tests what the hooks find there: `devices(rig)` maps the registers they use,
`MEDIA` is the order of the media when `board_media()` is a function; `rig.watchdog(base)` is for a chip that has a watchdog
([drivers.md](drivers.md)). Without it the first access to such a register ends the
test with its address. So a SoC or board with hooks passes the tests without a change outside its own directory. It is no part
of the ROM. Complete examples: `soc/kwref_arm_t` (clock gates, reset reason) and `boards/ref_m0_t` (straps). Class `Numbers` of
`tests/emu/devices.py` describes the file.

**A derived chip, a silicon revision or a derived board** contains only its differences: its `.cmake` file names the base, its
`soc.dtsi`, `board.dts` or header includes the file of the base, `<base/soc.dtsi>`, and says what is different. A file that it does
not have is found in the base. Examples: `soc/kwref_arm_s` (derived chip), `soc/kwref_arm_r1` (revision with an erratum),
`boards/ref_m0_n` (derived board), `boards/ref_m0_s` (the reference board with another SoC: `board.cmake` alone). Headers of SoC and
board are included in angle brackets, never in quotes: the quoted form would find the header of the base first, without any
warning. An erratum is a property of the device that has it; the driver tests it with a plain `if`, which costs nothing where it
is absent.

## 4 Tests

**On this computer** (`tests/subsys`, `tests/drivers`): the unchanged C files with models of all devices;
`tests/harness/harness.h` is the place to begin.
This is where selection, limits, errors at every command and media faults are tested in large numbers. The hooks of the chip are
replaced by those of the harness, which counts their calls. T14 exercises the registered devices and all 256 handle
values for each class. T15 checks failed opens, slot ownership, close and reopen. The compiler must also reject
mismatched handles and operation tables in `tools.handles`.

**Machine code** (`tests/emu`): the finished `rom.elf` on a Cortex-M0 emulator. One script by hand, which prints a line per case:

    python3 tests/emu/test_boot.py build/ref_m0-make/rom.elf build/ref_m0-make/tests/emu/numbers.txt build/ref_m0-make/tests/emu/image.bin

| Case | Script | Shows |
|---|---|---|
| S1 | `test_boot.py` | cold start with all cores; the complete state at the jump, and no stray write to RAM |
| S2 | `test_cores.py` | cores wait and arrive in the firmware; an unknown core stays in the ROM |
| S3 | `test_relay.py` | interrupts and SVC reach the image; without a relay word the ROM resets |
| S4 | `test_boot.py` | a request starts its slot once; a first BL1 on a device that had none |
| S5 | `test_boot.py` | damaged copy, no usable BL1, one damaged answer of the eMMC, dead medium |
| S6 | `test_stream.py` | recovery with real byte timing and a receiver of one byte; dead media; the sender is `scripts/send_image.py` |
| S7 | `test_boot.py` | depth of the stack |
| S8 | `test_boot.py` | clocks of work for each byte of a large image, without the time of the medium |
| S9 | `test_time.py` | every wait lasts at least its nominal time |
| S10 | `test_wdt.py` | a watchdog of 50 ms is served in time; a trial starts one |
| S11 | `test_guard.py` | every core runs the RAM guard of `kw_soc_asm.inc` before data RAM is used |
| REV, DER | `test_derivative.py` | a revision or derived chip against its base |

Every start of these tests also gives a hash of all that the ROM did to the devices. `bus_golden.txt` holds the hashes of the
reference boards: a change that must not alter the behaviour must not alter a hash.

Tests S10 and S11 put registers of their own at 0x40040000 (`tests/emu/wdt/wdt.overlay`) and 0x40050000 (`tests/emu/guard/`): where a
chip has a device there, move them. For the first one the build stops with error E15 at the overlay.

`tests/emu/devices.py` holds the devices, `image.S` the program that plays the next stage, `bench.py` the check of the
state at the jump. A model that sees something forbidden stops the test and says what it was.

**The other CPUs** (`tests/qemu`): on a Cortex-M3, M4 or M7 the C tests run once more, compiled by the cross compiler with the flags of
the ROM, on the QEMU board with that CPU. They show that the compiler made right code of the C files for this CPU. The start code,
the registers and the time are not in them, and T1 is left out: the vectors that the contract prints are for the chip id of the
reference chip. One test by hand is the command that `ctest --preset ref_m3-make -R qemu.T4 -V` prints.

**What no test here can show:** both eMMC hosts on silicon, timing and supply of real devices, the reset clock, wait states,
missing barriers, whether RAM survives a warm reset, how a core reads its number, whether a reset reaches every core, the real
SPI controller, UART, watchdog and straps.

## 5 Porting

Four cases, from the largest to the smallest. Each begins with the commands, which were run as printed in the folder of the
project; the names and numbers in them are examples. To try them, work in a copy of the folder.

| You have | You write | Section |
|---|---|---|
| a new chip | a directory of `soc/`, one of `boards/`, usually drivers for its SPI controller and UART | 5.1 |
| a chip that differs from one you have in some numbers or devices | a directory of `soc/` with the differences, one of `boards/` with two lines | 5.2 |
| the same chip with an erratum or a corrected mask | the same, with fewer lines | 5.3 |
| another board, or another use of the devices | a directory of `boards/` | 5.4 |

Nothing outside `soc/`, `boards/`, `drivers/`, `dts/bindings/` and the lists of section 5.5 changes for any of them.

### 5.1 A new chip

    cp -R soc/kwref_arm soc/xy100
    cp -R boards/ref_m0 boards/xy100_evb
    perl -pi -e 's/kwref_arm/xy100/g; s/KWREF_ARM/XY100/g' soc/xy100/* boards/xy100_evb/*
    perl -pi -e 's/ref_m0/xy100_evb/g; s/REF_M0/XY100_EVB/g' boards/xy100_evb/*
    perl -pi -e 's/<0x4B01>/<0x5801>/; s/(kw,rom-version = )<1>/$1<4>/' soc/xy100/soc.dtsi
    cmake -S . -B build/xy100_evb -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake -DKW_BOARD=xy100_evb
    cmake --build build/xy100_evb -j2
    ctest --test-dir build/xy100_evb --output-on-failure

This is a complete ROM of a chip that equals the reference chip but for its name, id and version, and it passes every test. From here
on replace one placeholder after the other and run the last two commands again. A file that you add later, for example `kw_soc.h` for a
derived chip that had none, takes effect with the next build of the same directory; it need not be configured by hand:

1. **`soc.dtsi`: every number** by the one of the data sheet: memory, cores, reset clock, addresses, dividers. The chip id comes from
   the register in contract 9.2 and must be entered there; the ROM version from the one in [FROZEN.md](FROZEN.md). A device that the
   chip does not have goes away with its node. The `compatible` of the eMMC node chooses the host driver.
2. **`soc.cmake`**: architecture and CPU. A Cortex-M0 cannot move its vector table, nor can a Cortex-M0+ that was made without VTOR:
   its tree includes `<armv6-m.dtsi>`. A Cortex-M3, M4 or M7 includes `<armv7-m.dtsi>`. `kw,cpu-accept` follows from the CPU
   (contract 9.1). `soc/kwref_arm_m3` is an example of the second kind.
3. **`kw_soc_asm.inc`**: how a core reads its number; RAM that must be written before it is read.
4. **`kw_soc.h` and a C file, the hooks**: clock gates and pins of the ROM's own devices, clock and phase of the eMMC host, card
   detect, reset reason, and on RISC-V the reset request. The comment in `include/kw/rom.h` says what each must do. Registers that only a
   hook uses are a node of class `none`, whose address the hook takes from `KW_DT_<LABEL>_BASE`. `sim.py`: these registers for the
   tests (section 3). `soc/kwref_arm_t` is a complete example.
5. **Drivers**: the SPI controller, the UART and, if the chip has one, the watchdog are IPs nobody has named yet.
   [drivers.md](drivers.md) goes through a new driver step by step and says what is easily missed.
6. **The board**, a copy of `boards/ref_m0`: devices, media and their order, straps; `sim.py` if it has hooks.
7. **`kw,poll-cycles` and `kw,loop-cycles`**: the fewest clocks one turn of a loop can take. On a Cortex-M0 test S9 finds a number that
   is too large. On another CPU measure on the first silicon or an RTL simulation; too small is safe, but `kw_delay_ms()` then takes
   longer.
8. **On hardware, before the tape-out**: every item of "what no test here can show" (section 4), with the same image on an FPGA or
   a test chip.

Whatever stays unknown stays marked PLACEHOLDER in the first lines of its file; `freeze.py` lists these files.

### 5.2 A derived chip

A chip with less data RAM and another reset clock than the reference chip:

    mkdir soc/xy100_lite boards/xy100_lite_evb
    cat > soc/xy100_lite/soc.cmake <<'END'
    # SoC "xy100_lite": kwref_arm with less data RAM and a faster reset clock.
    set(KW_SOC_BASE kwref_arm)
    END
    cat > soc/xy100_lite/soc.dtsi <<'END'
    /* SoC "xy100_lite", PLACEHOLDER derived chip: kwref_arm with less data RAM and a faster reset clock. */
    #include <kwref_arm/soc.dtsi>

    / { kw,chip-id = <0x5802>; kw,rom-version = <5>; };
    &data_ram { reg = <0x20000000 0x8000>; };
    &cpus { kw,reset-hz = <16000000>; };
    &emmc0 { kw,div-id = <20>; kw,div-xfer = <1>; };        /* 400 kHz, 8 MHz */
    &uart0 { kw,divider = <139>; };                         /* 115108 baud */
    END
    cat > boards/xy100_lite_evb/board.cmake <<'END'
    # Board "xy100_lite_evb": the reference board with the derived chip.
    set(KW_BOARD_BASE ref_m0)
    set(KW_SOC xy100_lite)
    END
    cmake -S . -B build/xy100_lite_evb -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake -DKW_BOARD=xy100_lite_evb
    cmake --build build/xy100_lite_evb -j2
    ctest --test-dir build/xy100_lite_evb --output-on-failure

The tests now include `sim.derivative`: the new ROM against the ROM of its base, with the same images. An image made for the base alone
is refused, one with both ids starts on both.

- A line in `soc.dtsi` replaces one property and keeps the others: everything that follows from a number must be said too. Here the
  dividers follow from the clock.
- A device that moved: `/delete-node/ &emmc0;`, then the node again with its new address (`soc/kwref_arm_s`). One that is gone:
  `/delete-node/`, and a board that does not name it. The generator says where a reference is left over.
- Hooks of its own: a `kw_soc.h` that includes `<kwref_arm/kw_soc.h>` first, and `KW_SOC_SOURCES`.
- A base may have a base, up to three levels in all.

### 5.3 A silicon revision

The same chip id, a new mask, therefore a new ROM version, and the errata:

    mkdir soc/kwref_arm_r9 boards/ref_m0_r9
    cat > soc/kwref_arm_r9/soc.cmake <<'END'
    # SoC "kwref_arm_r9": silicon revision.
    set(KW_SOC_BASE kwref_arm)
    END
    cat > soc/kwref_arm_r9/soc.dtsi <<'END'
    /* SoC "kwref_arm_r9", PLACEHOLDER silicon revision: the eMMC host must be reset twice. */
    #include <kwref_arm/soc.dtsi>

    / { kw,rom-version = <6>; };
    &emmc0 { kw,erratum-reset-twice; };
    END
    cat > boards/ref_m0_r9/board.cmake <<'END'
    # Board "ref_m0_r9": the reference board with the silicon revision.
    set(KW_BOARD_BASE ref_m0)
    set(KW_SOC kwref_arm_r9)
    END
    cmake -S . -B build/ref_m0_r9 -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake -DKW_BOARD=ref_m0_r9
    cmake --build build/ref_m0_r9 -j2
    ctest --test-dir build/ref_m0_r9 --output-on-failure

`sim.derivative` here compares the machine code of both ROMs and names every function that differs: `rom_main`, `rom_boot_pair`, which hold
the ROM version, and the function with the work-around. A revision may differ in its version and in errata only.

A **new erratum**: a name under `defines` in the binding of the driver, for example `"defines": ["kw,erratum-reset-twice",
"kw,erratum-slow-fifo"]`; an `if (KW_DT_DW_MSHC_ERRATUM_SLOW_FIFO)` in the driver, which costs nothing in the ROMs without it; the
property on the node of the revision. An erratum of the SoC itself is a matter of its hooks.

### 5.4 A board

A board without SPI NOR, whose eMMC has its slots in the user area:

    mkdir boards/ref_m0_user
    cat > boards/ref_m0_user/board.cmake <<'END'
    # Board "ref_m0_user": ref_m0 without SPI NOR, slots in the user area of the eMMC.
    set(KW_BOARD_BASE ref_m0)
    END
    cat > boards/ref_m0_user/board.dts <<'END'
    /* Board "ref_m0_user", PLACEHOLDER: ref_m0 without SPI NOR, slots in the user area of the eMMC. */
    #include <ref_m0/board.dts>

    &spi0 { status = "disabled"; };
    /delete-node/ &nor0;
    / { chosen { kw,boot-media = <2>; /delete-property/ kw,boot-flash; }; };
    END
    cmake -S . -B build/ref_m0_user -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake -DKW_BOARD=ref_m0_user
    cmake --build build/ref_m0_user -j2
    ctest --test-dir build/ref_m0_user --output-on-failure

The drivers of the flash and of the SPI controller are not in this ROM. `sim.base_board` starts the chip also with everything
the base of the board enables. What a board decides at run time, by a strap, is a hook: `boards/ref_m0_t`.

### 5.5 Making it permanent

For a chip or a board that stays:

1. **Preset.** Copy the entries `ref_m0_s` and `ref_m0_s-make` in all three lists of `CMakePresets.json` (configure, build, test) and give
   them the name of the board. The preset has the name of its board.
2. **Recorded numbers.** `tests/devicetree` compares the numbers of every directory of `boards/` with a recorded file, and fails as long
   as one has none. Read the new files, line by line against the data sheet, then record them; here for the four boards above:

       for b in xy100_evb xy100_lite_evb ref_m0_r9 ref_m0_user; do
           cp build/$b/gen/devicetree_facts.h tests/devicetree/facts/$b.h
       done

   For a derivative also state the differences to its base in `DIFFERENCES` of `tests/devicetree/test_derived.py`.
3. **C tests.** Two lines in `tests/CMakeLists.txt`:

       cat >> tests/CMakeLists.txt <<'END'
       kw_host_rom(rom_xy100 xy100_evb ENV)
       kw_host_tests(xy100 rom_xy100 T2 T3 T4 T5 T6 T7 T8 T9 T10 T12 T13 T14 T15)
       END
       cmake --preset host-make && cmake --build --preset host-make
       ctest --preset host-make -R 'xy100|devicetree'

   Without T6 if the ROM has no eMMC, without T7 if it has no SPI NOR. **For RISC-V this is the only test of behaviour**;
   for a Cortex-M3, M4 or M7 `tests/qemu` repeats it with the machine code of that CPU. `kwemu` knows the Cortex-M0 alone.
4. **Bus hashes.** `tests/emu/bus_golden.txt` holds what the ROM of each board does to its devices. When the port is done, add the lines
   that the emulator tests print with `--bus-record` in place of the comparison (the command of section 4 with `--bus "<board> boot"
   --bus-record`, and so on for each script); from then on no change of the behaviour goes unseen.

## 6 Recovery

A device that finds nothing to start, whose strap asks for it, or that was asked by a request takes an image over the UART:
115200 baud, 8N1 on the placeholder chip. The other end is

    python3 scripts/send_image.py --help

with the serial port and the image file as arguments. The image runs from RAM. Writing it to storage is the business of that image.

## 7 Freezing

A ROM that goes to a mask must be reproducible for as long as the chip is sold.

1. The preset of the chip and `host` pass all tests; the list of section 4, "what no test here can show", is done.
2. Look at the result first. The trial needs no git and writes only where it is told:

       python3 scripts/freeze.py make ref_m0 --trial build/trial
       python3 scripts/freeze.py verify build/trial

3. Commit everything. The next step needs git: it reads the commit id and refuses when this folder has uncommitted or
   unknown files. It never commits by itself.
4. Run `freeze.py make` with the board, without `--trial`, and with `--toolchain-archive` and the file the compiler was
   installed from. It builds twice in directories of different path length, compares, writes `release/<soc>-v<ROM version>/`
   and adds a line to [FROZEN.md](FROZEN.md).
   The mask holds what this one compiler made, so take one of the versions of the table in the [README](../README.md), run the tests
   with it (`scripts/toolchains.py`), and use the same one for every trial.
5. Commit `release/` and `doc/FROZEN.md`. Keep the toolchain archive, and a machine that runs it, with the data of the mask.

`verify` with the directory of a release builds the ROM again from the present sources. When it differs, it names the source
files and tools that differ from the manifest; check out the commit of the manifest to get the ROM back.

What decides the bytes: the files, flags and tools of `MANIFEST.txt`. What does not: date, build directory, generator, language
settings, environment variables. One limit: build in a real path. Through a symbolic link the debug information of
`rom.elf` would contain the path; `rom.bin` would not. `freeze.py` takes care of that.

## 8 RISC-V

The `ref_rv32` draft assembles and links with xPack `riscv-none-elf-gcc` 15.2.0 using the prefix expected by
`cmake/toolchain/riscv.cmake`. The instruction check on the ELF passed. The build still stops in the size check.
These are bytes before and after moving storage, eMMC and the UART protocol into subsystems.

| Part | Before | After | Budget |
|---|---:|---:|---:|
| vectors | 512 | 512 | 192 |
| image | 1,030 | 1,030 | 1,024 |
| medium layer | 622 | 630 | 512 |
| eMMC device | 918 | 970 | 768 |
| SPI NOR | 414 | 436 | 320 |
| stream | 186 | 264 | 192 |

The first five parts were already over budget. The stream now includes the reply and flush paths. The total
rose from 5,080 to 5,208 bytes. The common budgets have been kept. No boot has been verified on a RISC-V core.
Do not freeze a RISC-V ROM before all size checks, review against contract 5.4 and 7 and testing on a core model.
The source checks (`tools.programs`, `RiscvDraft`) cover the trap's stack setup and the flags for access relative to `gp`.
