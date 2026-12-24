# Guide to kw-bl1

For somebody who has to change BL1, bring it to a new chip, or ship it. "Contract n" is section n of the boot contract 1.0, the
written specification that connects ROM code, BL1 and firmware. This project's copy of it is `docs/boot-contract.md`; its numbers
are in `src/bl1.h`. All commands are given from the project folder.

1. [One start, from entry to jump](#1-one-start-from-entry-to-jump)
2. [A new chip](#2-a-new-chip)
3. [A new board](#3-a-new-board)
4. [Clock set-up](#4-clock-set-up)
5. [A work-around](#5-a-work-around)
6. [Other hooks: watchdog, signature, anti-rollback](#6-other-hooks-watchdog-signature-anti-rollback)
7. [Release](#7-release)
8. [Update in the field](#8-update-in-the-field)
9. [Tests](#9-tests)
10. [RISC-V](#10-risc-v)
11. [What only hardware can show](#11-what-only-hardware-can-show)

## 1 One start, from entry to jump

```
code RAM   | firmware is loaded here ...                  | BL1: code, constants, data  |
           ^ KW_CHIP_CODE_BASE                            ^ KW_BL1_BASE = end - KW_CHIP_LOADER_SIZE
data RAM   | shared block | not touched                   | variables ->      <- stack  |
           ^ KW_CHIP_DATA_BASE                            ^ end - 4096
```

| Step | Where | What happens |
|---|---|---|
| 1 | `src/arm/start.S`, `bl1_reset` | r0 = shared block, r1 = magic, as the ROM left them. BL1 takes over exceptions (relay word, or VTOR), clears its variables |
| 2 | `src/bl1_main.c`, `bl1_main()` | takes over the information block, or builds a new one if no ROM of the contract ran |
| 3 | hooks of the chip | work-arounds for this ROM version, then the clock |
| 4 | `bl1_main()` | takes the watchdog seconds out of the request, chooses the media, goes in rounds |
| 5 | `src/bl1_dev.c`, `dev_open()` | starts the medium from reset, whatever the ROM left |
| 6 | `src/bl1_image.c`, `examine()` | reads header and state record of slot 3 and 4; checks in the order of contract 2.3; class: on trial, confirmed, unconfirmed |
| 7 | `mark()` | only for an image on trial: writes the next "tried" word and reads it back, before a byte of the image is loaded |
| 8 | `load()` | payload to its place, CRC-32, signature hook |
| 9 | `start()`, `bl1_jump` | storage idle, block completed, vector base back to the ROM, jump |

If loading fails, BL1 goes on at step 7 with the other slot. If no slot starts, BL1 goes back to the ROM by a reset: at once if BL1
itself is on trial, so that the confirmed BL1 comes back; otherwise after `KW_BL1_ROUNDS` rounds with the request "recovery",
so that the ROM offers its stream. A BL1 built with `KW_BL1_STREAM` asks on its own UART instead.

The medium is the one the ROM loaded BL1 from; no other is touched. If the ROM names none, because BL1 came by its stream or no ROM
ran, BL1 searches every storage medium it was built for, `board_medium()` first, and writes into the information block where it
found the firmware.

Rules the code keeps, and a change has to keep:

- Interrupts stay masked. Every wait has a bound. An exception ends in `bl1_fault()`: failure signal, reset request.
- No field of a header is used before the header CRC fits; nothing is started before the payload CRC fits in RAM.
- BL1 writes one thing to storage: "tried" words of slot 3 and 4. It cannot erase; `tools/check_names.py` checks that no
  such command is in the sources.
- Outside its own two areas BL1 writes only the image it loads and its fields of the shared block.
- Sources under `src/` know no chip and no board by name. They ask for a number, an option or a hook.

## 2 A new chip

A chip is a directory `chips/<name>/`. If it is close to an existing one, derive it: the directory then holds only the
difference. This is a complete derived chip; the id is one of those the contract keeps for test chips (0x4B70 to 0x4B7F).

`chips/mychip/chip.cmake`

```cmake
set(KW_CHIP_BASE kwc1)                  # the chip this one is derived from
```

`chips/mychip/chip.h`

```c
/* Chip "mychip": kwc1 with 256 KiB of code RAM. */
#ifndef KW_CHIP_MYCHIP_H
#define KW_CHIP_MYCHIP_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B7E
#undef  KW_CHIP_CODE_SIZE
#define KW_CHIP_CODE_SIZE     0x00040000
#endif
```

Build it and run its machine code on the simulator:

```
cmake -S . -B build/mychip -G "Unix Makefiles" -DKW_CHIP=mychip -DKW_BOARD=kwb1 -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
cmake --build build/mychip
ctest --test-dir build/mychip
```

Two rules make a chain of chips safe, and `tools/check_names.py` checks both: everybody writes `#include <chip.h>`,
`<board.h>`, `<hooks.h>` (a quoted include in a source of the base would find the numbers of the base), and every such header
has an include guard with the name of its own directory. A chain has at most three levels.

A chip without a relative starts as a copy of `chips/kwc1/`. Then:

1. **`chip.cmake`**: `KW_ARCH`, `KW_CPU` (the `-mcpu` of the compiler), `KW_EMMC_HOST` (`dw` for DW MSHC, `sdhci` for DWC_mshc),
   `KW_SPI` and `KW_UART` (step 6), `KW_CHIP_SOURCES`.
2. **`chip.h`, identity and memory.** Id, CPU kind, RAM and the size of the loader area have to be the numbers the ROM of this
   chip was built with. `KW_CHIP_VECTOR_RELAY` is 1 for a CPU without vector base register (Cortex-M0).
3. **`chip.h`, clock.** `KW_CHIP_CLOCK_HZ` is the highest CPU clock BL1 ever runs with: chapter 4.
4. **`chip.h`, cycle counts.** `KW_CHIP_POLL_CYCLES` and `KW_CHIP_LOOP_CYCLES` turn milliseconds into turns of a loop. They are
   the *fewest* cycles one turn takes; a number that is too high makes BL1 give up too early. For a Cortex-M0 the test
   `sim.waits` measures every bounded wait of the build and fails if one is too short. For another CPU read the loops of
   `wait_clear()`, `wait_int()` and `bl1_delay_ms()` in `bl1.lst` and count low: a cache or a branch prediction makes a loop
   faster than its listing suggests.
5. **`chip.h`, eMMC.** Base address, offset of the FIFO (DW MSHC), the two dividers: at most 400 kHz during identification and at
   most 20 MHz afterwards, from the input clock the host has *after* the clock set-up.
6. **SPI controller and UART.** `src/ph_spi.c` and `src/ph_uart.c` drive invented hardware; leave them alone, other chips here
   use them. `src/bl1.h` declares the functions a driver has: `spi_init()`, `spi_cs()`, `spi_xfer()`; `uart_init()`,
   `uart_putc()`, `uart_getc()`. Every wait in them needs a bound and calls `chip_wdt_kick()`. A driver that several chips can
   use is `src/<name>_spi.c` or `src/<name>_uart.c`, and `chip.cmake` says `set(KW_SPI <name>)`. One that only this chip has
   lies in the directory of the chip, is listed in `KW_CHIP_SOURCES`, and `chip.cmake` says `set(KW_SPI chip)`. Derived chips
   inherit the choice.
7. **`hooks.h`** names what this chip implements. A hook that is not named does not exist, and nothing warns about a function
   that was written but not named; look for it in `bl1.map`.
   - `chip_emmc_clock_on()`: clock and reset of the eMMC host. DW MSHC also needs the phase of its drive clock here.
   - `chip_emmc_glue()`: DWC_mshc only, vendor registers and card detect, after the reset of the host.
   - `chip_reset()`: only if the reset request of the Cortex-M (AIRCR) does not reset the whole system. RISC-V always needs it.
     Begin it with a barrier (DSB, `fence`): the request to the ROM was written just before and has to be in RAM.
8. **Tests.** The simulator takes all numbers from the headers. A chip whose hooks touch registers needs a model of them in
   `Start.map_devices()` of `tests/sim/stub.py`: an address without a device is a bus fault, there as on the chip.
9. Add a preset to `CMakePresets.json`, for Ninja and with the ending `-make`.

## 3 A new board

`boards/<name>/board.h` holds the identity and the options of BL1. `boards/kwb1/board.h` explains each one, `boards/kwb1n/` shows
a derived board, with `KW_BOARD_BASE` in its `board.cmake`.

| Decision | Option |
|---|---|
| Is this BL1 for one board or for every board of the chip? | `KW_BOARD_ID`; 0 = every board. A board that can read its id names `board_id()` |
| Where is the firmware? | `KW_BL1_EMMC` (1 boot areas, 2 user area), `KW_BL1_NOR`, `board_medium()`: the one to search first when the ROM names none |
| How often is a firmware on trial started? | `KW_BL1_TRIALS`, 1 to 4 |
| Does a hanging firmware on trial get a watchdog when the request names no seconds? | `KW_BL1_TRIAL_WDT_S`; needs the hook of the chip |
| Does the board show that nothing could be started? | `board_fail_signal()` |

A number outside its range stops the build (`src/bl1_dev.c`). An option that is 0 costs no code. `tools/budget.txt` says how
much each part may take; a new source file needs a line there.

## 4 Clock set-up

By default the clock of the reset stays. To set a PLL, a chip implements `chip_clock_init()`; `chips/kwc1/clock.c` shows the form
for an invented controller.

1. Write the target into `chip.h` (`KW_CHIP_PLL_HZ` on kwc1) and raise `KW_CHIP_CLOCK_HZ` to it. All bounds come from
   `KW_CHIP_CLOCK_HZ`: before the PLL runs, or if it never locks, they only last longer.
2. Order inside the function: wait states of the memories up, PLL on, bounded wait for lock, switch. Without lock leave the reset
   clock on and return 0. Otherwise return the CPU clock in Hz; BL1 writes it into the information block and sets flag 5, and
   the firmware must not assume the reset clock.
3. Set both eMMC dividers and the divider of the UART for the new input clocks. If the PLL does not lock, the eMMC clock is slower
   than planned, which is allowed; the baud rate of the UART is wrong, so a stream of BL1 does not work then.
4. The fix-ups run before the clock set-up. They see the reset clock.
5. A revision whose PLL behaves differently gets an erratum flag: chapter 5.

## 5 A work-around

**For a bug of the silicon** use a number that the compiler sees. The base defines `KW_CHIP_ERRATUM_<NAME>` as 0; the revision, a
derived chip, redefines it as 1; the code asks `if (KW_CHIP_ERRATUM_<NAME>)`, which costs nothing where it is 0. Example:
`chips/kwc1_r1/` and `pll_wait()` in `chips/kwc1/clock.c`.

**For a bug of the ROM** one BL1 image often has to serve chips with different ROM masks, so the choice is made at run time, by
the ROM version in the information block. Add an entry to the table of the chip, `chips/kwc1/fixups.c`; the bug and the register
of this example are invented:

```c
static void fix_rom2_to_4_nor(void)     /* ROM 2 to 4 leave the SPI controller in 16-bit mode */
{
    wr32(KW_CHIP_SPI_BASE + 0x10, 0);
}

static const struct { uint16_t first, last; void (*fn)(void); } fixes[] = {
    { 2, 4, fix_rom2_to_4_nor },        /* first and last ROM version that need it */
    ...
};
```

- ROM versions are counted in one row across all chips (contract 9.2), so a range means the same masks on every chip that
  inherits the table. The last version is the last mask *known* to have the bug; a new mask is checked, not assumed.
- Version 0 means that no ROM of the contract ran (debugger). An entry `{ 0, 0, ... }` sets up what the ROM otherwise has done.
- The function runs before the clock set-up and before BL1 touches storage.
- Say in the comment what the ROM does wrong and how it shows. Nobody can read the ROM's intention from the fix.
- An entry costs 8 bytes and its function; the budget `chip-board` in `tools/budget.txt` holds all of it.
- Host test T8 checks which entries run for which version. Add the new range there.

If the bug makes a *firmware* image unusable on some masks, the image says so itself with `min_rom`; no code is needed.

## 6 Other hooks: watchdog, signature, anti-rollback

**Watchdog.** `chip_wdt_kick()` is called for every block, every 4 KiB of a CRC and from every loop that waits; the host tests
run with a model watchdog of 50 ms, which has to stay quiet. `chip_wdt_arm(s)` starts it for a firmware on trial with the
seconds the updater wrote into the request. It also has to report a watchdog that runs from reset: return 1, also for `s` = 0.

**Signature.** Name `bl1_sig_check(h, payload, sig)` in `hooks.h` or `board.h`. It gets the header that was checked, never a second
read of the medium. `KW_BL1_SIG_REQUIRED` refuses images without a signature block; without the hook it is a build error. A
verifier fits into the loader area beside the budget, but proves nothing while the chip has no locked anchor for the key and no
locked debug port. Do not call the result secure boot.

**Anti-rollback.** Name `bl1_floor()`: the lowest `rollback` level of a firmware that may start. The level has to live where
software cannot lower it, and is raised only after an image was confirmed.

## 7 Release

1. Raise `KW_BL1_VERSION` in `board.h`. The ROM prefers the higher version among confirmed copies, and a firmware can demand a BL1
   version (`min_bl1`), so two different releases never carry the same one.
2. Build and test the preset of the product, and the host tests. An existing build directory is fine: everything that holds a
   number of `chip.h` or `board.h` is made again. For the reference chip:

   ```
   cmake --preset m0-dw-make
   cmake --build --preset m0-dw-make
   ctest --preset m0-dw-make
   cmake --preset host-make
   cmake --build --preset host-make
   ctest --preset host-make
   ```

3. Look at the image and let the checks of a ROM judge it, with the numbers of the chip it is meant for:

   ```
   python3 tools/bl1img.py info build/m0-dw-make/bl1.img
   python3 tools/bl1img.py verify build/m0-dw-make/bl1.img --chip 0x4B01 --board 0x0001 --rom 1 --code-ram 0x10000000:0x20000 --accept 0x01
   ```

4. Keep `bl1.elf`, `bl1.map` and `bl1.img` together. `stamp` in the header is free for a build number.

Further fields of the header go through the build: `KW_BL1_PACK_ARGS` holds more arguments for `bl1img.py pack`, separated by
semicolons. This BL1 states that it needs ROM version 1 or later, and carries build number 7:

```
cmake --preset m0-dw-make -DKW_BL1_PACK_ARGS="--min-rom;1;--stamp;7"
cmake --build --preset m0-dw-make
```

The value stays with the build directory until it is given again. `--id CHIP:BOARD` there adds an identity, for chips that share
the memory map. `--sig FILE` appends a signature block. A signature covers bytes 0 to 123 of the header, which hold its size,
and the payload (contract 2.4): pack once with a dummy block of the same size, sign bytes 0 to 123 and the `payload_size` bytes
from offset 0x1000 of that image, pack again with the real block.

An image for production that no firmware has confirmed yet can carry the confirmation from the start. Use it for units whose BL1 was
tested before, and never for an update:

```
python3 tools/bl1img.py pack build/m0-dw-make/bl1.elf -o build/m0-dw-make/factory.img @build/m0-dw-make/imgargs.txt --state confirmed
```

Factory: `bl1.img` or `factory.img` into slot 1 and slot 2, the firmware into slot 3 (places: contract 3). Without any
confirmation the device starts as well (class "unconfirmed" is the last resort of the ROM), and the firmware confirms both.

## 8 Update in the field

BL1 never writes itself. The updater of the running firmware does it, by the rules of contract 4.2 and 4.3; this is their short
form.

1. The running system is confirmed, BL1 and firmware. The target is the BL1 slot it did *not* start from (`bl1_slot` in the
   information block names the other one).
2. The version of the new BL1 is not below the `min_bl1` of any usable firmware slot: both BL1 copies have to serve both
   firmware copies.
3. Write in this order: destroy the old header, payload (read back, compare the CRC), state record with the trial word, header
   block last. A power cut at any point leaves the other copy in charge.
4. Write the request "try BL1 slot n" with watchdog seconds, reset. The ROM starts the new BL1 once.
5. The new firmware start sees `bl1_how` = 2, tests itself, and sets the confirm word of the BL1 slot, then its own if that is open.
6. If a later firmware needs the new BL1, copy it into the other BL1 slot too, now with its confirm word set in advance.

| What goes wrong | What happens |
|---|---|
| Power cut while writing | the slot has no valid header; the other copy starts |
| The new BL1 starts no firmware (wrong board, storage not reached) | it asks for a reset after one round; the confirmed BL1 starts |
| The new BL1 hangs | the watchdog of the ROM resets if the chip has one, else somebody has to; then the confirmed BL1 starts |
| The new firmware start does not confirm | the next reset starts the confirmed BL1 |
| Both BL1 slots are lost | the ROM starts a firmware with `min_bl1` = 0 directly, else offers its stream |

The request needs RAM that survives a reset. On a chip without it a new BL1 cannot be tried: install it with the confirm word set
in advance, into one slot, and the second one only after the first has started.

**Recovery.** After `KW_BL1_ROUNDS` rounds without a usable firmware BL1 writes the request "recovery" into data RAM and resets,
and the ROM offers its stream. This too needs RAM that survives the reset. On a chip without it the request is lost, and ROM and
BL1 reset each other for ever: give such a chip a BL1 with a stream of its own (`KW_BL1_STREAM` 1), which asks on its own UART
instead.

The ROM refuses a firmware with `min_bl1` of 1 or more on its stream. For such a product keep a recovery BL1 at hand, a BL1 with
`KW_BL1_STREAM` 1: send it through the stream of the ROM, then the firmware through its own. `boards/kwb1r/` is such a board, the
preset `m0-recovery` builds it.

## 9 Tests

| Test | What it runs |
|---|---|
| `host.*` | the sources against models of eMMC, both hosts, SPI NOR, UART and watchdog: selection, power cuts, faults, RAM |
| `sim.start` | the machine code from the entry to the first instructions of a firmware, trial, bus fault, stack, return to the ROM, a BL1 that came by stream, stream, a block of a later contract |
| `sim.waits` | the duration in CPU cycles of every bounded wait the build contains |
| `sim.m0sim` | the simulator itself |
| `tools.*` | packing script, build checks, products of the build, paths that leave the folder; `tools.alone`: a copy of the folder; `tools.variants`: copies with a changed header, a chip with its own SPI driver, wrong options |

The simulator runs the presets for a Cortex-M0. Two of them exist for code the others do not have: `m0-recovery` has the stream
and the UART; `m0-vtor` has the entry and the jump of a CPU with a vector base register (the same instructions as on a
Cortex-M3, M4 or M7), a PLL, and the slots in the user area of the eMMC. The builds for the M3, M4 and M7 are checked, not run.

`sim.start` and `sim.waits` print what they measured, one line for each of S1 to S10; S8 only where the build has a stream:

```
ctest --preset m0-dw-make -R "sim.start|sim.waits" -V
```

The device models of `tests/host` and `tests/sim` were written separately, on purpose: an error of thought in one does not hide in
the other. `tests/m0sim` is a Cortex-M0 without interrupts and sleep; code that uses more of the CPU ends the run with an error.
It counts cycles for memories without wait states. If a change deepens the stack or slows a loop, `sim.start` and `sim.waits`
say so. Test a new check by breaking the code it watches once.

The host tests run with the address sanitizer. Should one of them stand still instead of printing the report of an error, start the
program by hand with `ASAN_OPTIONS=symbolize=0`: the step that looks up names was seen to hang.

## 10 RISC-V

`src/riscv/start.S` and `src/riscv/bl1.ld` are drafts that were never assembled, and the C code was never compiled for RISC-V.
With a compiler installed the preset `rv32` builds them; expect to correct them first. Then check: `mtvec` accepts the table
(some cores need an alignment of 64 or 256 bytes), `fence.i` exists, `gp` is never used, the chip names `chip_reset()`. There is
no simulator for RISC-V here, so the first run is on hardware or on a simulator you add.

## 11 What only hardware can show

Both eMMC hosts on silicon (data path without DMA, write, busy); reliable write and its refusal on real devices; PLL and clock
numbers; every bound in real time; the watchdog; barriers; RISC-V; the real SPI controller and UART.

The NOR flash after a power cut inside the program of a "tried" word: BL1 programs the same, partly programmed word again at the
next start. A part with built-in ECC may refuse a second program of a 16-byte unit. BL1 then reads back a wrong word, gives up
the trial and starts the confirmed image; the updater has to install the new one again. The host test T4 plays both kinds of
part.
