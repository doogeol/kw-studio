# Guide to kw-rom

For a person who has never seen the project: sections 1 to 3 take about an hour with the sources open. Section 5 is for
the port to a real chip, section 7 for the tape-out. "Contract n.m" is a clause of the written boot contract, version 1.0;
[README.md](../README.md) says where that document is. Have it at hand.

## 1 What happens after a reset

1. **Every core** enters `rom_reset` in `src/arm/start.S` with interrupts masked and reads its number. Core 0 goes on. The
   others wait in `rom_park`, with registers only, until the running firmware releases them.
2. **Core 0** clears the relay word (the first word of data RAM) and `.bss`, then calls `rom_main()`.
3. `rom_main()` fills the information block for the next stage and takes the *request*: three words that a firmware may
   have left in RAM before it reset, for example "start firmware slot 4 once". The bits that act are cleared before
   anything can hang, so a request acts in one start only.
4. For each storage medium of the board, `scan()` looks at the two BL1 slots, then at the two firmware slots: in a first
   pass for requested and confirmed images, in a second pass for any usable one. The first image that passes every check
   is loaded into RAM and started. A bad one gets a reject code in the information block, and the next one has its turn.
5. If nothing starts, the ROM asks with `?` for an image over the UART. If nobody answers, everything begins again, for ever.
6. The jump is `rom_jump` in `start.S`. From then on the ROM is only its vector table: on a CPU that cannot move its
   vectors (Cortex-M0) every exception still arrives there, and `rom_relay` hands it to the image.

Any exception inside the ROM itself ends in `rom_fault()`: signal, system reset.

## 2 Reading the sources

In this order; each file begins with what it is for.

| Minutes | File | Look for |
|---|---|---|
| 10 | `src/rom.h` | contract numbers, the two structures, the hooks with their defaults, every function that crosses a file |
| 5 | `src/rom_main.c` | the main loop; `request_take()`; the end record |
| 15 | `src/rom_image.c` | `hdr_check()`: the checks in the order of their reject codes; `rom_boot_pair()`: order of the two copies; `start()` |
| 5 | `src/rom_dev.c` | which block of which medium a slot is |
| 10 | `src/emmc_card.c`, then `src/emmc_dw.c` or `src/emmc_sdhci.c` | one recovery for every error; every wait has a bound |
| 5 | `src/nor.c`, `src/stream.c` | |
| 10 | `src/arm/start.S`, `src/arm/rom.ld` | parking, relay, the RAM the ROM may use |

Rules that hold everywhere, and what enforces them:

| Rule | Enforced by |
|---|---|
| Only the storage commands of contract 3.1 and 3.2, none of which writes | `tools/check_insn.py`; every model of the tests |
| Every wait ends, and serves the watchdog when it can last longer than 1 ms | `TMO()` in `rom.h`; tests S9, S10 and `host` |
| RAM and registers only through `ram_ptr()`, `rd32()`, `wr32()` ... | the host tests do not run otherwise |
| No division, no 64-bit arithmetic, no library | the link has no library, so a helper of the compiler is an error |
| No initialised data | linker script, `tools/check_insn.py` |
| No decision by the name of a chip or board | `tools/check_names.py` |
| Every part has a size budget | `tools/check_size.py`, `tools/budget.txt` |

## 3 Chips and boards

A chip is a directory of `chips/`: `chip.h` (numbers, also for assembly and linker script), `chip.cmake` (CPU, eMMC host,
base), `hooks.h` (C functions the chip supplies), `start.inc` (two assembly macros). `chips/kwc1/chip.h` explains every number.
A board is a directory of `boards/` with a `board.h`: which media the ROM contains and their order. Since a ROM is frozen
with its chip, a "board" is what the ROM assumes about every board that will ever carry the chip; whatever differs
between boards must be read from a strap.

**A hook** is named in `hooks.h` by a macro of its own name, `#define chip_wdt_kick() kwc9_wdt_kick()`, and defined in
`hooks.c`. A hook that is not named gets the default of `rom.h`. A board does the same in its `board.h` and `hooks.c`.

