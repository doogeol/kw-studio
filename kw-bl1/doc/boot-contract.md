# Boot contract 1.0: ROM code, BL1, firmware

Three separate projects implement this specification, each with its own code: the **ROM code** (first stage, never changed after
tape-out), the **BL1** (optional second stage, runs from RAM, replaceable in the field) and the **firmware**. Nothing else connects
them. Each project copies the numbers into a header of its own and tests them against the byte vectors of section 10.

The chain promises **integrity** (CRC-32) only. A signature check is a defined hook (2.4). The result must not be called secure boot.

## 1 Conventions

- Offsets are bytes from the start of the object. All fields are little endian. Block = 512 bytes. RND(x) = x rounded up to a multiple of 512.
- CRC-32 = the CRC of IEEE 802.3 / zlib: reflected polynomial 0xEDB88320, start 0xFFFFFFFF, result inverted. Vectors: end of section 10.
- Slots: **1** BL1 copy A, **2** BL1 copy B, **3** firmware copy A, **4** firmware copy B. Pair = the two slots of one type. Slot
  numbers are the only names of storage places that cross a project boundary.
- Loader = ROM or BL1. Chip table = the numbers a chip fixes (bases and sizes of code RAM and data RAM, cores, accepted CPU kinds,
  chip id, ROM version, loader area, media, line format of the stream, supply ramp of the eMMC, whether a watchdog runs from reset,
  whether RAM survives a warm reset); each project holds its own copy. 9.3 is the placeholder chip of the examples.
- Reserved = a writer writes 0, a reader ignores it.

## 2 Image

### 2.1 Content of a slot (= the image file a packing tool writes)

| Offset | Size | Content |
|---|---|---|
| 0x0000 | 512 | header block: header (2.2) in bytes 0..127; bytes 128..511 ignored, written as 0xFF |
| 0x0200 | 512 | state record (2.5); a packing tool writes 0xFF unless told otherwise |
| 0x0400 | 3072 | ignored, written as 0xFF |
| 0x1000 | RND(payload_size) | payload: the bytes copied to `load_addr`; padding 0x00 |
| 0x1000 + RND(payload_size) | RND(sig_size) | signature block (2.4); absent when `sig_size` = 0 |

One load region, no compression, no relocation.

### 2.2 Header, 128 bytes

| Off | Size | Field | Value and rule |
|---|---|---|---|
| 0 | 4 | magic | 0x474D494B (bytes 4B 49 4D 47, "KIMG") |
| 4 | 1 | hdr_version | 1 |
| 5 | 1 | type | 1 = BL1, 2 = firmware |
| 6 | 1 | cpu | CPU kind the payload is compiled for (9.1) |
| 7 | 1 | n_ids | number of valid entries in `ids`, 1..8 |
| 8 | 2 | flags_opt | features a loader may ignore. None defined: 0 |
| 10 | 2 | flags_req | features a loader must implement; a loader refuses every bit it does not know. None defined: 0 |
| 12 | 4 | payload_size | bytes of payload, 8 .. slot size - 4096 |
| 16 | 4 | load_addr | RAM address of payload byte 0; multiple of 4 |
| 20 | 4 | entry | Cortex-M: address of the image's vector table (word 0 initial stack pointer, word 1 first instruction with bit 0 set). RISC-V: address of the first instruction. A multiple of 4 on every CPU. Inside [load_addr, load_addr + payload_size - 8] |
| 24 | 4 | version | compared as an unsigned number; a later release has a higher one |
| 28 | 4 | rollback | anti-rollback level; refused when lower than the loader's floor (4.6). 0 when unused |
| 32 | 4 | min_bl1 | firmware: 0 = may be started by the ROM directly; otherwise only by a BL1 whose `version` is >= this. A firmware that must not run without a BL1 states at least 1 (4.1). BL1 images: 0 |
| 36 | 2 | min_rom | lowest ROM version the image runs with; 0 = any. ROM versions are counted across all chips (9.2) |
| 38 | 2 | sig_size | bytes of the signature block, 0 = none, at most 4096 |
| 40 | 4 | stamp | free (build number, date); a tool changes it to avoid a forbidden `hdr_crc` (2.5) |
| 44 | 4 | payload_crc | CRC-32 of the `payload_size` payload bytes |
| 48 | 32 | ids[8] | where the image runs: per entry 2 bytes chip id, 2 bytes board id (0 = every board of that chip). Unused entries 0 |
| 80 | 44 | reserved | 0 |
| 124 | 4 | hdr_crc | CRC-32 of bytes 0..123 |

Written by the packing tool of the image's project, never changed afterwards. Read by ROM, BL1 (firmware images), updater.

### 2.3 Checks of a loader, in this order; the first failure is the slot's reject code

