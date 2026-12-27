# Chain test: three finished binaries, one after the other

Design of the folder `chain-test/` at the top of the repository. It belongs to none of the three projects (`kw-rom`, `kw-bl1`,
`kw-rtos`), takes their finished binary files as arguments and shares nothing with them: no source, header, model, tool or build
step. No project's build or test depends on it. It judges only what the boot contract (`docs/boot-contract.md`, 1.0) defines.
Revision 2 follows the revised contract: selection in two passes, state words 16 bytes apart, a stream that is asked for block by
block, the request that keeps its seconds, and the stories of contract section 11.

## 1 What it is

A Python program (standard library only) that runs `rom.bin`, `bl1.img` and `firmware.img` as machine code in a Cortex-M0 instruction
simulator against models of the storage, and checks contract-level facts: which image was started, the state at each jump, the
information block, the state words on the medium, the release of the second core. It is the place where a mistake in the three
separate copies of the chip's numbers shows.

```
python3 chain-test/run.py --rom ROM.bin --bl1 BL1.img --fw FIRMWARE.img [--fw2 OTHER.img] [--bl1b OTHER.img]
        [--chip chain-test/chips/kwc1.json] [--medium emmc-boot|emmc-user|nor] [--scenario NAME ...] [-v]
exit status 0 = every chosen scenario passed; a line per scenario; with -v the trace of jumps and the block dumps
```

## 2 Files

```
chain-test/
  README.md            what it checks, how to call it, the virtual chip, how to add a scenario
  run.py               command line, scenario runner, report
  scenarios.py         the scenarios of section 4, each a function (machine, media, images) -> verdict
  contract.py          this folder's own reading of the contract: header, CRC, state words, slot places, block layout
  media.py             eMMC device model (three areas, commands 0, 1, 2, 3, 6, 7, 12, 13, 17, 18, 23, 24, 25; DAT0 is released only
                       while the card clock runs), SPI NOR model (with 0xAB), UART sender that gives 512 bytes for each `?`
  hosts.py             register models: DW MSHC, DWC_mshc, the placeholder SPI controller and UART
  chips/kwc1.json      the virtual chip: memory map, core-number register, device addresses, which host (a fourth copy of the numbers)
  m0sim/               this folder's own Cortex-M0 instruction simulator (copied in once by hand, owned here)
  selftest.py          tests of contract.py against the byte vectors of the contract, and of the models against small stubs
```

The models are written from the contract and the device standards, not from a project's driver: they accept every legal command
sequence, so a project may change its driver without breaking the chain test, and they fail a run on an illegal one (a write
command from the ROM, a FIFO misuse).

## 3 How a run works

1. Build the machine from the chip file: ROM region with `ROM.bin`, code RAM, data RAM (filled with 0xA5 for a cold start), two
   cores, device models.
2. Build the media with `contract.py`: each image file is placed into the slots the scenario names, damaged or given state words
   as the scenario says. Image files are used as they are; nothing is repacked.
3. Reset and run with a step limit. Break points are set at the `entry` of every placed image (from its header). At each one the
   runner records pc, r0, r1, MSP, PRIMASK, the relay word and the 48 bytes of the shared block.
4. Judge: the sequence of entries reached, the recorded state against contract section 7, the final information block against the
   expectation computed from contract 4.1 and 5.2, the state words on the medium, the commands the models saw.
5. A warm reset keeps RAM (request scenarios) and leaves the device models as they are (an eMMC that was busy stays busy); a power
   cycle refills RAM with 0xA5 and resets the device models.
6. The watchdog IP is unknown and the hooks of the reference chips are empty, so the test plays the watchdog itself: where a story
   says "the image hangs" the runner resets the machine after a step limit. Flag 2 is checked only with a chip file that names a
   watchdog model.

The firmware is watched from outside only: its console output is shown, never parsed. Two things are asked of it, both contract
level: it releases core 1 through the gate (core 1's pc enters the firmware's payload), and, in scenarios that say so, a state
word appears on the medium (confirmation). Scenarios that need the firmware to act send console lines given on the command line
(`--fw-confirm "update confirm"`), so no command name is built into the test.

## 4 Scenarios

