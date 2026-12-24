# Chain test: three finished binaries, one after the other

Runs `rom.bin`, `bl1.img` and `firmware.img` as machine code on a simulated Cortex-M0 chip with simulated storage, and checks what
the boot contract 1.0 promises: which image starts, the state at every jump, the information block, the request, the state words on
the medium, the release of the second core. It is the place where a mistake in one of the separate copies of the chip's numbers
shows.

It belongs to none of the three projects and shares nothing with them. It takes their finished files as arguments, and nothing in
this folder refers to a place outside of it. "[4.1]" in the sources is a section of the boot contract, the file `boot-contract.md`
in the `docs` folder of the repository.

> **There is no kw-rtos in this test yet.** The firmware of kw-rtos does not start from the contract today. Until it does, `--fw`
> takes a small stand-in made by `standin/make_fw.py`. A pass therefore says something about the ROM code and the BL1 and
> nothing about kw-rtos. `run.py` says so in every report that used a stand-in.

## Use

Needed: Python 3.8 or later. For the stand-in also `arm-none-eabi-gcc`.

```
python3 selftest.py                                        # the test of the test; needs no binary, under a second

python3 standin/make_fw.py --chip kwc1 -o fw.img
python3 standin/make_fw.py --chip kwc1 --version 0x20000 --size 9000 -o fw2.img
python3 run.py --rom rom.bin --bl1 bl1.img --fw fw.img --fw2 fw2.img \
        --bl1b bl1-version2.img --bl1b bl1-other-board.img --bl1-stream bl1-recovery.img [--medium nor] [--chip kwc1s] [-v]

python3 wrong_copies.py --rom rom.bin --bl1 bl1.img --fw fw.img    # does it notice a wrong number?
```

`run.py` prints a line per image and per scenario. Exit status: 0 every chosen scenario passed, 1 one failed, 2 none failed but one
could not run because its image was not given. `--scenario NAME ...` chooses, `--scenario nor` is the whole list on SPI NOR. `-v`
shows every jump: registers, shared block, state words written by a loader. The whole list takes 25 to 45 s of CPU time.

| Option | File |
|---|---|
| `--rom`, `--bl1`, `--fw` | the three binaries, as their projects build them |
| `--fw2` | a firmware with a higher version (`mixed-builds`) |
| `--bl1b` | another BL1, may be given twice: for the same board with a higher version (`mixed-builds`), for another board of the same chip (`bl1-trial-no-fw`). The header tells which it is |
| `--bl1-stream` | a BL1 that can receive a firmware on its own stream (last part of `no-firmware`) |
| `--bl1-trials` | how often this BL1 starts a firmware on trial, a build option of 1 to 4 [4.1]; 1 without the option |
| `--fw-confirm`, `--fw-trial-bits` | how to talk to this firmware: the console line that makes it confirm, and its own request bit "I asked for a trial" |

### Which builds fit together

The three files must describe the same chip: the chip id, not the name of a preset, decides.

| `--chip` | ROM code | BL1 |
|---|---|---|
| `kwc1` (0x4B01, two cores, DW MSHC) | preset `m0-dw` | presets `m0-dw`, `m0-recovery` (`--bl1-stream`); chip `kwc1` with board `kwb1n` (`--bl1b`; as `--bl1` with `--medium nor --bl1-trials 2`) |
| `kwc1s` (0x4B02, one core, DWC_mshc) | preset `derived-emmc` | presets `m0-sdhci`, `m0-derived` (`--bl1b`); chip `kwc1s` with board `kwb1r` (`--bl1-stream`) |
| `kwc1h` (0x4B71, two cores, DWC_mshc) | preset `m0-sdhci` | none: a test chip inside the ROM project. Without `--bl1` the scenarios `direct`, `direct-refused`, `trial-request`, `power-cycle` and, on the eMMC, `emmc-half-way` run |

A pair without a preset is built with `cmake -S . -B build/x -G "Unix Makefiles" -DKW_CHIP=kwc1s -DKW_BOARD=kwb1r
-DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake` in the folder of the project. Equal names of presets in two projects do not mean
the same chip: `m0-sdhci` is 0x4B71 in the ROM project and 0x4B02 in the BL1 project.

## Files