| Code | Check |
|---|---|
| 0x10 | header block cannot be read; stream: the state block cannot be read; SPI NOR: the repeat check of 3.2 fails |
| 0x11 | magic |
| 0x12 | hdr_version is not 1 |
| 0x13 | hdr_crc |
| 0x14 | type is not the type looked for (stream of the ROM: not 1 or 2; stream of a BL1: not 2) |
| 0x15 | flags_req has an unknown bit |
| 0x16 | cpu is not a kind the chip accepts |
| 0x17 | no entry i < min(n_ids, 8) with ids[i].chip = chip id and (ids[i].board = 0 or the loader's board id = 0 (unknown) or equal) |
| 0x18 | range: payload_size outside 8 .. slot size - 4096; T = RND(payload_size) + RND(sig_size) > slot size - 4096; load_addr not a multiple of 4; [load_addr, load_addr + T) not inside the loader's window (6); entry misaligned or outside; sig_size > 4096 |
| 0x19 | min_rom > version of the ROM; skipped by a BL1 that does not know the ROM version (8, item 5: `rom` = 0) |
| 0x1A | min_bl1: the ROM refuses a firmware with min_bl1 != 0; a BL1 refuses min_bl1 > its own version |
| 0x1B | rollback < floor (loaders built with a floor only) |
| 0x20 | payload or signature block cannot be read (T bytes from slot offset 0x1000 to load_addr) |
| 0x21 | CRC-32 of the loaded payload_size bytes is not payload_crc |
| 0x22 | signature hook refuses, or the loader demands a signature and sig_size = 0 |

Other codes: 0x00 slot not examined, 0x01 slot started, 0x02 passed 0x10..0x1B and was not loaded. Whole blocks are read, so T, not
payload_size, decides what RAM is written. Arithmetic must not wrap: sizes are tested before they are added.

The state block is read after the header has passed 0x11 to 0x1B, on SPI NOR after the repeat check of 3.2. In a storage slot a
state block that cannot be read is no reject: the slot is usable and none of its words counts as set (4.1). A loader uses no byte of
a read that failed. In a stream it is 0x10.

### 2.4 Signature block (no scheme is defined in 1.0)

Bytes 0..1 scheme (0 invalid, 1..0x7FFF for later revisions, 0x8000..0xFFFF private), bytes 2..3 length of the scheme data, then the
data. The block is loaded behind the padded payload, at load_addr + RND(payload_size); payload_crc does not cover it. Every scheme
covers header bytes 0..123 and all payload bytes, never the state record. The hook runs after 0x21 passed, before the jump, and gets
the header as the loader checked it, never a second read of the medium (so it works for a stream too). A loader without hook ignores
the block (integrity only); flags 3 and 4 of 5.2 say whether a hook accepted a signature block.

### 2.5 State record, slot offset 0x200: 32-bit words bound to the image by its `hdr_crc`

| Off | Word | Set when it equals | Meaning | Written by | Read by |
|---|---|---|---|---|---|
| 0 | confirm | hdr_crc ^ 0x4B4F4B4F | the image ran and was accepted | the running firmware (4.3), or a provisioning tool | ROM, BL1, updater |
| 16 | trial | hdr_crc ^ 0x4C495254 | BL1 shall try this unconfirmed image | updater or tool | BL1, updater |
| 32, 48, 64, 80 | tried[0..3] | hdr_crc ^ 0x44495254 | trial start number 1..4 has happened | BL1 before it loads the image; the updater, tried[0] only, after a trial through the request came back (4.3) | BL1, updater |

Every other value means "not set"; the rest of the block is ignored. Each word has a 16-byte unit of its own: a medium that allows
one program per 16-byte unit between two erases is enough [A: NOR parts with built-in ECC; data sheet of the chosen part]. A record
of another image never applies, whatever an erased medium reads (0x00 or 0xFF). Words are only ever set: on NOR by programming the
erased word, on eMMC by reading the block, changing the word and writing the block (reliable write where the device has it). A torn
write leaves "not set". A packing tool never emits a header for which one of the three set values is 0 or 0xFFFFFFFF (it changes
`stamp`). The ROM reads word 0 only. Example: E9.

A state block that cannot be read counts as "no word set". BL1 writes no tried word into it. The updater shows the slot as usable
without a mark (reject 0x10), protects it like a slot it cannot read at all, does not put it on trial, and writes the block anew
(0xFF and the confirm word) only when the image in it runs and confirms itself.

## 3 Storage

| Medium code | Slot 1 | Slot 2 | Slot 3 | Slot 4 |
|---|---|---|---|---|
| 1 eMMC, boot areas | boot area 1, byte 0 | boot area 2, byte 0 | boot area 1, byte 0x10000 | boot area 2, byte 0x10000 |
| 2 eMMC, user area | 0x100000 | 0x110000 | 0x120000 | 0x190000 |
| 3 SPI NOR | 0x000000 | 0x010000 | 0x020000 | 0x090000 |
| 4 UART stream | one image file of either type, no slot (3.3) | | | |

Slot size: BL1 0x10000 (64 KiB), firmware 0x70000 (448 KiB). Largest payload + signature: 61,440 and 454,656 bytes. A ROM is built for
the media of its chip: one eMMC layout (1 or 2) or none, SPI NOR or not, the stream or not; its board configuration fixes the order.

**3.1 eMMC as the ROM uses it (frozen).** After the controller reset and the supply ramp of the device (chip table; at least 74
clocks): CMD0, sent whatever DAT0 shows; CMD1 with argument 0x40FF8080 until bit 31 of the answer (bit 30 = sector addressing, else
byte addressing; a device that stays silent is asked again after a new CMD0, 50 times); CMD2; CMD3 (RCA 1); CMD7. One data line, at
most 400 kHz until CMD7, then at most 20 MHz. Boot area n: CMD6 0x02B30700, then CMD6 0x01B30n00, each followed by CMD13 (no
SWITCH_ERROR, state tran). Reads: CMD17, one block. With sector addressing, a block whose number is a multiple of 512 is read only
after a CMD17 of the second block behind it, whose data are dropped: a device that takes byte addresses refuses that one. (Not of the
next one: behind the header of slot 1 or 2 that is the state block, which need not be readable, 2.3. A BL1 reads no such header and
may take the next one.) A device that
answers byte addressing is tested before its first read: after CMD7 (layout 1: with boot area 1 selected) CMD17 with the argument
N + 1, N = the first block of the lowest slot the loader reads (ROM: slot 1, argument 1 or 2049; BL1: slot 3, argument 129 or 2305).
If data come, the device counts sectors and the medium is given up for this attempt (CMD0); else the identification is done once more
from the controller reset. After any error: once more from the controller reset. Last command before the jump: CMD0. Not used: boot
operation mode, EXT_CSD, BOOT_PARTITION_ENABLE, the reset pin.

What the device and its provisioning must keep for the life of the product:

- 512-byte sectors. A device with native 4 KiB sectors keeps its emulation on: USE_NATIVE_SECTOR, a one-time switch, removes CMD17 [V].
- A device with byte addressing answers CMD17 at an address that is no multiple of 512 with an address error and without data [A];
  the test above relies on it.
- Layout 1: boot areas of at least 512 KiB (BOOT_SIZE_MULT >= 4) without permanent write protection.
- Layout 2: WR_REL_SET bit 0 = 1 (EXT_CSD[167], written once, before the partitioning is completed) and the cache off, or flushed
  between the steps of 4.2. Without it a power cut during ANY later write to the user area may damage sectors written earlier, the
  confirmed slot included [V]; 4.4 then does not hold and nothing repairs it in the field.
- A firmware that uses HS200 or HS400 leaves that mode before a reset it asks for. That CMD0 at 400 kHz brings the device back
  after an unplanned reset is assumed [A]; if the chosen part does not, the board ties its reset input to the SoC reset.

**3.2 SPI NOR as the ROM uses it (frozen).** 0xAB (wake from deep power-down), 1 ms, 0x66 and 0x99 (reset), 0x05 until bit 0 is
clear (at most 500 ms), 0x03 with three address bytes. The board resets the chip together with the SoC, or the firmware never leaves
it in 4-byte address, continuous-read or QPI mode: the ROM cannot end those ([A] that 0xAB and the reset pair work on the chosen
part). The part erases in units of 4 KiB (0x20) inside the slots: the head of a slot is erased alone (4.2).

The part holds at least 1 MiB. A smaller one ignores the upper address bits and shows its content again, so for a header that passed
0x11 to 0x1B ROM and BL1 read the block at the header's address XOR 0x80000 (slot 1: 0x080000, slot 2: 0x090000, slot 3: 0x0A0000,
slot 4: 0x010000) and refuse the slot with 0x10 if that read fails or if bytes 0..3 and 124..127 there equal magic and hdr_crc of the
header. Slots 2 and 4 are each other's place: the same header in both is refused in both.

