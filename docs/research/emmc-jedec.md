# eMMC device protocol (JEDEC JESD84-B51, e.MMC 5.1) - implementation reference

Scope: what a tiny eMMC-only block layer and a 16 KB ROM boot loader need from the JEDEC
standard (no SD, no hot plug, single device on the bus). This file describes the *device*
(card) side protocol. Host controller registers (Synopsys etc.) are a different note.

Tag legend (every fact carries one):

| Tag | Meaning |
|---|---|
| [V] | Read this session in the text of S1 (JESD84-B51). Section (§), table (T) or figure (F) number follows. Where a figure number is cited together with "rendered page", the verifier read the bitmap figure from a rendered page image (the original author could not read bitmap figures). |
| [V-sec] | Seen this session in a secondary source (S2-S5, S7, S8, S10) through the fetch tool. The original author got free-form summaries; the verification pass re-fetched every such item with prompts asking for the exact lines, so the constants quoted below were seen as source lines, but still through the fetch tool's model, not as a byte-exact local copy. Lower confidence than [V]. |
| [V-ds] | Read this session (verification pass) in the vendor datasheet S9, text extracted locally. Shows what ONE real device reports; it is not a requirement of the standard. |
| [M] | From memory, NOT confirmed in a source this session. |
| [A] | My own derivation / recommendation / arithmetic from [V] facts. Not a statement of the standard. |
| UNKNOWN | Could not be determined. |

Numbers: `0x..` hex, `..b` binary. "EXT_CSD[n]" = byte index n of the 512-byte Extended CSD.
Printed page number in S1 = PDF page index - 20.

---

## 1. Sources

| Key | Document | Revision / date | URL | Fetched? |
|---|---|---|---|---|
| S1 | JEDEC Standard "Embedded Multi-Media Card (e.MMC) Electrical Standard (5.1)", JESD84-B51 (revision of JESD84-B50.1) | February 2015, 352 PDF pages | https://archive.org/download/SD-specs/JESD84-B51.pdf (redirects to an archive.org data node). Official location https://www.jedec.org/sites/default/files/docs/JESD84-B51.pdf answered HTTP 403 (needs JEDEC login). | YES, complete PDF. Text of all pages extracted locally (pure-stdlib script, outside the repo) and read: §4-§6.4, §6.6.1-6.6.15, 6.6.21, 6.6.23-6.6.26, 6.6.31, 6.6.34, 6.6.36-6.6.38, §6.7-§6.15, §7 (all), §8, §10.1, 10.3, 10.6-10.8, §11, Annex A.3-A.11, Annex C. Bitmap figures (state diagrams F20/F21/F25/F27 partly, F7, F36-F44) are NOT readable; their content is taken from the surrounding text/tables only. **Verification pass (2026-12-23):** fetched again through the fetch tool from the same archive.org item (redirect to https://dn760000.eu.archive.org/0/items/SD-specs/JESD84-B51.pdf; 6 509 799 bytes; SHA-256 c0833130e98055a7e09fc9ba615912753b028234d09e813b0379a2a23467eadb; cover page reads "JESD84-B51 (Revision of JESD84-B50.1, July 2014) FEBRUARY 2015"; 352 pages). jedec.org again answered HTTP 403 for the PDF and for the catalogue pages. Text re-extracted with a different extractor (macOS PDFKit) and every table quoted in this note compared again. Bitmap figures ARE readable when the page is rendered to an image: F7, F8, F20, F21, F25, F27, F38-F41, F54-F58 and A.92 were read that way. |
| S2 | Zephyr RTOS `subsys/sd/mmc.c` (Apache-2.0) | main branch, fetched 2026-12-23 | https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/subsys/sd/mmc.c | Yes, via fetch-tool summary; re-fetched in the verification pass with exact-line prompts |
| S3 | Zephyr RTOS `include/zephyr/sd/sd_spec.h` (Apache-2.0) | main branch | https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/include/zephyr/sd/sd_spec.h | Yes, via fetch-tool summary; re-fetched in the verification pass with exact-line prompts |
| S4 | Linux `drivers/mmc/core/mmc_ops.c` (GPL-2.0; only constants/behaviour noted, no code copied) | master | https://raw.githubusercontent.com/torvalds/linux/master/drivers/mmc/core/mmc_ops.c | Yes, via fetch-tool summary; re-fetched in the verification pass with exact-line prompts |
| S5 | Linux `drivers/mmc/core/mmc.c` (GPL-2.0; same remark) | master | https://raw.githubusercontent.com/torvalds/linux/master/drivers/mmc/core/mmc.c | Yes, via fetch-tool summary; re-fetched in the verification pass with exact-line prompts |
| S6 | JESD84-B51A (January 2019) and JESD84-B51B (September 2025, "5.1B") | - | only catalogue/search listings seen | NO, neither document was read (jedec.org HTTP 403; the mailing-list archive holding a copy was unreachable). Indirect evidence found in the verification pass [V-sec S5]: Linux master has a branch for EXT_CSD revision 9 and higher whose comment names JESD84-B51B (September 2025), and U-Boot master maps revision 9 to a "5.1B" version [V-sec S10], so EXT_CSD_REV = 9 for 5.1B is confirmed by two secondary sources; what else 5.1B (or 5.1A) changes is UNVERIFIED. |
| S7 | Linux `include/linux/mmc/mmc.h` (GPL-2.0; constants only) | master, fetched 2026-12-23 (verification pass) | https://raw.githubusercontent.com/torvalds/linux/master/include/linux/mmc/mmc.h | Yes, fetch tool with exact-line prompts: opcodes, R1 bit masks, EXT_CSD indexes, CMD38 arguments, `mmc_ready_for_data` |
| S8 | Zephyr RTOS `subsys/sd/sd_ops.c` and `subsys/sd/sd_utils.h` (Apache-2.0) | main branch, fetched 2026-12-23 (verification pass) | https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/subsys/sd/sd_ops.c , https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/subsys/sd/sd_utils.h | Yes, fetch tool with exact-line prompts: `sdmmc_wait_ready`, `sd_delay` |
| S9 | Kingston "Embedded Multi-Media Card (e.MMC 5.1) EMMC16G-MW28-04B10" datasheet | v1.0, 06/2025, 26 pages | https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/8856/EMMC16G-MW28-04B10.pdf | Yes (verification pass), text extracted locally; OCR/CID/CSD/EXT_CSD value tables read. Used only as an example of a real part's register values |
| S10 | U-Boot `drivers/mmc/mmc.c` (GPL-2.0+; behaviour and constants only, no code copied) | master, fetched 2026-12-23 (verification pass) | https://raw.githubusercontent.com/u-boot/u-boot/master/drivers/mmc/mmc.c | Yes, fetch tool with targeted questions (answers are the tool's description of the code, with short excerpts): EXT_CSD_REV table, CMD1 loop, CMD6 timeouts, busy polling, partition switch |

S1 is copyrighted by JEDEC (free download, no reproduction). Everything below is paraphrase
and tabulated facts; do not paste S1 text into the repository.

Known editorial slips inside S1 (so nobody is confused when comparing) [V]:
§6.6.6 points to "7.4.66" for BUS_WIDTH values (it is §7.4.67); §7.4.36 points to "6.6.34.1" for
the cache flushing policy (it is §6.6.38); BOOT_WP_STATUS/TCASE codes written "0x10" mean
binary 10b; Annex A.6.1 step 4 shows CMD1 arguments with bit 31 set although T49 says the
argument is the OCR *without* the busy bit.
More slips found in the verification pass [V]: §6.3.1 announces "four mechanisms" for entering
pre-idle but lists three; A.11 cites "7.4.49" for BOOT_WP (it is §7.4.74); §10.1.2 calls
EXT_CSD[241] "INI_TIMEOUT_PA" (T93: INI_TIMEOUT_AP); the captions of F20 and F21 say "state
diagram" but both are boot *timing* diagrams (the boot state diagram is F22); T54 says a device
has to accept CMD38 with bits 31 and 15 set without error and calls the behaviour undefined,
while T11 defines exactly that value (0x80008000) as Secure Trim Step 2; A.6.3 gives the one-byte
bus-test pattern 0x80 for a 1-bit bus while §6.6.4 says the pattern is at least two bytes long;
T93 prints BARRIER_CTRL [31] with cell type R/W (= one-time programmable) although §6.6.37 and
§7.4.113 describe it as an ON/OFF switch.

---

## 2. Overview

### 2.1 Device and bus

- Managed NAND: controller + flash behind an MMC bus. Signals: CLK (host to device),
  CMD (bidirectional; open-drain during identification, push-pull afterwards),
  DAT0-DAT7 (bidirectional push-pull), DS (data strobe, device to host, HS400 only),
  RST_n (hardware reset input), VCC (flash), VCCQ (I/O + controller). [V §5.3, T2]
- After power-up/reset only DAT0 carries data (1-bit). 4-bit (DAT0-3) or 8-bit is selected
  by the host. Device has internal pull-ups on DAT1-DAT7 (10-150 kOhm) which it disconnects
  when it enters 4-/8-bit mode. Host side pull-ups: CMD 4.7-100 kOhm, DAT 10-100 kOhm. [V §5.3, T200]
- Every bus operation = command token (48 bit, host) + optional response token (48 or 136 bit,
  device) + optional data blocks on DAT with CRC16 per line. CMD tokens carry CRC7. [V §5.3.1, §8.2]
- Busy: device pulls DAT0 low while programming / while its receive buffer is full. [V §6.6.8.1, §6.15.3]
- Write data handshake: after each written block the device returns a 3-bit CRC status on
  DAT0: 010b = accepted, 101b = CRC error (block discarded). [V §6.15.3, F10]
- CRC7 polynomial x^7+x^3+1, CRC16 polynomial x^16+x^12+x^5+1, both initial value 0,
  MSB (first transmitted bit) first. CRC16 is computed per data line. [V §8.2.1, §8.2.2]
  Test vectors, recomputed by me this session with those definitions [A, matching V values]:
  CMD0 arg 0 frame = 40 00 00 00 00 95; CMD21 arg 0 has CRC7 = 1111011b (0x7B), the value
  printed in F31; the 8-bit tuning block of §5.16 gives per-line CRC16 0xE946, 0x8D06, 0xA2E5,
  0xC59F for DAT0..DAT3 (and again for DAT4..DAT7), the values printed in F33 (line n carries
  bit n of every byte, first byte first). The verifier recomputed all of these independently
  (same results; the 4-bit pattern of §5.16 gives the same four CRC16 values on DAT0..DAT3).
  The CRC7 inside an R2 response protects only the 120 register bits [127:8], not the
  0x3F header byte (§8.2.1 gives 120 protected bits for CSD and CID) [V].
- Byte and bit order of a data block on the DAT lines in SDR mode [V F7, rendered page]:
  bytes go out lowest index first (F7 labels the first byte of the block "LSByte" and the last
  one "MSByte"). 1-bit bus: every byte MSB (b7) first on DAT0. 4-bit bus: two clocks per byte,
  high nibble first, DAT3 = b7 then b3, DAT2 = b6/b2, DAT1 = b5/b1, DAT0 = b4/b0. 8-bit bus:
  one byte per clock, DAT7 = b7 ... DAT0 = b0. Every used line has its own start bit (0), its
  own CRC16 and its own end bit (1).
- Voltages: VCC 2.7-3.6 V or 1.7-1.95 V; VCCQ 2.7-3.6 V, 1.70-1.95 V or 1.1-1.3 V.
  HS200/HS400 need VCCQ 1.8 V or 1.2 V. [V T198, T199, T4]

### 2.2 Operation modes and device states

| Mode | States (name, CURRENT_STATE code in R1) | CMD line |
|---|---|---|
| Boot mode | pre-idle, pre-boot, boot (not visible in R1) | pre-idle and pre-boot: open-drain; boot state: push-pull (T5). §6.3.3 adds: the host must use push-pull until the boot operation is terminated |
| Identification | idle (0), ready (1), ident (2) | open-drain |
| Data transfer | stby (3), tran (4), data (5), rcv (6), prg (7), dis (8), btst (9), slp (10) | push-pull |
| Interrupt | irq (wait-IRQ; no code) | open-drain |
| Inactive | ina (no code) | open-drain (T5) |

Source: [V §6.1 T5, T68 bits 12:9]. Codes 11-15 reserved. The R1 field shows the state at the
moment the command was *received*; a state change caused by the command is visible only in the
next response. [V T68]

### 2.3 Addressing and capacity

- Capacity <= 2 GB: 32-bit *byte* addresses; capacity from CSD (C_SIZE, C_SIZE_MULT, READ_BL_LEN). [V §5.2, §7.3.12]
- Capacity > 2 GB: 32-bit *sector* (512 B) addresses for read, write, erase and write-protect
  commands; CSD C_SIZE = 0xFFF, C_SIZE_MULT = 7; real size = SEC_COUNT (EXT_CSD[215:212]) x 512 B;
  valid sectors 0 .. SEC_COUNT-1; maximum 4 294 967 295 x 512 B. [V §5.2, §7.3.12, §7.3.15, §7.4.52, T50/T52/T54 notes]
- The device announces its mode in OCR[30:29] of the final (ready) CMD1 response
  (00b byte, 10b sector); the host should re-confirm with SEC_COUNT. [V §6.4.2, T74]
  Trap (verification pass): "re-confirm" must not mean "derive the address unit from the
  capacity". A device that was sector addressed before partitioning keeps sector addressing
  even when its user area shrinks to 2 GB or less (§6.2.4: the access mode is kept) [V].
  Take the address unit from OCR bit 30 of the ready response; Linux does that and additionally
  forces sector addressing when SEC_COUNT is above 4 194 304 [V-sec S5]. Never switch a device
  back to byte addressing because SEC_COUNT looks small.
- Default block length is 512 B after power-on/reset; 512 B support is mandatory. [V §7.3.7 note, §7.3.22]
- "4K native" devices: EXT_CSD[63] NATIVE_SECTOR_SIZE = 1. They ship in 512 B emulation
  (EXT_CSD[61] DATA_SECTOR_SIZE = 0). If someone disabled emulation (EXT_CSD[62] = 1, permanent):
  DATA_SECTOR_SIZE = 1, CMD17/CMD24 are unsupported, every transfer/erase must be a multiple of
  8 sectors aligned to 8, addresses stay in 512 B units. All devices > 256 GB are 4K native. [V §6.6.34, T40]

### 2.4 Bus speed modes

| Mode | Data rate | Bus width | Max clock | I/O voltage | Selected by |
|---|---|---|---|---|---|
| Identification (open-drain) | - | CMD only | 400 kHz (f_OD) | any | reset default |
| Backward-compatible ("legacy") | SDR | 1, 4, 8 | 26 MHz | 3 V / 1.8 V / 1.2 V | HS_TIMING = 0 (reset default) |
| High Speed SDR | SDR | 1, 4, 8 | 52 MHz | 3 V / 1.8 V / 1.2 V | HS_TIMING = 1 |
| High Speed DDR (DDR52) | DDR | 4, 8 | 52 MHz | 3 V / 1.8 V / 1.2 V | HS_TIMING = 1 then BUS_WIDTH = 5 or 6 |
| HS200 | SDR | 4, 8 | 200 MHz | 1.8 V / 1.2 V | HS_TIMING = 2 (+ tuning with CMD21) |
| HS400 | DDR | 8 | 200 MHz | 1.8 V / 1.2 V | via HS200 tuning, then HS_TIMING = 3 |

Source: [V T4, T208, T209, §6.6.2, §6.6.23, T143, T145].
- Until the CSD has been read the clock must stay at f_OD even though the bus is already
  push-pull after CMD3. [V §6.6]
- CSD TRAN_SPEED gives the legacy maximum; it is 26 MHz (code 0x32) for v4.3+ devices
  (20 MHz, 0x2A, for v4.0-4.2). [V §7.3.5]
- Host must not exceed 26 MHz before writing HS_TIMING. [V T209 note 3]
- Legacy-timing device outputs: set-up >= 11.7 ns, hold >= 8.3 ns relative to the rising edge;
  some devices drive on the falling edge in legacy mode. HS timing: output delay <= 13.7 ns,
  hold >= 2.5 ns; device inputs need >= 3 ns set-up and hold in both modes. [V T208, T209 note 5]
- Recommendation for this project [A]: BL0 = 1-bit, legacy timing, <= 400 kHz for CMD0..CMD3
  and a fixed safe clock (<= 26 MHz, e.g. 12-25 MHz) afterwards; BL1/firmware = 4- or 8-bit SDR,
  High Speed 52 MHz if DEVICE_TYPE bit 1 is set, else 26 MHz. Do not implement DDR52, HS200,
  HS400: they need 1.8 V I/O and/or sampling tuning and add code for no benefit on a chip with
  128-256 KB of code RAM.

### 2.5 Partitions (independent address spaces, each starting at address 0)

| Partition | Size | PARTITION_ACCESS value | Notes |
|---|---|---|---|
| User data area | SEC_COUNT x 512 B | 0 (default after any reset) | may contain one "enhanced" region (one-time setup) |
| Boot area partition 1 | 128 KB x BOOT_SIZE_MULT (EXT_CSD[226]) | 1 | size fixed by manufacturer |
| Boot area partition 2 | same as partition 1 | 2 | |
| RPMB | 128 KB x RPMB_SIZE_MULT (EXT_CSD[168]), max 16 MB | 3 | only authenticated frame access (CMD23 + CMD25/CMD18), HMAC-SHA-256 |
| General purpose 1-4 | host-defined, one-time programmable | 4-7 | absent unless created |

Source: [V §6.2.1, §6.3.2, T147, T156, §6.6.22]. Restrictions: boot partitions accept no
class 6 (write-protect) and class 7 (lock) commands; RPMB accepts only CMD0, 6, 8, 12, 13, 15
plus the RPMB sequences. [V §6.2.2] The volatile cache never applies to boot and RPMB
partitions. [V §6.6.31]

---

## 3. Register map (tables)

### 3.1 Device registers

| Register | Width | How to read | How to write | Purpose |
|---|---|---|---|---|
| OCR | 32 bit | CMD1 response (R3) | - | voltage window, access mode, power-up busy flag |
| CID | 128 bit | CMD2 (ready state) or CMD10 (stby), R2 | CMD26 (manufacturer only) | identification |
| RCA | 16 bit | - | CMD3 (host chooses) | address used in addressed commands; reset value 0x0001; 0x0000 = "deselect all" in CMD7 |
| DSR | 16 bit | - | CMD4 | optional driver stage tuning; default 0x404 |
| CSD | 128 bit | CMD9 (stby), R2 | CMD27 (few bits) | legacy geometry/timing data |
| EXT_CSD | 512 bytes | CMD8 as one 512-byte data block (tran state) | CMD6, one byte per command, indexes 0-191 only | properties (bytes 192-511, read-only) and modes (bytes 0-191) |
| Device status | 32 bit | every R1/R1b response, CMD13 | - | errors + state |
| QSR | 32 bit | CMD13 with SQS bit | - | command-queue status (ignore) |

