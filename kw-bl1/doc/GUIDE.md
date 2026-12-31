# Guide to kw-bl1

For the optional stage, see [제품별 진입점, 양산 이미지와 복구 정책](product-boot.ko.md).
The start below describes the reference boards. A board may supply its own `bl1_main`.

For somebody who has to change BL1, bring it to a new chip, or ship it. "Contract n" is section n of the boot contract 1.0, the
written specification that connects ROM code, BL1 and firmware. This project's copy of it is `doc/boot-contract.md`; its numbers
are in `include/kw/boot_share.h`. All commands are given from the project folder.

1. [One start, from entry to jump](#1-one-start-from-entry-to-jump)
2. [A new chip](#2-a-new-chip)
3. [A new board](#3-a-new-board)
4. [Clock set-up](#4-clock-set-up)
5. [A work-around](#5-a-work-around)
6. [Watchdog, signature, anti-rollback](#6-watchdog-signature-anti-rollback)
7. [Release](#7-release)
8. [Update in the field](#8-update-in-the-field)
9. [Tests](#9-tests)
10. [RISC-V](#10-risc-v)
11. [What only hardware can show](#11-what-only-hardware-can-show)

## 1 One start, from entry to jump

```
code RAM   | firmware is loaded here ...                  | BL1: code, constants, data  |
           ^ KW_DT_CODE_RAM_BASE                          ^ KW_BL1_BASE = end - KW_DT_LOADER_RAM_SIZE
data RAM   | shared block | not touched                   | variables ->      <- stack  |
           ^ KW_DT_DATA_RAM_BASE                          ^ end - 4096
```

| Step | Where | What happens |
|---|---|---|
| 1 | `arch/arm/kw_arm_start.S`, `bl1_reset` | r0 = shared block, r1 = magic, as the ROM left them. BL1 takes over exceptions (relay word, or VTOR), clears its variables |
| 2 | `subsys/boot/bl1_main.c`, `bl1_main()` | takes over the information block, or builds a new one if no ROM of the contract ran |
| 3 | `soc_fixups()`, `kw_clock_init()` | work-arounds of the chip for this ROM version, then the clock controller, if the board uses one |
| 4 | `bl1_main()` | takes the watchdog seconds out of the request, chooses the media, goes in rounds |
| 5 | `subsys/storage/bl1_medium.c`, `medium_open()` | starts the medium from reset, whatever the ROM left. From here the code reaches the hardware through device objects: `doc/drivers.md` |
| 6 | `subsys/boot/bl1_image.c`, `examine()` | reads header and state record of slot 3 and 4; checks in the order of contract 2.3; class: on trial, confirmed, unconfirmed |
| 7 | `mark()` | only for an image on trial: writes the next "tried" word and reads it back, before a byte of the image is loaded |
| 8 | `load()` | payload to its place, CRC-32, signature hook |
| 9 | `start()`, `bl1_jump` | storage idle, block completed, vector base back to the ROM, jump |

If loading fails, BL1 goes on at step 7 with the other slot. If no slot starts, BL1 goes back to the ROM by a reset: at once if BL1
itself is on trial, so that the confirmed BL1 comes back; otherwise after `KW_CFG_BL1_ROUNDS` rounds with the request "recovery",
so that the ROM offers its stream. A BL1 whose board names a `kw,recovery-uart` asks on its own UART instead.

The medium is the one the ROM loaded BL1 from; no other is touched. If the ROM names none, because BL1 came by its stream or no ROM
ran, BL1 searches every storage medium it was built for, `board_medium()` first, and writes into the information block where it
found the firmware.

Rules the code keeps, and a change has to keep:

- Interrupts stay masked. Every wait has a bound. An exception ends in `bl1_fault()`: failure signal, reset request.
- No field of a header is used before the header CRC fits; nothing is started before the payload CRC fits in RAM.
- BL1 writes one thing to storage: "tried" words of slot 3 and 4. It cannot erase; `scripts/check_names.py` checks that no
  such command is in the sources.
- An address on a medium and a place in RAM pass more than one guard, a write also W1 and W2: `README.md`, "The guards of a
  storage access". Do not take one out because another one "has checked that already".
- Outside its own two areas BL1 writes only the image it loads and its fields of the shared block.
- Sources outside of `soc/` and `boards/` know no chip and no board by name. They ask for a fact, an option or a hook.

## 2 A new chip

A chip is a directory `soc/<name>/`, a board a directory `boards/<name>/` that names its chip; a build is chosen by the board, so even
a first try of a chip needs one. Three cases: the chip is close to one that exists (2.1), it is a new silicon revision (2.2), or it
has no relative (2.3). In the first two the directory holds only the difference. Each example below is complete and can be typed in
as it stands (`tests/tools/test_variants.py` builds them from this text); the ids are some of those the contract keeps for test chips
(0x4B70 to 0x4B7F).

The name of a directory in `soc/` or `boards/` has small letters, digits and underscores. `scripts/check_names.py` refuses it, in any case,
as a word of the common sources, so that no code can ask which chip it runs on; a name that is a word there for another reason, such as
`core` or `one`, cannot be used. A name with a number in it, as `ref_m0`, does not meet this.

The directory of a chip:

| File | Content | Needed |
|---|---|---|
| `soc.cmake` | base (`KW_SOC_BASE`), or architecture and CPU of the compiler; C sources of this directory | always |
| `soc.dtsi` | the hardware facts, as devicetree: `doc/devicetree.md` | always |
| `kw_soc.h` | names the hook functions the chip has: 2.4 | without a base |
| `*.c` | the functions behind the hooks | if they do not fit into a macro |

### 2.1 A derived chip

`soc/mychip/soc.cmake`

```cmake
set(KW_SOC_BASE kwref_arm)              # the chip this one is derived from
```

`soc/mychip/soc.dtsi`

```dts
/* Chip "mychip": kwref_arm with 256 KiB of code RAM. */
#include <kwref_arm/soc.dtsi>

/ { kw,chip-id = <0x4B7E>; };
&code_ram { reg = <0x10000000 0x40000>; };
```

`boards/myboard/board.cmake`

```cmake
set(KW_BOARD_BASE ref_m0)               # everything else is as on this board
set(KW_SOC mychip)
```

Build it and run its machine code on the emulator:

```
cmake -S . -B build/myboard -G "Unix Makefiles" -DKW_BOARD=myboard -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/myboard
ctest --test-dir build/myboard
```

`soc/kwref_arm_s/` is an example with more in it: a device that moved to another address and has another driver.

Rules that make a chain safe, all checked by `scripts/check_names.py`: a file of a derived chip or board includes the same file of its
base as `<base/file>`; everybody writes `#include <kw_soc.h>` and `<kw_board.h>` (a quoted include in a source of the base would find
the hooks of the base); each of these headers has an include guard with the name of its own directory. A chain has at most three
levels.

### 2.2 A silicon revision

A revision keeps the chip id (contract 9.2). It is a derived chip whose `soc.dtsi` sets the flags of its errata on the nodes of the
IPs concerned. This one is a revision of `kwref_arm_v`, the test chip that uses its PLL, and the PLL locks slowly:

`soc/mychip_b/soc.cmake`

```cmake
set(KW_SOC_BASE kwref_arm_v)
```

`soc/mychip_b/soc.dtsi`

```dts
/* Revision B of kwref_arm_v: the PLL needs up to 10 ms to lock. */
#include <kwref_arm_v/soc.dtsi>

&clkc { kw,erratum-pll-slow-lock; };
```

`boards/myboard_b/board.cmake`

```cmake
set(KW_BOARD_BASE ref_m0_user)
set(KW_SOC mychip_b)
```

```
cmake -S . -B build/myboard_b -G "Unix Makefiles" -DKW_BOARD=myboard_b -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/myboard_b
grep SLOW_LOCK build/myboard_b/gen/devicetree_facts.h
ctest --test-dir build/myboard_b
```

The third command prints `#define KW_DT_CLKC_ERRATUM_PLL_SLOW_LOCK 1`. How a driver uses the flag, and how a new one is made:
chapter 5. An image for several revisions at once needs a choice at run time instead, which only the ROM version offers.

### 2.3 A chip without a relative

It states everything. This chip has a Cortex-M0, a DWC_mshc and the SPI controller and nothing else:

`soc/newchip/soc.cmake`

```cmake
set(KW_ARCH arm)                        # arch/<arch>/
set(KW_CPU cortex-m0)                   # -mcpu of the compiler
```

`soc/newchip/soc.dtsi`

```dts
/* PLACEHOLDER chip "newchip": an example, every number is invented. */
#include <armv6-m.dtsi>

/ {
    kw,chip-id = <0x4B7D>;
    kw,cpu-accept = <0x00000002>;
    chosen {
        kw,code-ram = &code_ram;
        kw,data-ram = &data_ram;
        kw,loader-ram-size = <0x4000>;
    };
    code_ram: memory@18000000 { reg = <0x18000000 0x30000>; };
    data_ram: memory@20000000 { reg = <0x20000000 0x18000>; };
    cpus: cpus {
        kw,cpu-kind = <0x01>;
        kw,clock-hz = <16000000>;
        kw,poll-cycles = <9>;
        kw,loop-cycles = <14>;
        cpu0: cpu@0 { compatible = "arm,cortex-m0"; reg = <0>; };
    };
    soc: soc {
        emmc0: mmc@50000000 {
            compatible = "snps,dwcmshc-sdhci";
            reg = <0x50000000 0x1000>;
            kw,power-byte = <0x0F>;
            kw,div-id = <20>;                   /* 16 MHz / (2 * 20) = 400 kHz */
            kw,div-xfer = <0>;                  /* 16 MHz */
            status = "disabled";
        };
        spi0: spi@50010000 {
            compatible = "kw,placeholder-spi";
            reg = <0x50010000 0x1000>;
            kw,divider = <1>;                   /* 16 MHz / (2 * 2) = 4 MHz */
            status = "disabled";
        };
    };
};
```

`soc/newchip/kw_soc.h`

```c
/* Chip "newchip": it has no hook functions. */
#ifndef KW_SOC_NEWCHIP_H
#define KW_SOC_NEWCHIP_H
#endif
```

`boards/newboard/board.cmake`

```cmake
set(KW_SOC newchip)
set(KW_BOARD_CONFIG KW_CFG_BL1_VERSION=1)
```

`boards/newboard/board.dts`

```dts
/* PLACEHOLDER board "newboard": firmware in the boot areas of the eMMC, else in SPI NOR. */
/dts-v1/;
#include <soc.dtsi>

/ {
    kw,board-id = <0x0001>;
    chosen { kw,boot-media = <1 3>; kw,boot-mmc = &emmc0; kw,boot-flash = &nor0; };
};
&emmc0 { status = "okay"; };
&spi0 {
    status = "okay";
    nor0: flash@0 { compatible = "jedec,spi-nor"; reg = <0>; };
};
```

`boards/newboard/kw_board.h`

```c
/* Board "newboard": it has no hook functions. */
#ifndef KW_BOARD_NEWBOARD_H
#define KW_BOARD_NEWBOARD_H
#endif
```

```
cmake -S . -B build/newboard -G "Unix Makefiles" -DKW_BOARD=newboard -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/newboard
ctest --test-dir build/newboard
```

What to put there for a real chip:

1. **Identity and memory.** Id, CPU kind, RAM and the size of the loader area have to be the numbers the ROM of this
   chip was built with. `kw,vector-relay` stands for a CPU without vector base register: include `<armv6-m.dtsi>` for it.
2. **Clock.** `kw,clock-hz` is the highest CPU clock BL1 ever runs with: chapter 4.
3. **Cycle counts.** `kw,poll-cycles` and `kw,loop-cycles` turn milliseconds into turns of a loop. They are
   the *fewest* cycles one turn takes; a number that is too high makes BL1 give up too early. For a Cortex-M0 the test
   `sim.waits` measures every bounded wait of the build and fails if one is too short. For another CPU read the loops of
   `wait_clear()`, `wait_int()` and `kw_delay_ms()` in `bl1.lst` and count low: a cache or a branch prediction makes a loop
   faster than its listing suggests.
4. **eMMC.** The host by its `compatible` (`snps,dw-mshc` or `snps,dwcmshc-sdhci`), its address, the offset of the FIFO (DW
   MSHC), the two dividers: at most 400 kHz during identification and at most 20 MHz afterwards, from the input clock the host has
   *after* the clock set-up.
5. **SPI controller and UART.** `drivers/spi/xspi.c` and `drivers/serial/xuart.c` drive invented hardware; leave them alone, other
   chips here use them. A real IP gets a driver, a binding and its `compatible` in the node: `doc/drivers.md` has a complete example.
6. **Labels.** Boards and tests expect `emmc0`, `spi0`, `nor0`, `uart0` and `clkc`.

### 2.4 The hooks of a chip

`kw_soc.h` names what the chip implements, by a macro with the name of the hook. A hook that is not named does not exist, and nothing
warns about a function that was written but not named; look for it in `bl1.map`. The eMMC hook defaults live in `include/kw/driver.h`.
Boot policy keeps its own defaults in `include/kw/bl1.h`.

- `soc_emmc_clock_on()`: clock and reset of the eMMC host. DW MSHC also needs the phase of its drive clock here.
- `soc_emmc_glue()`: DWC_mshc only, vendor registers and card detect, after the reset of the host.
- `soc_fixups()`: work-arounds for the ROM code: chapter 5.
- `soc_reset()`: only if the reset request of the Cortex-M (AIRCR) does not reset the whole system. RISC-V always needs it.
  Begin it with a barrier (DSB, `fence`): the request to the ROM was written just before and has to be in RAM.

Registers that only a hook uses are a node with `compatible = "kw,placeholder-sys"`: the hook gets `KW_DT_<LABEL>_BASE`. The emulator
takes all numbers from the devicetree, but a chip whose hooks touch registers needs a model of them in `Start.map_devices()` of
`tests/emu/stub.py`: an address without a device is a bus fault, there as on the chip.

Watchdog and clock controller are no hooks but devices with a driver: chapters 4 and 6.

### 2.5 A board that stays in the project

The tests of the preset `host` look at every directory of `boards/` and name what is missing. For `myboard` of 2.1:

1. Its presets in `CMakePresets.json`, for Ninja and with the ending `-make`: a copy of the entries of `ref_m0_s` in each of the three
   lists, with the new name in `name`, `inherits`, `configurePreset` and `KW_BOARD`.
2. Its facts, after a look at them:

   ```
   cp build/myboard/gen/devicetree_facts.h tests/devicetree/facts/myboard.h
   ```

3. If it is derived, a line in the table `DERIVED` of `tests/devicetree/test_derived.py`: the base, and every fact that differs from it.

   ```python
       ('myboard', 'ref_m0', {'CHIP_ID': (0x4B01, 0x4B7E), 'CODE_RAM_SIZE': (0x20000, 0x40000)}),
   ```

4. With a Cortex-M0, the record of its bus accesses (chapter 9):

   ```
   python3 tests/emu/test_start.py build/myboard build/myboard/tests/emu/config.txt myboard --record
   ```

Then:

```
cmake --preset host-make
cmake --build --preset host-make
ctest --preset host-make -LE alone
```

## 3 A new board

`boards/<name>/board.dts` holds the identity and says which devices BL1 uses for what; `board.cmake` names the chip and the options of
BL1; `kw_board.h` names the hooks of the board. `boards/ref_m0/` explains each line. A derived board again holds the difference
only. This one keeps its firmware in the user area of the eMMC, has no SPI NOR, and starts a firmware on trial up to three times:

`boards/userboard/board.cmake`

```cmake
set(KW_BOARD_BASE ref_m0)
set(KW_BOARD_CONFIG KW_CFG_BL1_TRIALS=3)
```

`boards/userboard/board.dts`

```dts
/* PLACEHOLDER board "userboard": ref_m0 with its slots in the user area of the eMMC and without SPI NOR. */
#include <ref_m0/board.dts>

/ {
    kw,board-id = <0x0010>;
    chosen {
        kw,boot-media = <2>;
        /delete-property/ kw,boot-flash;
    };
};
/delete-node/ &nor0;
&spi0 { status = "disabled"; };
```

```
cmake -S . -B build/userboard -G "Unix Makefiles" -DKW_BOARD=userboard -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake
cmake --build build/userboard
ctest --test-dir build/userboard
```

What a board decides:

| Decision | Where |
|---|---|
| Is this BL1 for one board or for every board of the chip? | `kw,board-id`; 0 = every board. A board that can read its id names `board_id()` in `kw_board.h` |
| Where is the firmware? | `kw,boot-media`: 1 boot areas, 2 user area of the eMMC, 3 SPI NOR, the one to search first when the ROM names none at the front; `kw,boot-mmc`, `kw,boot-flash` name the devices, which are set to `"okay"`. A strap that chooses names `board_medium()` |
| Does BL1 offer a recovery stream of its own? | `kw,recovery-uart` |
| How often is a firmware on trial started? | `KW_CFG_BL1_TRIALS`, 1 to 4 |
| Does a hanging firmware on trial get a watchdog when the request names no seconds? | `KW_CFG_BL1_TRIAL_WDT_S`; needs `kw,watchdog` |
| Does the board show that nothing could be started? | `board_fail_signal()` in `kw_board.h` |

The options `KW_CFG_*` stand in `KW_BOARD_CONFIG` of `board.cmake`, `include/kw/kw_config.h` lists all of them with their defaults. An
option that is not in this list stops the configuration, a number outside its range the build. The name of a board follows the rule of
chapter 2. A device that a board does not enable costs nothing: its driver is not compiled.
`scripts/budget.txt` says how much each part may take. Chapter 2.5 lists what else belongs to a board that stays.

## 4 Clock set-up

By default the clock of the reset stays. To set a PLL, a driver of the class `clock` implements the controller, and the board or the
chip enables its node and names it: `kw,clock = &clkc;`. `drivers/clock/clkc.c` shows the form for an invented controller,
`soc/kwref_arm_v/soc.dtsi` a chip that uses it.

1. Write the target into the node (`kw,pll-hz` of `clkc`; without one the driver does not compile) and raise `kw,clock-hz` to it. All bounds come from
   `kw,clock-hz`: before the PLL runs, or if it never locks, they only last longer.
2. Order inside the function: wait states of the memories up, PLL on, bounded wait for lock, switch. Without lock leave the reset
   clock on and return 0. Otherwise return the CPU clock in Hz; BL1 writes it into the information block and sets flag 5, and
   the firmware must not assume the reset clock.
3. Set both eMMC dividers and the divider of the UART for the new input clocks. If the PLL does not lock, the eMMC clock is slower
   than planned, which is allowed; the baud rate of the UART is wrong, so a stream of BL1 does not work then.
4. The fix-ups run before the clock set-up. They see the reset clock.
5. A revision whose PLL behaves differently gets an erratum flag: 2.2.

## 5 A work-around

**For a bug of the silicon** use a flag that the compiler sees. The binding of the driver lists `kw,erratum-<name>` under `defines`; the
revision, a derived chip, sets the property on the node of the IP; the driver asks `if (KW_DT_<DRIVER>_ERRATUM_<NAME>)`, which costs
nothing where it is 0. Example: `soc/kwref_arm_r1/`, `dts/bindings/clock/clkc.json` and `wait_lock()` in `drivers/clock/clkc.c`.

**For a bug of the ROM** one BL1 image often has to serve chips with different ROM masks, so the choice is made at run time, by
the ROM version in the information block. Add an entry to the table of the chip, `soc/kwref_arm/fixups.c`; the bug and the register
of this example are invented:

```c
static void fix_rom2_to_4_nor(void)     /* ROM 2 to 4 leave the SPI controller in 16-bit mode */
{
    wr32(KW_DT_SPI0_BASE + 0x10, 0);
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
- An entry costs 8 bytes and its function; the budget `hooks` in `scripts/budget.txt` holds all of it.
- Host test T8 checks which entries run for which version. Add the new range there.

If the bug makes a *firmware* image unusable on some masks, the image says so itself with `min_rom`; no code is needed.

## 6 Watchdog, signature, anti-rollback

**Watchdog.** A chip that has one gets a driver of the class `watchdog` (`doc/drivers.md`), and the board names the device:
`kw,watchdog = &wdt0;`. BL1 calls its `feed` for every block, every 4 KiB of a CRC and from every loop that waits; the host tests
run with a model watchdog of 50 ms, which has to stay quiet. `arm(s)` starts it for a firmware on trial with the seconds the updater
wrote into the request. It also has to report a watchdog that runs from reset: return 1, also for `s` = 0.

**Signature.** Name `bl1_sig_check(h, payload, sig)` in `kw_soc.h` or `kw_board.h`. It gets the header that was checked, never a second
read of the medium. `KW_CFG_BL1_SIG_REQUIRED` refuses images without a signature block; without the hook it is a build error. A
verifier fits into the loader area beside the budget, but proves nothing while the chip has no locked anchor for the key and no
locked debug port. Do not call the result secure boot.

**Anti-rollback.** Name `bl1_floor()`: the lowest `rollback` level of a firmware that may start. The level has to live where
software cannot lower it, and is raised only after an image was confirmed.

## 7 Release

1. Raise `KW_CFG_BL1_VERSION` in `board.cmake`. The ROM prefers the higher version among confirmed copies, and a firmware can demand a BL1
   version (`min_bl1`), so two different releases never carry the same one.
2. Build and test the preset of the product, and the host tests. An existing build directory is fine: everything that holds a
   fact of the devicetree or an option is made again, also after a file was added to a chip or board or taken away. For the reference board:

   ```
   cmake --preset ref_m0-make
   cmake --build --preset ref_m0-make
   ctest --preset ref_m0-make
   cmake --preset host-make
   cmake --build --preset host-make
   ctest --preset host-make
   ```

3. Look at the image and let the checks of a ROM judge it, with the numbers of the chip it is meant for:

   ```
   python3 scripts/bl1img.py info build/ref_m0-make/bl1.img
   python3 scripts/bl1img.py verify build/ref_m0-make/bl1.img --chip 0x4B01 --board 0x0001 --rom 1 --code-ram 0x10000000:0x20000 --accept 0x01
   ```

4. Keep `bl1.elf`, `bl1.map` and `bl1.img` together. `stamp` in the header is free for a build number.

Further fields of the header go through the build: `KW_BL1_PACK_ARGS` holds more arguments for `bl1img.py pack`, separated by
semicolons. This BL1 states that it needs ROM version 1 or later, and carries build number 7:

```
cmake --preset ref_m0-make -DKW_BL1_PACK_ARGS="--min-rom;1;--stamp;7"
cmake --build --preset ref_m0-make
```

The value stays with the build directory until it is given again. `--id CHIP:BOARD` there adds an identity, for chips that share
the memory map. `--sig FILE` appends a signature block. A signature covers bytes 0 to 123 of the header, which hold its size,
and the payload (contract 2.4): pack once with a dummy block of the same size, sign bytes 0 to 123 and the `payload_size` bytes
from offset 0x1000 of that image, pack again with the real block.

An image for production that no firmware has confirmed yet can carry the confirmation from the start. Use it for units whose BL1 was
tested before, and never for an update:

```
python3 scripts/bl1img.py pack build/ref_m0-make/bl1.elf -o build/ref_m0-make/factory.img @build/ref_m0-make/imgargs.txt --state confirmed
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

**Recovery.** After `KW_CFG_BL1_ROUNDS` rounds without a usable firmware BL1 writes the request "recovery" into data RAM and resets,
and the ROM offers its stream. This too needs RAM that survives the reset. On a chip without it the request is lost, and ROM and
BL1 reset each other for ever: give such a chip a BL1 with a stream of its own (`kw,recovery-uart`), which asks on its own UART
instead.

The ROM refuses a firmware with `min_bl1` of 1 or more on its stream. For such a product keep a recovery BL1 at hand, a BL1 with
`kw,recovery-uart`: send it through the stream of the ROM, then the firmware through its own. `boards/ref_m0_rec/` is such a board.

## 9 Tests

| Test | What it runs |
|---|---|
| `host.*` | the sources against models of eMMC, both hosts, SPI NOR, UART and watchdog: selection, power cuts, faults, RAM |
| `sim.start` | the machine code from the entry to the first instructions of a firmware, trial, bus fault, stack, return to the ROM, a BL1 that came by stream, stream, a block of a later contract |
| `sim.waits` | the duration in CPU cycles of every bounded wait the build contains |
| `sim.kwemu` | the emulator itself |
| `qemu.*` | only for a Cortex-M3, M4 and M7: the tests of `host.*` but T1, compiled for that CPU with the flags of BL1, on QEMU |
| `tools.handles` | compile 21 operations with all six handle classes and check driver table declarations |
| `T17`, `T18` | storage lifetime, wrong slots, timeout bytes, object identity, command indices and all 256 handle values |
| `devicetree.derived` | the facts of every board against their record; what a derived chip or board changes |
| `tools.*` | packing script, devicetree generator, build checks, products of the build, layout, paths that leave the folder; `tools.inventory`: no test case got lost; `tools.alone`: a copy of the folder; `tools.variants`: copies with changed facts, options and files, a chip with an SPI controller of its own, two with a watchdog, which every wait has to serve, wrong options, the examples of the documents |

The emulator runs the boards with a Cortex-M0. Two of them exist for code the others do not have: `ref_m0_rec` has the stream
and the UART; `ref_m0_v` has the entry and the jump of a CPU with a vector base register (the same instructions as on a
Cortex-M3, M4 or M7), a PLL, and the slots in the user area of the eMMC. For the M3, M4 and M7, QEMU runs the C files with the harness
in place of the registers (`tests/qemu`, T2 through T18). The NOR-only `ref_m3_n` preset runs tool tests.
The separate chain test boots the M3 images, including NOR and UART recovery, between ROM and firmware.
No full boot has been measured for the M4 or M7 images.

`sim.start` and `sim.waits` print what they measured, one line for each of S1 to S12; S8 only where the build has a stream:

```
ctest --preset ref_m0-make -R "sim.start|sim.waits" -V
```

S11 compares what BL1 did to the hardware with `tests/emu/bus_golden.txt`: a hash over every register access of every start, without
the polls of status registers. A change that is not meant to alter the behaviour leaves the hashes alone, even if the code gets
faster or slower. After one that is, record the board again; a new board gets its record the same way:

```
python3 tests/emu/test_start.py build/ref_m0-make build/ref_m0-make/tests/emu/config.txt ref_m0 --record
```

The device models of `tests/models` and `tests/emu` were written separately, on purpose: an error of thought in one does not hide in
the other. `scripts/kwemu` is a Cortex-M0 without interrupts and sleep; code that uses more of the CPU ends the run with an error.
It counts cycles for memories without wait states. If a change deepens the stack or slows a loop, `sim.start` and `sim.waits`
say so. Test a new check by breaking the code it watches once.

The host tests run with the address sanitizer. Should one of them stand still instead of printing the report of an error, start the
program by hand with `ASAN_OPTIONS=symbolize=0`: the step that looks up names was seen to hang.

## 10 RISC-V

`ref_rv32` is a draft. xPack `riscv-none-elf-gcc` 15.2.0 assembles the entry code and links `bl1.elf`.
The link map has 6,036 bytes of code and constants and 596 bytes of static RAM. Five parts exceed their budgets
in bytes, so the build stops before packaging.

| Part | Measured | Budget |
|---|---:|---:|
| Entry | 512 | 192 |
| Image checks and selection | 1,232 | 1,152 |
| Storage | 756 | 608 |
| eMMC device | 1,344 | 1,088 |
| SPI NOR | 760 | 544 |

Running `python3 scripts/check_insn.py build/ref_rv32/bl1.elf --arch rv32` separately reports two writes at
entry. The startup code masks interrupts with `csrci mstatus, 8` and `csrw mie, zero`. The checker rejects writes
to either register. Both findings and the same five size failures predate the driver split. The budgets and
instruction rules are unchanged. This image has no boot test.

A port also needs to check that `mtvec` accepts the trap table alignment, the core has `fence.i`, the code needs no
`gp`, and the chip provides `soc_reset()`. The current entry does not support `kw,vector-relay`.

## 11 What only hardware can show

Both eMMC hosts on silicon (data path without DMA, write, busy); reliable write and its refusal on real devices; PLL and clock
numbers; every bound in real time; the watchdog; barriers; RISC-V; the real SPI controller and UART.

The NOR flash after a power cut inside the program of a "tried" word: BL1 programs the same, partly programmed word again at the
next start. A part with built-in ECC may refuse a second program of a 16-byte unit. BL1 then reads back a wrong word, gives up
the trial and starts the confirmed image; the updater has to install the new one again. The host test T4 plays both kinds of
part.
