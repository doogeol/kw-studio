# M3 chain: one Cortex-M3 reference chip through ROM, BL1 and kw-rtos

Design for the owner's decision: on Cortex-M3 the chain ROM -> (BL1 ->) kw-rtos boots end to end and is tested, on eMMC and on
SPI NOR, direct and through BL1. Three projects, no shared code; what fits together is data. Written 2026-12-26 from the trees
`kw-rom`, `kw-bl1`, `chain-test` (commit 227f579) and the shared `kw-rtos` tree. Nothing was built or run for this note.

## 0 Why it cannot boot today

| # | Fact found | Effect |
|---|---|---|
| F1 | chip id: kw-rom and kw-bl1 `kwref_arm_m3` = 0x4B73, kw-rtos `ref_m3` = 0x4B70 (also kw-bl1 `kwref_arm_v`) | every loader rejects the firmware with 0x17; 9.2 keeps 0x4B70..7F private to one project |
| F2 | RAM: kw-rom 256 KiB code, 128 KiB data; kw-bl1 and kw-rtos 128 KiB, 64 KiB | three copies of one map disagree: BL1 and firmware put the loader area at 0x1001C000, the ROM's code RAM ends at 0x1003FFFF |
| F3 | cores: kw-rom 2, kw-rtos 4 | shared block 64 or 88 bytes; two copies of one number disagree |
| F4 | clock: the ROM writes `clk_hz` 8,000,000; kw-rtos `ref_m3` is built with the default 100 MHz | `kw_boot_init()` ends in `kw_fatal_hook(6)` |
| F5 | devices: eMMC host 0x40010000 / 0x40005000, SPI 0x40020000 / 0x40004000, UART 0x40030000 / 0x40001000, core number 0x40000000 / 0x4000B000 (boot projects / kw-rtos); 0x40000000 is the clock controller of kw-rtos | first access of the next stage faults |
| F6 | `kw,placeholder-uart` and `kw,placeholder-spi` name two different invented register layouts: 4 and 3 registers in the boot projects, FIFO units in kw-rtos | one device, two drivers that do not fit it |
| F7 | card clock: the boot projects divide an 8 MHz input by 20; the clock tree of kw-rtos feeds the host from the 24 MHz oscillator | 1.2 MHz during identification: breaks contract 3.1 |
| F8 | kw-rtos `ref_m3` has its slots on the eMMC only and an application partition at NOR 0x000000, where the ROM looks for slots | no NOR chain; application data in a boot place |
| F9 | board id: kw-bl1 `ref_m3` inherits 0x0001, kw-rtos says 0x0011 | 0x17 |
| F10 | chain-test simulates ARMv6-M only; its firmware is a stand-in that sets state words through a test port | no Thumb-2, no real updater |

## 1 The chip: `kwref_arm_m3`

Same name in all three projects (`soc/kwref_arm_m3/`), preset and board `ref_m3`. **Every number is a PLACEHOLDER** until a real
part exists, except the rows marked [C], which the contract fixes. "Wins" names the project whose present number is kept.

