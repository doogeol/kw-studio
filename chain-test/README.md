# Chain test: three finished binaries, one after the other

Runs `rom.bin`, `bl1.img` and `firmware.img` as machine code on a simulated chip with a Cortex-M3 or a Cortex-M0 and with simulated
storage, and checks what the boot contract 1.0 promises: which image starts, the state at every jump, the information block, the
request, the state words on the medium, the release of the second core. It is the place where a mistake in one of the separate copies of the chip's numbers
shows.

It takes the projects' finished files as arguments. Its checks are independent of their sources and directory layout.
For the optional product test, `--pack` also lets you run a supplied packer to create the firmware fixture.
"[4.1]" in the sources is a section of the boot contract, the file `boot-contract.md` in the `docs` folder of the repository.

**On the Cortex-M3 chip `kwref_arm_m3` the firmware is kw-rtos**: its sample `boot_shell`, the file that its build leaves, with the real
drivers for UART, eMMC and SPI NOR. The chip has no test port, so nothing else can pass there: a state word gets onto the medium
through a driver or not at all.

> **The runs for the chips with a Cortex-M0 have no kw-rtos in them.** kw-rtos has a board with the number of one of them (`ref_m0`, chip
> 0x4B01), but its clock and its addresses are others, and it cannot run on this chip. So `--fw` takes a small
> stand-in made by `standin/make_fw.py`. A pass with it says something about the ROM code and the BL1 and nothing about kw-rtos.
> `run.py` says for every firmware image whether it is the stand-in.

## Use

Needed: Python 3.8 or later. For the stand-in also `arm-none-eabi-gcc`; for one test of `selftest.py` that and `qemu-system-arm`.

```
python3 selftest.py                                        # the test of the test; needs no binary, under a second

python3 run.py --board ref_m3 --rom rom.bin --bl1 bl1.img --fw boot_shell.img --fw2 boot_shell-version2.img
        --bl1b bl1-version2.img --bl1b bl1-ref_m3_n.img --bl1-stream bl1-ref_m3_rec.img [-v]

python3 standin/make_fw.py --chip kwref_arm -o fw.img
python3 standin/make_fw.py --chip kwref_arm --version 0x20000 --size 9000 -o fw2.img
python3 run.py --rom rom.bin --bl1 bl1.img --fw fw.img --fw2 fw2.img \
        --bl1b bl1-version2.img --bl1b bl1-other-board.img --bl1-stream bl1-recovery.img [--medium nor] [--chip kwref_arm_s] [-v]

python3 wrong_copies.py --rom rom.bin --bl1 bl1.img --fw fw.img    # does it notice a wrong number? --help: for ref_m3
```

`run.py` prints a line per image and per scenario. Exit status: 0 every chosen scenario passed, 1 one failed, 2 none failed but one
could not run because its image was not given. `--scenario NAME ...` chooses, `--scenario nor` is the whole list on SPI NOR. `-v`
shows every jump: registers, shared block, state words written by a loader. The whole list takes 25 to 45 s of CPU time on a chip with
a Cortex-M0, three and a half minutes on `ref_m3` and six and a half on `ref_m3_n`: a firmware of 50 KB comes over the UART at 115200
baud several times, and a ROM that waits for an eMMC that is not there does so in full.

| Option | File |
|---|---|
| `--rom`, `--bl1`, `--fw` | the three binaries, as their projects build them |
| `--board` | a board that a chip file describes: which memories are fitted. It chooses chip and medium; `ref_m3`, `ref_m3_n` |
| `--chip`, `--medium` | for a chip file without boards |
| `--fw2` | a firmware with a higher version (`mixed-builds`) |
| `--bl1b` | another BL1, may be given twice: for the same board with a higher version (`mixed-builds`), for another board of the same chip (`bl1-trial-no-fw`). The header tells which it is |
| `--bl1-stream` | a BL1 that can receive a firmware on its own stream (last part of `no-firmware`) |
| `--bl1-trials` | how often this BL1 starts a firmware on trial, a build option of 1 to 4 [4.1]; 1 without the option |
| `--fw-confirm`, `--fw-trial`, `--fw-put`, `--fw-trial-bits` | how to talk to this firmware: the console lines that make it confirm, ask for a trial and take an image file, and its own request bit "I asked for a trial" |

