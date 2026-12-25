# Chain test: three finished binaries, one after the other

Runs `rom.bin`, `bl1.img` and `firmware.img` as machine code on a simulated Cortex-M0 chip with simulated storage, and checks what
the boot contract 1.0 promises: which image starts, the state at every jump, the information block, the request, the state words on
the medium, the release of the second core. It is the place where a mistake in one of the separate copies of the chip's numbers
shows.

It belongs to none of the three projects and shares nothing with them. It takes their finished files as arguments, and nothing in
this folder refers to a place outside of it. "[4.1]" in the sources is a section of the boot contract, the file `boot-contract.md`
in the `docs` folder of the repository.

> **The runs described here have no kw-rtos in them.** The BL1 accepts the `smp_demo` image that kw-rtos builds for its board
> `emu_m0`, and the reset code of that image runs, but it then stops at its first access to 0x40001000: the chip of this test does
> not model the devices of `emu_m0`. So `--fw` takes a small stand-in made by `standin/make_fw.py`. A pass with it says something
> about the ROM code and the BL1 and nothing about kw-rtos. `run.py` says so in every report that used a stand-in.

## Use

Needed: Python 3.8 or later. For the stand-in also `arm-none-eabi-gcc`.

```
python3 selftest.py                                        # the test of the test; needs no binary, under a second

python3 standin/make_fw.py --chip kwref_arm -o fw.img
python3 standin/make_fw.py --chip kwref_arm --version 0x20000 --size 9000 -o fw2.img
python3 run.py --rom rom.bin --bl1 bl1.img --fw fw.img --fw2 fw2.img \
        --bl1b bl1-version2.img --bl1b bl1-other-board.img --bl1-stream bl1-recovery.img [--medium nor] [--chip kwref_arm_s] [-v]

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

A chip has the name of its SoC in both projects (contract 9.2); a preset has the name of its board. The projects offer every preset
also with the ending `-make`, for make instead of Ninja; the images are in `build/<preset>/` of the project.

| `--chip` | ROM code | `--bl1` | `--bl1b`, another board | `--bl1-stream` |
|---|---|---|---|---|
| `kwref_arm` (0x4B01, two cores, DW MSHC) | `ref_m0` | `ref_m0` | `ref_m0_n` | `ref_m0_rec` |
| `kwref_arm_s` (0x4B02, one core, DWC_mshc) | `ref_m0_s` | `ref_m0_s` | `ref_m0_s_n` | `ref_m0_s_rec` |
| `kwref_arm_h` (0x4B71, two cores, DWC_mshc) | `ref_m0_h` | none | - | - |

- `kwref_arm_h` is a test chip inside the ROM project. Without `--bl1` the scenarios `direct`, `direct-refused`, `trial-request`,
  `power-cycle` and, on the eMMC, `emmc-half-way` run.
- The BL1 with a higher version (the second `--bl1b`) has no preset: build a copy of the BL1 project with `KW_CFG_BL1_VERSION=2` in
  `boards/ref_m0/board.cmake`; the other boards inherit it.
- The BL1 of `ref_m0_n` and `ref_m0_s_n` can also be `--bl1` with `--medium nor`. Both start a firmware on trial twice:
  `--bl1-trials 2`.

### Several compilers

```
python3 toolchains.py --rom-builds <dir of ROM builds> --bl1-builds <dir of BL1 builds> [--across] <toolchain> ...
```

runs the list for the binaries of several releases of `arm-none-eabi-gcc`, 10.3 to 15.3, and makes the stand-in with each. The two
directories are what the program `scripts/toolchains.py` of the ROM and of the BL1 project leaves with `--work`. `--across` also
combines the oldest ROM with the newest BL1 and firmware and the reverse. A start of the program with `--help` says the rest.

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
| `toolchains.py` | `run.py` for the binaries of several compilers |
| `selftest.py` | `contract.py` against every byte vector of the contract; simulator and models against small stubs |
| `wrong_copies.py` | copies of the binaries (21 for `kwref_arm`) with one mistake each; every one has to be found |

## What is watched in every scenario

- At every jump [7]: the image is complete in RAM, pc, r0, r1, MSP, PRIMASK, thread mode, relay word 0, no interrupt enabled or
  pending, SysTick off, other cores parked in the ROM, last eMMC command CMD0, NOR deselected.
- RAM [5, 6]: no loader writes a gate, data RAM below its own area, or code RAM outside of the images it loads.
- Every field of the information block and the request, against `contract.predict()`.
- Media [2.5, 3.1, 3.2, 4.2]: the ROM writes nothing and uses only the frozen commands, at most 400 kHz until CMD7 and 20 MHz
  afterwards; a BL1 writes tried words only, and no 16-byte unit of the NOR twice.
- Controllers: commands without a card clock, FIFO misuse, registers written while they are locked, status bits left over ...
- UART: no byte is cut off, by a new set-up, by the jump to an image or by a reset that a loader asks for.
- Any fault of a core.

The models accept every legal command sequence, not only the one of today's drivers. DMA, boot operation mode and commands outside
of the model are reported by name; they are missing here, not forbidden (the ROM's frozen list excepted).

## The virtual chip

`chips/kwref_arm.json` holds the placeholder chip of contract 9.3. The contract does not give addresses for the devices of the
placeholder chips, a register layout for SPI controller and UART, or RAM sizes for `kwref_arm_s`: these were read off the bus
accesses, the machine code and the headers of the finished `rom.bin` and `bl1.img`. So for these numbers the test finds a **difference**
between ROM code and BL1, or a change against the day they were written down, but not a mistake both have had from the beginning.
All of them are PLACEHOLDERS until a real chip exists.

The stand-in reaches the state words through a test port at 0x4FFF0000 (`TestPort` in `bench.py`), which no chip has.

## Known result

With the builds of 2026-12-25 every scenario passes for `kwref_arm` and `kwref_arm_s`, on the eMMC boot areas and on SPI NOR, and
the five of the direct path for `kwref_arm_h`. Two rules are easy to break and have scenarios of their own:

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
- `--medium emmc-user` needs a ROM built for that layout, and no board of the ROM project has it. Take a copy of that project with
  `kw,boot-media = <2 3>` in `boards/ref_m0/board.dts`, and the BL1 of board `ref_m0_user`.