| File | Content |
|---|---|
| `contract.py` | this folder's own reading of the contract: formats, damaged and re-numbered images, and `predict()`, which computes what one start has to do |
| `media.py` | eMMC device, SPI NOR, the person at the other end of the UART |
| `hosts.py` | registers of the DW MSHC, the DWC_mshc, and the PLACEHOLDER SPI controller and UART |
| `m0sim/` | the Cortex-M0 simulator |
| `bench.py` | chip and board put together; the watch over every rule that holds in every scenario |
| `scenarios.py`, `run.py` | the scenarios; command line and report |
| `chips/*.json` | the virtual chips: one more copy of the numbers |
| `standin/` | the stand-in firmware and the program that makes it |
| `selftest.py` | `contract.py` against every byte vector of the contract; simulator and models against small stubs |
| `wrong_copies.py` | twenty copies of the binaries with one mistake each; every one has to be found |

## What is watched in every scenario

- At every jump [7]: the image is complete in RAM, pc, r0, r1, MSP, PRIMASK, thread mode, relay word 0, no interrupt enabled or
  pending, SysTick off, other cores parked in the ROM, last eMMC command CMD0, NOR deselected.
- RAM [5, 6]: no loader writes a gate, data RAM below its own area, or code RAM outside of the images it loads.
- Every field of the information block and the request, against `contract.predict()`.
- Media [2.5, 3.1, 3.2, 4.2]: the ROM writes nothing and uses only the frozen commands, at most 400 kHz until CMD7 and 20 MHz
  afterwards; a BL1 writes tried words only, and no 16-byte unit of the NOR twice.
- Controllers: commands without a card clock, FIFO misuse, registers written while they are locked, status bits left over ...
- Any fault of a core.

The models accept every legal command sequence, not only the one of today's drivers. DMA, boot operation mode and commands outside
of the model are reported by name; they are missing here, not forbidden (the ROM's frozen list excepted).

## The virtual chip

`chips/kwc1.json` holds the placeholder chip of contract 9.3. The contract does not give addresses for the devices of the
placeholder chips, a register layout for SPI controller and UART, or RAM sizes for `kwc1s`: these were read off the bus accesses,
the machine code and the headers of the finished `rom.bin` and `bl1.img`. So for these numbers the test finds a **difference**
between ROM code and BL1, or a change against the day they were written down, but not a mistake both have had from the beginning.
All of them are PLACEHOLDERS until a real chip exists.

The stand-in reaches the state words through a test port at 0x4FFF0000 (`TestPort` in `bench.py`), which no chip has.

## Known result

With the builds of 2026-12-24 every scenario passes for `kwc1` and `kwc1s`, on the eMMC boot areas and on SPI NOR. Two rules are easy to
break and have scenarios of their own:

- `stream-bl1` (story C8) with `--medium nor`: a BL1 that came by stream is told `medium` = 4 and has to find the firmware on every
  storage medium it was built for, not only on the first one of its board.
- `emmc-half-way`: an eMMC that stops answering during its identification still gets a CMD0 before an image of another medium starts.

## A new scenario

Write a function in `scenarios.py`, `@scenario("name", "story of the contract")`, that builds a bench, places images and calls
`t.expect(bench, starts, rejects)`: a reset, with the images that must start. `cold=True` is a power cycle, `cmd=` a request that
the firmware leaves. Say what must happen in plain numbers; `expect()` compares them with `contract.predict()` too and reports "THE
TEST IS WRONG" if the two do not agree. `contract.py` makes changed images: `reheader()`, `flip()`, `torn_payload()`, `hanging()`.

A new chip is a new file in `chips/`; another controller is a class in `hosts.py` and its name in `Bench._build()`.

## Limits

- Cortex-M0 only. No real time (a step counts as two cycles), no barriers, no caches, nothing electrical.
- No watchdog model: where an image hangs, the test resets the chip itself, and flag 2 of the information block is not checked.
- The supply ramp of the eMMC is not judged, only the 74 clocks before the first command.
- After a start from the stream the contract does not say to which medium the four reject codes belong: they are not compared then.
- The BL1 takes the chip id from the ROM's information block. A wrong number in its own table is visible here only in the header
  of its image.
- `--medium emmc-user` needs a ROM built for that layout, and no board of the ROM project has it. The list passed once with a copy
  of that project in which `KW_ROM_EMMC` was 2, and the BL1 of chip `kwc1` with board `test_user`.