### Which builds fit together

The three files must describe the same chip: the chip id, not the name of a preset, decides.

A chip has the name of its SoC in both projects (contract 9.2); a preset has the name of its board. The projects offer every preset
also with the ending `-make`, for make instead of Ninja; the images are in `build/<preset>/` of the project.

| Chip | Option | ROM code | `--bl1` | `--bl1b`, another board | `--bl1-stream` | `--fw` |
|---|---|---|---|---|---|---|
| `kwref_arm_m3` (0x4B03, two Cortex-M3, DW MSHC) | `--board ref_m3` | `ref_m3` | `ref_m3` | `ref_m3_n` | `ref_m3_rec` | kw-rtos `ref_m3`, `boot_shell` |
| the same, slots in SPI NOR, no eMMC | `--board ref_m3_n --bl1-trials 2` | `ref_m3` | `ref_m3_n` | `ref_m3` | `ref_m3_rec` | kw-rtos `ref_m3_n`, `boot_shell` |
| `kwref_arm` (0x4B01, two Cortex-M0, DW MSHC) | `--chip kwref_arm` | `ref_m0` | `ref_m0` | `ref_m0_n` | `ref_m0_rec` | stand-in |
| `kwref_arm_s` (0x4B02, one Cortex-M0, DWC_mshc) | `--chip kwref_arm_s` | `ref_m0_s` | `ref_m0_s` | `ref_m0_s_n` | `ref_m0_s_rec` | stand-in |
| `kwref_arm_h` (0x4B71, two Cortex-M0, DWC_mshc) | `--chip kwref_arm_h` | `ref_m0_h` | none | - | - | stand-in |

- `kwref_arm_h` is a test chip inside the ROM project. Without `--bl1` the scenarios `direct`, `direct-refused`, `trial-request`,
  `power-cycle` and, on the eMMC, `emmc-half-way` run.
- The BL1 with a higher version (the second `--bl1b`) has no preset: build a copy of the BL1 project with `KW_CFG_BL1_VERSION=2` in
  `boards/ref_m0/board.cmake`; the other boards inherit it. A kw-rtos with a higher version: `-DKW_CFG_BOOT_VERSION=2` for its CMake.
- One firmware file of kw-rtos serves the direct path and the way through a BL1: its header says `min_bl1` = 0. The scenarios change
  headers, for example the version, and never a byte of a payload.
- `--bl1-stream` of `ref_m3_n` is a BL1 for board `ref_m3`; the last part of `no-firmware` sends a firmware whose header lists both boards.
- The BL1 of `ref_m0_n` and `ref_m0_s_n` can also be `--bl1` with `--medium nor`. Both start a firmware on trial twice:
  `--bl1-trials 2`.

### Several compilers

```
python3 toolchains.py --rom-builds <dir> --bl1-builds <dir> --fw-builds <dir> [--fw-next <dir>] [--bl1-next <dir>] [--across]
        <toolchain> ...
```

runs the list for the binaries of several releases of `arm-none-eabi-gcc`, 10.3 to 15.3, and makes the stand-in with each. The directories
are what the program `scripts/toolchains.py` of the ROM and of the BL1 project leaves with `--work`, and `kw matrix` of kw-rtos with `-o`.
`--across` also combines the oldest ROM with the newest BL1 and firmware and the reverse. A start of the program with `--help` says the
rest.

## Optional custom_m0 product chain

Use Python 3.8 or later. Set `PACK` to the ROM board's trusted `custom_m0` packer `pack.py`, which both ROM
presets share. Put `arm-none-eabi-gcc` and `arm-none-eabi-objcopy` on `PATH`. Run these commands from this directory.

**Firmware only, direct_m0 (21 cases).** Set `DIRECT_ROM` to this preset's `rom.bin`. The first command needs
no BL1 source, build or image. The optional second command installs the supplied confirmed BL1 in both NOR
slots and tests that the ROM still ignores it. Even explicit `KRQ1` requests for slots 1 and 2 must leave
both BL1 status bytes zero. Only the NOR mirror check for slot 4 may touch the BL1 region. In UART recovery
the ROM must reject a BL1 header with `E14` and accept the next firmware. Without `--bl1` the test generates
a minimal BL1 test record in memory for this rejection check.