**3.3 Stream.** The ROM sends `?` (0x3F) whenever it is ready for the next 512 bytes of the image file: block 0 first, then every
block in order to the end of the file. It waits 2 s for the first byte of a block and 1 s for each further one. The sender waits for
each `?` and then sends exactly the next 512 bytes; it never sends unasked, so the ROM needs neither a receive FIFO nor a flow
control line, whatever its clock. In place of a `?` the ROM may answer `E` (0x45) and the reject code; after the last block it
answers `K` (0x4B) just before the image starts, or `E` and the code. Line format: chip table. The stream of a BL1 (4.1) works the
same way and takes a firmware image only: a BL1 image is refused with 0x14.

**Fixed for ever by a ROM:** its media, the table above, 3.1 to 3.3, 2.1 to 2.3, word 0 of 2.5, the ROM's part of 4.1, sections 5
to 7. **Free to change with a new BL1:** where it looks for the firmware pair (default: the table above, so one firmware file serves
both paths; another place needs a medium code of its own, 5.2), the number of trial starts, bus speed, added checks.

## 4 Selection, trial, confirmation

**4.1 Rule (ROM and BL1).** A slot that passes 0x10..0x1B is *usable* and gets a class:

- **T** on trial. ROM: the request (5.3) names the slot. BL1: confirm not set, trial set, fewer than N tried words set (N = 1; a BL1 may be built with up to 4).
- **C** confirmed: confirm set (and not T).
- **U** unconfirmed: everything else, also a slot whose state block cannot be read.

Order inside a pair: T, C, U; inside a class the higher `version`; equal: the lower slot number. A loader loads in that order
(0x20..0x22); the first image that passes is started. BL1 sets the next tried word and reads it back before it loads a T slot; if that
fails the slot counts as U. `how` (5.2) = 1 if confirm is set, else 2 for class T, else 3 (last resort).

ROM, for each medium in its order, two passes over both pairs. **Pass 1** takes classes T and C only: the BL1 pair, then the firmware
pair (direct path: `min_bl1` = 0). **Pass 2** takes every usable slot, again BL1 pair, then firmware pair. So an unconfirmed image
of either type starts only when no requested and no confirmed image of that medium does: a new BL1 that failed its trial, or whose
header was completed just before a power cut, never hides a confirmed firmware. Then the next medium; then the stream; then all
again, for ever. A firmware that must not run without a BL1 states `min_bl1` >= 1.

BL1: the firmware pair in one pass (T, C, U); then its own stream, if built. A BL1 that went through its sources once and started
nothing (a) asks for a system reset at once if it is on trial itself (`bl1_how` = 2): the request is consumed, so the confirmed BL1
or the direct path starts next; (b) otherwise, if it has no stream of its own, writes the request "recovery" (5.3, examples R4 and R5) after
a few rounds and asks for a system reset, so that the stream of the ROM is reached.

**4.2 Who writes.** The ROM never writes to storage. BL1 writes tried words only. Everything else is written by the firmware's updater or by
a provisioning tool, in this order for a slot: (1) destroy the header (NOR: program the 128 header bytes to 0, then erase the first
4 KiB; eMMC: write zero blocks 0 and 1), (2) payload and signature block, read back and compare the CRC, (3) state record, (4) header
block last. Rules of a writer:

- It never touches the slot its own system was started from (`fw_slot`, `bl1_slot` on `medium`) except to set its confirm word.
- It starts (1) only while that slot is confirmed (an operator may override this, for a target that is not confirmed), and it never
  destroys a confirmed slot whose partner in the pair is not confirmed.
- A system that was not started from the medium it writes (stream, another medium) has no such slot: of a pair it takes the slot
  that is not confirmed, else the one with the lower version, else copy B.