| Item | Value | Wins |
|---|---|---|
| chip id | **0x4B03**, a new line in contract 9.2 (not a test id: three projects must agree on it) | new |
| ROM version | **4**, the next number of the one register (1, 2, 3 are taken); `rom` of the information block = 0x4B030004 | new |
| CPU | 2 x Cortex-M3, VTOR, NVIC with 32 lines and 3 priority bits; MPU and exclusive monitor: unknown, not used | cores: kw-rom |
| accepted CPU kinds | 0x03 only (mask 0x08): this ROM has no relay (5.5), so images of kind 0x01, 0x02 cannot take exceptions | kw-rom |
| ROM | 0x00000000, 16 KiB | all |
| code RAM | 0x10000000, 128 KiB | kw-bl1, kw-rtos |
| data RAM | 0x20000000, 64 KiB; D = 0x20000000; survives a warm reset; readable before it is written | kw-bl1, kw-rtos |
| shared block [C] | 64 bytes; gate of core 1 at 0x20000030 | |
| loader area | last 0x4000 of code RAM: 0x1001C000..0x1001FFFF (BL1 lives here) | all |
| loader data area [C] | 0x2000F000..0x2000FFFF | |
| window | ROM: all of code RAM. BL1: 0x10000000..0x1001BFFF, so payload + signature <= 114,688 bytes | |
| clocks | oscillator 24 MHz; CPU and bus 8 MHz at reset (field BUS, `clkc` + 0x04 bits 3:0, resets to 2: rate = 24 MHz / (2 + 1)); every gate (`clkc` + 0x10) open at reset; **no loader touches the clock controller**: `clk_hz` = 8,000,000, flag 5 = 0 | tree: kw-rtos, 8 MHz: boot projects |
| reset | a reset (pin, SYSRESETREQ, watchdog) reaches every core and every device, the clock controller included; all cores leave reset together | |
| watchdog | none runs from reset. The unit at 0x40008000 exists; loaders do not know it in step 1 (section 8) | |
| system block | 0x4000B000: +0x00 number of the reading core, +0x04 IPI set, +0x08 IPI clear (line 31), +0x0C core run (a write changes nothing on this chip) | kw-rtos |
| clock controller | 0x40000000, `kw,reg-clocks` as kw-rtos describes it | kw-rtos |
| eMMC host | DW MSHC at 0x40005000, line 5, data FIFO at +0x200, depth 128, card clock input 24 MHz: identification divider 30 (400 kHz), transfer divider 1 (12 MHz); supply ramp 35 ms. Layout 1 (boot areas) | kw-rtos |
| SPI controller | 0x40004000, line 4, input 8 MHz; NOR at chip select 0 | kw-rtos |
| UART | 0x40001000, line 1, input 8 MHz, divider 69: stream 115200 baud 8N1 | kw-rtos |
| ROM media order | 1 (eMMC boot areas), 3 (SPI NOR), then the stream | kw-rom |
| firmware only | uart1 0x40002000, i2c0 0x40003000, dma0 (PL080) 0x40007000, wdt0 0x40008000, spmi0 0x40009000, timer0 0x4000A000, qspi0 0x4000C000, as in `soc/kwref_arm/soc.dtsi` of kw-rtos | kw-rtos |

The device map of kw-rtos is kept because nine boards, the clock tree and the driver tests hang on it; in the boot projects the
same change is a handful of devicetree lines and a few regenerated fact files. Memory is the smaller of the owner's range
(code 128 to 256 KiB, data 64 to 128 KiB): the tightest case is the one that is tested. Two cores: contract 9.3 and the ROM say
so already, no `ref_m3` image has ever run with four, and every parked core costs a simulator step per instruction.

**Placeholder UART and SPI controller are one IP each, with the layout of kw-rtos** (richer: FIFOs, interrupt enables, DMA
requests; a loader drives it by polling). A compatible names one IP, so the boot projects change their two drivers for every chip,
the Cortex-M0 chips included. What a loader uses:

| Unit | Registers (32 bits) | Loader's use |
|---|---|---|
| UART | DATA 0x00 (7:0; a read takes a byte only while RXNE), STATUS 0x04 (0 RXNE, 1 TXNF, 2 TXIDLE), CTRL 0x08 (0 EN, 1 RXIE, 2 TXIE, 9:8 data bits - 5), BAUDDIV 0x0C (input / baud) | BAUDDIV = 69, CTRL = 0x301; drain while RXNE; send after TXNF; before a jump or a reset wait for TXIDLE; never RXIE, TXIE |
| SPI | CTRL 0x00 (0 EN, 10:8 chip select number, 16 CSON), CLKDIV 0x04 (SCK = input / (2 x (CLKDIV + 1))), DATA 0x08, STATUS 0x0C (0 BUSY, 1 RXVALID, 2 TXNF), CAPS 0x14 | CLKDIV = 0, CTRL = EN; frame: CTRL = EN + CSON; byte: write DATA, poll RXVALID, read DATA; end: wait for not BUSY, CTRL = EN |

**Data sheet.** A real chip comes with one. For the placeholder it is the new document `docs/chip-kwref_arm_m3.md`: the table
above, interrupt lines, reset values, and the complete register maps of UART, SPI controller, clock controller, system block and
watchdog. It holds no source and no project reads it at build time; each project and chain-test copy its numbers by hand. It is
written from the two unit descriptions in kw-rtos (`drivers/serial/xuart.h`, `drivers/spi/xspi.h` and their models) by reading.