| Name | Media | Expected |
|---|---|---|
| good | BL1 in slots 1, 2 and firmware in 3, 4, all confirmed | ROM -> BL1 slot 1 -> firmware slot 3; information block: how 1 / 1, rejects 01 02 01 02; core 1 released; last eMMC command of each stage CMD0 |
| direct | BL1 slots empty | ROM -> firmware slot 3; `bl1_slot` 0; rejects 11 11 01 02 |
| direct-refused | BL1 slots empty, firmware with `min_bl1` > 0 | nothing starts; rejects .. .. 1A 1A; `?` on the UART |
| bl1-payload | slot 2 newer, one payload bit flipped | BL1 slot 1 starts; reject of slot 2 = 21 |
| bl1-both-bad | both BL1 payloads damaged | firmware slot 3 directly (or 1A and `?` if it needs BL1) |
| fw-header | firmware slot 4 newer, header bit flipped | slot 3 starts; reject of slot 4 = 13 |
| fw-torn | slot 4: header complete, payload half written | slot 3 starts; reject 21 |
| last-resort | no state word anywhere | the higher versions start with how 3 |
| versions | every pair of (BL1 version, firmware `min_bl1`), (ROM version, `min_rom`) around the limit | started or 1A / 19 as contract 2.3 says |
| identity | an image packed for another chip id; for another board | reject 17 (the board case in BL1 only when the ROM has no board id) |
| trial-bl1path | firmware slot 4 newer, unconfirmed, trial word set | slot 4 starts once with how 2 and a tried word is on the medium before its entry; after a reset without confirmation slot 3 starts; with `--fw-confirm` slot 4 is confirmed and starts again with how 1 |
| trial-request | direct path, request R1 of the contract in RAM, warm reset | slot 4 once with how 2, flag 0; next reset slot 3; the request reads "R1 after the ROM" of the contract at the first storage access (bits 7:0 gone, the seconds kept) |
| trial-bl1 | BL1 slot 2 newer, unconfirmed, request names it | BL1 slot 2 once with `bl1_how` 2; with `--fw-confirm` its confirm word appears |
| power-cycle | a request in RAM, then a power cycle | request ignored |
| stream | media empty; the BL1 file sent on the UART, 512 bytes for each `?`, receive FIFO of one byte | one `?` per block, then `K`; BL1 runs with `bl1_how` 4 |
| mixed-builds | `--bl1b`, `--fw2` built from other source states | as `good`, with the higher versions chosen |
| nor | the same list on the SPI NOR layout | the same |
| first-bl1 (C2) | firmware slot 3 confirmed, no BL1; then a BL1 with the trial word in slot 1 and the request "try BL1 slot 1, 10 s"; the BL1 is a stub that hangs | BL1 once with `bl1_how` 2; after the runner's reset, at two more resets and after a power cycle: firmware slot 3 directly |
| bl1-trial-no-fw (C3) | confirmed BL1 in slot 1, a newer BL1 built for another board in slot 2 with the request | slot 2 once; it asks for a reset itself (write to the reset register seen); then BL1 slot 1 and the firmware |
| fw-trial-hang (C4, C5) | both paths: new firmware on trial is a stub that hangs; request with 10 s | BL1 path: a tried word at offset 0x220 of the slot before its entry; direct path: none; after the runner's reset the old firmware; some time later tried[0] is on the medium on the direct path too (the returning firmware sets it, contract 4.3) |
| no-firmware (C6) | confirmed BL1, both firmware slots destroyed | BL1 resets with the request R4 in RAM; the ROM asks with `?`; a firmware with `min_bl1` 0 sent block by block starts with `fw_how` 4 (one that needs a BL1 gets `E` 1A there: it comes in through a BL1 built with its own stream, sent first) |
| warm-busy (C7) | `good`, then a reset while the eMMC model is busy with a write and while it sends a block | the same images start in the first round of the ROM |
| stream-bl1 (C8) | BL1 by stream, firmware in slot 3 | information block at the firmware: `medium` = the storage medium, `bl1_how` 4, `fw_slot` 3 |
| confirm-cut (C9) | `last-resort` with `--fw-confirm`, power cut after the first state word write | the BL1 slot is the confirmed one; the next start confirms the firmware |
| state-lost (C11) | eMMC: the cut inside the confirm write leaves the state block unreadable; the firmware alone on both paths, beside a confirmed one, and the BL1 alone | it starts with `how` 3, confirms itself again, then `how` 1; a confirmed one beside it starts first |
| bl1-mirror (C10) | BL1 version 3 in both slots, firmware with `min_bl1` 3; one BL1 header destroyed | the other copy starts the firmware |

Damaged, torn and mixed-version media are made by `contract.py`, and so are the stub images that only hang (a payload of two
instructions with a valid header); a scenario never needs a special build of a project. A BL1 for another board is `--bl1b`, the
ordinary build of the derived board.

## 5 Limits

- Cortex-M0 only (the simulator); the virtual chip uses the PLACEHOLDER devices of the reference chips. The three projects must
  describe that same chip (their `kwc1` / emulator board); a disagreement is a finding of this test, not an error of it.
- No timing, no barriers, no real device behaviour. The firmware is an ordinary kw-rtos image for the emulator board; a scenario
  runs it only until core 1 is released (and the confirmation, where asked).
- Run by CI after the three projects were built separately, with the three files handed over as artifacts.

## 6 Work packages

| WP | Content | Done when |
|---|---|---|
| C1 | `contract.py`, `selftest.py` | the contract's vectors pass |
| C2 | `media.py`, `hosts.py`, `m0sim/` copy, `chips/kwc1.json` | self-tests with small hand-written stubs pass |
| C3 | `run.py`, `scenarios.py`, `README.md` | every scenario passes with the first complete builds of the three projects, or names the project whose copy of a number differs |