- Both BL1 copies must serve both firmware copies. A firmware with `min_bl1` = v is written only if no usable BL1 slot holds a
  version below v; a BL1 is not written if its version is below the `min_bl1` of a usable firmware slot. To get there, a confirmed
  BL1 may be copied into the other BL1 slot with its confirm word set in advance (the same bytes are already proven).

**4.3 Trial.** The updater writes the new image into the other slot with the trial word set, writes the request (slot, watchdog seconds),
resets. Behind a BL1 the trial word alone is enough: any reset after the installation starts the trial, and without a request the
watchdog seconds are the default of the BL1 build (5.3); where that is 0 or the chip has no watchdog, a new image that hangs stands
until something resets the chip. An image the ROM loads (BL1; firmware on the direct path) is started once through the request, an image BL1 loads through the
trial word; the loader that starts an image on trial arms the watchdog with the seconds of the request where the chip has one (5.3).
The started firmware tests itself and sets the confirm words: first that of the BL1 slot when `bl1_how` is 2 or 3, then that of its
own slot (a cut between the two leaves a confirmed BL1 with an unconfirmed firmware, which starts; the other order could drop the BL1
without a trace). Without the confirmation the confirmed image starts again: at the next reset, or, behind a BL1 built with N > 1,
after N trial starts. A pair without a confirmed image has nothing to return to: its highest usable image starts, the failed one
included (4.4). The updater of the image that is back learns that the trial came back (a request bit of its own, 5.3) and sets
tried[0] of the image that failed if no BL1 has, so that both paths leave the same record: "trial set, tried, not confirmed" is
never tried again by mistake. To try the same image again the updater writes a new state record (NOR:
erase the head, write state and header; the payload stays) or installs it again. One stage is on trial at a time. To keep a lower
version, the updater destroys, in the start that confirms and after the confirm word, the header of the other confirmed slot if that
one would win at the next reset: a higher version, or the same version in the lower slot with another `hdr_crc`. A start in which the
updater found the slot already confirmed, or cannot read its state block either, tidies nothing, whatever `how` says: the image was
confirmed or may have been, and a loader may have failed to read the record that one time. A device fresh from the factory needs no record (class U starts in pass 2) and confirms itself; a tool may write confirm in advance.

The request needs RAM that survives a warm reset (or another carrier named in the chip table). Without one, images loaded by the ROM
cannot be tried: installing one means writing confirm in advance, without automatic return.

**4.4 Power cut.** "Confirmed" = the image pass 1 finds. A device without any confirmed image starts its highest usable one (pass 2).

| Cut during | Slot afterwards | Next start |
|---|---|---|
| (1) to (3) | header destroyed or absent | confirmed |
| (4) header | torn: 0x13; complete: usable, unconfirmed | confirmed; BL1 path with trial set: BL1 starts the trial |
| request written, before the reset | unchanged: usable, trial set, no tried word | image the ROM loads (BL1; firmware on the direct path): confirmed (a power cut loses the request); the updater asks again. Firmware behind a BL1: the BL1 starts the trial through the trial word, with the seconds of the request if it survived, else the default of its build (5.3) |
| BL1 sets tried | NOR: not set, or set. eMMC with reliable write: old or new block; plain write: a block of any content, or one that cannot be read | not set: trial again. Set: counted as one trial start; when N are counted, confirmed starts. No word set in the content: class U, confirmed starts. Cannot be read: class U; confirmed starts. Then install again |
| trial running | BL1 path: tried set. Request path: unchanged until the returning firmware sets tried[0] | confirmed (a BL1 with N > 1: the trial again until N tried words are set) |
| confirm | NOR: not set, or set. eMMC with reliable write: old or new block; plain write: a block of any content, or one that cannot be read | not set: as a failed trial; the image is intact. Set: confirmed. No word set in the content: class U. Cannot be read: class U. A confirmed image of the pair starts; if there is none, the image starts as last resort (`how` 3) and its confirmation writes the state block anew |

Layout 2 keeps these rows only on a device prepared as 3.1 says.

**4.5 Wear.** A start writes nothing, with one exception: a tried word, which a BL1 sets before it loads an image on trial, or the
updater after a trial through the request came back (4.3). An update writes each payload block of one slot once, the header block twice
and the state block up to four times (emptied, trial word, tried, confirm), once more per further trial start; on NOR the head is
erased once and each word is programmed once.

**4.6 Anti-rollback (optional).** One floor per image type. A loader built with floors refuses `rollback` < the floor of the image's
type. The floors live where software cannot lower them (chip table: OTP or none); the floor of a type is raised only after an image
of that type was confirmed.

## 5 Shared block: the first bytes of data RAM

Base D = base of data RAM. Size 48 + 12 x (cores - 1), rounded up to 8. No image places anything else there; start code does not clear it.

| Off | Size | Field | Writer |
|---|---|---|---|
| 0 | 4 | vectors: relay word (5.5) | ROM writes 0 at reset (core 0, on every CPU); then the image that takes over exceptions |
| 4 | 32 | information block (5.2) | ROM; BL1 changes the fields marked B and renews the CRC |
| 36 | 12 | request (5.3) | firmware; a BL1 that asks for recovery (4.1); each stage clears its part |
| 48 | 12 each | gate of core 1, 2, ... (5.4) | firmware core 0 and the parked core; never a loader |

### 5.2 Information block