## 2 Boards, identities, ROM version fields

| Board | Id | Chip | What it is | Projects |
|---|---|---|---|---|
| `ref_m3` | **0x0011** | 0x4B03 | eMMC with the four slots in the boot areas; NOR for data (its first MiB stays free, below) | all; the ROM is built with board id 0 |
| `ref_m3_n` | **0x001A** | 0x4B03 | derived from `ref_m3`: no eMMC fitted, the four slots in SPI NOR | kw-bl1, kw-rtos |
| `ref_m3_rec` | 0x0011 | 0x4B03 | derived: BL1 with a stream of its own on uart0 | kw-bl1 |

- One ROM mask serves every board of the chip (`kw,board-id = <0>`). It therefore reads NOR 0x000000..0x0FFFFF on `ref_m3` too:
  kw-rtos moves `nor-data` of `ref_m3` to 0x100000 and gives the first MiB no application partition.
- Contract 9.2 gets, as additions (8.6): chip 0x4B03 "kwref_arm_m3" (reference, Cortex-M3), boards 0x0011 "ref_m3" and 0x001A
  "ref_m3_n", ROM version placeholder kwref_arm_m3 = 4. 9.3 gets one paragraph with the chip-table rows of section 1.
- Images: `cpu` = 0x03; `ids` = (0x4B03, board); `min_rom` = 0; firmware `min_bl1` = 0, so one firmware file serves the direct
  path and the path through BL1; BL1 `version` 1 (2 for the mixed-builds scenario, built as for `ref_m0`).
- Test chips keep their private ids and never enter a chain run: kw-rom 0x4B71, 72, 74, 77, 7A; kw-bl1 0x4B70, 74, 77, 7A;
  kw-rtos 0x4B70 to 0x4B7A. Equal numbers in two projects mean nothing.

## 3 Changes per project

Rule for all three: a chip or board is described, not programmed; no code asks for a name; a derived one states its differences.

**docs.** `boot-contract.md` 9.2 and 9.3 as above (kw-bl1 keeps its own copy in `doc/`: changed by hand). New
`chip-kwref_arm_m3.md`. `chain-test/README.md` table of builds.

**kw-rom.**
1. `soc/kwref_arm_m3/soc.dtsi`: id 0x4B03, ROM version 4, code RAM 0x20000, data RAM 0x10000, `kw,coreid-reg = <0x4000B000>`,
   `mmc@40005000` (`kw,div-id = <30>`, `kw,div-xfer = <1>`), `spi@40004000`, `serial@40001000`. No longer called a test chip;
   still PLACEHOLDER. Expected facts: `CHIP_ID 0x4B03, ROM_VERSION 4, CODE_RAM_SIZE 0x20000, DATA_RAM_SIZE 0x10000, NUM_CPUS 2,
   COREID_REG 0x4000B000, EMMC0_BASE 0x40005000, EMMC0_DIV_ID 30, EMMC0_DIV_XFER 1, SPI0_BASE 0x40004000, UART0_BASE 0x40001000`.
2. `drivers/serial/xuart.c`, `drivers/spi/xspi.c` and their bindings for the layout of section 1 (`kw,divider` up to 20 bits; a
   clock divider for the SPI controller). Models in `tests/models`, `tests/emu/devices.py`. `tests/emu/bus_golden.txt` is made
   again in a commit that holds nothing but these two drivers, their models and the hashes; the eMMC part of no trace may change.
3. The test chips `kwref_arm_m4`, `_m7` stay derived from it and follow; ids and ROM versions (0x7F74, 0x7F77) stay.
4. Presets, README tables, `tests/devicetree`. The size checks, 16,384 bytes and the budgets of `scripts/budget.txt` stay as they are.

**kw-bl1.**
1. `soc/kwref_arm_m3`: a chip of its own (no longer "kwref_arm with another CPU"): the numbers of section 1, `kw,cpu-kind = <0x03>`,
   `kw,clock-hz = <8000000>`, `kw,loader-ram-size = <0x4000>`, eMMC dividers 30 and 1, `kw,power-ms = <1>`. No clock controller
   node in use: the reset clock stays, and BL1's PLL driver knows another invented unit (covered by `kwref_arm_v` alone).