Source: [V §5.3 T3, §7, §7.5, §7.6, §7.7].

### 3.2 Command set

Command token: start 0, direction 1, index[45:40], argument[39:8], CRC7[7:1], end 1 (48 bits). [V T47]
Types: bc = broadcast no response, bcr = broadcast with response, ac = addressed no data,
adtc = addressed with data. [V §6.10.1]

Commands a small driver may use (all rows [V T49-T54, T60]; "state" = legal current state -> next state):

| CMD | Name | Type | Argument [31:0] | Resp | State transition | Data phase |
|---|---|---|---|---|---|---|
| 0 | GO_IDLE_STATE | bc | 0x00000000 | none | any except ina -> idle | - |
| 0 | GO_PRE_IDLE_STATE | bc | 0xF0F0F0F0 | none | any except ina -> pre-idle (software reset that takes the same pre-idle / pre-boot path as power-up; unlike a power cycle or RST_n it does NOT clear R/W/C_P bits such as power-on write protection) | - |
| 0 | BOOT_INITIATION | - | 0xFFFFFFFA | none | pre-boot -> boot (alternative boot). In any other state except ina it acts as a reset to idle | boot data stream |
| 1 | SEND_OP_COND | bcr | OCR without busy bit | R3 | idle -> ready (ready) / idle (still busy) / ina (incompatible) | - |
| 2 | ALL_SEND_CID | bcr | stuff | R2 | ready -> ident | - |
| 3 | SET_RELATIVE_ADDR | ac | [31:16] RCA, [15:0] stuff | R1 | ident -> stby | - |
| 4 | SET_DSR | bc | [31:16] DSR | none | stby -> stby | - |
| 5 | SLEEP_AWAKE | ac | [31:16] RCA, [15] 1 = sleep / 0 = awake, [14:0] stuff | R1b | stby -> slp; slp -> stby | - |
| 6 | SWITCH | ac | [31:26] 0, [25:24] access, [23:16] index, [15:8] value, [7:3] 0, [2:0] cmd set | R1b | tran -> prg -> tran | - |
| 7 | SELECT/DESELECT | ac | [31:16] RCA, [15:0] stuff | R1 (stby->tran), R1b (dis->prg) | own RCA: stby -> tran, dis -> prg. Other RCA (0 = nobody): tran -> stby, data -> stby, prg -> dis | - |
| 8 | SEND_EXT_CSD | adtc | stuff | R1 | tran -> data -> tran | device sends 512 bytes |
| 9 | SEND_CSD | ac | [31:16] RCA | R2 | stby -> stby (only legal in stby) | - |
| 10 | SEND_CID | ac | [31:16] RCA | R2 | stby -> stby | - |
| 12 | STOP_TRANSMISSION | ac | [31:16] RCA (only used with HPI; the device does no RCA check on CMD12, T49 note 2), [15:1] stuff, [0] HPI | R1 (read) / R1b (write) | data -> tran; rcv -> prg; with HPI bit: prg -> prg | - |
| 13 | SEND_STATUS | ac | [31:16] RCA, [15] SQS (0), [14:1] stuff, [0] HPI | R1 | stby, tran, data, btst, rcv, prg, dis: no change | - |
| 14 | BUSTEST_R | adtc | stuff | R1 | btst -> tran | device sends reversed pattern |
| 15 | GO_INACTIVE_STATE | ac | [31:16] RCA | none | stby/tran/data/btst/rcv/prg/dis -> ina (only a power cycle leaves ina) | - |
| 16 | SET_BLOCKLEN | ac | block length in bytes | R1 | tran -> tran | - |
| 17 | READ_SINGLE_BLOCK | adtc | data address | R1 | tran -> data -> tran | 1 block read |
| 18 | READ_MULTIPLE_BLOCK | adtc | data address | R1 | tran -> data (-> tran after count or CMD12) | n blocks read |
| 19 | BUSTEST_W | adtc | stuff | R1 | tran -> btst | host sends pattern |
| 21 | SEND_TUNING_BLOCK | adtc | stuff | R1 | tran -> data -> tran (HS200 only, device unlocked) | 64 B (4-bit) / 128 B (8-bit) |
| 23 | SET_BLOCK_COUNT | ac | [31] reliable write, [30] 0 (1 = packed), [29] tag request, [28:25] context ID, [24] forced programming, [23:16] 0, [15:0] block count | R1 | tran -> tran | - |
| 24 | WRITE_BLOCK | adtc | data address | R1 | tran -> rcv -> prg -> tran | 1 block write |
| 25 | WRITE_MULTIPLE_BLOCK | adtc | data address | R1 | tran -> rcv (-> prg -> tran) | n blocks write |
| 35 | ERASE_GROUP_START | ac | data address | R1 | tran -> tran | - |
| 36 | ERASE_GROUP_END | ac | data address | R1 | tran -> tran | - |
| 38 | ERASE | ac | [31] secure, [15] force garbage collect, [1] discard enable, [0] identify write blocks / trim; others 0 | R1b | tran -> prg -> tran | - |

- "Data address" = byte address for <= 2 GB devices, sector address for > 2 GB devices. [V T50/T52/T54 notes]
- CMD1 and CMD2 responses arrive exactly N_ID = 5 clocks after the command (open-drain timing). [V §6.15.1, T71]
- A command with wrong CRC or illegal in the current state gets NO response and causes NO
  state change; COM_CRC_ERROR / ILLEGAL_COMMAND are reported in the response of the next
  valid command. [V §6.8.1]
- CMD7 with a non-matching RCA (deselect): S1 does not say whether a response is sent. T49
  note 1 defines the response type only for the two *select* cases (R1 for stby -> tran, R1b
  for dis -> prg) and T60 calls the deselect rows "Device is not addressed". Linux sends its
  deselect CMD7 with argument 0 and expects no response at all [V-sec S4]. Driver rule: send
  the deselect with "no response expected". That the device really stays silent is [M].
- State changes that happen without a command (not in T60, read from the state diagram F27
  [V, rendered page]): data -> tran when a single block / the pre-defined count has been sent
  ("operation complete"); rcv -> prg when the single block / the pre-defined count has been
  received ("transfer complete"); prg -> tran and dis -> stby when programming ends
  ("operation complete"). CMD13 and CMD55 never change the state.
- After an RCA is assigned the device no longer answers CMD1, CMD2, CMD3. [V §6.6]
- CMD7 with own RCA while already in tran is ignored and may count as illegal. [V §6.6]
- CMD16, CMD19/CMD14 and CMD42 are illegal once a DDR bus mode is selected. [V §6.6, §6.6.24]
- Not needed (ignore): 4, 10, 14/19 (bus test, optional), 15, 21, 26, 27 (program CID/CSD),
  28-31 (write-protect groups), 39/40 (fast I/O, interrupt mode), 42 (lock), 44-48 (command queue),
  49 (set time), 53/54 (security protocols), 55/56 (application/general). Reserved or obsolete
  indexes: 11, 20, 22, 32-34, 37, 41, 43, 50-52, 57-63. [V T49-T59]
- Command classes (CSD CCC bit n = class n): 0 basic, 2 block read, 4 block write, 5 erase,
  6 write protection, 7 lock, 8 application, 9 I/O, 10 security protocols, 11 command queue.
  T219 lists classes 0, 2, 4, 5, 6, 7 as mandatory host functions (a boot loader can still
  leave 5-7 unused). [V T48, T83, T219]

### 3.3 Response formats