| Off | Size | Field | Meaning |
|---|---|---|---|
| 4 | 4 | version | 1: version of this whole section 5 and of 6 and 7. Never moves |
| 8 | 4 | rom | chip id << 16 \| ROM version |
| 12 | 1 | medium (B) | storage medium (code of section 3) of the slots named in `bl1_slot` and `fw_slot`. The ROM writes the medium it loaded from; a BL1 that loads the firmware from storage writes the medium it used. A BL1 that finds no storage medium here (it came by stream, or no ROM ran) searches every storage medium of its build, in the order of its board. 4 only if every started image came by stream. A loader that keeps the firmware pair outside the table of section 3 writes a code of its own, 0x10 or higher |
| 13 | 1 | reset | reason: 0 unknown, 1 power-on, 2 reset pin, 3 watchdog, 4 software request, 5 lock-up, 6 brown-out, 0x80.. chip specific |
| 14 | 1 | cores | cores the ROM knows = gates + 1. A firmware releases only cores below this number and keeps the gates of all of them free |
| 15 | 1 | flags (B) | bit 0 a request (bits 7:0) was consumed; 1 recovery was asked for and not served yet; 2 a watchdog runs at the jump, whoever started it; 3 the BL1 image carried a signature block that a hook accepted; 4 the same for the firmware image; 5 the clock tree differs from the reset state |
| 16 | 1 | bl1_slot | 1 or 2; 0 = no BL1 ran, or it came by stream (`bl1_how` = 4) |
| 17 | 1 | bl1_how | 0 none, 1 confirmed, 2 trial, 3 last resort, 4 stream. 3 does not say that confirm is not set: the loader may not have been able to read the record |
| 18 | 1 | fw_slot (B) | 3 or 4; 0 = stream |
| 19 | 1 | fw_how (B) | as bl1_how |
| 20 | 4 | reject[4] (B: 2, 3) | reject code (2.3) of slot 1, 2, 3, 4. Entries 0 and 1 are the ROM's, from the storage medium it opened last. Entries 2 and 3 are from the loader that looked for the firmware last (a BL1 writes over the ROM's), from the storage medium that loader searched last. The halves name one medium unless a BL1 that came by stream searched storage itself. A slot nobody looked at on that medium reads 0x00; one examined twice has the later code. For a reader that wants to know which slot is good only `bl1_slot`, `fw_slot` and the two `how` fields count |
| 24 | 4 | bl1_version | `version` of the started BL1, 0 if none |
| 28 | 4 | clk_hz (B) | CPU clock at the jump in Hz; the ROM writes its reset clock or 0 = unknown |
| 32 | 4 | crc | CRC-32 of bytes 4..31, by the last writer |

A reader accepts the block only if it implements `version` and the CRC fits; else it behaves as if no loader had run (no gates, no
relay: one core, no update). Unknown values of reset, how, reject and unknown flag bits are tolerated; an updater refuses to write
on a `medium` it does not know. A BL1 never changes a block whose `version` it does not implement (8).

### 5.3 Request

| Off | Size | Field |
|---|---|---|
| 36 | 4 | magic 0x3151524B ("KRQ1") |
| 40 | 4 | cmd: bits 1:0 try BL1 slot (0 none, 1, 2); 3:2 try firmware slot (0 none, 1 = slot 3, 2 = slot 4); 4 recovery (stream) instead of storage; 7:5 reserved; 15:8 watchdog seconds for a trial start, 0 = none named; 31:16 owned by the firmware |
| 44 | 4 | check = ~cmd |

Valid = magic and check fit. The ROM reads it once at reset, then clears bits 7:0 and renews check (invalid: clears magic) before it
touches a medium: these bits act in one start only.

- **Seconds.** Bits 15:8 stay in place for a BL1. The loader that starts an image on trial (`how` = 2) arms the watchdog with them
  where the chip has one: the ROM for an image the request names, a BL1 for a firmware it starts through the trial word. A BL1 takes
  the bits at its start and clears them (check renewed). Seconds alone start nothing. A BL1 that finds no seconds (the field is 0, or
  no valid request is there: a trial it starts after a power cut, or a second start of N) uses the default of its build, 0 = none
  unless the product sets one.
- **Recovery.** By request the ROM offers the stream alone for 10 rounds (at least 20 s) and from then on tries storage again in
  every round: a request sent by mistake, or by a BL1 without firmware, cannot stop an unattended device. A strap holds storage off
  as long as it is set. A ROM without stream sets flag 1 and goes on with storage. A BL1 that asks for recovery (4.1) writes cmd =
  bit 4 alone if no valid request is there (R4); over a valid request it sets bit 4, keeps bits 31:16 and writes bits 15:0
  otherwise as 0 (R5).
- **Bits 31:16** pass through the loaders: no loader changes them in a valid request, also not a BL1 that writes the recovery
  request. The firmware reads the request at its start, then clears bits 15:0 and every bit of its own that has done its work.

A writer with a data cache cleans the block to RAM before the reset.

### 5.4 Parked cores and their release

After reset every core other than core 0 waits in the ROM, using registers only. Gate of core c (1..) at D + 48 + 12 x (c - 1):
+0 cmd, +4 ack, +8 entry (the address the core jumps to; on Cortex-M with bit 0 set). STOP = 0x53544F50, SEEN = 0x5345454E, GO = 0x474F4F4F.

Parked core: (a) reads cmd until it is STOP; (b) writes ack = SEEN and reads cmd, repeatedly, until cmd is GO; (c) memory barrier
(RISC-V: also `fence.i`), reads entry, jumps there with its core number in r0 / a0, interrupts masked, stack pointer undefined.
Firmware, core 0: ack = 0, cmd = STOP (barrier after each), release the core from hardware reset if the chip holds it, wait a bounded
time for ack = SEEN, entry = address, barrier, cmd = GO. A core the ROM does not know (number >= `cores`) never leaves the ROM.
Loaders never write a gate. A firmware with a data cache cleans a gate word to RAM after each write. The protocol rests on two
facts of the chip table: a reset reaches every core, and RAM may be read before it was written (a chip with ECC or parity RAM
initialises the shared block in its ROM at power-on, before any core reads it).

### 5.5 Relay word (CPUs without a vector base register, e.g. Cortex-M0)

Every ROM vector except reset reads the word at D: 0 = the ROM handles the exception itself (reset); otherwise it is the address of a
word-aligned table of handler addresses indexed by the exception number (16 + up to 32 entries), and the ROM jumps to that handler
with LR and the stacked frame untouched (r0, r1 are free: they are stacked). One word serves all cores. An image writes it before it
unmasks interrupts and writes 0 before its table goes away.