2. The two drivers, their models and goldens as in kw-rom.
3. Boards `ref_m3` (own `board.dts`: id 0x0011), `ref_m3_n` (id 0x001A, `kw,boot-media = <3>`, two trial starts as `ref_m0_n`),
   `ref_m3_rec`; presets with the `-make` twins. `kwref_arm_m4`, `_m7`, `_v` are not touched.

**kw-rtos** (in the shared tree, by copy and merge as the work rules say).
1. `soc/kwref_arm_m3/`: derived from the template `kwref_arm`: the CPU is the Cortex-M3, two cores (cpu2, cpu3 deleted), the DW
   MSHC is the only eMMC host, `KW_BOARD_BOOT_CHIP_ID 0x4B03`, `KW_CFG_CPU_HZ=8000000` as a fact of the chip.
2. `boards/ref_m3`: `KW_SOC kwref_arm_m3`, `KW_CFG_NUM_CORES=2`, `nor-data` at 0x100000. `boards/ref_m3_n` (0x001A): eMMC off,
   `KW_CFG_EMMC=0`, NOR partitions 1 to 4 at the places of contract 3. Budgets and size documents follow.
3. Sample `samples/boot_shell`: the product-shaped start of `doc/boot.md` without self-confirmation: `kw_dev_init(1)`,
   `kw_update_init()`, the other core released, then the shell on uart0 (serial class, the real driver) with `boot` and `update`.
   Components for clock, serial, SPI, flash, eMMC, storage, update; no watchdog component in step 1. Built for `ref_m3` and
   `ref_m3_n`; a second build with `-DKW_CFG_BOOT_VERSION=2` is the newer firmware.
4. `tests/target/boot/virtual_chip.c`, its overlay and the image `upd_virtual_chip` (an invented UART poked by hand, the eMMC line
   pended by a thread) are retired once the sample passes the chain.
5. Not in this step, and to be said in the files: the template `kwref_arm` and the example chips `kwref_arm_s`, `_b`, `_r1` keep
   test ids and are not the chips of those names in the boot projects; `emu_m0` and `emu_m0_s` use the contract ids 0x4B01 and 0x4B02 for simulator chips.
   Aligning Cortex-M0 is the same work again and comes after M3.

## 4 The firmware image and its start

Packed by kw-rtos alone, in its normal build (`scripts/kwimg.py pack`, called by `kw_boot_image()`); chain-test and the boot
projects add nothing to it and change no byte of it.