| Type | Length | Layout (bit positions in the token) | CRC7 | Used by |
|---|---|---|---|---|
| R1 | 48 | start 0, dir 0, [45:40] command index, [39:8] device status, [7:1] CRC7, end 1 | yes | most commands |
| R1b | 48 | same as R1; afterwards the device may hold DAT0 low (busy). Busy starts 2 clocks after the command end bit (2-4 clocks in HS200/HS400) | yes | CMD5, 6, 7 (dis->prg), 12 (write), 28, 29, 38, 48 |
| R2 | 136 | start 0, dir 0, [133:128] = 111111b, [127:1] CID or CSD bits 127..1 (includes the register's own CRC7), end 1 | internal | CMD2, 9, 10 |
| R3 | 48 | start 0, dir 0, [45:40] = 111111b, [39:8] OCR, [7:1] = 1111111b, end 1 | NO (host must not check CRC nor command index) | CMD1 |
| R4 | 48 | fast I/O (CMD39) | yes | ignore |
| R5 | 48 | interrupt request (CMD40) | yes | ignore |

Source: [V §6.12 T63-T67, §6.15.1, §6.15.8.5]. No response at all: CMD0, CMD4, CMD15. [V T49]

### 3.4 OCR (CMD1 argument and R3 payload)

| Bits | Field | Value in e.MMC |
|---|---|---|
| 31 | power-up status: 0 = device still busy with power-up, 1 = ready | - |
| 30:29 | access mode: 00b byte, 10b sector | valid only in the response that has bit 31 = 1 |
| 28:24 | reserved | 0 |
| 23:15 | 2.7-3.6 V window | all ones |
| 14:8 | 2.0-2.6 V window | 0 |
| 7 | 1.70-1.95 V window | 1 for dual-voltage devices / e.MMC |
| 6:0 | reserved | 0 |

Source: [V §7.1 T74]. Fixed response patterns of e.MMC devices, whatever window the host
sends: busy 0x00FF8080 (<= 2 GB) or 0x40FF8080 (> 2 GB); ready 0x80FF8080 (<= 2 GB) or
0xC0FF8080 (> 2 GB). [V §6.4.2]
Host argument: set bits 30:29 = 10b to declare "I can do sector addressing"; a > 2 GB device goes
to the inactive state if the host does not (exception: argument 0x00000000 is a harmless
query). Recommended argument 0x40FF8080 [A]. Secondary confirmation, re-read in the
verification pass [V-sec]: Zephyr S3 defines sector mode = bit 30, the 2.7-3.6 V window =
0x1FF << 15, 1.70-1.95 V = bit 7 and busy = bit 31, and S2 ORs the first three into the CMD1
argument (the conditions under which each voltage flag is added were not examined); Linux S5 sends
the negotiated voltage mask (without the busy bit) with bit 30 set, and decides
sector addressing from bit 30 of the response. Zephyr's argument is built only from those
three flags, so it never contains bit 31; that Linux's voltage mask never contains bit 31 is
[M] (it is derived from the host's voltage capability mask). Both therefore follow T49 and not
the A.6.1 example. A real part reports exactly these fields: bit 7 = 1,
bits 23:15 = 0x1FF, bits 30:29 = 10b [V-ds S9]. Keep the argument identical for every
CMD1 of one initialization. [V §6.4.3]

### 3.5 CID (128 bit, R2)

| Slice | Field | Meaning |
|---|---|---|
| [127:120] | MID | manufacturer ID (JEDEC assigned) |
| [119:114] | reserved | |
| [113:112] | CBX | 00b removable device, 01b BGA (embedded), 10b PoP |
| [111:104] | OID | OEM/application ID |
| [103:56] | PNM | product name, 6 ASCII characters |
| [55:48] | PRV | product revision, two BCD nibbles n.m |
| [47:16] | PSN | 32-bit serial number |
| [15:8] | MDT | month (high nibble, 1 = January), year (low nibble, 0 = 1997, or 2013 when EXT_CSD_REV > 4) |
| [7:1] | CRC7 | |
| [0] | always 1 | (replaced by the end bit in R2) |

Source: [V §7.2 T75-T77]. A tiny driver only stores it (16 bytes) for diagnostics.

### 3.6 CSD (128 bit, R2)

| Slice | Field | Meaning / coding | Needed? |
|---|---|---|---|
| [127:126] | CSD_STRUCTURE | 2 = v1.2; 3 = "see EXT_CSD[194]" | sanity only |
| [125:122] | SPEC_VERS | 4 = v4.x/5.x (EXT_CSD and CMD6 exist); < 4 = pre-4.0 card | yes: refuse < 4 |
| [119:112] | TAAC | bits 2:0 unit 1 ns x 10^n (n = 0..7); bits 6:3 mantissa code {0 rsvd, 1.0, 1.2, 1.3, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 4.5, 5.0, 5.5, 6.0, 7.0, 8.0} | read timeout |
| [111:104] | NSAC | clock-dependent access time, unit 100 clocks | read timeout |
| [103:96] | TRAN_SPEED | bits 2:0 unit 100 kHz x 10^n (n = 0..3); bits 6:3 mantissa {0 rsvd, 1.0, 1.2, 1.3, 1.5, 2.0, 2.6, 3.0, 3.5, 4.0, 4.5, 5.2, 5.5, 6.0, 7.0, 8.0}; 0x32 = 26 MHz | legacy clock limit |
| [95:84] | CCC | supported command classes bitmap | optional |
| [83:80] | READ_BL_LEN | max read block = 2^n bytes | <= 2 GB capacity |
| [79] | READ_BL_PARTIAL | partial read blocks allowed | no |
| [78] / [77] | WRITE_BLK_MISALIGN / READ_BLK_MISALIGN | | no |
| [76] | DSR_IMP | DSR implemented | no |
| [73:62] | C_SIZE | 0xFFF on > 2 GB devices | <= 2 GB capacity |
| [61:50] | VDD_R/W_CURR_MIN/MAX | current codes | no |
| [49:47] | C_SIZE_MULT | 7 on > 2 GB devices | <= 2 GB capacity |
| [46:42] | ERASE_GRP_SIZE | legacy erase group = (ERASE_GRP_SIZE+1) x (ERASE_GRP_MULT+1) write blocks | only if erase without ERASE_GROUP_DEF |
| [41:37] | ERASE_GRP_MULT | | same |
| [36:32] | WP_GRP_SIZE | (n+1) erase groups | no |
| [31] | WP_GRP_ENABLE | | no |
| [30:29] | DEFAULT_ECC | | no |
| [28:26] | R2W_FACTOR | typical program time = read access time x 2^n | write timeout |
| [25:22] | WRITE_BL_LEN | | no |
| [21] | WRITE_BL_PARTIAL | | no |
| [16] | CONTENT_PROT_APP | | no |
| [15] / [11:10] | FILE_FORMAT_GRP / FILE_FORMAT | | no |
| [14] | COPY | | no |
| [13] | PERM_WRITE_PROTECT | whole device permanently read-only (OTP!) | never set |
| [12] | TMP_WRITE_PROTECT | whole device temporarily read-only | optional check |
| [9:8] | ECC | | no |
| [7:1] | CRC7 | | |

Source: [V §7.3 T78-T91]. Capacity for <= 2 GB devices = (C_SIZE+1) x 2^(C_SIZE_MULT+2) x 2^READ_BL_LEN
bytes. [V §7.3.12] Slices not in the table are reserved: [121:120], [75:74], [20:17]; bit [0]
is always 1 and is replaced by the end bit in R2. [V T78]
Example of a real part [V-ds S9, 16 GB e.MMC 5.1]: CSD_STRUCTURE 3, SPEC_VERS 4, TAAC 0x4F
(= 4.0 x 10 ms = 40 ms), NSAC 0x01, TRAN_SPEED 0x32, CCC 0x8F5 (classes 0, 2, 4, 5, 6, 7, 11),
READ_BL_LEN 9, C_SIZE 0xFFF, C_SIZE_MULT 7, R2W_FACTOR 2, ERASE_GRP_SIZE 0x1F, ERASE_GRP_MULT
0x1F, WP_GRP_SIZE 0x0F. The values the original author remembered for other parts (TAAC 0x27 =
15 ms, CCC 0x0F5) stay [M]; TAAC and CCC clearly differ between parts, so never hard-code them.
Host-controller note [A]: controllers deliver R2 in different alignments (some drop the CRC
byte and shift by 8); write one `csd_bits(resp, msb, lsb)` helper per controller.

### 3.7 EXT_CSD (512 bytes, CMD8)

General rules [V §6.6.1, §7.4]:
- Bytes 192-511 = Properties segment (read-only). Bytes 0-191 = Modes segment (written with CMD6).
- Multi-byte fields are little-endian (lowest index = least significant byte).
- Reserved and write-only fields read as 0 (so by the standard BUS_WIDTH, FLUSH_CACHE,
  BKOPS_START read 0). Zephyr nevertheless copies EXT_CSD[183] into its `bus_width` field
  [V-sec S2], and the register value table printed in the vendor datasheet S9 lists BUS_WIDTH
  [183] = 0x02 next to HS_TIMING [185] = 0x01 [V-ds], which looks like a dump taken in 8-bit
  High Speed mode and suggests that this real part returns the selected width (my reading of
  the table, the datasheet does not comment on it); do not depend on either behaviour.
- Byte n of the register is the n-th byte received in the CMD8 data block (first byte received
  = index 0). Basis: F7 labels the first transmitted byte of a data block "LSByte" and §7.4
  describes bytes 511..192 as the most significant part of the register [V, my inference from these two
  statements; S1 has no sentence that says it directly]. Linux and Zephyr index the 512-byte
  receive buffer directly with the EXT_CSD index and assemble SEC_COUNT little-endian from
  offset 212 [V-sec S2, S4, S5].
- Cell types:

| Type | Meaning | Reset by power cycle | Reset by RST_n | Reset by CMD0 |
|---|---|---|---|---|
| R | read-only | - | - | - |
| W | one-time programmable, not readable | no | no | no |
| R/W | one-time programmable, readable | no | no | no |
| W/E, R/W/E | multiple writes, nonvolatile | no | no | no |
| R/W/C_P | writable after being cleared; cleared by power failure and hardware reset | yes | yes | NO |
| R/W/E_P, W/E_P | multiple writes, volatile | yes | yes | yes (any CMD0) |

Fields a small driver needs (all [V T93] for index/type; detail section given):

| Index | Field | Type | Meaning / encoding | Detail |
|---|---|---|---|---|
| 192 | EXT_CSD_REV | R | 0 = v4.0, 1 = 4.1, 2 = 4.2, 3 = 4.3, 4 = "obsolete" in T139 (it was v4.4: U-Boot maps value 4 to its 4.4 version constant [V-sec S10]), 5 = 4.41, 6 = 4.5/4.51, 7 = 5.0/5.01, 8 = 5.1; 9-255 reserved in S1; larger values must not be rejected. Value 9 is used by 5.1B (JESD84-B51B) according to Linux and U-Boot [V-sec S5, S10]. U-Boot maps the revision through a table and returns an error for a value beyond the table end [V-sec S10]; a build whose table ends at 8 would therefore refuse a 5.1B device (my inference), which shows why hosts must not reject higher values | §7.4.61 T139, Annex C.8 |
| 194 | CSD_STRUCTURE | R | 2 = CSD v1.2 | T138 |
| 196 | DEVICE_TYPE | R | bit 0 HS 26 MHz, bit 1 HS 52 MHz, bit 2 DDR52 1.8/3 V, bit 3 DDR52 1.2 V, bit 4 HS200 1.8 V, bit 5 HS200 1.2 V, bit 6 HS400 1.8 V, bit 7 HS400 1.2 V | T137 |
| 185 | HS_TIMING | R/W/E_P | bits 3:0 timing: 0 legacy, 1 High Speed, 2 HS200, 3 HS400; bits 7:4 driver strength (0 = default, mandatory) | T142/T143 |
| 183 | BUS_WIDTH | W/E_P (reads 0) | bits 3:0: 0 = 1-bit, 1 = 4-bit, 2 = 8-bit, 5 = 4-bit DDR, 6 = 8-bit DDR; bit 7 = enhanced strobe (HS400 only) | T144/T145 |
| 215:212 | SEC_COUNT | R | user area size in 512 B sectors (LSB at 212) | §7.4.52 |
| 179 | PARTITION_CONFIG | bits 6:3 R/W/E, bits 2:0 R/W/E_P | see §4.3 | T147 |
| 177 | BOOT_BUS_CONDITIONS | R/W/E | see §4.3 | T149 |
| 178 | BOOT_CONFIG_PROT | bit 4 R/W, bit 0 R/W/C_P | see §4.3 | T148 |
| 226 | BOOT_SIZE_MULT | R | each boot partition = 128 KB x value; 0 = no boot partition / boot mode unsupported | T120 |
| 228 | BOOT_INFO | R | bit 0 ALT_BOOT_MODE (mandatory 1 since v4.4), bit 1 DDR_BOOT_MODE, bit 2 HS_BOOT_MODE; valid values 0x00, 0x01, 0x05, 0x07 | T119 |
| 168 | RPMB_SIZE_MULT | R | RPMB = 128 KB x value (0 = none, max 0x80 = 16 MB) | T156 |
| 162 | RST_n_FUNCTION | R/W (once) | bits 1:0: 0 = RST_n temporarily disabled (factory default), 1 = permanently enabled, 2 = permanently disabled | T160 |
| 173 | BOOT_WP | bits 4, 2 R/W; others R/W/C_P | see §4.3 | T153 |
| 174 | BOOT_WP_STATUS | R | bits 1:0 boot area 1, bits 3:2 boot area 2: 00b none, 01b power-on protected, 10b permanently protected | T152 |
| 248 | GENERIC_CMD6_TIME | R | default CMD6 busy timeout = value x 10 ms (0 = not defined). Does not cover BKOPS_START, SANITIZE_START, FLUSH_CACHE | T109 |
| 199 | PARTITION_SWITCH_TIME | R | timeout for a CMD6 that changes PARTITION_ACCESS = value x 10 ms | T134 |
| 175 | ERASE_GROUP_DEF | R/W/E_P | bit 0 = 1: use high-capacity erase group, erase timeout and WP group definitions | T151 |
| 224 | HC_ERASE_GRP_SIZE | R | erase group = 512 KB x value (0 = unsupported) | T123 |
| 223 | ERASE_TIMEOUT_MULT | R | erase timeout = 300 ms x value per erase group | T124 |
| 232 | TRIM_MULT | R | trim/discard timeout = 300 ms x value per erase group touched | T115 |
| 231 | SEC_FEATURE_SUPPORT | R | bit 0 SECURE_ER_EN, bit 2 SEC_BD_BLK_EN, bit 4 SEC_GB_CL_EN (trim = CMD38 argument bits 15 and 0 supported), bit 6 SEC_SANITIZE | T116 |
| 181 | ERASED_MEM_CONT | R | value read from erased/trimmed blocks: 0 = all 0, 1 = all 1 | T146 |
| 33 | CACHE_CTRL | R/W/E_P | bit 0 CACHE_EN (0 after power-up, RST_n, CMD0) | T184 |
| 32 | FLUSH_CACHE | W/E_P | bit 0 FLUSH (write 1 = flush now), bit 1 BARRIER | T185 |
| 252:249 | CACHE_SIZE | R | cache size in kilobits; 0 = no cache | §7.4.30 |
| 34 | POWER_OFF_NOTIFICATION | R/W/E_P | 0 none, 1 POWERED_ON, 2 POWER_OFF_SHORT, 3 POWER_OFF_LONG, 4 SLEEP_NOTIFICATION | T183 |
| 247 | POWER_OFF_LONG_TIME | R | x 10 ms | T110 |
| 217 | S_A_TIMEOUT | R | sleep/awake timeout = 100 ns x 2^value (max code 0x17) | T129 |
| 216 | SLEEP_NOTIFICATION_TIME | R | 10 us x 2^value | T130 |
| 167 | WR_REL_SET | R/W (once, whole byte) | bit 0 user area, bits 1-4 GP1-GP4: 1 = device protects previously written data on power loss | T157 |
| 166 | WR_REL_PARAM | R | bit 0 HS_CTRL_REL, bit 2 EN_REL_WR, bit 4 EN_RPMB_REL_WR (5.1 requires bits 0 and 2 = 1) | T158 |
| 222 | REL_WR_SEC_C | R | fixed 1, no effect | §7.4.46 |
| 246 | BKOPS_STATUS | R | bits 1:0: 0 none, 1 non-critical, 2 performance impacted, 3 critical | T111 |
| 163 | BKOPS_EN | bit 0 R/W, bit 1 R/W/E | bit 0 MANUAL_EN (one-time), bit 1 AUTO_EN (default vendor specific) | T159 |
| 164 | BKOPS_START | W/E_P | any write starts background operations, busy until done | §7.4.81 |
| 61 | DATA_SECTOR_SIZE | R | 0 = 512 B, 1 = 4 KB (see §2.3) | §7.4.100 |
| 63 | NATIVE_SECTOR_SIZE | R | 0 = 512 B, 1 = 4 KB | §7.4.98 |
| 241 | INI_TIMEOUT_AP | R | CMD1 time limit for the first power-up after partitioning = value x 100 ms | T113 |
| 187 | POWER_CLASS | R/W/E_P | bits 3:0 selected power class (0 after reset) | T141 |
| 203-200 | PWR_CL_26_360, PWR_CL_52_360, PWR_CL_26_195, PWR_CL_52_195 | R | bits 7:4 class needed for 8-bit, bits 3:0 for 4-bit at that clock/voltage | §7.4.55 T133 |

Remaining fields (for completeness; ignore in a tiny driver) [V T93]:

| Index | Field | Index | Field |
|---|---|---|---|
| 505 | EXT_SECURITY_ERR | 504 | S_CMD_SET |
| 503 | HPI_FEATURES (bit 0 supported, bit 1: 0 = CMD13 based, 1 = CMD12 based) | 502 | BKOPS_SUPPORT (bit 0) |
| 501 / 500 | MAX_PACKED_READS / WRITES | 499-497 | DATA_TAG_SUPPORT, TAG_UNIT_SIZE, TAG_RES_SIZE |
| 496 / 495 | CONTEXT_CAPABILITIES / LARGE_UNIT_SIZE_M1 | 494 | EXT_SUPPORT |
| 493 / 492 | SUPPORTED_MODES (bit 0 FFU) / FFU_FEATURES | 491 | OPERATION_CODE_TIMEOUT |
| 490:487 | FFU_ARG | 486 | BARRIER_SUPPORT |
| 308 / 307 | CMDQ_SUPPORT / CMDQ_DEPTH | 305:302 | NUMBER_OF_FW_SECTORS_CORRECTLY_PROGRAMMED |
| 301:270 | VENDOR_PROPRIETARY_HEALTH_REPORT | 269 / 268 | DEVICE_LIFE_TIME_EST_TYP_B / _A (1..10 = 10 % steps used, 11 = exceeded) |
| 267 | PRE_EOL_INFO (1 normal, 2 warning, 3 urgent) | 266-264 | OPTIMAL_READ_SIZE, OPTIMAL_WRITE_SIZE, OPTIMAL_TRIM_UNIT_SIZE |
| 263:262 | DEVICE_VERSION | 261:254 | FIRMWARE_VERSION |
| 253 | PWR_CL_DDR_200_360 | 245:242 | CORRECTLY_PRG_SECTORS_NUM (sectors written by the last CMD25) |
| 240 | CACHE_FLUSH_POLICY (bit 0 FIFO) | 239-236 | PWR_CL_DDR_52_360, PWR_CL_DDR_52_195, PWR_CL_200_195, PWR_CL_200_130 |
| 235 / 234 | MIN_PERF_DDR_W_8_52 / R_8_52 | 230 / 229 | SEC_ERASE_MULT / SEC_TRIM_MULT |
| 225 | ACC_SIZE (super page) | 221 | HC_WP_GRP_SIZE |
| 220 / 219 | S_C_VCC / S_C_VCCQ (sleep current 1 uA x 2^n) | 218 | PRODUCTION_STATE_AWARENESS_TIMEOUT |
| 211 | SECURE_WP_INFO | 210-205 | MIN_PERF_* |
| 198 | OUT_OF_INTERRUPT_TIME (x 10 ms) | 197 | DRIVER_STRENGTH (bit n = type n supported) |
| 191 / 189 | CMD_SET / CMD_SET_REV | 184 | STROBE_SUPPORT |
| 171 | USER_WP | 169 | FW_CONFIG (bit 0 = firmware update permanently disabled) |
| 165 | SANITIZE_START | 161 | HPI_MGMT (bit 0 HPI_EN) |
| 160 | PARTITIONING_SUPPORT (bits 2:0 all 1 in 5.1) | 159:157 | MAX_ENH_SIZE_MULT |
| 156 | PARTITIONS_ATTRIBUTE | 155 | PARTITION_SETTING_COMPLETED |
| 154:143 | GP_SIZE_MULT (4 x 3 bytes) | 142:140 / 139:136 | ENH_SIZE_MULT / ENH_START_ADDR |
| 134 | SEC_BAD_BLK_MGMNT | 133 | PRODUCTION_STATE_AWARENESS |
| 132 | TCASE_SUPPORT | 131 | PERIODIC_WAKEUP |
| 130 | PROGRAM_CID_CSD_DDR_SUPPORT | 127:64 | VENDOR_SPECIFIC_FIELD |
| 62 | USE_NATIVE_SECTOR (one-time) | 60 | INI_TIMEOUT_EMU (x 100 ms) |
| 59 | CLASS_6_CTRL | 58 | DYNCAP_NEEDED |
| 57:56 / 55:54 | EXCEPTION_EVENTS_CTRL / _STATUS (status bit 0 URGENT_BKOPS, 1 DYNCAP_NEEDED, 2 SYSPOOL_EXHAUSTED, 3 PACKED_FAILURE, 4 EXTENDED_SECURITY_FAILURE) | 53:52 | EXT_PARTITIONS_ATTRIBUTE |
| 51:37 | CONTEXT_CONF | 36 / 35 | PACKED_COMMAND_STATUS / PACKED_FAILURE_INDEX |
| 31 | BARRIER_CTRL | 30 / 29 | MODE_CONFIG / MODE_OPERATION_CODES (FFU) |
| 26 | FFU_STATUS | 25:22 / 21:18 | PRE_LOADING_DATA_SIZE / MAX_PRE_LOADING_DATA_SIZE |
| 17 | PRODUCT_STATE_AWARENESS_ENABLEMENT | 16 | SECURE_REMOVAL_TYPE |
| 15 | CMDQ_MODE_EN | 14:0, 27-28, 135, 128-129, 170, 172, 176, 180, 182, 186, 188, 190, 193, 195, 204, 227, 233, 306, 309-485, 506-511 | reserved |

Naming trap when reading Linux code [V-sec S7 against V T93]: Linux calls byte 236
`EXT_CSD_PWR_CL_200_195` and byte 237 `EXT_CSD_PWR_CL_200_360`; in S1 (and in Zephyr S3) byte 236
is PWR_CL_200_130 and byte 237 is PWR_CL_200_195. All other Linux and Zephyr index constants
that were compared (68 and 28 of them) carry the S1 index under an equivalent name.

Which fields exist in older devices: boot fields, sleep, reliable write, high-capacity erase
group appeared in v4.3; partitions, RPMB, RST_n, pre-idle CMD0 argument, trim, DDR, mandatory
alternative boot in v4.4; BKOPS and HPI in v4.41; HS200, cache, discard, sanitize, 4K path,
independent boot-area protection in v4.5; HS400, FFU, health report, sleep notification in v5.0;
command queue, enhanced strobe, barrier, cache flush policy, BKOPS AUTO_EN, secure WP in v5.1.
[V Annex C] Linux gates, re-read in the verification pass [V-sec S5]: SEC_COUNT on
EXT_CSD_REV >= 2, boot partitions on >= 3, general purpose partitions on >= 4, RPMB, HPI and
BKOPS on >= 5, GENERIC_CMD6_TIME, POWER_OFF_LONG_TIME, cache size and POWER_OFF_NOTIFICATION
on >= 6, a v5.1 block on >= 8 and a 5.1B block on >= 9. Linux never rejects a high
EXT_CSD_REV; the only rejection is an EXT_CSD CSD_STRUCTURE [194] value above 2 (when the CSD
says "see EXT_CSD").

Register values of one real 16 GB e.MMC 5.1 part, to calibrate expectations [V-ds S9]:
EXT_CSD_REV 8, CSD_STRUCTURE[194] 2, DEVICE_TYPE 0x57, SEC_COUNT 30 615 552, BOOT_SIZE_MULT
0x20 (4 MB each), RPMB_SIZE_MULT 0x20 (4 MB), BOOT_INFO 0x07, PARTITION_CONFIG 0x00,
BOOT_BUS_CONDITIONS 0x00, RST_n_FUNCTION 0x00, GENERIC_CMD6_TIME 0x19 (250 ms),
PARTITION_SWITCH_TIME 0x03 (30 ms), POWER_OFF_LONG_TIME 0x03, INI_TIMEOUT_AP 0x64 (10 s),
S_A_TIMEOUT 0x13, HC_ERASE_GRP_SIZE 0x01, HC_WP_GRP_SIZE 0x10, ERASE_TIMEOUT_MULT 0x05,
TRIM_MULT 0x05, SEC_FEATURE_SUPPORT 0x55, ERASED_MEM_CONT 0x00, CACHE_SIZE 512 (kilobits),
CACHE_FLUSH_POLICY 0x01, WR_REL_PARAM 0x15, WR_REL_SET 0x1F, PARTITIONING_SUPPORT 0x07,
BKOPS_SUPPORT 0x01, HPI_FEATURES 0x01, all PWR_CL_* bytes 0x00, DATA_SECTOR_SIZE 0,
NATIVE_SECTOR_SIZE 0, CMDQ_SUPPORT 1.

### 3.8 Timing parameters and timeouts

Bus protocol counts (clock cycles) [V T71; HS200/HS400 values T72]:

| Symbol | Min | Max | Meaning |
|---|---|---|---|
| N_CR | 2 | 64 | command end bit to response start (push-pull); no response after 64 clocks = timeout |
| N_ID | 5 | 5 | CMD1/CMD2 command to response (open-drain) |
| N_AC | 2 (8 in HS200/HS400) | 10 x (TAAC x f + 100 x NSAC) | read command end bit (or previous block) to data start bit |
| N_RC | 8 | - | response end to next command |
| N_CC | 8 | - | command (no response) to next command |
| N_WR | 2 | - | response end to start of write data |
| N_ST | 2 (2-4 in HS200/HS400) | 2 | stop command / boot termination to end of data |
| N_SB-A / N_SB-B / N_SB-C | 4 / 4 / 2 | 4 / 4 / 2 | CMD12 end bit to busy in the three stop cases (4-6 / 4-6 / 2-4 in HS200/HS400) |
| N_CD | 56 | - | boot termination (CMD high) to next command |
| N_CP | 74 | - | CMD held low to make the device recognise boot mode |
| N_SC | 8 | - | after a boot operation: clock cycles at the identification clock (<= 400 kHz), counted from the point where the host has changed the bus from push-pull to open-drain / slowed the clock, to the start bit of CMD1 [V F56 "Bus mode change timing (push-pull to open-drain)", rendered page; T71 only gives the number, the wording is my reading of the figure] |
| N_CRC | 2 | 8 | HS200: write data end bit to CRC status start |
| t_BA | - | 50 ms | boot: CMD low (or CMD0 0xFFFFFFFA) to boot acknowledge |
| t_BD | - | 1 s | boot: CMD low (or CMD0 0xFFFFFFFA) to first boot data |

Other time limits:

| Item | Value | Source |
|---|---|---|
| Power-up wait before first command | longest of 1 ms, 74 clocks, supply ramp-up, (boot operation period) | [V §10.1] |
| Supply ramp-up | <= 35 ms (3.3 V), 25 ms (1.8 V), 20 ms (1.2 V) | [V T198] |
| RST_n pulse width / RST_n high to command / RST_n high interval | >= 1 us / >= 200 us (plus 74 clocks before CMD1 or CMD0 0xFFFFFFFA) / >= 1 us | [V T73] |
| Device ready after first CMD1 | <= 1 s (no boot operation executed). First power-up after partitioning: INI_TIMEOUT_AP x 100 ms; after disabling 512 B emulation: INI_TIMEOUT_EMU x 100 ms | [V §10.1, §10.1.2, T113, T173] |
| Internal init after power-on when RST_n cannot be seen yet | <= 1 s | [V §6.3.1] |
| Clocks after a transaction before the clock may stop | 8 | [V §6.7] |
| Read data timeout | 10 x (TAAC + NSAC x 100 clocks) | [V §6.8.2, T71] |
| Write / program busy timeout | 10 x read access time x 2^R2W_FACTOR per block | [V §6.8.2, T89] |
| CMD6 busy | GENERIC_CMD6_TIME x 10 ms unless a specific one applies | [V T109] |
| Partition switch (CMD6 on PARTITION_ACCESS) | PARTITION_SWITCH_TIME x 10 ms | [V §6.8.2, T134] |
| Erase (ERASE_GROUP_DEF = 1) | 300 ms x ERASE_TIMEOUT_MULT x number of erase groups | [V T124] |
| Erase (legacy groups) | about number of erase blocks x block write delay | [V §6.8.2] |
| Trim / discard | 300 ms x TRIM_MULT x number of erase groups touched | [V T115] |
| Secure erase / secure trim | 300 ms x ERASE_TIMEOUT_MULT x SEC_ERASE_MULT (or SEC_TRIM_MULT) per group | [V T117, T118] |
| Sleep / awake (CMD5) | 100 ns x 2^S_A_TIMEOUT (max 838.86 ms) | [V T129] |
| POWER_OFF_SHORT / POWER_OFF_LONG / SLEEP_NOTIFICATION | generic CMD6 time / POWER_OFF_LONG_TIME x 10 ms / 10 us x 2^SLEEP_NOTIFICATION_TIME | [V T183, T110, T130] |
| Cache flush, cache off, BKOPS_START, SANITIZE_START | no defined maximum | [V §6.6.31, T109] |
| HPI: CMD12/13 end bit to DAT0 release | OUT_OF_INTERRUPT_TIME x 10 ms | [V T135] |
| 40 consecutive CMD21 tuning blocks | <= 150 ms | [V §6.6.5.1] |
| Force erase (CMD42) | 3 minutes | [V §6.8.2] |

Practical values used by open-source hosts (all re-read as source lines in the verification
pass): Linux polls CMD1 with a period constant of 4 ms and a time limit of 1 s (how its
polling helper spaces successive polls was not examined); its generic CMD6 timeout is 500 ms for
devices with EXT_CSD_REV < 6 and 10 ms x EXT_CSD[248] for REV >= 6 with NO special case for
the value 0 (corrected: the original note said "500 ms when GENERIC_CMD6_TIME is 0"); the
partition switch time is 10 ms x EXT_CSD[199], replaced by the generic time when 0 and raised
to at least 300 ms; 30 s for cache flush; max(generic time, 1.6 s) for cache enable; 120 s
BKOPS; 240 s sanitize; POWER_OFF_SHORT uses the generic time and POWER_OFF_LONG uses
10 ms x EXT_CSD[247]; CMD0 is followed by a 1 ms delay. [V-sec S4, S5] Zephyr retries CMD1
with `sd_delay(10)` between tries (`sd_delay` takes milliseconds [V-sec S8]) up to a
build-time retry count, always with the same argument. [V-sec S2]
Recommendation [A]: no TAAC/NSAC arithmetic in BL0/BL1; use fixed generous software timeouts
(response: controller's 64-clock timeout; read block: 1 s; write busy: 5 s; CMD6: value from
EXT_CSD with a floor of 500 ms, or a fixed 2.6 s = 255 x 10 ms + margin when EXT_CSD was not read).
Calibration against the real part of S9 (verification pass) [A from V-ds values]: TAAC 40 ms,
NSAC 1, R2W_FACTOR 2 give a formal read limit of 10 x 40 ms = 0.4 s (+ 1000 clocks) per block
and a formal program limit of 10 x 160 ms = 1.6 s per written block. The fixed 1 s read limit
is fine; the fixed 5 s write-busy limit is shorter than the formal limit once more than three
blocks are written in one command, so scale the write-busy limit with the block count (or use
a much larger fixed value for multi-block writes). A zero in EXT_CSD[248] or [199] means "not
defined": apply the floor instead of a zero timeout.

---

## 4. Bit fields

### 4.1 Device status (R1 payload, 32 bit) [V §6.13 T68]

Type E = error bit, cleared once it has been reported in a response; type S = live status.
Detection R = reported in the response to the offending command (command not executed, no
state change); X = detected during execution, reported in the response to a later command
(CMD12 or CMD13).

| Bit | Name | Type | Det | Meaning |
|---|---|---|---|---|
| 31 | ADDRESS_OUT_OF_RANGE | E | R, X | address argument out of range; or a multi-block transfer ran past the end |
| 30 | ADDRESS_MISALIGN | E | R, X | first block or a later block not aligned to physical blocks |
| 29 | BLOCK_LEN_ERROR | E | R | CMD16 length too large, or current block length illegal for this command |
| 28 | ERASE_SEQ_ERROR | E | R | CMD35/36/38 out of sequence |
| 27 | ERASE_PARAM | E | X | invalid erase group selection |
| 26 | WP_VIOLATION | E | X | attempt to program a write-protected block |
| 25 | DEVICE_IS_LOCKED | S | R | device locked by password |
| 24 | LOCK_UNLOCK_FAILED | E | X | |
| 23 | COM_CRC_ERROR | E | R | CRC of the *previous* command failed |
| 22 | ILLEGAL_COMMAND | E | R | *previous* command illegal in that state |
| 21 | DEVICE_ECC_FAILED | E | X | internal ECC could not correct the data |
| 20 | CC_ERROR | E | R | internal controller error not related to the host command |
| 19 | ERROR | E | X | generic error during execution (read/write failure, flush error, misaligned reliable write) |
| 18, 17 | obsolete | | | ignore |
| 16 | CID/CSD_OVERWRITE | E | X | |
| 15 | WP_ERASE_SKIP | E | X | erase skipped protected blocks |
| 14 | reserved | | | 0 |
| 13 | ERASE_RESET | E | R | erase sequence aborted by a non-erase command |
| 12:9 | CURRENT_STATE | S | R | 0 idle, 1 ready, 2 ident, 3 stby, 4 tran, 5 data, 6 rcv, 7 prg, 8 dis, 9 btst, 10 slp |
| 8 | READY_FOR_DATA | S | R | buffer-empty signalling (1 = can accept data) |
| 7 | SWITCH_ERROR | E | X | the last CMD6 did not take effect |
| 6 | EXCEPTION_EVENT | S | R | some enabled bit in EXCEPTION_EVENTS_STATUS is set (e.g. urgent BKOPS) |
| 5 | APP_CMD | S | R | |
| 4 | reserved | | | |
| 3:2 | application specific | | | |
| 1:0 | manufacturer test | | | |

Masks [A, computed from the table]: all E bits = 0xFDF9A080; "hard" errors excluding
WP_ERASE_SKIP/ERASE_RESET = 0xFDF90080; state = (status >> 9) & 0xF; ready = status & 0x100.

### 4.2 Command arguments

CMD0 [V T49, §6.4.1]: 0x00000000 idle; 0xF0F0F0F0 pre-idle; 0xFFFFFFFA boot initiation.
Any other value is treated as a plain reset to idle (in every state except ina).

CMD6 SWITCH [V T49, T6]:

| Bits | Field | Values |
|---|---|---|
| 31:26 | 0 | |
| 25:24 | Access | 0 = command set (index/value ignored), 1 = set bits (OR value into the byte), 2 = clear bits (AND NOT value), 3 = write byte |
| 23:16 | Index | 0-191 valid; 192-255 -> no change + SWITCH_ERROR |
| 15:8 | Value | |
| 7:3 | 0 | |
| 2:0 | Cmd Set | used only with access 0; ignored for accesses 1-3 (§6.6.1). The examples of S1 send 0; Linux puts 1 here in every CMD6 (argument = 3 << 24, index << 16, value << 8, plus 1) [V-sec S4, S7], so a device model must ignore these bits for accesses 1-3 |

Worked constants: HS_TIMING = 1 -> 0x03B90100 [V A.6.2]; 4-bit bus -> 0x03B70100, 8-bit bus ->
0x03B70200 [V A.6.3]. Computed the same way [A]: ERASE_GROUP_DEF = 1 -> 0x03AF0100;
PARTITION_CONFIG write byte v -> 0x03B30000 | (v << 8); clear PARTITION_ACCESS bits ->
0x02B30700; set access boot 1 / boot 2 after clearing -> 0x01B30100 / 0x01B30200;
BOOT_BUS_CONDITIONS write v -> 0x03B10000 | (v << 8); RST_n_FUNCTION = 1 -> 0x03A20100;
BOOT_WP write v -> 0x03AD0000 | (v << 8); FLUSH_CACHE -> 0x03200100; CACHE_CTRL on/off ->
0x03210100 / 0x03210000; POWER_OFF_NOTIFICATION = 1 -> 0x03220100; POWER_CLASS = n ->
0x03BB0000 | (n << 8).

CMD23 SET_BLOCK_COUNT [V T52]: bit 31 reliable write request; bit 30 = 0 (1 = packed command);
bit 29 tag request; bits 28:25 context ID; bit 24 forced programming (bypass cache; ignored
when bit 31 is set or cache is off); bits 23:16 = 0; bits 15:0 number of blocks (0 = the
following transfer is open-ended). Must immediately precede CMD18/CMD25. [V §6.6.7.1, §6.6.8.1, §6.6.32]

CMD38 ERASE [V T11, T12, T54]:

| Argument | Operation | Needs |
|---|---|---|
| 0x00000000 | erase the erase groups selected by CMD35/36 | - |
| 0x00000001 | trim the write blocks selected by CMD35/36 | SEC_GB_CL_EN (EXT_CSD[231] bit 4) |
| 0x00000003 | discard the write blocks selected by CMD35/36 | - |
| 0x80000000 | secure erase | SECURE_ER_EN (bit 0) |
| 0x80000001 | secure trim step 1 (mark) | bits 4 and 0 |
| 0x80008000 | secure trim step 2 (purge marked blocks; CMD35/36 values ignored) | bits 4 and 0 |

CMD35/CMD36 arguments: first and last address (inclusive) in the device's address unit. For
erase they are rounded down to erase-group boundaries; for trim/discard they are write-block
(sector) addresses. [V §6.6.9, §6.6.10, §6.6.12]

CMD5 [V T49, §6.6.21]: [31:16] RCA, bit 15 = 1 sleep / 0 awake.
CMD12 / CMD13 [V T49]: bit 0 = HPI request; RCA in CMD12 is only meaningful with HPI.
CMD13 bit 15 (SQS) must be 0 unless command queuing is used.

### 4.3 Boot related EXT_CSD bytes

PARTITION_CONFIG [179] [V T147]:

| Bits | Field | Type | Values |
|---|---|---|---|
| 7 | reserved | | |
| 6 | BOOT_ACK | R/W/E (nonvolatile) | 0 = no acknowledge (default), 1 = send acknowledge in boot mode |
| 5:3 | BOOT_PARTITION_ENABLE | R/W/E (nonvolatile) | 0 = device not boot enabled (default), 1 = boot partition 1, 2 = boot partition 2, 7 = user area, 3-6 reserved |
| 2:0 | PARTITION_ACCESS | R/W/E_P (volatile) | 0 = user area (default), 1 = boot 1, 2 = boot 2, 3 = RPMB, 4-7 = general purpose 1-4 |

Useful values [A]: 0x48 = ack + boot from boot 1; 0x50 = ack + boot 2; 0x78 = ack + user area;
0x08 / 0x10 = same without ack.

BOOT_BUS_CONDITIONS [177] (nonvolatile) [V T149]:

| Bits | Field | Values |
|---|---|---|
| 7:5 | reserved | |
| 4:3 | BOOT_MODE | 0 = SDR + legacy timing (default), 1 = SDR + High Speed timing (needs BOOT_INFO bit 2), 2 = DDR (needs BOOT_INFO bit 1), 3 reserved |
| 2 | RESET_BOOT_BUS_CONDITIONS | 0 = return to 1-bit SDR legacy after boot (default), 1 = keep boot width/timing after boot |
| 1:0 | BOOT_BUS_WIDTH | 0 = 1-bit SDR (4-bit if DDR) (default), 1 = 4-bit, 2 = 8-bit, 3 reserved |

If no boot operation is executed the device always starts 1-bit/SDR/legacy. With bit 2 = 1
the retain behaviour has special cases around CMD0 (T150, F23); keep it 0. [V §6.3.6, §7.4.71]

BOOT_CONFIG_PROT [178] [V T148]: bit 0 PWR_BOOT_CONFIG_PROT (locks BOOT_PARTITION_ENABLE,
BOOT_ACK and BOOT_BUS_CONDITIONS until power cycle / hardware reset; not cleared by CMD0);
bit 4 PERM_BOOT_CONFIG_PROT (locks them forever, irreversible).

BOOT_WP [173] [V T153, §6.3.7, A.11]; writable once per power cycle (bits 4 and 2 once ever):

| Bit | Name | Type | Meaning |
|---|---|---|---|
| 7 | B_SEC_WP_SEL | R/W/C_P | 0 = bits 2 and 0 apply to both boot partitions; 1 = each applies only to the partition chosen by bit 3 / bit 1 |
| 6 | B_PWR_WP_DIS | R/W/C_P | 1 = forbid power-on protection for this power cycle |
| 5 | reserved | | |
| 4 | B_PERM_WP_DIS | R/W (OTP) | 1 = permanently forbid permanent protection (recommended when not wanted) |
| 3 | B_PERM_WP_SEC_SEL | R/W/C_P | which partition bit 2 applies to (0 = boot 1, 1 = boot 2) when bit 7 = 1 |
| 2 | B_PERM_WP_EN | R/W (OTP) | 1 = boot area permanently write protected (irreversible) |
| 1 | B_PWR_WP_SEC_SEL | R/W/C_P | which partition bit 0 applies to when bit 7 = 1 |
| 0 | B_PWR_WP_EN | R/W/C_P | 1 = boot area write protected until next power cycle or hardware reset |

Values [A]: 0x01 = protect both boot partitions until power cycle; 0x81 = only boot 1;
0x83 = only boot 2; add 0x10 to forbid permanent protection for good (0x11, 0x91, 0x93).
If one area is already permanently protected, bit 3 must repeat the earlier selection or
both areas become permanently protected. [V A.11]
Caution: §6.3.7 says the *first* write to this register permanently fixes the two one-time
bits (4 and 2) and tells the host to follow the flow chart F24 for that first write: no
permanent protection wanted -> write bit 4 = 1 and bit 2 = 0; permanent protection of boot 1 /
boot 2 / both -> values of the form 10x001xxb / 10x011xxb / 00x0x1xxb, then power cycle. [V §6.3.7, F24]
Whether a first write that leaves both bits 0 really freezes them at 0 is not clear from the
text (UNKNOWN); the safe policy is to decide the permanent-protection question in the very first
BOOT_WP write a device ever receives.
Hints only, found in the verification pass [A]: T153 describes bit 4 = 0 as the state in
which the host may still set B_PERM_WP_EN, and F24 makes the "no permanent protection" decision by
writing bit 4 = 1, which would be pointless if a first write of zeros already froze both bits.
Linux defines only the bit masks (bit 6, 4, 2, 0) [V-sec S7]; its write policy was not examined.
Further rules [V T153 text]: one write that sets both the enable and the disable bit of the
same protection type (bits 2 + 4, or bits 0 + 6) has no effect; when permanent and power-on
protection hit the same partition, permanent wins; once bit 7 selected per-partition
protection this cannot be reverted within the power cycle.
Worked example [V A.11]: boot area 2 was permanently protected earlier, so after a power cycle
the register reads 0x04 (bits 7 and 3 are R/W/C_P and read 0 again). To add power-on protection
of boot area 1 the host must write 1000 1101b = 0x8D (bits 7, 3, 2, 0); A.11 warns that unless
bits 7 and 3 are both set in that write, both boot areas end up permanently protected by
accident. What a write with bit 2 = 0 (e.g. 0x81) does in that situation is not
described. So treat the values 0x81 / 0x83 above as safe only while BOOT_WP reads back with
bit 2 = 0 [A]: always read EXT_CSD[173] and [174] first.

RST_n_FUNCTION [162] [V T160]: 0 = RST_n ignored (factory default), 1 = RST_n permanently
enabled, 2 = permanently disabled; can be written once. Writing 1 does not itself reset the
device.

### 4.4 Other fields in use

- HS_TIMING [185], BUS_WIDTH [183], DEVICE_TYPE [196]: see §3.7. HS_TIMING must be 1 before
  a DDR bus width (5/6) is written. [V T145 note] Invalid value -> byte unchanged + SWITCH_ERROR. [V §6.6.2.1, §6.6.6]
- POWER_OFF_NOTIFICATION [34] [V §6.6.36, T183]: once changed from 0 it cannot be written
  back to 0 (SWITCH_ERROR). While it is 1 the host promises to notify (write 2 or 3 and wait
  for busy to end) before removing power. Any command after writing 2/3/4 puts it back to 1.
- CACHE_CTRL [33] / FLUSH_CACHE [32] [V §6.6.31, T184, T185]: see §5.13.
- ERASE_GROUP_DEF [175]: volatile; must be set after every power-up before read/write/erase/
  write-protect commands if the device has configured partitions; the host must use the same
  value in every power cycle. [V §6.2.5, §6.6.15]
  Interoperability note (verification pass) [V-sec S5]: Linux writes ERASE_GROUP_DEF = 1 on
  every initialisation of a device with EXT_CSD_REV >= 3, before any partition switch or
  erase. A device that is also written under Linux and has write-protect groups, general
  purpose partitions or an enhanced area should therefore get the same setting from this
  driver; for plain read/write of an unpartitioned device the bit does not change addressing.
  The last half-sentence is [A].
- USER_WP [171] [V T154]: bit 0 US_PWR_WP_EN, bit 2 US_PERM_WP_EN (CMD28 then protects
  permanently), bit 3 US_PWR_WP_DIS, bit 4 US_PERM_WP_DIS, bit 6 CD_PERM_WP_DIS, bit 7 PERM_PSWD_DIS.
- BKOPS: BKOPS_STATUS [246] level 2 or 3 sets URGENT_BKOPS and thus R1 bit 6. [V §6.6.25]

### 4.5 One-time-programmable (irreversible) fields - never write from generic code

Added in the verification pass; collected from the cell types of T93 / T78 and the field
descriptions [V]. Cell type "R/W" means "one time programmable and readable". A CMD6 helper
of a small driver should refuse these indexes unless a provisioning tool asks explicitly.

| EXT_CSD index | Field / bits | Effect of the one write |
|---|---|---|
| 178 | BOOT_CONFIG_PROT bit 4 (PERM_BOOT_CONFIG_PROT) | boot configuration (BOOT_ACK, BOOT_PARTITION_ENABLE, byte 177) frozen forever |
| 173 | BOOT_WP bit 4 (B_PERM_WP_DIS), bit 2 (B_PERM_WP_EN) | permanent boot-area write protection forbidden / applied forever (see §4.3) |
| 171 | USER_WP bit 7 (PERM_PSWD_DIS), bit 6 (CD_PERM_WP_DIS), bit 4 (US_PERM_WP_DIS) | password features / CSD permanent WP / per-group permanent WP disabled forever |
| 169 | FW_CONFIG bit 0 | firmware update disabled permanently |
| 167 | WR_REL_SET (whole byte, one write) | write reliability per partition; only during partitioning |
| 163 | BKOPS_EN bit 0 (MANUAL_EN) | one-time; bit 1 (AUTO_EN) is R/W/E and can be changed freely |
| 162 | RST_n_FUNCTION | RST_n permanently enabled (1) or permanently disabled (2) |
| 156, 155, 154:143, 142:140, 139:136, 53:52 | partitioning: PARTITIONS_ATTRIBUTE, PARTITION_SETTING_COMPLETED, GP_SIZE_MULT, ENH_SIZE_MULT, ENH_START_ADDR, EXT_PARTITIONS_ATTRIBUTE | general purpose partitions / enhanced area defined once per device life; takes effect after the next power cycle and destroys stored data |
| 134 | SEC_BAD_BLK_MGMNT | one-time |
| 62 | USE_NATIVE_SECTOR | 512 B emulation off forever; user area content undefined afterwards |
| 17 | PRODUCT_STATE_AWARENESS_ENABLEMENT bit 4 | can be set to 1 a single time (T190 note 2) |
| 16 | SECURE_REMOVAL_TYPE bits 5:4 | settable once, meant for system integration (§7.4.120) |
| 31 | BARRIER_CTRL | printed as R/W in T93 (probably an editorial slip, see §1); do not touch |

CSD via CMD27: PERM_WRITE_PROTECT [13] (whole device read-only forever), COPY [14],
FILE_FORMAT_GRP [15], FILE_FORMAT [11:10] are R/W (one-time). CMD26 programs the CID once.
Not one-time but nonvolatile (survive power cycles; rewritable): PARTITION_CONFIG bits 6:3,
BOOT_BUS_CONDITIONS, BKOPS_EN bit 1, PRODUCTION_STATE_AWARENESS [133], PERIODIC_WAKEUP [131]
(cell type R/W/E).

---

## 5. Programming sequences

All sequences assume one device, host-chosen RCA (any non-zero value; default register value
is 1, the application note suggests a value > 1 [V A.6.1]). `addr(lba)` = lba for sector-mode
devices, lba x 512 for byte-mode devices.

### 5.1 Power-up and reset

1. Supplies stable (VCC and VCCQ may ramp in any order). CMD and DAT lines pulled up. [V §10.1.2]
2. Start CLK at <= 400 kHz; wait the longest of 1 ms, 74 clocks and the supply ramp time. [V §10.1]
3. The device is in pre-idle. If BOOT_PARTITION_ENABLE = 0 (or boot unsupported) it goes
   straight to idle and ignores everything except CMD1. If it is boot enabled it sits in
   pre-boot waiting for a boot initiation; CMD1 received there also starts normal
   identification; anything else sends it to idle. [V §10.1, §6.3.3]
4. Resets: CMD0 arg 0 (-> idle), CMD0 arg 0xF0F0F0F0 (-> pre-idle, same state path as
   power-up, but R/W/C_P bits such as power-on write protection are NOT cleared by any CMD0),
   RST_n pulse (only if RST_n_FUNCTION = 1; -> pre-idle; also clears power-on write
   protection), power cycle (VCC or VCCQ < 0.5 V for > 1 ms). No CMD0 is accepted in the
   inactive state, and F27 draws the RST_n path "from all states except (ina)": only a power
   cycle leaves ina. [V §6.3.1, §6.4.1, §10.1.3, T60, F27, §7.4 cell types]
   All of them: RCA = 0x0001, 1-bit bus, legacy timing, PARTITION_ACCESS = 0, cache off,
   every R/W/E_P and W/E_P byte back to default; any running program/erase is aborted and may
   leave the addressed data undefined (unless it was a reliable write). [V §6.6, §7.4 cell types]
5. Warm start hint [A]: a boot stage that does not know the device state (SoC reset without
   eMMC reset) should begin with CMD0 0xF0F0F0F0 followed by >= 74 clocks if it wants boot
   mode, or CMD0 0x00000000 if it goes straight to CMD1.
   Basis for sending that CMD0 at <= 400 kHz whatever speed mode an earlier stage left behind
   [A, built on V facts]: CMD0 is legal in every state except ina, including slp and prg
   (T60); the device's command input timing in HS200/HS400 only has minimum set-up/hold times
   (1.4 ns / 0.8 ns, T212; §10.10.1 says HS400 uses the HS200 CMD input timing) and no minimum
   clock frequency (T211), and CMD0 has no response. S1 has no sentence that states this as a
   recovery rule, and a device in ina is not recovered.
   Caveat [V §6.3.3, §6.3.4]: a device whose boot initiation failed (CMD low for < 74 clocks,
   or another command received in pre-boot) stays locked out of boot mode; the text names
   only a power cycle or a hardware reset as the way out. Whether CMD0 0xF0F0F0F0 also lifts
   that lock-out is not stated (F22
   draws CMD0 0xF0F0F0F0 -> pre-idle from every state except ina, which suggests it does):
   UNKNOWN, so always keep the command-path fallback.

### 5.2 Identification (clock <= 400 kHz, CMD open-drain)

| Step | Command | Check |
|---|---|---|
| 1 | CMD0, arg 0x00000000 | no response; then >= 8 clocks |
| 2 | CMD1, arg 0x40FF8080, repeat | R3 (ignore CRC/index). Bit 31 = 0: wait a few ms and repeat with the same argument; limit 1 s after the first CMD1 (longer for the first start after partitioning). Bit 31 = 1: ready; sector mode if bits 30:29 = 10b. No response: no device, or it went inactive |
| 3 | CMD2, arg 0 | R2 = CID |
| 4 | CMD3, arg RCA << 16 | R1; device now in stby, bus push-pull |
| 5 | CMD9, arg RCA << 16 | R2 = CSD. SPEC_VERS must be >= 4. Only now may the clock rise to TRAN_SPEED (<= 26 MHz) |
| 6 | CMD7, arg RCA << 16 | R1 (shows stby; device is now in tran) |
| 7 | CMD8, arg 0, read 512 bytes | EXT_CSD; needs the data path, 1-bit |
| 8 | CMD13, arg RCA << 16 | optional: state must be 4 (tran), no error bits |

Source: [V §6.4, §6.6, A.6.1, A.6.2, T60]. In a single-device system one CMD2/CMD3 round is
enough. [V A.3] Zephyr and Linux follow the same order; Linux sends CMD0 first, Zephyr's
`mmc.c` starts at CMD1. [V-sec S2, S5]
Details added in the verification pass: CMD3 itself is still sent and answered with open-drain
timing (its response comes after N_CR, not N_ID); the device switches its CMD driver to
push-pull on entering stby, and Linux switches the host to push-pull right after CMD3
[V §6.15.1, §6.4.4; V-sec S5]. If CMD2 gets no response within N_ID + 1 clocks there is no
device in the ready state [V §6.15.1]. RCA value: Linux assigns 1 (the register default), Zephyr
a build-time constant; S1's annex suggests a value greater than 1 [V-sec S5, S2; V A.6.1].
Exact order re-read from the sources [V-sec]: Linux = CMD0, CMD1, CMD2, CMD3, CMD9, CMD7,
CMD8; Zephyr = CMD1, CMD2, CMD3, CMD9, clock up from TRAN_SPEED, CMD7, CMD6 bus width, CMD8,
timing, cache enable. Zephyr refuses a CSD_STRUCTURE below 2.

After step 7 decide:
- capacity = SEC_COUNT x 512 if sector mode, else from CSD;
- refuse or special-case DATA_SECTOR_SIZE = 1 (§2.3);
- remember PARTITION_CONFIG (needed for read-modify-write), GENERIC_CMD6_TIME,
  PARTITION_SWITCH_TIME, BOOT_SIZE_MULT, DEVICE_TYPE.

Minimal ROM variant [A]: steps 1-4, 6, then CMD17 reads. CMD9 and CMD8 can be skipped if the
ROM takes sector/byte mode from the CMD1 response, keeps block length 512 and uses a fixed
safe clock; the letter of §6.6 wants the CSD read before leaving f_OD, so sending CMD9 and
ignoring most of it is the conservative choice.
If the ROM does skip CMD9, a fixed clock of at most 20 MHz stays inside TRAN_SPEED of every
device that can pass the SPEC_VERS >= 4 test: S1 fixes TRAN_SPEED at 20 MHz for v4.0-v4.2 and
at 26 MHz for v4.3 (the text names only "v4.3"; the 5.1 part of S9 also reports 0x32 = 26 MHz
[V-ds]) [A from V §7.3.5]. Remember that CMD9 is legal only in stby, i.e.
before CMD7 [V T60]; after CMD7 the CSD can no longer be read without deselecting.

### 5.3 CMD6 SWITCH procedure (one EXT_CSD byte)

1. Device must be in tran. Send CMD6 (R1b). Its R1 shows the state before the switch and
   cannot yet show the result (SWITCH_ERROR is an execution-mode error). [V T60, §6.13]
2. Wait for busy to end (DAT0 high). The device may or may not go busy. Time limit per §3.8. [V §6.6.1]
3. Send CMD13 and check: SWITCH_ERROR (bit 7) = 0, no other error bit, CURRENT_STATE = tran.
   SWITCH_ERROR means the byte was left unchanged. [V §6.6.1, T68]
4. If the controller cannot sense DAT0: poll CMD13 until READY_FOR_DATA (bit 8) = 1 AND
   CURRENT_STATE = 4 (tran), or simply wait the full timeout. This exact two-part predicate
   is what Linux uses (`mmc_ready_for_data`; its comment explains that the status bits are not
   reliable on every device, hence both checks; a CMD13 CRC error can optionally be counted as
   "still busy") and
   what Zephyr uses (`sdmmc_wait_ready`: first the host's DAT0 busy check, then CMD13 with the
   same two conditions, polled every 125 us) [V-sec S4, S7, S8]. S1 itself only says that busy
   is tied to the prg state and that READY_FOR_DATA mirrors the buffer-empty signalling
   [V §6.15.3, T68]. The original note said "state no longer prg and READY_FOR_DATA" from
   memory; that weaker form is what U-Boot's general busy poll uses, while U-Boot's CMD6 path
   also waits for tran [V-sec S10]. Use the stricter form (state = tran): it is correct for
   every command that ends in tran, and CMD6, writes and erases all do.
   When the host has neither a DAT0 busy check nor CMD13 polling enabled, Linux just sleeps
   for the whole timeout; U-Boot does the same when DAT0 sensing is unavailable and status
   polling is switched off. [V-sec S4, S10]
   More U-Boot behaviour for comparison [V-sec S10]: CMD1 is first sent with argument 0 (a
   query, as in the flow chart A.92), then with "sector mode + common voltage bits" for up to
   1 s; RCA = 1; CMD0 is preceded by 1 ms and followed by 2 ms of delay; default CMD6 timeout
   500 ms, else 10 ms x EXT_CSD[248], and 10 ms x EXT_CSD[199] for a PARTITION_CONFIG write;
   a partition switch is retried up to three times; boot and RPMB sizes are computed as the
   multiplier shifted left by 17 (x 128 KB).

Special case HS_TIMING: while the device changes its timing, a CMD13 may be answered with a
CRC error; do not use CMD13 to poll for the end of busy here. Wait for DAT0 (or the full
timeout), switch the host clock/timing, then send CMD13 with the new timing. [V §6.6.2 note, §6.6.2.2 step 4]
The CMD6 R1b response itself may also carry SWITCH_ERROR in some situations described by the
standard (§6.2.4 wording); check bit 7 in both responses. [A]

### 5.4 Speed and bus width (after §5.2)

High Speed [V §6.6.2.1, A.6.2]:
1. Need CSD SPEC_VERS >= 4 (CMD6 and EXT_CSD exist) and DEVICE_TYPE bit 0 or bit 1.
2. CMD6 HS_TIMING = 1 (0x03B90100), wait busy.
3. Host: enable its high-speed sampling/timing, clock <= 52 MHz (bit 1) or <= 26 MHz (only bit 0).
4. CMD13 check.

Bus width [V §6.6.6, A.6.3, T145]:
1. (Optional) bus test §5.5.
2. (Optional) if PWR_CL_ff_vvv for the wanted width/frequency/voltage is non-zero, write that
   class to POWER_CLASS first. [V §6.6.3, A.6.3]
3. CMD6 BUS_WIDTH = 1 (4-bit) or 2 (8-bit), wait busy.
4. Host: switch its own data width.
5. CMD13 check, then verify the data lines: read EXT_CSD again in the new width and compare
   with the copy read in 1-bit mode (BUS_WIDTH is write-only and cannot be read back).
   [A; Linux does exactly this when the host has no bus-test capability, V-sec S5]

Order used by Zephyr: bus width first (before reading EXT_CSD), then timing. Linux: timing
first, then bus width (8 -> 4 -> 1 fallback), then power class. [V-sec S2, S5] Either works for SDR.

HS200 (not recommended here; for reference) [V §6.6.2.2]: VCCQ 1.8/1.2 V; device unlocked;
DEVICE_TYPE bit 4/5; set bus width 4/8; CMD6 HS_TIMING = 2 (| driver strength << 4); wait
busy; CMD13 sent with HS200 timing must show tran and no error; only then raise the clock
(<= 200 MHz); tune with CMD21 (§5.16). (Order corrected in the verification pass: S1 step 4
does the CMD13 check before step 5 raises the frequency. The bus width switch may be done at
any point before tuning, F28 note 2.)
HS400 [V §6.6.2.3]: reach HS200 and tune at the target frequency; HS_TIMING = 1 and clock
<= 52 MHz; BUS_WIDTH = 6 (8-bit DDR); HS_TIMING = 3; clock <= 200 MHz. With enhanced strobe
(EXT_CSD[184] = 1) no tuning: HS_TIMING = 1, BUS_WIDTH = 0x86, HS_TIMING = 3.
DDR52 [V §6.6.23]: HS_TIMING = 1, then BUS_WIDTH = 5 or 6; block length fixed at 512.

### 5.5 Bus test (optional, SDR only) [V §6.6.4, T7-T10, A.6.3, §6.15.4]

1. CMD19 (tran -> btst), then send one data block on all lines used: 8-bit: bytes
   0x55, 0xAA, 0, 0, 0, 0, 0, 0; 4-bit: 0x5A, 0, 0, 0; 1-bit: 0x80. CRC16 optional, ignored by the device.
2. CMD14 (btst -> tran), read 8 / 4 / 1 bytes. The device returns the first two bits of every
   line inverted: expect 0xAA, 0x55 (8-bit), 0xA5 (4-bit), 0x40 in the top two bits (1-bit).
   XOR of sent and received must be all ones in the tested bits (mask 0xFFFF / 0xFF / 0xC0).
3. No response to CMD19 = function not supported (check with CMD13).
The device always answers on all eight lines and may omit CRC16, so many host controllers flag
a data CRC error on CMD14; this is why the EXT_CSD compare of §5.4 is the usual substitute. [A]
Verification notes: the 1-bit pattern is the single byte 0x80 in A.6.3, but §6.6.4 says the
pattern is at least two bytes long and T8 draws 12 bits on DAT0, so send 0x80 0x00 to satisfy
both [V]. Linux uses exactly the 8-byte and 4-byte patterns above, tests only 4- and 8-bit
widths (returns success without a test for 1-bit), compares only the first 2 bytes (8-bit) or
1 byte (4-bit) with "sent XOR received == 0xFF", and ignores the result of CMD19 itself
[V-sec S4].

### 5.6 Read [V §6.6.7, §6.15.2, T50]

- Single block: CMD17 (addr) -> R1 -> one 512-byte block + CRC16 -> device back in tran.
- Multi-block, pre-defined count (preferred): CMD23 (count) -> R1; CMD18 (addr) -> R1 ->
  count blocks -> device returns to tran by itself. Do NOT send CMD12 afterwards: in tran it is
  an illegal command (no response, ILLEGAL_COMMAND latched). Send CMD12 only if the transfer
  failed midway.
- Multi-block, open-ended: CMD18 (addr) -> blocks until CMD12 (R1); the device may already
  have fetched past the last block, so ADDRESS_OUT_OF_RANGE in the CMD12 response after reading
  the last sectors of the partition must be ignored. [V §6.8.3]
- Errors at command time (R mode): ADDRESS_OUT_OF_RANGE, BLOCK_LEN_ERROR, ADDRESS_MISALIGN
  in the R1 of CMD17/18; no data follows, state stays tran.
- Error during a multi-block read: the device stops sending and stays in data state; host
  sends CMD12 and finds the error in its response.
- CMD16 is not needed (512 is the default and the only legal data block length on > 2 GB devices).

### 5.7 Write [V §6.6.8, §6.15.3, T52]

- Single block: CMD24 (addr) -> R1 -> host sends block + CRC16 (>= N_WR = 2 clocks after the
  response) -> CRC status on DAT0 -> busy (DAT0 low) until programmed -> tran.
- Multi-block pre-defined: CMD23 (count) + CMD25 (addr); after the last block the device goes
  rcv -> prg -> tran by itself; no CMD12 (same illegal-command remark as for read).
- Multi-block open-ended: CMD25, blocks, CMD12 (R1b) -> prg -> tran. Do not let CMD12 cut
  the CRC status of the last block, otherwise that block is not programmed. [V §6.15.3 F49/F50, §6.15.8.3]
- Between blocks DAT0 low means "buffer full"; after the last block it means "programming".
- After busy ends send CMD13 and check the error bits (WP_VIOLATION, ERROR, DEVICE_ECC_FAILED,
  ADDRESS_OUT_OF_RANGE ...): execution errors are only visible there or in the CMD12 response. [V §6.13]
- Negative CRC status (101b): block discarded, following blocks ignored; host must CMD12 and retry.
- If a pre-defined multi-block write is aborted, the remaining blocks are undefined;
  CORRECTLY_PRG_SECTORS_NUM (EXT_CSD[245:242]) tells how many sectors made it. [V §6.6.8.1, §7.4.34]
- Writes are completed in the order received. [V §6.6.8]
- The clock must keep running (or be restarted) for the device to release busy. [V §6.7]

Reliable write [V §6.6.8.1]: CMD23 with bit 31 set + CMD25. Guarantees per sector: after a
power loss each 512-byte sector (4 KB on native-4K devices) holds either the old or the new
content, never garbage; across sectors any mix of old/new is possible. Block size is forced
to 512; must be sector aligned (else ERROR bit 19); no size limit; bypasses the cache.

### 5.8 Erase, trim, discard [V §6.6.9, §6.6.10, §6.6.12]

1. CMD35 (first address), 2. CMD36 (last address), 3. CMD38 (argument per §4.2), R1b + busy.
- Any other command between them except CMD13 aborts the sequence (ERASE_RESET);
  wrong order -> ERASE_SEQ_ERROR; bad address -> ADDRESS_OUT_OF_RANGE.
- Erase works on whole erase groups (512 KB x HC_ERASE_GRP_SIZE when ERASE_GROUP_DEF = 1,
  else the CSD formula); trim and discard work on sectors.
- After erase/trim the range reads as ERASED_MEM_CONT (all 0 or all 1). After discard the
  content is undefined (old data may still be returned).
- Protected blocks are skipped (WP_ERASE_SKIP).
- Trim needs SEC_GB_CL_EN; discard exists since v4.5. Linux prefers discard, then trim, then erase. [V-sec S5]
- A reset or power loss during erase/trim leaves the range undefined.
A tiny driver can omit this entirely: plain overwrite is always allowed. [A]

### 5.9 Partition access [V §6.2.5, §6.3.5]

1. new = (saved PARTITION_CONFIG & 0xF8) | n; CMD6 write byte index 179 (§5.3) with the
   PARTITION_SWITCH_TIME limit.
2. Use CMD17/18/24/25 with addresses starting at 0 of that partition. Running past the end
   gives ADDRESS_OUT_OF_RANGE (the part inside the partition is still written).
3. Switch back to 0 (user area) when done. Any reset or power loss also returns to the user area.
- Selecting a partition that does not exist -> SWITCH_ERROR, access unchanged.
- Bits 6:3 of the same byte are nonvolatile boot settings: never write the byte without
  preserving them (or use access modes 1/2 on bits 2:0 only). [A]
- No flush is needed when switching partitions; cached user-area data is not lost. [V §6.6.31]
- Hand-over trap (verification pass): PARTITION_ACCESS is only reset by CMD0, RST_n or a power
  cycle [V §6.2.5, cell type R/W/E_P]. A boot stage that reads a boot partition and then hands
  the already-initialised device to the next stage without a CMD0 leaves every later
  CMD17/18/24/25 pointing at the boot partition. Linux defends against this: after reading
  EXT_CSD during init it writes PARTITION_CONFIG back with the access bits cleared whenever
  they are non-zero [V-sec S5]. Rule for this project [A]: the stage that selected a partition
  restores access 0 before returning, and the block layer checks byte 179 after CMD8.

### 5.10 Boot operation mode (reading boot data without commands) [V §6.3, §6.15.5, §6.15.6, §10.1]

Preconditions (nonvolatile, set once at provisioning): BOOT_PARTITION_ENABLE != 0;
optionally BOOT_ACK = 1; BOOT_BUS_CONDITIONS for width/timing. With the factory default
(BOOT_PARTITION_ENABLE = 0) the device never enters pre-boot and boot mode yields nothing.

Original boot mode:
1. Device in pre-boot (after power-up, RST_n, or CMD0 0xF0F0F0F0). Clock running. The host
   drives CMD with a push-pull driver for the whole boot operation (required by §6.3.3 until
   the boot operation has ended); T5 lists pre-idle/pre-boot under open-drain and the boot
   state under push-pull.
2. Host drives CMD low and keeps it low for >= 74 clocks and for the whole transfer.
3. If BOOT_ACK = 1: within 50 ms the device sends on DAT0: start bit 0, pattern 0 1 0, end bit 1
   (same shape as a positive CRC status). DAT1-7 undefined during the acknowledge.
4. Within 1 s of CMD going low the device starts sending data blocks: 512 bytes + CRC16 each,
   framed like a multiple-block read, on the configured width, from offset 0 of the enabled
   partition, 128 KB x BOOT_SIZE_MULT in total = 256 x BOOT_SIZE_MULT blocks. (The standard
   gives this single size formula and does not treat the user-area boot source separately;
   that the same amount is streamed from the user area is my reading [A].)
5. End: host releases/drives CMD high. Mid-block the device stops within N_ST = 2 clocks;
   between blocks it releases the lines within 2 clocks. Or the device stops by itself after
   the last block. Device is then in idle.
6. Put CMD back to open-drain and the clock to <= 400 kHz, wait >= 56 clocks after CMD went
   high (N_CD; the text of F20 splits it as "8 clocks + 48 clocks") with at least N_SC = 8
   clocks at the slow clock directly before the start bit of CMD1, then start the normal
   sequence with CMD1. [V F20, F54-F56 rendered pages, T71; the N_SC part is my reading of F56]

Alternative boot mode (BOOT_INFO bit 0; mandatory since v4.4):
1. After >= 74 clocks in pre-boot send CMD0 with argument 0xFFFFFFFA (no response).
2. Acknowledge and data exactly as above (limits counted from that CMD0).
3. End: send CMD0 with argument 0x00000000. This is required even if the device already
   went idle after delivering everything.
4. CMD1.

Failure rules: CMD low for fewer than 74 clocks, or any other command (except CMD1 / the
boot initiation) while in pre-boot, cancels boot mode; the device does not answer and stays
out of boot mode until the next power cycle or hardware reset, sitting in idle. [V §6.3.3, §6.3.4]
CMD1 in pre-boot simply starts normal identification. HS200/HS400 cannot be used for boot.
If the user area is the boot source and it is password locked, no data is sent. [V §6.3.5]

Clock during boot [A]: the bus is push-pull and BOOT_MODE selects legacy (<= 26 MHz) or High
Speed (<= 52 MHz) timing, so the 400 kHz limit of open-drain identification does not apply; the
standard gives no separate boot clock number.
Supporting evidence found in the verification pass [V]: §6.3.3 refers to the push-pull
interface timings of §10.6 for the boot data (T209 backward-compatible f_PP 0-26 MHz, T208
High Speed f_PP 0-52 MHz), and F56 writes "Clock = <= 400 kHz" only over the part that follows
"Boot operation complete". There is still no sentence that states a boot clock limit, so the
conclusion stays [A]. The alternative-boot figures F57/F58 point to the same F56 for the gap
between the terminating CMD0 and CMD1.
Timing picture of both boot modes [V F20, F21, F54, F55, F57, F58, rendered pages]: boot
acknowledge "S 0 1 0 E" on DAT0 within t_BA = 50 ms; first data block within t_BD = 1 s; both
are measured from CMD going low (original mode) or from the CMD0 0xFFFFFFFA (alternative
mode); blocks follow each other with N_AC gaps; after termination the data lines are released
within N_ST.

ROM design consequences [A]:
- Boot mode needs a host controller that can hold CMD low and receive data blocks without a
  command; that is controller specific. The protocol side is tiny (no command layer at all).
- A ROM must time out (>= 1 s for data, 50 ms for the acknowledge when it relies on it) and
  fall back to the command path (§5.2 + §5.9 + §5.6), because an unprovisioned or wrongly
  configured device stays silent.
- The command path can follow the same selection as the device: read EXT_CSD[179] bits 5:3 and
  read boot partition 1 or 2 (or the user area for value 7).

### 5.11 Provisioning the boot configuration (factory / update tool) [V §6.3.5-6.3.7, §7.4.69-7.4.74]

1. Select a boot partition (§5.9), write the image with CMD24/25, switch back.
2. CMD6 PARTITION_CONFIG = BOOT_ACK | BOOT_PARTITION_ENABLE (| access 0), e.g. 0x48.
3. CMD6 BOOT_BUS_CONDITIONS if anything other than 1-bit legacy is wanted.
4. Optional, irreversible or semi-permanent - decide deliberately:
   RST_n_FUNCTION = 1 (one-time) so that the SoC can hard-reset the device;
   BOOT_WP (power-on protection each boot, or B_PERM_WP_DIS to forbid permanent protection);
   BOOT_CONFIG_PROT.
Content written before soldering can be damaged by soldering heat; the standard has a
"production state awareness" feature for that (EXT_CSD[133], [17]) - out of scope here. [V §6.6.17]

### 5.12 Sleep and power-off [V §6.6.21, §6.6.36]

- Sleep: CMD7 with RCA 0 (deselect, -> stby), CMD5 with bit 15 = 1, wait busy
  (limit 100 ns x 2^S_A_TIMEOUT). In slp only CMD5 and resets are accepted; VCC may be removed
  (VCCQ must stay). Wake: restore VCC, CMD5 with bit 15 = 0, wait busy, CMD7 to select.
- Cached data may be lost in sleep: flush before. [V §6.6.31]
- Power-off notification is optional; leaving EXT_CSD[34] = 0 is legal and means the device
  must not expect a notification.

### 5.13 Cache and flush [V §6.6.31, §6.6.37, §6.6.38]

- The cache is OFF after power-up, RST_n and CMD0. A driver that never writes CACHE_CTRL has
  no cache: when busy ends after a write, the data is in nonvolatile storage.
- Cache ON (CACHE_CTRL bit 0 = 1, only if CACHE_SIZE != 0): busy end / READY_FOR_DATA after
  CMD24/25 only means "data is in the volatile cache". Cached data can be lost on sudden
  power loss, and the device may drop it on RST_n or CMD0. Between flushes the device may
  write to flash in any order.
- Flush: CMD6 FLUSH_CACHE bit 0 = 1; R1b busy until everything is nonvolatile; no maximum
  time; errors appear as ERROR (bit 19) in CMD13 and cannot be attributed to a specific block.
  Writing CACHE_CTRL = 0 also flushes.
- Ways to bypass the cache for one write: reliable write (CMD23 bit 31) or forced programming
  (CMD23 bit 24). Such a write may reach flash before older cached data even across a
  barrier, so flush first when order matters.
- Barrier (FLUSH_CACHE bit 1, needs BARRIER_SUPPORT and BARRIER_CTRL) and the FIFO policy bit
  are 5.1 optimisations; ignore.
- Warning for anyone porting from an existing stack (verification pass) [V-sec]: Zephyr's
  `mmc.c` turns the cache ON during card init whenever CACHE_SIZE != 0 (CMD6 index 33, value
  1) [S2]; Linux also enables it during init (timeout max(generic CMD6 time, 1.6 s); the
  guarding condition was not re-read, from memory it is CACHE_SIZE > 0 [M]) and flushes with a
  30 s timeout [S5]. With either behaviour copied, the "cache stays off, busy end = durable"
  assumption of §5.14 is no longer true. The real part of S9 does have a cache (CACHE_SIZE =
  512 kbit) [V-ds].

### 5.14 What matters for an A/B update scheme

Facts [V]:
- Boot partitions and RPMB are never cached and always have the "previously written data is
  protected" reliability, independent of WR_REL_SET. [§6.6.8, §6.6.31]
- In the user area, WR_REL_SET bit 0 = 0 means the device is tuned for speed and data written
  by earlier completed writes can be damaged if power fails during a later write;
  bit 0 = 1 means earlier data is safe. The byte is one-time programmable and only during the
  partitioning procedure (before PARTITION_SETTING_COMPLETED), effective after a power cycle. [§6.6.8, T157]
- Reliable write gives per-sector atomicity only (§5.7).
- A reset or power loss during an ordinary write may leave the addressed range undefined. [§6.6]
- With the cache off, completion of busy + clean CMD13 status = durable.
- PARTITION_CONFIG bits 6:3 (which boot partition the device streams) are nonvolatile and can
  be rewritten any number of times unless BOOT_CONFIG_PROT locks them. [T147, T148]

Guidance [A]:
- Keep the cache off (default). Then no flush call is needed anywhere in BL1/firmware.
- Put A/B state in exactly one 512-byte sector (or two copies with sequence number + CRC) and
  update it with a reliable write; never spread one logical state over several sectors.
- Write the inactive image with normal multi-block writes, verify by reading back, and only
  then update the state sector.
- For BL1 itself use the two boot partitions as slots A and B. Switching the slot the device
  streams in boot mode is a CMD6 on PARTITION_CONFIG; whether that nonvolatile update is
  atomic under power loss is not stated in the standard (UNKNOWN), so the ROM should also be
  able to try the other partition when the header/checksum of the selected one is bad.
- Consider power-on write protection of the active boot partition (BOOT_WP 0x81/0x83) right
  after BL1 has decided which slot is active; it lasts until the next power cycle/hardware reset
  and the register can be written only once per power cycle, so the updater must write the
  inactive slot in a power cycle where it is not protected.
- If the device has WR_REL_SET bit 0 = 0, a power cut while writing slot B could in principle
  disturb slot A in the user area; boot partitions do not have this weakness.

### 5.15 Error handling and recovery [A, built on V §6.8, §6.13, T60]

1. Command response timeout (no start bit within 64 clocks): the command was illegal in the
   current state, had a CRC error, or the device is busy/absent. Send CMD13: its response shows
   ILLEGAL_COMMAND/COM_CRC_ERROR of the previous command and the real state.
2. Data timeout / data CRC error in a read: CMD13; if state = data (5) send CMD12; back in
   tran retry.
3. Write failure: CMD13; if state = rcv (6) send CMD12 and wait busy; if prg (7) wait; then
   check status and retry the whole transfer (or from CORRECTLY_PRG_SECTORS_NUM).
4. Stuck in prg beyond the timeout, or no answer to CMD13: CMD0 (arg 0) and full
   re-initialisation (§5.2); as last resort RST_n or power cycle. Only a power cycle
   recovers a device in the inactive state.
5. After any re-initialisation redo bus width / timing / ERASE_GROUP_DEF / partition access:
   all volatile settings are gone.

### 5.16 HS200 tuning block (reference only) [V §6.6.5.1, F31-F33]

CMD21: R1, then one block that lasts 128 clocks: 64 bytes on a 4-bit bus, 128 bytes on an
8-bit bus, followed by CRC16; legal only in HS200 mode with the device unlocked; no CMD16 needed.
8-bit pattern (128 bytes, in transmission order):

```
FF FF 00 FF FF FF 00 00 FF FF CC CC CC 33 CC CC CC 33 33 CC CC CC FF FF FF EE FF FF FF EE EE FF
FF FF DD FF FF FF DD DD FF FF FF BB FF FF FF BB BB FF FF FF 77 FF FF FF 77 77 FF 77 BB DD EE FF
FF FF FF 00 FF FF FF 00 00 FF FF CC CC CC 33 CC CC CC 33 33 CC CC CC FF FF FF EE FF FF FF EE EE
FF FF FF DD FF FF FF DD DD FF FF FF BB FF FF FF BB BB FF FF FF 77 FF FF FF 77 77 FF 77 BB DD EE
```

4-bit pattern (64 bytes) = the same nibble sequence on DAT[3:0]:

```
FF 0F FF 00 FF CC C3 CC C3 3C CC FF FE FF FE EF FF DF FF DD FF FB FF FB BF FF 7F FF 77 F7 BD EF
FF F0 FF F0 0F FC CC 3C CC 33 CC CF FF EF FF EE FF FD FF FD DF FF BF FF BB FF F7 FF F7 7F 7B DE
```

Per-line CRC16 values given by the standard for the 8-bit case: DAT0/DAT4 0xE946, DAT1/DAT5
0x8D06, DAT2/DAT6 0xA2E5, DAT3/DAT7 0xC59F. (Hex bytes above were assembled by me from the
nibble rows of F32 and cross-checked against the DAT0 bit string of F33.)

---

## 6. Things a tiny polling/interrupt driver needs vs can ignore

The device never interrupts by itself: all "interrupts" are host-controller events (command
done, data done, busy end, errors). The only device-originated asynchronous signal is DAT0
going high at the end of busy. [V §6.15]

| Item | BL0 (16 KB ROM, read-only) | BL1 / firmware block layer |
|---|---|---|
| CMD0, CMD1 loop, CMD2, CMD3, CMD7 | need | need |
| CMD9 (CSD) | optional (only TRAN_SPEED/SPEC_VERS) | need (SPEC_VERS, legacy capacity for <= 2 GB devices) |
| CMD8 (EXT_CSD) | optional: only byte 179 to follow BOOT_PARTITION_ENABLE | need: 192, 196, 212-215, 179, 226, 248, 199, 61, 177 |
| CMD6 + busy wait + CMD13 check | only to select a boot partition | need (bus width, HS timing, partition access) |
| CMD17 | need | need |
| CMD23 + CMD18 / CMD25, CMD24 | no | need |
| CMD12 | no (single-block reads only) | need for error recovery / open-ended transfers |
| CMD13 | recommended after CMD6 | need |
| Reliable write (CMD23 bit 31) | no | need for A/B state |
| Sector vs byte addressing | need (from CMD1 response bit 30) | need |
| Boot operation mode (§5.10) | optional fast path, needs controller support and fallback | no |
| 4-/8-bit bus, High Speed | no (1-bit legacy is enough for <= 256 KB images) | yes |
| CMD35/36/38 erase, trim, discard | no | optional |
| Cache, flush, barrier | no | no if the cache is never enabled |
| Power-off notification, sleep (CMD5) | no | only for low-power products |
| BOOT_WP power-on protection | no | optional hardening |
| RST_n | use if board wires it and RST_n_FUNCTION = 1 | same |

Can be ignored completely: DSR (CMD4), interrupt mode (CMD40), fast I/O (CMD39), CMD55/56,
lock/unlock (CMD42), CMD26/27, write-protect groups (CMD28-31), secure erase/trim, sanitize,
HPI, manual/auto BKOPS, packed commands, context IDs, data tag, real-time clock (CMD49),
dynamic capacity, field firmware update, production state awareness, command queuing
(CMD44-48, QSR), security protocol pass-through (CMD53/54), DDR52/HS200/HS400/enhanced strobe,
tuning, driver strength, general purpose partitions and enhanced areas, RPMB (unless secure
storage is a product requirement), bus test, power classes (check PWR_CL bytes are 0 for the
chosen mode; if not, either set POWER_CLASS or stay 1-bit) [A].

Smallest practical state for the block layer [A]: RCA (16 bit), flags (sector addressing,
bus width, high speed), SEC_COUNT (32 bit), cached PARTITION_CONFIG (8 bit), current partition
(3 bit), GENERIC_CMD6_TIME and PARTITION_SWITCH_TIME (2 bytes), BOOT_SIZE_MULT (1 byte). The
512-byte EXT_CSD buffer can be a temporary (stack or shared sector buffer), not static data.

---

## 7. A behavioural model for host tests

Goal: a C model of the eMMC *device* that sits behind the host-controller model so that the
unmodified driver stack (host driver + this protocol layer) runs on a PC. The host-controller
model translates register writes into calls like the ones below and turns the results into
its own status/interrupt bits. Everything in this chapter is a design proposal [A] whose
rules are taken from the [V] facts cited.

### 7.1 Interface towards the host-controller model

```c
/* returns response kind: none / R1 / R1b / R2 / R3 ; fills resp[] */
int  emmc_cmd(struct emmc *m, uint8_t index, uint32_t arg, bool crc_ok, uint8_t resp[17]);
/* data phase, called by the controller model when it moves blocks */
int  emmc_read_block(struct emmc *m, uint8_t *buf, size_t len);   /* device -> host, <0 = no data (timeout) */
int  emmc_write_block(struct emmc *m, const uint8_t *buf, size_t len, bool crc_ok); /* returns CRC status 0b010 / 0b101 */
bool emmc_dat0_busy(struct emmc *m);                 /* true while DAT0 is held low */
void emmc_advance(struct emmc *m, uint64_t ns);      /* model time for busy / power-up delays */
void emmc_power_cycle(struct emmc *m);
void emmc_rst_n_pulse(struct emmc *m);               /* acts only if RST_n_FUNCTION == 1 */
/* boot mode hooks */
void emmc_cmd_line_low(struct emmc *m, unsigned clocks);  /* original boot initiation */
void emmc_cmd_line_high(struct emmc *m);
```

### 7.2 State to keep

| State | Persistence | Reset value |
|---|---|---|
| backing stores: user area, boot 1, boot 2, RPMB (and optional GP) | persistent | test fixture |
| CID[16], CSD[16] | persistent | fixture |
| EXT_CSD[512] | properties persistent; modes bytes per cell type (§3.7) | fixture |
| device state (pre-idle, pre-boot, boot, idle, ready, ident, stby, tran, data, rcv, prg, dis, btst, slp, ina) | volatile | pre-idle then pre-boot (boot enabled) or idle |
| RCA | volatile | 0x0001 |
| latched error bits (type E) | volatile, cleared when reported | 0 |
| pending "previous command" errors (COM_CRC_ERROR, ILLEGAL_COMMAND) | volatile | 0 |
| block length | volatile | 512 |
| CMD23 context: count, reliable flag, valid-for-next-command flag | volatile | invalid |
| transfer context: partition, next address, remaining blocks, open-ended flag | volatile | none |
| erase context: start, end, sequence step | volatile | none |
| busy-until time; CMD1 "power-up done" time | volatile | fixture knobs |
| write-protect state of boot areas (power-on, permanent) | per type | from EXT_CSD[173] |
| boot streaming context: source partition, offset, ack pending | volatile | none |

Reset handling (cell types of §3.7):
- CMD0 (any argument): R/W/E_P and W/E_P bytes to defaults (HS_TIMING, BUS_WIDTH,
  POWER_CLASS, PARTITION_ACCESS bits, ERASE_GROUP_DEF, CACHE_CTRL, POWER_OFF_NOTIFICATION,
  HPI_MGMT, CLASS_6_CTRL, EXCEPTION_EVENTS_CTRL, CMDQ_MODE_EN ...), RCA = 1, block length 512,
  contexts cleared, cache content dropped.
- RST_n / power cycle: the same plus R/W/C_P bits (BOOT_WP bits 7, 6, 3, 1, 0;
  BOOT_CONFIG_PROT bit 0; USER_WP bit 3), power-on write protection released.
- State after reset: argument 0x00000000 (or any value other than the two special ones) ->
  idle; 0xF0F0F0F0, RST_n, power cycle -> pre-idle -> pre-boot if BOOT_PARTITION_ENABLE != 0
  and BOOT_SIZE_MULT != 0, else idle.

### 7.3 Command processing rules

1. `crc_ok == false`: no response, no state change, latch COM_CRC_ERROR for the next response. [V §6.8.1]
2. Look up (state, command) in the transition table of §3.2 (T60). Not legal: no response,
   no state change, latch ILLEGAL_COMMAND. Addressed commands whose RCA field differs from the
   device RCA are ignored silently (except CMD7, which deselects) [M: S1 has no explicit
   sentence; a single-device system never exercises it]. CMD12 is the opposite exception: the
   device does no RCA check on it (T49 note 2), so the model must accept CMD12 with any RCA
   field [V]. The model must also ignore bits [2:0] of a CMD6 argument for accesses 1-3
   (Linux sends 1 there, §4.2).
3. R1 payload = latched E bits | pending previous-command errors | live S bits
   (CURRENT_STATE = state before this command, READY_FOR_DATA, DEVICE_IS_LOCKED, EXCEPTION_EVENT);
   then clear the reported E bits. [V T68]
4. Response-mode errors (R): set the bit in this response and do not execute / do not change
   state. Execution-mode errors (X): latch for the next response.
5. Per command:
   - CMD1 (idle or pre-boot): if model time < power-up-done time return the busy pattern
     (0x00FF8080 / 0x40FF8080) and stay in idle; else return 0x80FF8080 / 0xC0FF8080 and go to
     ready. If the device is > 2 GB and the argument has neither sector mode nor value 0, go
     to ina (no further responses). The R3 has no valid CRC. [V §6.4.2]
   - CMD2 (ready): R2 with CID -> ident. CMD3 (ident): store RCA -> stby.
   - CMD9 / CMD10 (stby only): R2.
   - CMD7: matching RCA: stby -> tran (R1) or dis -> prg (R1b); non-matching: tran/data -> stby,
     prg -> dis, no response ("no response" is [M] for the device, [V-sec] as host expectation,
     see §3.2). Matching RCA while already in tran or prg: no response, ILLEGAL_COMMAND may be
     latched (T60 shows "-"; §6.6 says the command is ignored and may count as illegal) [V].
   - CMD8 (tran): -> data; data phase delivers the 512 EXT_CSD bytes with write-only and
     reserved bytes as 0; -> tran.
   - CMD6 (tran): -> prg with a busy time knob; apply at once or at busy end:
     index > 191, write to a read-only byte, invalid value for HS_TIMING / BUS_WIDTH /
     POWER_CLASS / POWER_OFF_NOTIFICATION / PARTITION_ACCESS (non-existent partition), a second
     write to a one-time field: byte unchanged, latch SWITCH_ERROR. (Behaviour for read-only
     bytes inside the modes segment is my assumption.) Side effects: index 179 changes the
     active backing store; 183/185 only recorded (a strict model can refuse data transfers
     when the controller model's width/timing disagrees); 33/32 cache on/off/flush; 162 one-time;
     173 once per power cycle; 164/165 just busy.
   - CMD13 (stby..dis): R1, no state change. During prg return state 7 and READY_FOR_DATA = 0
     until busy ends, then tran with READY_FOR_DATA = 1.
   - CMD16 (tran): accept 512; other values: BLOCK_LEN_ERROR (or accept and then fail reads,
     for <= 2 GB device models with partial block support).
   - CMD23 (tran): remember count/flags; valid only if the very next command is CMD18/CMD25
     (any other command invalidates it).
   - CMD17 / CMD18 (tran): check address range of the active partition (sector or byte unit
     according to capacity), alignment; on error set the R bit and stay in tran; else -> data.
     Each `emmc_read_block` returns the next 512 bytes; pre-defined count: -> tran after the
     last block; open-ended: continue until CMD12; reading past the end latches
     ADDRESS_OUT_OF_RANGE and stops delivering data (state stays data until CMD12).
   - CMD24 / CMD25 (tran): same checks plus write protection (boot area protected ->
     WP_VIOLATION latched, data ignored); -> rcv. Each `emmc_write_block`: bad CRC -> return
     0b101 and ignore the rest; good -> 0b010, store. After the last block (count reached) or
     CMD12: -> prg, busy for a knob time, then tran. Reliable flag: commit sector by sector so
     that a "power cut" injected in the middle leaves old-or-new sectors; non-reliable writes
     may leave garbage in the sector being written when a power cut is injected.
   - CMD12: data -> tran (R1); rcv -> prg (R1b, busy); in tran: illegal (no response).
   - CMD35 / CMD36 / CMD38: sequence tracking, erase fills with ERASED_MEM_CONT pattern
     (rounding to erase groups for argument 0; exact sectors for trim; discard may leave data).
   - CMD5: stby <-> slp with busy. In slp only CMD5 and CMD0 are accepted.
   - CMD14/CMD19, CMD21: implement only if the driver uses them (patterns in §5.5, §5.16).
   - CMD0: see §7.2; in pre-boot, argument 0xFFFFFFFA starts boot streaming instead.
6. Busy: `emmc_dat0_busy` is true from an R1b command or the end of written data until the
   busy-until time. The controller model raises its "busy end / transfer complete" event when it
   turns false. Optionally model "busy is only released on a clock edge" by releasing it only
   inside `emmc_advance` calls made while the controller's clock is enabled. [V §6.7]

### 7.4 Boot mode model

- `emmc_cmd_line_low(clocks)` in pre-boot: clocks >= 74 -> state boot; schedule the
  acknowledge (if BOOT_ACK) within 50 ms and the first data within 1 s (knobs); data source =
  boot 1 / boot 2 / user area per BOOT_PARTITION_ENABLE; length 128 KB x BOOT_SIZE_MULT; blocks
  of 512 bytes handed out through the same block call the controller model uses for reads.
  clocks < 74 -> idle, boot locked out until power cycle / RST_n.
- `emmc_cmd_line_high()` or end of data -> idle. Next command must be CMD1.
- Alternative: CMD0 0xFFFFFFFA in pre-boot starts the same stream; CMD0 0x00000000 ends it.
- Any other command in pre-boot (except CMD1): no response, -> idle, boot locked out.
- Width/timing of the stream from BOOT_BUS_CONDITIONS (the controller model must be
  configured the same way or the test should fail).

### 7.5 Interrupt generation

None from the device. The controller model derives: command complete (response delivered or
64-clock timeout when `emmc_cmd` returns "none" for a command that expects a response),
response CRC error (never for R3), data block ready / data timeout, data CRC error (injected),
write CRC status, busy end (DAT0 rising), boot acknowledge received, boot data start.

### 7.6 Fixture defaults that are legal per the standard [A, values chosen by me]

EXT_CSD: [192] = 8, [194] = 2, [196] = 0x57 (or 0x03 for a plain 3.3 V part), [212..215] =
SEC_COUNT (must exceed 4 194 304 sectors for a sector-mode device; back it sparsely), [226] =
0x20 (4 MB boot partitions) or 0x01 to keep tests small, [168] = 0x01, [228] = 0x07, [179] = 0x00
(factory) or 0x48 (provisioned), [177] = 0x00, [162] = 0x00, [248] = 0x0A (100 ms), [199] = 0x0A,
[224] = 0x01, [223] = 0x01, [232] = 0x01, [231] = 0x55, [181] = 0x00, [160] = 0x07, [166] = 0x15,
[167] = 0x1F or 0x00, [502] = 0x01, [503] = 0x01, [504] = 0x01, [217] = 0x10, [222] = 0x01,
[249..252] = 0 (no cache), [61] = [63] = 0. CSD: CSD_STRUCTURE 3, SPEC_VERS 4, TRAN_SPEED 0x32,
READ_BL_LEN 9, C_SIZE 0xFFF, C_SIZE_MULT 7, CCC 0x0F5. Also keep a <= 2 GB byte-addressed
fixture (OCR 0x80FF8080) to exercise the other addressing path.

### 7.7 Fault-injection knobs worth having

CMD1 busy for n polls / forever; no response to any command (absent device); response CRC
error on command k; data CRC error on block k; negative CRC status on written block k; busy
longer than the driver timeout; SWITCH_ERROR on a given index; device stays in prg; power cut
at block k of a write (reliable vs normal semantics); boot mode: no acknowledge, no data,
truncated stream; RST_n ignored (RST_n_FUNCTION = 0); 4K-native device (DATA_SECTOR_SIZE = 1).

---

## 8. Open questions / unverified items

| # | Item | Status |
|---|---|---|
| 1 | Contents of JESD84-B51A (2019) and JESD84-B51B (2025); whether EXT_CSD_REV 9 exists and what it adds | Documents still NOT read (jedec.org HTTP 403; mailing-list archive unreachable). EXT_CSD_REV 9 = 5.1B is confirmed by two secondary sources [V-sec S5, S10]: U-Boot master maps revision 9 to a "5.1B" version constant, and Linux master tests for revision 9 or higher under a comment naming JESD84-B51B (September 2025) and then adds 16 years to the CID manufacturing year when the year computed so far is below 2023. Combined with its older rule (REV >= 5: add 16 when below 2010) this gives, for REV >= 9: y = 0..9 -> 2029..2038, y = 10..12 -> 2023..2025, y = 13..15 -> 2026..2028 (mapping derived by me from the two quoted adjustments, not read in a JEDEC text). Everything else in 5.1A / 5.1B: UNVERIFIED |
| 2 | Bitmap figures of S1 (state diagrams F20, F21, F25, F27; SDR data packet format F7; timing diagrams F36-F44, F56) | RESOLVED for F7, F8, F20, F21, F22 (text), F25, F27, F38-F41, F54-F58 and A.92: read from rendered page images in the verification pass and worked into §2.1, §2.2, §3.2, §3.8, §5.2, §5.10. Not viewed as images: F36, F37, F42-F53, F59-F68 (their text labels were readable in the extraction; HS200/HS400 figures are out of scope) |
| 3 | Bit order of data on the lines in SDR mode (8-bit: one byte per clock, DAT7 = MSB; 4-bit: high nibble first; 1-bit: MSB first) | RESOLVED [V F7, rendered page]: exactly as stated; bytes go out lowest index first |
| 4 | EXT_CSD byte 0 is the first byte of the CMD8 data block | [V] by inference (F7: first transmitted byte = "LSByte"; §7.4: bytes 511..192 are the most significant part) plus [V-sec] (Linux and Zephyr index the receive buffer directly). S1 has no sentence that says it directly |
| 5 | CMD7 deselect (non-matching RCA or RCA 0) produces no response | S1 is silent: T49 note 1 defines R1 / R1b only for the two select cases. Host-side expectation "no response" confirmed in Linux [V-sec S4]. Device behaviour stays [M] |
| 6 | Exact CMD13 "busy finished" predicate | RESOLVED as host practice [V-sec S4, S7, S8, S10]: READY_FOR_DATA = 1 AND CURRENT_STATE = tran (Linux, Zephyr, U-Boot's CMD6 path); U-Boot's general busy poll uses the weaker "READY_FOR_DATA and state not prg". Not a statement of S1 |
| 7 | Whether a CMD13 between CMD23 and CMD18/CMD25 cancels the block count | UNKNOWN. All of S1 searched: only "immediately preceding" (§6.6.7.1, §6.6.8.1); do not do it |
| 8 | Behaviour of CMD6 writes to read-only bytes inside the modes segment (indexes 160, 166, 168, 174, 181, 184, 189 ...) | UNKNOWN. Every SWITCH_ERROR statement of S1 is field specific (index > 191; invalid HS_TIMING / BUS_WIDTH / POWER_CLASS / POWER_OFF_NOTIFICATION value; non-existent partition; partition parameters; USE_NATIVE_SECTOR on a 512 B device; PRE_LOADING_DATA_SIZE too large; unsupported production-state mode; write-protect bytes in secure WP mode). No general rule; the model's SWITCH_ERROR stays an assumption [A] |
| 9 | Power-fail atomicity of nonvolatile EXT_CSD updates (PARTITION_CONFIG, BOOT_BUS_CONDITIONS) | UNKNOWN. S1 uses "atomic" only for reliable-write sectors (§6.6.8.1, §6.6.34.2) and for one RPMB write access (§6.6.22.4.3) |
| 10 | Maximum clock allowed during boot operation mode | [A], now with supporting [V] evidence (§6.3.3 refers to the §10.6 push-pull timings; F56 writes "Clock = <= 400 kHz" only after "Boot operation complete"). No explicit sentence |
| 11 | Meaning of timing symbol N_SC (8 clocks) in T71 | RESOLVED [V F56, rendered page]: at least 8 clocks at <= 400 kHz between the push-pull -> open-drain bus mode change after a boot operation and the start bit of CMD1 (wording = my reading of the figure; S1 has no text for it) |
| 12 | Maximum N_AC in HS200/HS400 | UNKNOWN. T72 prints "-" in the Max column for N_AC; whether the T71 formula still applies is not said. Irrelevant if HS200 is not implemented |
| 13 | Real devices' worst-case write busy and first-power-up CMD1 time | device datasheet; standard gives 10 x typical and 1 s. One data point [V-ds S9]: TAAC 40 ms, R2W_FACTOR 2 (x 4), GENERIC_CMD6_TIME 250 ms, PARTITION_SWITCH_TIME 30 ms, ERASE_TIMEOUT_MULT 5 (1.5 s per group), INI_TIMEOUT_AP 10 s; S9 gives no power-up time of its own |
| 14 | Recommended CMD1 argument 0x40FF8080 | [A] + [V-sec] (Zephyr flag values; Linux sends its voltage mask with bit 30 set), both re-read. The contradiction inside S1 (T49 "OCR without busy" vs. annex A.6.1 0x80FF8080 / 0xC0FF8080) was confirmed |
| 15 | Typical CSD values and typical BOOT_SIZE_MULT of 4 MB parts | One real part read [V-ds S9]: TAAC 0x4F, NSAC 1, TRAN_SPEED 0x32, CCC 0x8F5, BOOT_SIZE_MULT 0x20 (2 x 4 MB), RPMB 4 MB. The remembered TAAC 0x27 / CCC 0x0F5 stay [M] |
| 16 | CMD0 sent at 400 kHz reliably resets a device left in HS200/HS400 by a previous stage | [A] built on [V] facts (T60: CMD0 legal in every state except ina; T211, T212, §10.10.1: command input needs only minimum set-up/hold, no minimum clock frequency). Not stated as a rule by S1 and not tried on hardware; use RST_n or a power cycle when available |
| 17 | Which EXT_CSD fields exist per EXT_CSD_REV beyond the feature list of Annex C | Linux revision gates re-read as source lines [V-sec S5] (§3.7). S1 has no per-field history beyond Annex C |
| 18 | Whether the target SoC's eMMC host IP supports boot mode (CMD held low, boot acknowledge, boot data without command) | belongs to the host-controller research note |
| 19 | Secondary-source facts tagged [V-sec] | Improved, not eliminated: every [V-sec] constant was re-fetched with prompts asking for the exact source lines, but the fetch tool still passes the file through a model and nothing was compared with a local copy. Re-check a constant before copying it into code that must match Linux/Zephyr exactly |
| 20 | BOOT_WP: does the first write ever made freeze the one-time bits 4 (B_PERM_WP_DIS) and 2 (B_PERM_WP_EN) even when both are written 0? | UNKNOWN (§6.3.7 wording suggests it; T153 and F24 hint the other way, see §4.3); decide the policy in the first write |
| 21 | Does EXT_CSD[183] BUS_WIDTH read back the selected width or 0? | standard: write-only, reads 0 [V]; the register value table of one real part shows 0x02 there [V-ds S9], which suggests a read-back of the selected width (my reading, not stated by the datasheet); never rely on it |
| 22 | Amount of data streamed in boot mode when the user area is the boot source | [A]: same formula 128 KB x BOOT_SIZE_MULT; S1 gives only this one formula (§6.3.3, §6.3.4) |
| 23 | Does CMD0 0xF0F0F0F0 lift the boot-mode lock-out after a failed boot initiation? | UNKNOWN (new, verification pass). The text of §6.3.3 names only a power cycle or a hardware reset; F22 draws CMD0 0xF0F0F0F0 back to pre-idle from every state except ina |
| 24 | GENERIC_CMD6_TIME = 0 ("not defined") on a device with EXT_CSD_REV >= 6 | new, verification pass: Linux has no special case and would then use a zero timeout [V-sec S5]; whether such devices exist is UNKNOWN; keep the software floor of §3.8 |
| 25 | Do devices ignore addressed commands that carry a foreign RCA (other than CMD7 and CMD12)? | [M]; never exercised in a single-device system |
| 26 | Earlier standards JESD84-B50 (5.0) and JESD84-B451 (4.51) | not read; differences are known only through Annex C of S1 [V] |
| 27 | Clock frequency and CMD driver mode for the 74 start-up clocks and for the boot-initiating CMD0 (0xFFFFFFFA) of the alternative boot mode | UNKNOWN (new, verification pass). T5 lists pre-boot as an open-drain state, §6.3.4 demands push-pull for the whole boot operation, F21 draws one uniform clock. Since neither CMD0 nor the boot stream makes the device drive CMD, a host that keeps CMD push-pull during the whole boot attempt cannot cause contention [A]; the frequency question stays open, the conservative choice is <= 400 kHz until the first boot data block has started |

---

## 9. Verification log (adversarial verification pass, 2026-12-23)

Done by a second agent that assumed the note was wrong until checked. Result in one line: no
wrong command index, argument bit, register index, bit position, encoding or timeout number
was found in §3 and §4; the errors were in a few behavioural statements (listed in 9.3) and in
some confidence tags (9.4).

### 9.1 Sources reached in this pass

| Source | How | Result |
|---|---|---|
| S1 JESD84-B51 | Searched for the official document; jedec.org answered HTTP 403 for the PDF and for both catalogue pages (B51, B51B). Fetched again with the fetch tool from archive.org (item "SD-specs", data node dn760000.eu.archive.org); 6 509 799 bytes; SHA-256 c0833130e98055a7e09fc9ba615912753b028234d09e813b0379a2a23467eadb; cover page: "JESD84-B51 (Revision of JESD84-B50.1, July 2014) FEBRUARY 2015"; 352 pages | Read. Text of all 352 pages extracted with macOS PDFKit (a different extractor than the author's script), table numbering identical (T1-T220). Pages 31, 32, 38, 49, 50, 56, 60, 154-156, 165, 172, 173 and 291 were also rendered to images and viewed, to read bitmap figures and merged table cells |
| S2-S5 | fetch tool, prompts asking for the exact lines | Read (see 9.2) |
| S7, S8 | new: Linux `mmc.h`; Zephyr `sd_ops.c`, `sd_utils.h` | Read |
| S10 | new: U-Boot `drivers/mmc/mmc.c`, fetch tool with targeted questions | Read (as a third opinion on host practice) |
| S9 | new: one vendor datasheet (Kingston EMMC16G-MW28-04B10 v1.0) from a distributor's document server; text extracted locally | Read (register value tables) |
| JESD84-B51A, JESD84-B51B, JESD84-B50, JESD84-B451 | - | NOT reached |

No tool was installed. Nothing in the repository was touched except this notes file. The fetch
tool stored the two fetched PDF files (S1, S9) in its own tool-results folder; the extracted
text, rendered page images and helper scripts live in the session scratchpad (temporary, may
be gone later). Full text of S1 with page markers ("=== PAGE n ===", n = PDF page, printed
page = n - 20): `<local path>`.
It is JEDEC-copyrighted text: read it there, do not copy it into the repository.

### 9.2 What was compared with the sources

| Part of this note | Compared with | Result |
|---|---|---|
| §2.1 signals, pull-ups, tokens, CRC polynomials, voltages | S1 §5.3, T1-T3, T198-T200, §8.2.1, §8.2.2, F7, F10 | correct; bit order added from F7 |
| §2.2 modes and states | S1 T5 (rendered page), T68 | CMD-line column corrected (9.3 no. 1) |
| §2.3 addressing, capacity, 4K sectors | S1 §5.2, §6.4.2, §7.3.12, §7.3.15, §7.4.52, §6.6.34, T39, T40 | correct |
| §2.4 speed modes and interface timing numbers | S1 T4, T208, T209, §6.6, §7.3.5 | correct |
| §2.5 partitions and command restrictions | S1 §6.2.1, §6.2.2, §6.3.2, T147, T156, §6.6.31, §6.6.22.3 | correct |
| §3.1 register list | S1 T3, §7.5, §7.6, §7.7 | correct |
| §3.2 every command row: index, type, each argument field, response type, state transitions | S1 T47, T49-T59 (text); T60-T62, F25, F27 (rendered pages) | correct; two wording fixes (9.3 no. 2, 9) |
| §3.3 response formats | S1 T63-T67, §6.15.1, F38, F39, §6.15.8.5 | correct |
| §3.4 OCR | S1 T74, §6.4.2, §6.4.3 | correct |
| §3.5 CID | S1 T75-T77 | correct |
| §3.6 CSD: every slice, TAAC and TRAN_SPEED code tables, capacity formula | S1 T78-T91, §7.3.12 | correct; "typical values" replaced (9.3 no. 7) |
| §3.7 EXT_CSD: all 115 index/name pairs; cell types, bit fields, units and encodings of every row of the "needed" table; reserved ranges | S1 T93 and §7.4.1-§7.4.121 (T94-T192) read completely | correct |
| §3.7 EXT_CSD indexes, second opinion | Linux S7 (68 index constants) and Zephyr S3 (28 index constants) | all agree with S1; only the Linux *names* of bytes 236 / 237 differ (see §3.7) |
| §3.8 timing symbols and time limits | S1 T71, T72, T73, §6.7, §6.8.2, §10.1, §10.1.2, T198 and the tables cited per row | correct; N_SC meaning added (9.3 no. 8) |
| §4.1 device status: 32 bits, type, detection mode | S1 T68; Linux S7 R1 masks | correct |
| §4.2 command arguments | S1 T49, T6, T52, T11, T12, T54; Linux S7 CMD38 arguments | correct |
| §4.3 boot bytes 179, 177, 178, 173, 174, 162 | S1 T147-T153, T160, §6.3.6, §6.3.7, F24, A.11 | correct |
| §4.4 | S1 §6.6.2.1, §6.6.6, §6.6.36, T183, §6.2.5, §6.6.15, T154, §6.6.25 | correct |
| §5.1, §5.2 power-up, reset, identification | S1 §10.1, §10.1.2, §10.1.3, §6.3.1, §6.4, §6.6, A.6.1, A.6.2, A.3, F25, A.92 | correct |
| §5.3-§5.5 CMD6, speed, width, bus test | S1 §6.6.1-§6.6.6, T7-T10, A.6.3, §6.15.4 | HS200 order fixed (9.3 no. 5), busy predicate fixed (no. 4) |
| §5.6-§5.8 read, write, reliable write, erase/trim/discard | S1 §6.6.7.1, §6.6.8, §6.6.8.1, §6.8.3, §6.6.9, §6.6.10, §6.6.12, §6.15.3, §6.15.8.3 | correct |
| §5.9-§5.11 partitions, boot mode, provisioning | S1 §6.2.5, §6.3.3-§6.3.7, F20-F23, §6.15.5, §6.15.6, F54-F58, §6.6.17 | wording fixes (9.3 no. 6) |
| §5.12-§5.14 sleep, power-off, cache, A/B facts | S1 §6.6.21, §6.6.36, §6.6.31, §6.6.37, §6.6.38, §6.6.8, T157 | correct |
| §5.16 tuning block | S1 F31-F33: all 128 bytes of the 8-bit pattern compared; the 64-byte 4-bit pattern checked to be the same sequence of low nibbles; CRC values recomputed | correct |
| §7 model rules | S1 T60, T68, §6.8.1, T49 notes | CMD12 / CMD6 / CMD7 rules added |
| Linux and Zephyr constants and behaviour ([V-sec] items) | S2-S5, S7, S8 re-fetched | one statement wrong (9.3 no. 3), rest confirmed |

Numbers recomputed independently: CRC7 of CMD0 argument 0 = 0x4A (frame 40 00 00 00 00 95);
CRC7 of CMD21 argument 0 = 0x7B; per-line CRC16 of the tuning block = 0xE946, 0x8D06, 0xA2E5,
0xC59F for the 8-bit and for the 4-bit pattern; R1 masks 0xFDF9A080 and 0xFDF90080; all 16
CMD6 argument constants of §4.2; S_A_TIMEOUT code 0x17 = 838.86 ms; 2 GiB = 4 194 304 sectors.
Extra command frames computed with the same routine, usable as test vectors [A]:
CMD1 argument 0x40FF8080 = 41 40 FF 80 80 89; CMD0 argument 0xF0F0F0F0 = 40 F0 F0 F0 F0 FD;
CMD0 argument 0xFFFFFFFA = 40 FF FF FF FA E5.

Not compared (the note only names these features): RPMB frame formats (T17-T35), command
queuing (§6.6.39, T43-T46, Annex B), packed commands, context management, data tag, field
firmware update, HS200/HS400 electrical tables (T210-T218), lock/unlock data structure (T16).

### 9.3 Corrections made (old -> new)

| No. | Where | Old | New | Basis |
|---|---|---|---|---|
| 1 | §2.2 table, CMD line column | Boot mode: "push-pull while streaming"; Inactive: "-" | pre-idle and pre-boot: open-drain, boot state: push-pull; inactive: open-drain | S1 T5 (rendered page), §6.3.3 |
| 2 | §3.2 CMD0 0xF0F0F0F0; §5.1 step 4 | "software reset as deep as power-up" / "same as power-up" | same state path as power-up, but R/W/C_P bits (e.g. power-on write protection) are not cleared by any CMD0 | S1 §7.4 cell types, §6.3.1 |
| 3 | §3.8 Linux CMD6 default | "uses 500 ms when GENERIC_CMD6_TIME is 0" | 500 ms only for EXT_CSD_REV < 6; for REV >= 6 it is 10 ms x EXT_CSD[248] with no special case for 0 | Linux S5 lines |
| 4 | §5.3 step 4, CMD13 busy predicate | "state is no longer prg (7) and READY_FOR_DATA is set [M]" | READY_FOR_DATA = 1 AND CURRENT_STATE = tran [V-sec]; the old form turned out to be U-Boot's general busy poll [V-sec], so it was not wrong, only weaker and untagged as to origin | Linux S7, S4; Zephyr S8; U-Boot S10 |
| 5 | §5.4 HS200 sequence | "wait busy; raise clock <= 200 MHz; CMD13 with HS200 timing" | wait busy; CMD13 with HS200 timing; then raise the clock | S1 §6.6.2.2 steps 4-5, F28 |
| 6 | §5.10 steps 1 and 6 | "CMD push-pull" in pre-boot; "wait >= 56 clocks (N_CD)" | host uses push-pull for the boot operation (pre-boot is listed as open-drain in T5); after boot: open-drain, <= 400 kHz, N_CD = 56 clocks including N_SC = 8 slow clocks before CMD1 | S1 T5, §6.3.3, F20, F54-F56 |
| 7 | §3.6 typical CSD | "TAAC 0x27, ... CCC 0x0F5 [M]" given as typical | values of a real part: TAAC 0x4F, CCC 0x8F5 [V-ds]; the old pair kept as [M] | S9 |
| 8 | §3.8 N_SC | "meaning ... UNKNOWN" | bus mode change push-pull -> open-drain after boot, to CMD1 | S1 F56 (rendered page) |
| 9 | §3.2 CMD7 deselect | "returns no response [M]" | S1 silent; host expectation "no response" [V-sec]; device behaviour [M] | S1 T49 note 1, T60; Linux S4 |
| 10 | §3.7 BUS_WIDTH read-back | "real devices are said to return it [M]" | the value table of one real part shows 0x02 at index 183 [V-ds]; that this is a read-back is an interpretation | S9 |
| 11 | §3.7 EXT_CSD_REV | "4 = obsolete (4.4)", list ends at 8 | S1 only says "obsolete"; "(4.4)" now rests on U-Boot [V-sec]; value 9 = 5.1B added [V-sec] | S1 T139; Linux S5; U-Boot S10 |
| 12 | §3.8 Zephyr | "sd_delay(10) (milliseconds [M])" | milliseconds [V-sec] | Zephyr S8 |
| 13 | §5.5 bus test, 1-bit pattern | "1-bit: 0x80" | kept, with the note that §6.6.4 asks for at least two bytes (send 0x80 0x00) | S1 §6.6.4, T8, A.6.3 |

### 9.4 Tag changes

- [M] -> [V]: bit / nibble order on the DAT lines (F7).
- UNKNOWN -> [V]: meaning of N_SC (F56).
- [V-sec only] -> [V by inference] + [V-sec]: EXT_CSD index 0 is the first byte received.
- [M] -> [V-sec]: CMD13 "busy finished" predicate (stricter Linux/Zephyr form adopted, the
  old form traced to U-Boot); `sd_delay` unit; host-side "no response" for a CMD7 deselect.
- [M] -> [V-ds]: 4 MB boot partitions as a typical BOOT_SIZE_MULT (one part); BUS_WIDTH
  read-back ([V-ds] for the printed value, interpretation as read-back is mine).
- [M] -> [A built on V facts]: CMD0 at <= 400 kHz reaches a device left in HS200/HS400.
- [V-sec "summary"] -> [V-sec "exact lines requested"]: all Linux and Zephyr constants.
- Downgraded: only the remark "(4.4)" for EXT_CSD_REV 4 (from [V] to [V-sec]: T139 says just
  "obsolete", U-Boot supplies the 4.4). No other [V] statement had to be downgraded: every [V] citation of §2-§5 that names a table was looked up in that table, and
  the section citations were looked up in the PDFKit text of the cited section; all were found.

### 9.5 Material added in this pass

§2.1 bit order and R2 CRC coverage; §3.2 state changes without a command (F27); §3.7 register
values of a real part and the full list of Linux revision gates; §4.2 note on CMD6 bits [2:0];
§4.3 extra BOOT_WP rules and the A.11 worked example (0x8D); §4.5 list of one-time-programmable
fields; §5.1 basis for the low-speed CMD0 and the boot lock-out caveat; §5.2 CMD3 / RCA / order
details and the "at most 20 MHz without CSD" remark; §5.5 Linux bus-test behaviour; §5.9
hand-over trap (PARTITION_ACCESS survives without a CMD0); §5.10 boot timing picture and clock
evidence; §5.13 porting warning (Zephyr and Linux enable the cache); §4.4 Linux always sets
ERASE_GROUP_DEF; §3.7 Linux naming trap for bytes 236 / 237; §2.3 addressing trap after
partitioning; §3.8 timeout calibration against a real part; §7.3 model rules for CMD12, CMD6,
CMD7; §8 items 23-27; additional editorial slips of S1 in §1.

### 9.6 Still unverified after this pass

1. JESD84-B51A and JESD84-B51B were not read; only "EXT_CSD_REV 9 = 5.1B" (Linux and U-Boot)
   and "changed CID year rule" (Linux) are known [V-sec]. JESD84-B50 / B451 were not read either.
2. Device behaviour on a CMD7 deselect (response or not) and on addressed commands with a
   foreign RCA: [M].
3. CMD13 between CMD23 and CMD18/CMD25: UNKNOWN.
4. CMD6 write to a read-only byte of the modes segment: UNKNOWN (model assumption [A]).
5. Power-fail atomicity of PARTITION_CONFIG / BOOT_BUS_CONDITIONS updates: UNKNOWN.
6. BOOT_WP: whether a first write with bits 4 and 2 = 0 freezes them; what a write with
   bit 2 = 0 does once a boot area is permanently protected: UNKNOWN.
7. Whether CMD0 0xF0F0F0F0 lifts the boot-mode lock-out after a failed boot initiation: UNKNOWN.
8. Maximum clock during the boot operation (26 / 52 MHz by BOOT_MODE) and the amount of data
   streamed when the user area is the boot source: [A].
9. Exact start point of N_SC and the split "8 + 48" of N_CD: my reading of F56 / F20. Clock
   frequency and CMD driver mode before and during the boot-initiating CMD0 of the alternative
   boot mode: UNKNOWN.
10. Maximum N_AC in HS200/HS400: UNKNOWN.
11. That a CMD0 at <= 400 kHz recovers a device from HS200/HS400: [A], not tried on hardware.
12. Typical values other than the one real part read (TAAC 0x27, CCC 0x0F5): [M]. Worst-case
    busy and power-up times of the actual part: need its datasheet.
13. All Linux / Zephyr / U-Boot facts are [V-sec] (fetch tool, exact lines requested for Linux
    and Zephyr, a described summary with short excerpts for U-Boot; no local copy).
    The conditions under which Zephyr adds each voltage flag to the CMD1 argument, Linux's
    write policy for BOOT_WP, the condition guarding Linux's cache enable, how Linux's CMD1
    polling helper spaces its polls, and whether Linux's CMD1 voltage mask can contain bit 31
    were not examined ([M] where the note states them).
14. All [A] items (software timeout recommendations, error recovery procedure, A/B guidance,
    minimal ROM sequence, R1 masks, the behavioural model and its fixture defaults) remain
    derivations of the authors, not statements of the standard.
15. Whether the target SoC's host controller supports boot mode: other research note.