## 6 Memory

| Region | Who may write |
|---|---|
| shared block | section 5 |
| loader data area: last 4096 bytes of data RAM | stack and variables of ROM, then of BL1; free for the running firmware, lost at a reset |
| rest of data RAM | no loader; it survives a warm reset if the hardware keeps RAM |
| loader area: last L bytes of code RAM (chip table; 16384 on the placeholder chips) | the ROM loads BL1 here; BL1's whole image lives here |
| rest of code RAM | whoever loads an image |

Window of 0x18: ROM = all of code RAM; BL1 = code RAM below its own image (a firmware that reaches the loader area starts only
directly). Once started, the firmware owns everything but the shared block.

## 7 State at the jump

| Item | Cortex-M | RISC-V (RV32, machine mode) |
|---|---|---|
| Registers | r0 = D, r1 = 0x4342574B; MSP = word 0 of the table at `entry`; pc = word 1; rest undefined | a0 = D, a1 = 0x4342574B; pc = `entry`; sp, gp, tp undefined |
| Mode | Thread, privileged, MSP, PRIMASK = 1, CONTROL = 0 | mstatus.MIE = 0, mie = 0 |
| Vector base | the ROM's (a BL1 puts it back): VTOR = ROM table where the CPU has VTOR; relay word 0 on every CPU; the image installs its own | the ROM's (a BL1 puts it back): mtvec; relay word 0; the image installs its own |
| Interrupt controller, timer | nothing enabled or pending by a loader; SysTick stopped | |
| Caches, MPU / PMP, FPU | off, as after reset | |
| Loaded code | visible to the core (barriers done) | visible to the hart (`fence.i` done); other harts: `fence.i` in the gate (5.4) |
| Clocks | reset state unless flag 5; then `clk_hz` holds the CPU clock | |
| Watchdog | not running unless flag 2; then it runs (armed by a loader for a trial, or running from reset on this chip) and the image serves it or stops it | |
| Storage | eMMC idle after CMD0, controller on; NOR deselected. The next stage starts both from reset | |
| Other cores | parked in the ROM (5.4) | |

A row with one entry holds for both CPU families (SysTick: Cortex-M; PMP: RISC-V).

## 8 Versions

1. A ROM never changes. Everything it reads or writes is frozen with it (end of section 3).
2. `hdr_version`: a loader accepts the versions it implements, a ROM 1.0 only 1. Later versions keep bytes 0..5. An image is packed
   in a version the ROM of its chip knows. Inside version 1, later revisions may give meaning to reserved bytes and `flags_opt` bits
   (old loaders ignore them) and to `flags_req` bits (old loaders refuse the image).
3. New firmware or BL1, old ROM: the image states its needs in `min_rom`, `min_bl1`; work-arounds are chosen by the ROM version in
   `rom` (5.2), which names one mask across all chips (9.2). 4.2 keeps both BL1 copies new enough for both firmware copies.
4. Old firmware, new ROM (new chip): the new ROM writes `version` 1 as long as sections 5 to 7 hold for it; additions go into
   tolerated values. A ROM that breaks them writes a higher `version`; older firmware and BL1 then do not rely on the block.
5. BL1 keeps every field it does not own and renews the CRC. It leaves a block whose `version` it does not implement untouched (the
   firmware then sees what the ROM wrote). Started without a valid block of this contract (r0, r1 or CRC wrong: debugger, test) it
   builds a version 1 block with `rom` = 0 and `cores` = 1. In both cases it does not know the ROM: it checks 0x17 against the chip id
   of its own build and skips 0x19. A firmware states the BL1 it needs in `min_bl1`.
6. This document: 1.x adds without breaking; 2.0 needs a new `hdr_version` or information `version`.

## 9 Numbers

**9.1 CPU kinds:** 0x01 Cortex-M0, 0x02 Cortex-M0+, 0x03 Cortex-M3, 0x04 Cortex-M4 (no FPU use), 0x05 Cortex-M4 with FPv4-SP (hard
float), 0x06 Cortex-M7 (no FPU use), 0x07 Cortex-M7 FPv5-SP, 0x08 Cortex-M7 FPv5-DP, 0x10 RV32IMC with Zicsr and Zifencei (ilp32).
A chip accepts every kind its CPU executes (a chip with a Cortex-M4F: 0x04 and 0x05; with a Cortex-M0+: 0x01 and 0x02).

**9.2 Identities (placeholders until real parts exist):** chips 0x4B01 "kwref_arm" (reference), 0x4B02 "kwref_arm_s" (derived: less RAM, fewer
cores), 0x4B03 "kwref_arm_m3" (reference, Cortex-M3); boards 0x0001 "ref_m0", 0x0002 "ref_m0_n" (derived), 0x0011 "ref_m3", 0x001A "ref_m3_n"
(derived). Chip ids 0 and 0xFFFF are never used. A silicon revision is no identity:
it shows in the ROM version, or a stage reads it from the chip. ROM versions are counted in one register across all chips of this
contract: every new mask, of whichever chip or revision, takes the next number (placeholders: kwref_arm = 1, its revision = 2, kwref_arm_s = 3,
kwref_arm_m3 = 4).
So `min_rom` and a work-around chosen by ROM version mean the same on every chip an image lists. Chip ids 0x4B70..0x4B7F are for test
chips inside the projects, never a real part. The names are labels of this document. An image fits a loader by the numbers in `ids`
alone (0x17); a project may use one of these names for a chip or board of its own that carries other numbers, and says in its tree
which of its chips and boards carry the numbers above.