```sh
python3 product_chain.py --direct-only --rom "$DIRECT_ROM" --pack "$PACK"
python3 product_chain.py --direct-only --rom "$DIRECT_ROM" --bl1 "$BL1" --pack "$PACK"
```

**Selectable BL1, custom_m0.** Set `ROM` to this preset's `rom.bin`. The first command runs 20 cases with
both BL1 slots empty. Requests for either slot report absent images and fall through to the PRD1 firmware.
For 22 cases with a loader present, set `BL1` to the `custom_m0` loader's `bl1.img`. On the same chip, a normal
boot must run firmware directly, a valid `KRQ1` command 1 must select BL1 once, and the following reset must
run firmware directly again. Additional cases cover a valid, missing or damaged BL1 in slot 2.

```sh
python3 product_chain.py --rom "$ROM" --pack "$PACK"
python3 product_chain.py --rom "$ROM" --bl1 "$BL1" --pack "$PACK"
```

With `--pack` the test runs `standin/make_fw.py` for `kwref_arm` (version 7, 5,001 bytes), extracts the raw firmware
and runs the specified Python packer with `--version 7 --block 2`. Temporary firmware files are removed on exit.
With existing KIMG and PRD1 files containing the same unpadded firmware payload, replace `--pack "$PACK"` with
`--fw fw.img --product product.img` in any command above. This requires only Python and the finished binaries.

The test observes the CPU at every jump and SPI reads to distinguish identical firmware payloads. It checks
the shared block and CRC, request consumption before media access, second-core startup and unchanged flash.
Cases cover PRD1 alone, both slot boundaries, bad header and payload CRCs, product ID mismatch, invalid block ranges,
factory fallback and a standard KIMG version comparison. It exits at the first failure. The firmware is the
Cortex-M0 stand-in. The regular `run.py` scenarios remain independent.

## Files

| File | Content |
|---|---|
| `contract.py` | this folder's own reading of the contract: formats, damaged and re-numbered images, and `predict()`, which computes what one start has to do |
| `media.py` | eMMC device, SPI NOR, the person or the program at the other end of the UART |
| `hosts.py` | registers of the DW MSHC, the DWC_mshc, and the PLACEHOLDER SPI controller, UART and clock controller |
| `cmsim/` | the simulator of Cortex-M0 and Cortex-M3 |
| `bench.py` | chip and board put together; the watch over every rule that holds in every scenario |
| `product_chain.py` | direct firmware boot and optional BL1 with the custom_m0 PRD1 format |
| `scenarios.py`, `run.py` | the scenarios; command line and report |
| `chips/*.json` | the virtual chips: one more copy of the numbers |
| `standin/` | the stand-in firmware and the program that makes it |
| `toolchains.py` | `run.py` for the binaries of several compilers |
| `selftest.py` | `contract.py` against every byte vector of the contract; simulator and models against small stubs |
| `selftest_m3.S` | a program that `selftest.py` runs in `cmsim` and on QEMU: flags, IT blocks, exceptions, BASEPRI, faults. QEMU cannot run the chain itself: it has no machine with these devices |
| `wrong_copies.py` | copies of the binaries (21 for `kwref_arm`, 24 for `kwref_arm_m3`) with one mistake each; every one has to be found |

## What is watched in every scenario

- At every jump [7]: the image is complete in RAM, pc, r0, r1, MSP, PRIMASK, thread mode, relay word 0, no interrupt enabled or
  pending, SysTick off, other cores parked in the ROM, last eMMC command CMD0, NOR deselected. On a Cortex-M3 also VTOR = the table of the
  ROM, BASEPRI and FAULTMASK 0, MPU off, no fault status left over.
- At the gate [5.4]: the second core enters at the address of its gate with its number in r0 and with interrupts masked. On a
  Cortex-M3 every core then has to use a vector table inside the firmware.
- The firmware [4.2, 5.3]: it takes the request (bits 15:0 are clear afterwards), and it writes confirm words and tried[0] and nothing else.
  While it installs a file it writes to the slot of that file only. It is judged by the media, RAM and the pins. What it prints is
  read in one place, `Bench.install()`: a program that sends a file has to wait until the firmware asks for it.