**`sim.py`** beside a `hooks.c` tells the simulator tests what the hooks find there: `devices(rig)` maps the registers they use,
`MEDIA` is the order of the media when `board_media()` is a function. Without it the first access to such a register ends the
test with its address. So a chip or board with hooks passes the tests without a change outside its own directory. It is no part
of the ROM. Complete examples: `chips/kwc1t` (clock gates, reset reason) and `boards/kwb1t` (straps). Class `Numbers` of
`tests/sim/devices.py` describes the file.

**A derived chip, a silicon revision or a derived board** contains only its differences: its header includes the header of
its base and redefines numbers, and `chip.cmake` names the base. Examples: `chips/kwc1s` (derived chip), `chips/kwc1_r1`
(revision with an erratum), `boards/kwb1n`. Sources include `<chip.h>` in angle brackets, never in quotes: the quoted form
would find the header of the base first, without any warning. An erratum is a flag that is 0 in the base; the code tests
it with a plain `if`, which costs nothing where it is 0.

A pair without a preset is built with

    cmake -S . -B build/pair -G "Unix Makefiles" -DKW_CHIP=kwc1_r1 -DKW_BOARD=kwb1n -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
    cmake --build build/pair

## 4 Tests

**On this computer** (`tests/host`): the unchanged C files with models of all devices; `harness.h` is the place to begin.
This is where selection, limits, errors at every command and media faults are tested in large numbers. The hooks of the chip are
replaced by those of the harness, which counts their calls.

**Machine code** (`tests/sim`): the finished `rom.elf` on a Cortex-M0 simulator. One script by hand, which prints a line per case:

    python3 tests/sim/test_boot.py build/m0-dw-make/rom.elf build/m0-dw-make/tests/sim/numbers.txt build/m0-dw-make/tests/sim/image.bin

| Case | Script | Shows |
|---|---|---|
| S1 | `test_boot.py` | cold start with all cores; the complete state at the jump, and no stray write to RAM |
| S2 | `test_cores.py` | cores wait and arrive in the firmware; an unknown core stays in the ROM |
| S3 | `test_relay.py` | interrupts and SVC reach the image; without a relay word the ROM resets |
| S4 | `test_boot.py` | a request starts its slot once; a first BL1 on a device that had none |
| S5 | `test_boot.py` | damaged copy, no usable BL1, one damaged answer of the eMMC, dead medium |
| S6 | `test_stream.py` | recovery with real byte timing and a receiver of one byte; dead media; the sender is `tools/send_image.py` |
| S7 | `test_boot.py` | depth of the stack |
| S8 | `test_boot.py` | clocks of work for each byte of a large image, without the time of the medium |
| S9 | `test_time.py` | every wait lasts at least its nominal time |
| S10 | `test_wdt.py` | a watchdog of 50 ms is served in time; a trial starts one |
| S11 | `test_guard.py` | every core runs the RAM guard of `start.inc` before data RAM is used |
| REV, DER | `test_derivative.py` | a revision or derived chip against its base |

`tests/sim/devices.py` holds the devices, `image.S` the program that plays the next stage, `bench.py` the check of the
state at the jump. A model that sees something forbidden stops the test and says what it was.

**What no test here can show:** both eMMC hosts on silicon, timing and supply of real devices, the reset clock, wait states,
missing barriers, whether RAM survives a warm reset, how a core reads its number, whether a reset reaches every core, the real
SPI controller, UART, watchdog and straps.

## 5 Porting to a real chip

1. Copy `chips/kwc1` to a directory with the name of the chip and rename the include guards. Replace every number of `chip.h`
   by the one of the data sheet. The chip id comes from the register in contract 9.2 and must be entered there; the ROM version
   from the one in [FROZEN.md](FROZEN.md).
2. `chip.cmake`: CPU, eMMC host (`dw` or `sdhci`), empty base.
3. `start.inc`: how a core reads its number; RAM that must be written before it is read.
4. `hooks.h`, `hooks.c`: clock gates and pins of the ROM's own devices, clock and phase of the eMMC host, card detect,
   reset reason, watchdog, and on RISC-V the reset request. The comment in `src/rom.h` says what each hook must do. `sim.py`:
   the registers they use (section 3).