**9.3 Placeholder chip of the examples:** ROM 0x00000000, 16 KiB; code RAM 0x10000000, 128 KiB; data RAM 0x20000000, 64 KiB (D =
0x20000000); loader area 0x1001C000..0x1001FFFF; 2 cores; accepts CPU kind 0x01; ROM version 1; reset clock 8 MHz; stream 115200 baud, 8N1; eMMC supply ramp 35 ms; no watchdog from reset.

**Placeholder chip kwref_arm_m3 (0x4B03):** the same memories, loader area, reset clock, stream and supply ramp as the chip above, 2 cores, no watchdog from reset;
accepts CPU kind 0x03; ROM version 4; media 1, 3, stream; RAM survives a warm reset. Its boards: 0x0011 with the slots in the boot areas of the
eMMC, 0x001A without eMMC, with the slots in SPI NOR; the ROM is built with board id 0. The addresses of its devices are no part of this
contract; the data sheet of the placeholder, `chip-kwref_arm_m3.md`, has them.

## 10 Examples

Headers are complete (bytes not printed are 0). Offsets 0x200 and 0x1000 as in 2.1. Placeholder chip of 9.3.

**E1** firmware 1.2 for chip 0x4B01, board 0x0001, confirmed.
```
00: 4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00
10: 00 00 00 10 00 00 00 10 02 00 01 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 24 12 26 20 28 78 6C 14
30: 01 4B 01 00 | 34..7B: 00 | 7C: 22 DC 78 BE
state 0x200: 6D 97 37 F5 (hdr_crc ^ 0x4B4F4B4F), rest FF
payload 0x1000: 00 00 01 20 09 00 00 10 FE E7 FE E7 FE E7 FE E7
```
Verdict: usable, confirmed; payload CRC-32 146C7828 fits; ROM (direct path) and BL1 start it with how = 1.

**E2** BL1 version 3 for chip 0x4B01, any board, never confirmed.
```
00: 4B 49 4D 47 01 01 01 01 00 00 00 00 10 00 00 00
10: 00 C0 01 10 00 C0 01 10 03 00 00 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 07 00 00 00 66 3F 07 5A
30: 01 4B 00 00 | 34..7B: 00 | 7C: 46 92 0D 0D
state 0x200: FF FF FF FF, rest FF
payload 0x1000: 00 00 01 20 09 C0 01 10 FE E7 FE E7 FE E7 FE E7
```
Verdict: usable, unconfirmed: started when the request names its slot (how = 2), or in pass 2, when no requested or confirmed image of the medium started (how = 3). Confirmed, word 0 reads 09 D9 42 46.

**E3** E1 with byte 0x18 changed from 02 to 03 (one bit of `version`). Verdict: reject 0x13 (header CRC): computed CBE71ABF, stored BE78DC22.

**E4** E1 with the last payload byte changed from E7 to 67. Verdict: header usable; after loading reject 0x21 (payload CRC): computed F9D4FB08, stored 146C7828.

**E5** E1 with the state word 0 = 09 D9 42 46 (the confirmation of E2: a stale record). Verdict: usable, unconfirmed: the word is not E1's hdr_crc ^ 0x4B4F4B4F.

**E6** firmware built for chip 0x4B7F only.
```
00: 4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00
10: 00 00 00 10 00 00 00 10 03 00 01 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 00 00 00 00 28 78 6C 14
30: 7F 4B 00 00 | 34..7B: 00 | 7C: 9A 67 2F 13
state 0x200: FF FF FF FF
payload 0x1000: 00 00 01 20 09 00 00 10 FE E7 FE E7 FE E7 FE E7
```
Verdict: on chip 0x4B01: reject 0x17 (identity).

**E7** firmware whose 8192 bytes at 0x1001F000 pass the end of code RAM.
```
00: 4B 49 4D 47 01 02 01 01 00 00 00 00 00 20 00 00
10: 00 F0 01 10 00 F0 01 10 03 00 01 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 00 00 00 00 78 56 34 12
30: 01 4B 00 00 | 34..7B: 00 | 7C: E8 71 B3 42
state 0x200: FF FF FF FF
payload 0x1000: 00 00 01 20 09 00 00 10 FE E7 FE E7 FE E7 FE E7
```
Verdict: reject 0x18 (range), before any payload byte is read. The example is no whole image file: only the first 16 of its 8192
payload bytes are printed, and `payload_crc` (12345678) belongs to no payload; the verdict falls before either is read.

**E8** firmware 2.0, needs BL1 version >= 2; identities (0x4B7F, any board), (0x4B01, board 0x0002).
```
00: 4B 49 4D 47 01 02 01 02 00 00 00 00 10 00 00 00
10: 00 00 00 10 00 00 00 10 00 00 02 00 00 00 00 00
20: 02 00 00 00 01 00 00 00 00 00 00 00 28 78 6C 14
30: 7F 4B 00 00 01 4B 02 00 | 38..7B: 00 | 7C: 1E 6F 8A 2E
state 0x200: FF FF FF FF
payload 0x1000: 00 00 01 20 09 00 00 10 FE E7 FE E7 FE E7 FE E7
```
Verdict: ROM with board id 0 (direct path): reject 0x1A. BL1 built for board 0x0002 or for every board (id 0): version 1 reject 0x1A, version 2 usable, unconfirmed. Every BL1 built for board 0x0001: reject 0x17 (identity is checked first).

**E9** E1 never confirmed, with its state record after one trial start by BL1 (words 16 bytes apart, 2.5).
```
state 0x200: FF FF FF FF FF FF FF FF FF FF FF FF FF FF FF FF
state 0x210: 76 8E 31 F2 FF FF FF FF FF FF FF FF FF FF FF FF
state 0x220: 76 8E 31 FA FF FF FF FF FF FF FF FF FF FF FF FF
```
Verdict: usable; trial word at 0x210 (hdr_crc ^ 0x4C495254), tried[0] at 0x220 (hdr_crc ^ 0x44495254), confirm not set. BL1 with N = 1: class U (the one trial start has happened). BL1 with N = 2: class T; it sets tried[1] at 0x230 to the same value before it loads. ROM: class U unless the request names the slot.