- A file for the firmware comes at the pace of the line, 115200 baud without flow control: a byte that is not taken in time is lost, and
  that is a fault.
- RAM [5, 6]: no loader writes a gate, data RAM below its own area, or code RAM outside of the images it loads.
- Every field of the information block and the request, against `contract.predict()`.
- Media [2.5, 3.1, 3.2, 4.2]: the ROM writes nothing and uses only the frozen commands, at most 400 kHz until CMD7 and 20 MHz
  afterwards; a BL1 writes tried words only, and no 16-byte unit of the NOR twice.
- Controllers: commands without a card clock, FIFO misuse, registers written while they are locked, status bits left over ...
- FIFOs of UART and SPI controller: a loader gets one byte in each direction, because contract 3.3 promises that a ROM needs none. The
  firmware gets the depth of the chip.
- Clock controller and system block of the Cortex-M3 chip: no loader writes to them, no device is used while its gate is closed.
- UART: no byte is cut off, by a new set-up, by the jump to an image or by a reset that a loader asks for.
- Any fault of a core.

The models accept every legal command sequence, not only the one of today's drivers. DMA, boot operation mode and commands outside
of the model are reported by name; they are missing here, not forbidden (the ROM's frozen list excepted).

## The virtual chips

`chips/kwref_arm_m3.json` is written from the data sheet of that placeholder, `chip-kwref_arm_m3.md` in the `docs` folder of the repository,
not from a devicetree of a project: it is one of the four copies of these numbers. Its boards say which memories are fitted:
`ref_m3` has an eMMC of 128 MiB and a SPI NOR of 16 MiB with four data lines, `ref_m3_n` the NOR alone: the eMMC host is there and nothing
answers it.

`chips/kwref_arm.json` holds the placeholder chip of contract 9.3. The contract does not give addresses for the devices of the
placeholder chips, a register layout for SPI controller and UART, or RAM sizes for `kwref_arm_s`: these were read off the bus
accesses, the machine code and the headers of the finished `rom.bin` and `bl1.img`. So for these numbers the test finds a **difference**
between ROM code and BL1, or a change against the day they were written down, but not a mistake both have had from the beginning.
All of them are PLACEHOLDERS until a real chip exists.

The stand-in reaches the state words through a test port at 0x4FFF0000 (`TestPort` in `bench.py`), which no chip has. It exists only for
chip files that do not say `"test_port": false`.

## Known result

With the builds of 2026-12-27 (all three projects as of the commit that added story C11):

| Chip, board | Firmware | Compilers | Result |
|---|---|---|---|
| `kwref_arm_m3`, `ref_m3` (eMMC) and `ref_m3_n` (SPI NOR) | kw-rtos | 10.3, 13.3, 15.3 | all 30 and all 29 scenarios pass |
| `kwref_arm`, `kwref_arm_s`, eMMC and SPI NOR | stand-in | 13.3 | all 27 and all 26 |

One scenario less on SPI NOR: `state-lost` needs an eMMC. A ROM code or a BL1 from before that day fails it, and so does a firmware whose
eMMC driver calls a block without data a time-out of the device.

Older runs, not repeated, without `state-lost`: the ROM of 10.3 with the rest of 15.3 and the reverse, all other scenarios; `kwref_arm_h`
with 13.3, the 5 of the direct path on the eMMC and 4 on SPI NOR; 11.3, 12.3 and 14.3 on the Cortex-M3 boards, the scenarios `good`, `direct`, `fresh-device`, `fw-trial-hang`,
`install`; 10.3 and 15.3 on the Cortex-M0 chips.

`install`: the firmware keeps up with the line; at most 59 bytes waited (GCC 13.3), and its receive ring has room for 256. A kw-rtos from
before 2026-12-26, step `m3-chain-fix`, fails it and `install-cut`: it lost bytes at 115200 baud with a CPU clock of 8 MHz. One from
before step `owner-decisions` of the same day fails both, too: it wrote the trial word when the trial was asked for, not before the
header as contract 4.2 says, so a power cut left a complete new header that nothing called a trial.

A firmware built for the other board is refused by the BL1 of `ref_m3` and of `ref_m3_n` with 17; the ROM, which knows no board, starts it.

Five rules are easy to break and have scenarios of their own:

- `stream-bl1` (story C8) with `--medium nor`: a BL1 that came by stream is told `medium` = 4 and has to find the firmware on every
  storage medium it was built for, not only on the first one of its board.
- `install-cut`: the trial word has to be on the medium before the header [4.2]. A complete header without it is an image that no
  loader tries and that nobody has confirmed.
- `state-lost`: a state block that cannot be read is no reason to refuse the slot [2.3], and no loader may come across it on the way to
  another block: the ROM reads the second block behind the header of slot 1 first, not the next one [3.1].
- `install`: the firmware has to take its file at the pace of the line, at the CPU clock of a reset, while it writes the medium.
- `emmc-half-way`: an eMMC that stops answering during its identification still gets a CMD0 before an image of another medium starts.

## A new scenario

Write a function in `scenarios.py`, `@scenario("name", "story of the contract")`, that builds a bench, places images and calls
`t.expect(bench, starts, rejects)`: a reset, with the images that must start. `cold=True` is a power cycle, `cmd=` a request that
the firmware leaves. Say what must happen in plain numbers; `expect()` compares them with `contract.predict()` too and reports "THE
TEST IS WRONG" if the two do not agree. `contract.py` makes changed images: `reheader()`, `flip()`, `torn_payload()`, `hanging()`.

A scenario that needs more of the firmware than the stand-in can do says `own_drivers=True` and is on the list of the chips without a
test port only. One that SPI NOR cannot get into says `emmc_only=True`.

A new chip is a new file in `chips/`; another controller is a class in `hosts.py` and its name in `Bench._build()`.

## Limits

- No real time. On a Cortex-M0 a step counts as two cycles; on a Cortex-M3 an instruction takes the cycles of its CPU, without wait states.
  Blocks of the eMMC arrive at once. No barriers, no caches, nothing electrical.
- No watchdog model, because no loader has a driver for one: where an image hangs, the test resets the chip itself. So of the stories C2, C4
  and C5 only a part is shown: flag 2 is always clear, reset reason 3 never appears, and nobody measures the deadline of a trial.
- The power cuts of `install-cut` leave a write done in full, by half or by a quarter. No block becomes unreadable, no cell reads
  differently from one time to the next, and the blocks of a write reach the medium in their order. In `state-lost` the test itself
  makes the state block unreadable behind the cut, whether the firmware asked for a reliable write or not; the model answers a read of
  it with CARD_ECC_FAILED and no data, and reads it again after the next write. What a real device does is not known. Where the header is complete, a
  BL1 starts the new image, which hangs; the test ends that trial with a power cycle, no watchdog does.
- DMA of the firmware is not in the models; `boot_shell` works without.
- The supply ramp of the eMMC is not judged, only the 74 clocks before the first command.
- After a start from the stream the four reject codes are not compared. The contract says to which medium they belong (5.2);
  `contract.predict()` does not follow a ROM over the media that it could not open.
- The BL1 takes the chip id from the ROM's information block. A wrong number in its own table is visible here only in the header
  of its image.
- `--medium emmc-user` needs a ROM built for that layout, and no board of the ROM project has it. Take a copy of that project with
  `kw,boot-media = <2 3>` in `boards/ref_m0/board.dts`, and the BL1 of board `ref_m0_user`.

## Product firmware on the Cortex-M3

For the SPI NOR `ref_m3_n` model use the finished Cortex-M3 product binaries and the matching `boot_shell`.
The factory KIMG and the product PRD1 must carry the same firmware. Omit `--bl1` to test direct boot alone.

```sh
python3 -B product_shell.py --rom "$ROM" --bl1 "$BL1" --fw "$FW" --product "$PRODUCT" --check-read-only
```

The test checks both cores, the UART `boot` response and fallback after payload corruption in simulated flash.
`--check-read-only` also requires the firmware's slot 4 protection to deny simulated upload and revoke requests.
The stock updater only recognizes KIMG and may report the running PRD1 slot as invalid.