5. Replace `src/ph_spi.c` and `src/ph_uart.c` by drivers of the real controllers, with the same functions. `src/rom.h` says what
   the rest of the ROM relies on. What is easily missed:
   - every wait has a bound, and its loop calls `chip_wdt_kick()`;
   - `spi_xfer()` returns `SPI_TIMEOUT` when a byte does not finish, also when the block has no clock and every register reads 0;
   - `uart_init()` leaves the receiver empty, FIFO included;
   - `uart_flush()` waits for "transmission complete", not for "room in the FIFO" or "holding register empty": the image that starts
     next may set up the UART in its first instructions.
6. The board: media, their order, straps; `sim.py` if it has hooks.
7. `KW_CHIP_POLL_CYCLES` and `KW_CHIP_LOOP_CYCLES`: the fewest clocks one turn can take. On a Cortex-M0 test S9 finds a
   number that is too large. On another CPU measure on the first silicon or an RTL simulation; too small is safe, but
   `rom_delay_ms()` then takes longer.
8. Tests:
   - Add a preset in `CMakePresets.json`, with its twin for make. It brings the build checks and, on a Cortex-M0, the simulator tests.
   - Add the pair to `tests/host/CMakeLists.txt`: `kw_host_rom(rom_x <chip> <board> ENV)` and `kw_host_tests(x rom_x T2 T3 T4 T5 T6 T7
     T8 T9 T10)`, without T6 if the ROM has no eMMC and without T7 if it has no SPI NOR. **For a Cortex-M3, M4 or M7 and for RISC-V
     this is the only test of behaviour**: the simulator knows the Cortex-M0 alone.
   - The models in `tests/sim/devices.py` and `tests/host` (`model_nor.c`, `model_uart.c`) follow the placeholder SPI controller and
     UART: change them together with the drivers.
9. On hardware, before the tape-out: every item of "what no test here can show", with the same image on an FPGA or a test chip.

Whatever stays unknown stays marked PLACEHOLDER; `freeze.py` lists the files whose head says so.

## 6 Recovery

A device that finds nothing to start, whose strap asks for it, or that was asked by a request takes an image over the UART:
115200 baud, 8N1 on the placeholder chip. The other end is

    python3 tools/send_image.py --help

with the serial port and the image file as arguments. The image runs from RAM. Writing it to storage is the business of that image.

## 7 Freezing

A ROM that goes to a mask must be reproducible for as long as the chip is sold.

1. The preset of the chip and `host` pass all tests; the list of section 5, number 9, is done.
2. Look at the result first. The trial needs no git and writes only where it is told:

       python3 tools/freeze.py make kwc1 kwb1 --trial build/trial
       python3 tools/freeze.py verify build/trial

3. Commit everything. The next step needs git: it reads the commit id and refuses when this folder has uncommitted or
   unknown files. It never commits by itself.
4. Run `freeze.py make` with chip and board, without `--trial`, and with `--toolchain-archive` and the file the compiler was
   installed from. It builds twice in directories of different path length, compares, writes `release/<chip>-v<ROM version>/`
   and adds a line to [FROZEN.md](FROZEN.md).
5. Commit `release/` and `docs/FROZEN.md`. Keep the toolchain archive, and a machine that runs it, with the data of the mask.

`verify` with the directory of a release builds the ROM again from the present sources. When it differs, it names the source
files and tools that differ from the manifest; check out the commit of the manifest to get the ROM back.

What decides the bytes: the files, flags and tools of `MANIFEST.txt`. What does not: date, build directory, generator, language
settings, environment variables. One limit: build in a real path. Through a symbolic link the debug information of
`rom.elf` would contain the path; `rom.bin` would not. `freeze.py` takes care of that.

## 8 RISC-V

`src/riscv/`, `chips/kwcv/` and `cmake/riscv.cmake` follow the same contract, but no RISC-V assembler and no simulator was at
hand: the files were **never assembled and never run**. Before any use: assemble, link, review against contract 5.4 and 7,
and test on a model of the core. No RISC-V ROM may be frozen before that.