**I1** eMMC boot areas, power-on; BL1 slot 1 (confirmed, version 3) set 48 MHz and started firmware slot 3 (confirmed).
```
04: 01 00 00 00 01 00 01 4B 01 01 02 20
10: 01 01 03 01 01 02 01 02 03 00 00 00 00 6C DC 02
20: B9 71 6F 9C
```
Reading: valid (CRC over 0x04..0x1F); nothing to confirm.

**I2** direct path from SPI NOR, software reset with request R1: firmware slot 4 on trial, watchdog running; BL1 slots erased.
```
04: 01 00 00 00 01 00 01 4B 03 04 02 05
10: 00 00 04 02 11 11 02 01 00 00 00 00 00 12 7A 00
20: 84 28 B7 52
```
Reading: the firmware confirms slot 4 and serves or stops the watchdog.

**I3** fall-back: BL1 slot 2 failed its payload CRC, slot 1 started; firmware slot 4 has a bad header CRC, slot 3 started unconfirmed.
```
04: 01 00 00 00 01 00 01 4B 01 03 02 00
10: 01 01 03 03 01 21 01 13 03 00 00 00 00 12 7A 00
20: 04 70 DD 4A
```
Reading: reset by watchdog; the firmware confirms slot 3 after its self-test and reports slots 2 and 4.

**I4** I1 with byte 0x12 (`fw_slot`) 03 -> 04, CRC unchanged. Reading: invalid (computed F9A2DB79): as if no loader had run.

Requests (offset 0x24):
```
R1  4B 52 51 31 08 0A 00 00 F7 F5 FF FF   valid: try firmware slot 4 once, watchdog 10 s
R2  4B 52 51 31 08 0A 00 00 F6 F5 FF FF   invalid (check): ignored, magic cleared
R3  4B 52 51 31 01 00 01 00 FE FF FE FF   valid: try BL1 slot 1; bit 16 belongs to the firmware
R4  4B 52 51 31 10 00 00 00 EF FF FF FF   valid: recovery (what a BL1 that found nothing to start writes when no valid request is there)
R5  4B 52 51 31 10 00 33 00 EF FF CC FF   valid: recovery written by a BL1 over the valid request 00 00 33 00: bits 31:16 kept
R1 after the ROM: 4B 52 51 31 00 0A 00 00 FF F5 FF FF   bits 7:0 cleared, the seconds stay for a BL1
R3 after the ROM: 4B 52 51 31 00 00 01 00 FF FF FE FF
```
CRC-32 vectors: "123456789" -> CBF43926; "KIMG" -> BF755314; 124 zero bytes -> 15D70E0C.

## 11 Stories for a chain test

A chain test runs the three finished binaries one after the other in a simulator. It belongs to none of the three projects. Whatever
form it takes, these stories must come out as written; most of them failed in an earlier draft of the designs.

| # | Story | Must happen |
|---|---|---|
| C1 | fresh device: BL1 in slot 1, firmware in slot 3, no state record | BL1 (how 3) starts the firmware (how 3); after the confirmation both start with how 1 |
| C2 | a device that runs on the direct path gets its first BL1: installed with the trial word, request "try BL1 slot 1, 10 s"; the BL1 hangs | once the BL1 (how 2; flag 2 where the chip has a watchdog); after the watchdog reset, at every later reset and after a power cycle the confirmed firmware, directly |
| C3 | a new BL1 on trial accepts no firmware (built for another board) | it asks for a reset after one round; the confirmed BL1 starts the firmware; the updater reports that the trial came back |
| C4 | firmware update behind a BL1, 10 s, the new firmware hangs | BL1 sets tried[0], arms the watchdog where the chip has one (flag 2) and starts it; after the reset the old firmware; never the new one again. Exception: a BL1 built with N > 1 (4.1; the placeholder boards 0x0002 "ref_m0_n" and 0x001A "ref_m3_n": N = 2) starts the new firmware N times, a tried word before each start, the later starts with the default seconds of its build only (5.3); then the old firmware, and never the new one again |
| C5 | the same on the direct path | the ROM arms the watchdog where the chip has one; after the reset the old firmware, which sets tried[0] of the new slot |
| C6 | confirmed BL1, both firmware slots destroyed | BL1 writes the recovery request (R4 after power-on; R5 over a firmware's bits) and resets after a few rounds; the ROM asks with `?`; an image sent block by block starts with how 4 |
| C7 | watchdog reset while the firmware is writing to the eMMC | the ROM starts the same images as before, in its first round |
| C8 | BL1 received by the stream, firmware in slot 3 | the firmware finds `medium` = the storage medium, `bl1_how` 4, `fw_slot` 3 and can write the BL1 slots |
| C9 | power cut between the two confirm words of C1 | BL1 confirmed; the firmware starts as last resort and confirms itself |
| C10 | BL1 version 3 in both slots after the mirror step, firmware that needs 3; then one BL1 slot decays | the other BL1 copy starts the firmware |
| C11 | eMMC with plain write, fresh device (C1): the power cut inside the confirm write of the firmware slot leaves the state block unreadable | BL1 (confirmed) starts the firmware as last resort, reject 0x01; the firmware confirms itself; then `how` 1. The same on the direct path |

Text revised 2026-12-26 (no number, layout or behaviour changed): 2.3, 3, 3.1, 3.2, 3.3, 4.3, 4.4, 4.5, 5.2, 5.3, 7, 8, 9.2, E7, C4.

Behaviour changed 2026-12-27 (no number, no layout): 2.3, 2.5, 4.1, 4.3, 4.4, 5.2, C11; 3.1 (the ROM reads block N + 2 before a block N that is a multiple
of 512, no longer N + 1).