| Header field | Value |
|---|---|
| type, cpu, ids | 2, 0x03, (0x4B03, 0x0011) or (0x4B03, 0x001A) |
| load_addr = entry | 0x10000000: the image begins with its vector table `kw_vectors` |
| vector word 0, word 1 | top of the handler stack of core 0, in data RAM above the shared block and below 0x2000F000; `kw_reset` with bit 0 set |
| end of payload | <= 0x1001C000 (linker assertion; the same limit is BL1's window) |
| version, min_bl1, min_rom, rollback, sig_size | `KW_CFG_BOOT_VERSION`, 0, 0, 0, 0 |
| state record | 0xFF: a fresh device; the firmware confirms itself |

Hand-over, direct or through BL1, as contract 7 says and as chain-test checks at every jump:

1. r0 = 0x20000000, r1 = 0x4342574B, MSP = word 0, pc = word 1, Thread mode, privileged, PRIMASK = 1, CONTROL = 0, BASEPRI = 0,
   FAULTMASK = 0, **VTOR = 0x00000000 (the ROM's table; BL1 puts it back)**, relay word 0, nothing enabled or pending in the
   NVIC, SysTick stopped, MPU off, core 1 in the ROM's parking loop, last eMMC command CMD0, NOR deselected, UART idle.
2. `kw_reset`: stack, `.data`, `.bss`, then **VTOR = `kw_vectors`** (it never writes the relay word), then `kw_boot_init()`.
3. `kw_boot_init()` takes the block at its own D (it does not use r0, r1), accepts it by `version` = 1 and CRC, and stops with
   fatal 6 unless `cores` <= 2 and `clk_hz` = 8,000,000 (or 0 with flag 5 clear). It keeps `medium`, `fw_slot`, `bl1_slot`, both
   `how`, the reject codes, takes the request and clears bits 15:0; its own bit "I asked for a trial" is 0x0002 in bits 31:16.
4. Core 1: ack = 0, cmd = STOP, a write to "core run", wait for SEEN, entry with bit 0, cmd = GO; the core enters with r0 = 1.
5. Confirmation, tried[0] after a returned trial and every installation go through the real storage drivers: eMMC boot areas
   (CMD6 access, read, change the word, write) or NOR (program the erased word). Before a reset it asks for, the firmware leaves
   HS timing and never leaves the NOR in 4-byte, continuous-read or QPI mode (3.1, 3.2).

## 5 chain-test

1. **Simulator.** `m0sim` becomes `cmsim` with ARMv7-M beside ARMv6-M: Thumb-2, IT blocks, BASEPRI and FAULTMASK, priorities,
   VTOR on every core, the fault status registers, SysTick, PendSV, SVCall. As with `m0sim`, the source is copied once, by
   hand, from the simulator of kw-rtos (`scripts/kwemu`: `cpu7.py`, `thumb2.py`, the newer `machine.py`); from then on it belongs
   to chain-test and follows no other copy. An instruction it does not know stops the run as a failure, never as a skip.
2. **QEMU cannot run the chain:** no machine of `qemu-system-arm` has this memory map, a DW MSHC with boot areas or the two
   placeholder units, and it loads no device models. Its use: `selftest.py` runs small Thumb-2 programs (arithmetic and flags,
   IT, exception entry and return with BASEPRI, stacking) in `cmsim` and on `-M mps2-an385`, and compares registers and
   stack. Without QEMU that part reports NOT RUN.
3. **Chip file** `chips/kwref_arm_m3.json`, written from the data sheet, not from a devicetree: `"cpu": "cortex-m3"`, lines,
   priority bits, section 1, reset values of the clock controller, and the boards (id, eMMC fitted or not, capacity of the eMMC
   so that the partitions of the firmware fit, the NOR part). The store of a medium becomes sparse.
4. **Models** (`hosts.py`): UART and SPI controller in the new layout for all chips, with their interrupt lines; DW MSHC with its
   interrupt line; clock controller (register file with reset values); system block with the IPI line per core. As today, a model
   implements what the data sheet says, and anything outside is reported by name.
5. **No test port on this chip.** 0x4FFF0000 is not mapped for `kwref_arm_m3`, and `standin/make_fw.py` has no Cortex-M3
   target: a run can pass only with a firmware that writes its state words through its own drivers. `run.py` prints for every
   image whether it is the stand-in; the stand-in stays for the Cortex-M0 chips (its UART structure follows the new layout).
6. **Checks at a jump** gain the ARMv7-M items of section 4.1. The firmware is judged by media, RAM and pins, never by its
   console text; the only line typed is `update confirm` (`--fw-confirm`), the trial bit is `--fw-trial-bits 0x2`.
7. `run.py --board ref_m3|ref_m3_n`; `toolchains.py --fw-builds <dir>` takes the trees that `kw matrix` of kw-rtos leaves;
   `wrong_copies.py` gets the list for this chip, with a wrong reset clock and a wrong core count in the ROM (the firmware must
   stop) besides the present ones.
8. Step budgets grow with a real firmware (its start, its eMMC set-up, an image of an estimated 50 KiB at 115200 baud; no size was measured for this note). They are raised
   by what is measured; the baud rate and the waits of the models are not changed to save time.

## 6 Frozen: must not move

- Contract 2.1 to 2.3 (image, header, order of checks and reject codes), word 0 of 2.5 and the three set values, the slot table of
  3 and the command lists of 3.1 to 3.3, the ROM's part of 4.1, all of 5 (shared block, information block, request, gates,
  relay word), 6, 7, the CPU kind numbers of 9.1, every byte vector of section 10, the stories of section 11.
- This step only **adds** to 9.2 and 9.3. No new header field, flag, medium code or reject code.
- `entry` is the address of the vector table. At the jump VTOR is the ROM's, on every path. The ROM writes relay word 0 on every CPU.
- The ROM is built with board id 0 and never learns a board. It writes nothing to storage. Loaders write no gate.
- The loader area is the last 0x4000 bytes of code RAM, the loader data area the last 4096 bytes of data RAM.
- No project reads a file of another one; chain-test takes finished files only and builds nothing into them.
- No check is weakened: budgets, the 16 KiB of the ROM, golden hashes (made again only where section 3 says, in a commit of their own).

## 7 Test matrix

Images: R = `rom.bin` of kw-rom `ref_m3`; B, Bn, Brec = `bl1.img` of kw-bl1 `ref_m3`, `ref_m3_n`, `ref_m3_rec`; B2 = B with version
2; F, Fn = `boot_shell.img` of kw-rtos `ref_m3`, `ref_m3_n`; F2, Fn2 = the same with version 2. All from the `-make` presets.

| Row | Medium, board | Path | Files | Scenarios |
|---|---|---|---|---|
| A | eMMC boot areas, `ref_m3` | through BL1 | R, B, F, F2, B2, Bn, Brec | the whole list: stories C1 to C10 and the present others |
| B | eMMC boot areas, `ref_m3` | direct | R, F, F2 | `direct`, `direct-refused`, `trial-request`, `power-cycle`, `emmc-half-way`, and the both-path ones (`fw-header`, `fw-torn`, `last-resort`, `versions`, `identity`) |
| C | SPI NOR, `ref_m3_n`; the board file says that no eMMC is fitted: the host is there, nothing answers CMD1, in every scenario | through BL1 | R, Bn, Fn, Fn2, B (as the other board), Brec | the whole list, in its SPI NOR forms |
| D | SPI NOR, `ref_m3_n`, as row C | direct | R, Fn, Fn2 | as row B |

- What every row proves with the real firmware: both cores run it; `update confirm` sets the confirm words in the order of 4.3
  on the medium; a returned trial leaves tried[0]; the request comes back with bits 15:0 clear; the next reset starts the same
  slots with how 1; no fault of a core, no access outside the data sheet.
- Compilers: rows A to D with 13.3; rows A and C with 10.3 and 15.3; `--across` (oldest ROM with newest BL1 and firmware, and
  the reverse) on row A; 11.3, 12.3, 14.3: row A, and of row C `good`, `direct`, `fresh-device`, `fw-trial-hang`.
- Negative controls: `wrong_copies.py` for this chip; `selftest.py` (contract vectors, simulator, models); F on board `ref_m3_n`
  and Fn on `ref_m3` are refused with 0x17 by the BL1 of the board; the ROM, built with board id 0, starts them, as contract 2.3 says.
- Unchanged and still required: the present runs for `kwref_arm`, `kwref_arm_s`, `kwref_arm_h` with the stand-in, and in each
  project its own tests, `check_alone`, `check_names`, size checks.
- A run counts only with exit status 0. NOT RUN (status 2) is reported as not run.

## 8 Order, and what is left out

1. docs (contract additions, data sheet). 2. In parallel: kw-rom, kw-bl1, kw-rtos (section 3), `cmsim` with its self-test.
3. chain-test chip, models, checks. 4. Rows A and B, then C and D. 5. Compilers.

Left out of step 1, each with its reason:

- **Watchdog.** The chip has one, the loaders have no driver for it: flag 2 stays 0, a trial has no deadline, and chain-test
  resets the chip itself where an image hangs, as today. Step 2 adds the driver in kw-rom and kw-bl1, the watchdog component in
  the sample, the model, and the checks of flag 2 and reset reason 3 in C2, C4, C5. Until then these three stories are only
  partly shown, and the report must say so.
- **Clock set-up by BL1** (flag 5, a higher `clk_hz`): the reference chip stays at its reset clock.
- **eMMC user area** (layout 2), **signature hook**, **anti-rollback floor**: no board of this chip uses them.
- **Cortex-M0 with the real firmware**, and the names `kwref_arm`, `_s`, `_r1` that mean different chips in kw-rtos: after M3.
- **The finished M3 ROM and BL1 inside their own projects:** their emulators are ARMv6-M; on this chip the finished files run
  in chain-test only, the C files on QEMU as before.

Open, for the owner or the first implementer to settle, none blocks the start: (a) whether the NOR of `ref_m3_n` is wired
with four data lines (then the SPI and NOR models need the four-line phases) or with one; (b) the eMMC capacity of the board
file; (c) whether the firmware should also compare r0, r1 with its own D before it trusts the block (the contract does not ask).
