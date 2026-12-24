# SPI NOR: quad, protection, security registers, per maker

Research note, 2026-12-24, for the design `nor-user.md` (orders: `decisions/shared.md` section 21, entry 15:05, points 1-6). Facts only; section 8 says what they mean for a chip table.

**Tags.** [V] read in the maker's data sheet (list below; the page is the PDF page). [V2] read in a second-hand source, not in the standard: Zephyr sources, a Linux patch that paraphrases JESD216B, or
a maker's own SFDP table. [M] from memory, check before use. [T] computed here from the data sheets. A fact without a part name holds for all parts read of that maker, and for no other part.
JEDEC's own JESD216 text was **not** read (needs a login): everything about it is [V2].

| Key | Data sheet read | Key | Data sheet read |
|---|---|---|---|
| WJ | W25Q128JV Rev M, 2024-12-24 | P32 | P25Q32H V1.4, 2021-03 |
| WD | W25Q128JV-DTR Rev C, 2018 | P16, P80 | P25Q16H V2.1, P25Q80H V1.7, 2021 |
| WW | W25Q64JW_DTR Rev B, 2019 | P40U | P25Q40U/20U/10U/05U V2.2, 2021 |
| W256 | W25Q256JV automotive Rev B, 2018 | P16L | P25Q16LE V1.5, 2022 |
| G128, G64 | GD25Q128E Rev 1.4, GD25Q64E Rev 1.6, 2024 | P32S, P128 | P25Q32SH V1.8, P25Q128H V1.5, 2023 |
| G64H | GD25Q64H Rev 1.2, 2025 | PY32 | PY25Q32HB, 2023-08 |
| G16 | GD25Q16E Rev 1.1, 2020 | PY64, PY128 | PY25Q64HA V0.5, PY25Q128HA (109-page edition) |
| GL | GD25LQ128E Rev 1.1, 2023 | IS | IS25LP128F/WP128F Rev A8, 2023 |
| ML | MX25L12833F Rev 1.0, 2017 | MT | MT25QL128ABA Rev K, 2019 |
| ML32, ML35 | MX25L3233F Rev 1.7, MX25L12835F Rev 1.5 | ZB | ZB25VQ64C V0.0 (preliminary) |
| MU, MU64 | MX25U12832F Rev 1.4, MX25U6432F Rev 1.1 | XM | XM25QH64C Rev 1.0, 2020 |
| MR | MX25R6435F Rev 1.6, 2022 | BY | BY25Q128AS Rev 2.1 |

Sources: Winbond from mm.digikey.com, atta.szlcsc.com, e2e.ti.com; GigaDevice from download.gigadevice.com, endrich.com, community.nxp.com; Macronix from macronix.com, mxic.com.tw, mm.digikey.com, e2e.ti.com;
Puya from puyasemi.com and atta.szlcsc.com; others from riyao-tw.com, xmcwh.com, mt-system.ru, atta.szlcsc.com.

## 0. The trap: the same opcode does different things

A driver that sends a "usual" command before it knows the maker can change or damage the chip. Send only 9Fh and 5Ah before the table entry is chosen. All rows [V].

| Opcode | Winbond, XMC, Zbit, Boya | GigaDevice | Puya | Macronix | ISSI | Micron |
|---|---|---|---|---|---|---|
| 11h | write SR3 | write SR3 (G128, G64, G64H) | write configure register (P32, P32S, P128, PY) | - | - | - |
| 15h | read SR3 | read SR3 | read configure register; **45h** on P25Q32H of ordering option "D" | read configuration register | **write AutoBoot register** | - |
| 31h | write SR2 | write SR2 (G128, G64, G64H); none on G16, GL | write SR2 (P32, P32S, P128, PY); **write configure register on P25Q16H, P25Q80H, P25Q16LE**; invalid on P25Q32H "D" | - | - | - |
| 35h | read SR2 | read SR2 | read SR2 | **enter QPI** | **enter QPI** | **enter quad protocol** |
| 38h | enter QPI | enter QPI (GL) | enter QPI (chips with QPI) | **quad page program 1-4-4** | quad page program (same as 32h) | extended quad program 1-4-4 |
| 42h | program security register | same | same | - | **write function register (OTP bits!)** | program OTP |
| 44h | erase security register | same | same | read factory mode status (MU, MU64) | - | - |
| 48h | read security register | same | same | - | read function register | - |
| 50h | volatile status write enable | same | same | - | - | clear flag status register |
| 2Fh | - | - | - | **write security register = lock OTP** | program ASP register (OTP) | - |
| 68h | - | - | - | **WPSEL: changes the protection scheme for ever** (ML, MU, MU64, ML35) | read information row | - |
| 81h | - | - | page erase | - | - | write volatile configuration |
| 4Bh | unique id | unique id | unique id | - | unique id | read OTP |

## 1. Identification (9Fh) and variants

| Maker | Ids read | Remark |
|---|---|---|
| Winbond EFh | EF 40 18 (JV -IQ/IN/JQ), EF 70 18 (JV -IM/JM), EF 80 17 (64JW -IM), EF 40 19 (256JV) [V] | the middle byte tells the option group: 40 = QE delivered as 1, 70 = QE delivered as 0 with QPI and DTR (-M data sheet). JW -IQ is EF 60 xx [M]. Capacity 14..18h = 1..16 MiB |
| GigaDevice C8h | C8 40 15 / 17 / 18 (Q), C8 60 18 (LQ, 1.8 V) [V] | GD25Q64E and GD25Q64H both C8 40 17 but differ in SR3, lock kinds, DTR |
| Macronix C2h | C2 20 16 / 18 (L), C2 25 37 / 38 (U), C2 28 17 (R) [V] | **MX25L12833F and MX25L12835F share C2 20 18** but have different OTP size and customer area. The U parts read 25 36.. for 4 MiB, R 28 14..16 for the smaller sizes [M] |
| Puya 85h | P25Q: 85 60 10..13 (40U family), 14, 15, 16, 18; PY25Q: 85 20 16, 17, 18 [V] | **same id, different chip:** 85 60 15 = P25Q16H (2.3-3.6 V) and P25Q16LE (1.65-2.0 V); 85 60 16 = P25Q32H and P25Q32SH (different SR2 bit 10, configure register, reset and erase rules) |
| ISSI 9Dh | 9D 60 18 [V] | WP (1.8 V) 9D 70 xx [M] |
| Micron 20h | 20 BA 18 [V]; 1.8 V 20 BB xx [M] | **XMC uses 20h too**: 20 40 17 [V]. Decide by the second byte, too |
| Zbit 5Eh, Boya 68h | 5E 40 17 (5E 60 17 when read in QPI), 68 40 18 [V] | |

So 9Fh alone does not name the chip. The devicetree must be able to state the exact part; the id is then a check, not the only key.

## 2. Quad

### 2.1 Read and program commands

- **6Bh (1-1-4):** address on 1 line, 8 dummy clocks, data on 4. Same on all parts read [V] (Macronix: 8 is the default of a configurable number). No mode bits, so no continuous read can be entered by it.
- **EBh (1-4-4):** address 6 clocks, mode byte 2 clocks, then 4 dummy clocks by default: **6 clocks between address and data** on all makers read but one [V]. Micron: 10 by default, set by a register [V]; its
  first dummy clock carries the XIP confirmation bit instead of a mode byte (0 = stay, 1 = leave; FFh fits) [V]. SFDP calls this "2 mode clocks, 4 wait states" (Puya table: 44h EBh) [V].
- **32h (1-1-4 program):** Winbond, GigaDevice, Puya, ISSI, Zbit, XMC, Boya, Micron [V]. **38h (1-4-4 program):** Macronix only has this one; ISSI takes 38h as another code for 32h; Micron has both [V].
  Data are 1..256 bytes and wrap inside the page. Quad program saves bus time only; with a slow clock the gain is small beside tPP [V, WJ 8.2.14].
- Dual: 3Bh (1-1-2, 8 dummy), BBh (1-2-2, 4 clocks of mode) everywhere [V]. Dual program A2h: Puya P25Q and Micron only [V].
- E7h (quad word read, even address, fewer dummies): Puya P32/P32S/PY, Macronix MU/MU64 (there: 4 dummies, any address stated in the command table), Micron [V]. Not needed.
- The clock limit depends on the number of dummy clocks, set by a bit that is volatile on some makers and not on others:

| Maker | Bit | Default clocks and limit | Changed to |
|---|---|---|---|
| GigaDevice | DC, **non-volatile**: S16 (G128, G64, G64H), **S12 on G16** | EBh 6: 104 MHz; BBh 4: 104 | EBh 10, BBh 8: 133 (3.0-3.6 V) |
| Macronix L/U-F | DC1:0, volatile, CR bits 7:6 | EBh 6: 84; 6Bh 8: 104 | 10 clocks: 120-133 |
| Macronix ML32, MR | DC, volatile, CR bit 6 | EBh 6: 104 (ML32) | 10: 133 (ML32) |
| Puya P32S, P128, PY | DC, volatile, configure register bit 1 | EBh 6: 104 (P128: 120) | 10: 120-133 |
| Winbond JV | none | EBh 6: 133 at 3.0 V, 104 at 2.7 V | - |
| ISSI, Micron, XMC | read parameter (C0h/63h), 81h or B1h, SR3 bits | see data sheet | |

All rows [V]. For the first version: leave the bits as they are and limit the clock, one number per command class in the chip entry.

### 2.2 Continuous read ("XIP", 0-4-4) and how to leave it

- Winbond (WD, WW), GigaDevice, Puya, Zbit: mode byte with **M5:M4 = 1,0** keeps the chip in the mode; the next access starts with the address [V]. Any other value leaves it after the next CS# rise. WJ (non-DTR) wants the
  mode byte Fxh [V, note 11].
- Macronix: the mode is kept while **each upper mode bit differs from the lower one** (A5h, 5Ah, F0h, 0Fh); FFh, 00h, AAh, 55h leave it [V, MU 9-18].
- **Mode byte FFh is therefore "no continuous read" for every maker**; the driver sends FFh and never needs an exit in normal work.
- After a reset of the CPU alone the chip may still be in the mode (set by other software, or by a memory-mapped controller). Exit: hold IO0 high for 8 clocks (FFh on one line) for 3-byte addresses [V Macronix 9-18, Puya
  "release read enhanced" FFh]; 4-byte parts need more clocks [M]. Send it once at probe before 9Fh; as a command FFh is harmless on the parts read (NOP or QPI exit).

### 2.3 Quad enable (QE)

| Family | Bit | Write | One-byte 01h and SR2 | QER in SFDP |
|---|---|---|---|---|
| Winbond JV, JW | SR2 bit 1 (S9) | 06h, 31h + SR2 (or 01h + SR1 + SR2) | SR2 kept; "previous generations" clear CMP and QE [V, WJ 8.2.5] | not in the data sheet |
| GigaDevice Q64E, Q128E, Q64H | S9 | 06h, 31h + SR2; **01h takes one byte only** [V 7.4] | kept | not in the data sheet |
| GigaDevice Q16E, LQ128E | S9 | 06h, 01h + SR1 + SR2; no 31h | **clears CMP and QE** [V 7.4] | not in the data sheet |
| Puya P25Q16H, 80H, 40U, 16LE | S9 | 06h, 01h + SR1 + SR2; **31h is another register** | clears CMP, QE, SRP1 [V] | absent (9 double words) |
| Puya P25Q32H (default option), 32SH, 128H | S9 | 06h, 31h + SR2; 01h listed with one byte | text says CMP, QE, SRP1 are cleared [V] | absent |
| Puya P25Q32H option "D" | S9 | 01h + 2 bytes; 31h invalid | cleared | absent |
| Puya PY25Q | S9 | 31h + SR2, or 01h + 2 bytes | kept [V 10.7] | absent |
| Macronix L, U, R | **SR bit 6** | 06h, 01h + SR (more bytes = CR) | - | not in the data sheet |
| ISSI | SR bit 6 | 06h, 01h + SR | - | 010b [V] |
| Micron | **none**; quad commands always work; bit 6 of its SR is **BP3** | - | - | 000b [M] |
| Zbit, XMC, Boya | S9 | 31h + SR2 | kept (Zbit, XMC [V]) | 101b, 100b [V]; Boya absent |
| 3Eh / 3Fh | SR2 bit 7 | write 3Eh, read 3Fh: **no part read here uses it** | | 011b [V2] |

Rules that follow [T]: (a) always read SR1 and SR2, change bits, write back; (b) where 01h with one byte clears SR2, any change of BP bits must be written with two bytes; (c) read back and compare; (d) setting bit 6 blindly on a Micron part
protects half of it or more.

**Pins.** QE = 1 turns WP# into IO2 and HOLD#/RESET# into IO3: the pin functions are off, hardware protection by WP# and the reset by pin are gone [V all]. Makers warn not to set QE if WP# or HOLD# is tied to a supply. QE is
delivered as 1 on Winbond -IQ/-IN/-JQ (called "fixed") and on Puya ordering option "Q", as 0 otherwise [V]. On Macronix the hardware protected mode is off in QPI and with QE = 1 [V ML 9-10].

**QPI (4-4-4), note only.** Enter 38h (Winbond DTR/JW, GigaDevice LQ, Puya, Zbit, XMC) or 35h (Macronix, Micron); leave FFh or F5h [V]. Needs QE = 1; dummy clocks then depend on C0h. Not needed: 1-1-4 and 1-4-4 give nearly the
same rate for blocks, and a chip left in QPI does not answer 9Fh on one line.

### 2.4 SFDP (5Ah, 3 address bytes, 8 dummy clocks)

Signature "SFDP", parameter headers of 8 bytes; header 0 points to the basic table (BFP) and gives its length in double words (DW, counted from 1). All of this [V2] (Zephyr `drivers/flash/jesd216.c/.h`), consistent with the
SFDP tables printed by Puya, Zbit, XMC, ISSI:

| What | Where |
|---|---|
| 4 KiB erase: supported (01b), its opcode | DW1 bits 1:0, 15:8 |
| 1-1-2, 1-2-2, 1-4-4, 1-1-4 read supported | DW1 bits 16, 20, 21, 22 |
| Address bytes (00b 3, 01b 3 or 4, 10b 4) | DW1 bits 18:17 |
| Size | DW2: bit 31 = 0: bits - 1; bit 31 = 1: 2^N bits |
| 1-4-4 read: wait states, mode clocks, opcode | DW3 bits 4:0, 7:5, 15:8 |
| 1-1-4 read: the same | DW3 bits 20:16, 23:21, 31:24 |
| 1-1-2 and 1-2-2 read | DW4, lower and upper half |
| Four erase types: 2^N bytes, opcode (N = 0: type absent) | DW8, DW9, 16 bits each |
| Erase times: count, unit 1 / 16 / 128 / 1000 ms; factor for the maximum | DW10 |
| Page size 2^N, page and byte program time, chip erase time | DW11 (page: bits 7:4) |
| Suspend and resume; deep power down opcodes and delays | DW12, DW13; DW14 |
| **Quad enable requirement (QER)** | **DW15 bits 22:20** |
| 0-4-4 supported, exit, entry | DW15 bits 9, 15:10, 19:16 |
| 4-byte entry and exit, soft reset, SR1 volatility | DW16 bits 31:24, 23:14, 13:8, 6:0 |

QER values [V2]: 0 no bit. 1: S9, 01h with two bytes, one byte clears SR2. 2: SR1 bit 6. 3: SR2 bit 7 by 3Eh/3Fh. 4: as 1 without the clearing. 5: S9, SR2 read by 35h, written by 01h with two bytes. 6: S9 by 31h [V2 for the name `S2B1v6`, M for the
meaning].

**Limits.** All Puya parts read and the Boya part have a BFP of only **9 DW** (first edition): no QER, no times, no page size [V]. PY25Q prints erase type 4 as size 00h, opcode 81h: a reader that ignores size 0 would use a command the chip does not
list [V]. SFDP says **nothing standard about block protection, lock bits or security registers**; Puya's own second table has bits for individual lock and secured OTP [V]. So SFDP can fill size, erase types and reads for an unknown chip;
protection and security registers need an entry per family.

## 3. Protection

### 3.1 Status registers

| | SR1 (05h) bits 7..0 | SR2 (35h) bits 15..8 | Third register |
|---|---|---|---|
| Winbond | SRP SEC TB BP2 BP1 BP0 WEL BUSY | SUS CMP LB3 LB2 LB1 - QE SRL | SR3 (15h/11h): HOLD/RST DRV1 DRV0 - - **WPS** - - |
| Winbond 32 MiB | SRP **TB BP3** BP2 BP1 BP0 WEL BUSY (no SEC) | same | + ADP (power-up 4-byte), ADS |
| GigaDevice | SRP0 BP4 BP3 BP2 BP1 BP0 WEL WIP | SUS1 CMP LB3 LB2 LB1 SUS2 QE SRP1; **G16: SUS CMP - DC LB1 LB0 QE SRP1** | G128, G64H: HOLD/RST DRV1 DRV0 - - - - DC; G64 without HOLD/RST; G16, GL: none |
| Puya P25Q | as GigaDevice | SUS1 CMP LB3 LB2 LB1 SUS2 QE SRP1 | CR: P16, P80, P16L bit 7 = 512-byte page mode only; P32 HOLD/RST DRV1 DRV0 QP - **WPS** - -; 40U: none |
| Puya P32S, PY25Q | as GigaDevice | SUS CMP LB3 LB2 LB1 **EP_FAIL** QE SRP1 | HOLD/RST DRV1 DRV0 (P32S: MPM1 MPM0) **WPS** DC DLP |
| Macronix | **SRWD QE BP3 BP2 BP1 BP0** WEL WIP | - | CR (15h), **TB = bit 3, OTP**; MR has CR2 with L/H |
| ISSI | SRWD QE BP3 BP2 BP1 BP0 WEL WIP | - | function register (48h/42h): IRL3..0, ESUS, PSUS, **TBS (OTP)**, RESET# off (OTP) |
| Micron | SRWD **BP3 TB** BP2 BP1 BP0 WEL WIP | - | flag status register (70h) |
| Zbit, XMC, Boya | as Winbond / Winbond / GigaDevice | as Winbond (Boya: SUS1, SUS2) | Zbit: with WPS; XMC: HOLD/RST DRV1 DRV0 - - - DC1 DC0, no WPS; Boya: no WPS found |

All [V]. GigaDevice's and Puya's BP4 is Winbond's SEC, BP3 is TB. P32's text contradicts itself on which of S15 and S10 is erase suspend and which program suspend (10.5 against 10.45) [V]: test both bits.
Macronix writes CR with the second byte of 01h, CR2 (MR) with the third. **On Macronix and ISSI, choosing "bottom" is irreversible** [V].

### 3.2 The ranges as two rules [T]

**Rule A** (Winbond up to 16 MiB, GigaDevice, Puya, Zbit, XMC, Boya). n = BP2:0, S = chip size.

- n = 0: nothing. n = 7: all.
- SEC (BP4) = 0: length = max(64 KiB, S/64) << (n - 1), at most S.
- SEC = 1: length = 4 KiB << (n - 1), at most 32 KiB.
- TB (BP3) = 0: at the top; 1: at the bottom. CMP = 1: exactly the rest is protected.
- Chips of 2 MiB and less: n = 6 means "all" also with SEC = 1. On W25Q the code SEC = 1, n = 6 is not listed: do not write it.

Checked by script against every printed row of 19 data sheets of 1 to 16 MiB (1,190 codes, CMP 0 and 1): 1,170 agree with the first four lines; 16 are the 2 MiB rule; 4 are one line of PY25Q32HB's CMP = 1 table that contradicts the line before it. P40U (512 KiB and less)
has tables of its own; not checked by the script.

**Rule B** (Macronix, ISSI standard, Micron, and W25Q256 with CMP as in A): n = BP3:0, length = 64 KiB << (n - 1), at most S; TB as above; no CMP, no 4 KiB steps (Micron: 64 KiB "sectors"). ISSI's ordering option "B" has another table for n = 9..14
(growing complements), not visible in the id [V].

A request for a range that is not in the rule must be refused (or answered with the range that would result), never rounded in silence. Winbond's and GigaDevice's QE, LB and CMP live in the register that is written for CMP: read, modify, write.

### 3.3 Locks of the status register

| SRP1/SRL, SRP0 | Meaning | Return |
|---|---|---|
| 0, 0 | writable after 06h | - |
| 0, 1 | WP# low locks it (only while QE = 0) | WP# high |
| 1, 0 | locked until the next power cycle | power cycle; G64H: also by reset 66h/99h; PY25Q: **not** by any reset [V] |
| 1, 1 | **permanent** (GigaDevice E, Puya: "special order") | never |

Winbond JV/JW and GigaDevice Q64H differ: SRL = 1 locks until power-off **whatever SRP is**, and the permanent form needs a prefix sequence AAh, 55h that the makers give on request [V]. Whether a standard part of the other families ignores or
obeys "1, 1" is not said: treat 1, 1 as permanent. Macronix and ISSI have SRWD with WP# only [V]; Micron the same plus its lock bits. The configure register is covered by the same lock on P32S [V]; not stated for the others.

### 3.4 Volatile write (50h)

50h, then 01h/31h/11h: the bits change at once, WEL stays 0, no tW, no wear; lost at power-off or reset [V Winbond 8.2.5, GigaDevice 7.5, Puya 10.4]. No other command may stand between 50h and the write (GigaDevice). Macronix, ISSI, Micron do not list 50h for
this; Micron uses it to clear flags. Good for "unprotect, write, protect" at run time. **Never send LB bits changed from 0 to 1 this way:** they are OTP and the data sheets do not say what happens; copy the old value.

### 3.5 Individual block locks

- **WPS scheme** (Winbond JV/JW, Puya P32, P32S, P128, PY25Q, Zbit): WPS = 1 switches the BP bits off and one volatile lock per unit on. Units: the 16 sectors (4 KiB) of the first and of the last 64 KiB block, and every other 64 KiB block. 36h lock, 39h
  unlock, 3Dh read (bit 0; P32 lists 3Ch and 3Dh), 7Eh all, 98h none; 36h, 39h, 7Eh, 98h after 06h [V]. **All locks are 1 after each power-up and reset: with WPS = 1 the whole chip starts protected** [V]. No GigaDevice part read here, no XMC, no Boya, none of
  P25Q 16H/80H/40U/16LE has it [V].
- **Macronix (ML, MU, MU64, ML35):** 68h (WPSEL) moves the chip from BP bits to sector protection **for ever (OTP)**. Then each unit (same grid as above) has a volatile DPB (E0h read, E1h write, FFh = protected, all 1 at power-up) and a non-volatile SPB (E2h read, E3h
  set, E4h erase all); 4-byte addresses even on 3-byte chips; 7Eh/98h set or clear all DPB; lock register 2Ch/2Dh bit 6 = 0 freezes the SPB for ever; WP# low then protects everything [V ML 9-30, 9-31]. ML32 and MR have BP bits only [V]. Older parts have
  36h/39h/3Ch block locks after 68h [M].
- **ISSI F:** DYB (volatile) and PPB (non-volatile) per sector or block, 7Eh/98h, password and freeze [V]. Older ones: 26h/24h sector unlock [M].
- **Micron:** volatile lock bits E8h read, E5h write per 64 KiB sector, open at power-up; bit 1 is a lock-down until power cycle or reset; non-volatile bits E2h, E3h, E4h [V].

### 3.6 A program or erase of a protected address

The command is ignored; WIP may never be seen as 1. How software learns it:

| Maker | Sign |
|---|---|
| Winbond, GigaDevice, Puya P32/P16/P80/40U/16LE/P128, Zbit, XMC, Boya | **none** in the registers: compute the range before the command, or read back [V: "ignored"] |
| Puya P32S, PY25Q | SR2 bit 2 (S10) EP_FAIL: failure, reset during the operation, or protected; cleared by the next good operation [V] |
| Macronix | RDSCUR (2Bh) bit 5 P_FAIL, bit 6 E_FAIL: the same rule [V] |
| ISSI | extended read register: PROT_E, P_ERR, E_ERR [V] |
| Micron | flag status bits 1 (protection), 4 (program), 5 (erase); must be cleared by 50h, and the chip refuses work until then [V; the refusal M] |

An erase that touches a protected part is ignored as a whole [V]. Chip erase runs only with nothing protected; Macronix in sector mode skips the protected units instead [V ML].

## 4. Security registers and OTP areas

| Maker, part | Number x size | Addresses | Commands | Lock |
|---|---|---|---|---|
| Winbond JV, JW, 256JV; XMC; Boya | 3 x 256 B | 001000h, 002000h, 003000h | 44h erase, 42h program, 48h read (8 dummy) | LB1, LB2, LB3 = S11, S12, S13 |
| GigaDevice Q64E, Q128E, Q64H, LQ128E; Zbit | 3 x 1024 B | the same | the same | LB1..3 = S11..S13 |
| **GigaDevice Q16E** | **2 x 1024 B** | **000000h**, 001000h | the same | **LB0 = S10, LB1 = S11** (S12 = DC!) |
| Puya P25Q 40U, 80H, 16H, 16LE | 3 x 512 B | 001000h.. | the same | LB1..3 = S11..S13 |
| Puya P25Q32H, 32SH, 128H, PY25Q | 3 x 1024 B | 001000h.. | the same | the same |
| Macronix L-F 33F, U-F, R | 2 x 512 B: 000-1FFh customer, 200-3FFh factory | in OTP mode, from 0 | B1h enter, normal read and 02h, C1h leave; **no erase** | 2Fh sets LDSO (2Bh bit 1); bit 0: factory part locked |
| Macronix ML32 | 1 x 512 B, all of it for the customer or for the factory | same | same | same |
| Macronix ML35 | 1 x 512 B, 16 B of it an "electrical serial number" | same | same | same |
| ISSI | 4 x 256 B | 000000h, 001000h, 002000h, 003000h | 64h erase, 62h program, 68h read | function register bits 4..7 (OTP), by 42h |
| Micron | 1 x 64 B + control byte 40h | 0 | 4Bh read (8 dummy), 42h program, no erase | bit 0 of the control byte = 0 |

All [V]. More facts:

- All three lock bits are one-time: once 1, the register is read-only for ever; erase and program are ignored [V]. They sit in the byte with QE, CMP and SRP1: a careless read-modify-write that sets a wrong bit cannot be undone.
- Between the registers lie holes; the bits A11:A10 (or A11:A8) must be 0 [V]. Reading past the end wraps to the start of the same register (GigaDevice, Puya) [V]: never read across.
- Program: at most one page (256 B) per command on Winbond and GigaDevice (a 1024 B register is 4 pages); P32 says up to 1024 bytes in one command [V 10.37], PY25Q gives its time "up to 256 bytes". Split at 256 B: right for all.
- Erase clears the whole register (one address per register) and lasts as long as a sector erase: tSE (Winbond, GigaDevice, Puya P25Q), own values on PY25Q: 40-50 ms typical, 240-300 ms maximum [V].
- Read is on one line with 8 dummy clocks on all the 48h parts [V]. On Macronix the normal read commands are used.
- **Macronix's OTP mode is a state of the chip:** between B1h and C1h every read returns OTP data and the array is not reachable [V]. The bus lock must span the whole sequence, nothing may execute from this flash, and an interrupted sequence must be closed by C1h (or reset).
  After the lock-down only reading works there.
- The registers are not covered by BP bits [M]; they are not mapped into the array.
- **Unique id:** 4Bh + 4 dummy bytes: 64 bits on Winbond, XMC, Boya; 128 bits on GigaDevice, Puya, Zbit, ISSI [V]. (PY25Q lists 3 address bytes and 8 dummy clocks: the same wire picture.) Macronix has no 4Bh: only what the factory wrote into the OTP area
  [V]. Micron: in the long answer to 9Fh (20 bytes) [V].

## 5. Times and work while busy

Typical / maximum [V]. The wait must be bounded by the maximum of the chip entry; page erase and "10 ms" erase times of P25Q make a common typical value pointless.

| Part | tW (status) | Page program | 4 KiB erase | 64 KiB erase | Chip erase |
|---|---|---|---|---|---|
| W25Q128JV | 10 / 15 ms | 0.4 / 3 ms | 45 / 400 ms | 0.15 / 2 s | 40 / 200 s |
| W25Q64JW | 1 / 15 | 0.8 / 3 | 45 / 400 | 0.15 / 2 | 20 / 100 |
| GD25Q128E (85 C) | 5 / 30 | 0.5 / 2.4 | 45 / 300 | 0.25 / 1.6 | 50 / 100 |
| GD25Q64H (85 C) | 2 / 30 | 0.3 / 2 | 40 / 300 | 0.25 / 1 | 15 / 30 |
| GD25LQ128E | 5 / 30 | 0.5 / 2.4 | 70 / 400 | 0.3 / 1.2 | 50 / 120 |
| MX25L12833F | - / 40 | 0.33 / 1.2 | 25 / 120 | 0.25 / 0.65 | 26 / 60 |
| MX25U12832F | - / 40 | 0.4 / 3 | 30 / 200 | 0.3 / 2 | 36 / 100 |
| MX25R6435F, low power | 10 / 30 | **3.2 / 10** | 58 / 240 | 0.8 / 3.5 | 120 / 240 |
| P25Q16H, 80H | 8 / 12 | 2 / 3 | **8 / 20** | **8 / 20 ms** | **8 / 20 ms** |
| P25Q32H | 8 / 12 | 2 / 3 | 10 / 20 | 10 / 20 ms | 10 / 20 ms |
| P25Q32SH | 8 / 12 | 1.6 / 2.5 | 16 / 30 | 16 / 30 ms | 96 / 160 ms |
| P25Q128H | 8 / 12 | 1.5 / 3 | 16 / 30 | 16 / 30 ms | 0.52 / 0.8 |
| PY25Q32HB | 5 / 12 | 0.4 / 2.4 | 40 / 300 | 0.15 / 1.2 s | 10 / 30 |
| PY25Q128HA | 8 / 12 | 0.5 / 2.4 | 50 / 240 | 0.3 / 1.2 | 50 / 120 |
| IS25LP128F | 2 / 15 | 0.2 / 0.8 | 100 / 300 | 0.17 / 1 | 35 / 90 |
| MT25QL128 | 1.3 / 8 | 0.12 / 1.8 | 50 / 400 | 0.15 / 1 | 38 / 114 |
| ZB25VQ64C, XM25QH64C | 2 or 1 / **50** | 0.5 / 2-3 | 45, 40 / 400 | 0.25 / 1.8-2 | 25-30 / 50-100 |

GigaDevice's higher temperature grades have longer maxima (4 KiB up to 800 ms on Q16E, 64 KiB 3 s) [V].

- **While busy** only the status reads work (05h; also 35h, 15h; Macronix 2Bh; Micron 70h; ISSI its extended register), suspend, and the reset pair 66h, 99h. All else is ignored, also reads of the array and 48h [V].
- **Status writes are non-volatile operations:** power loss during tW can leave wrong protection bits [M]; do not write a value that is already there. Endurance of the status register is limited like the array's [M].
- **Suspend 75h, resume 7Ah** (also B0h/30h on Macronix and P25Q; ISSI names both). Not allowed during status writes, chip erase, security register erase [V Winbond, GigaDevice, Puya]. Ready after 20-30 us (MR 60, IS 100). After a resume wait before the next
  suspend: Winbond 20 us; GigaDevice 100 us; P25Q32H 20 us, with at least 350 us now and then so that the work advances [V]. While an erase is suspended: read elsewhere, page program outside the block. P25Q40U: "contact Puya" [V].
- **Reset 66h, 99h:** 30 us; during an erase up to 12 ms (GigaDevice, Puya); during a status write 12 ms (Puya) [V]. Clears volatile bits, WPS locks go back to "locked".

## 6. Table maker x function

Yes = in the data sheets read; "-" = not listed there. Details in the sections above.

| Function | Winbond W25Q | GigaDevice GD25Q/LQ | Macronix MX25L/U/R | Puya P25Q | Puya PY25Q | ISSI LP-F | Micron MT25Q | Zbit / XMC / Boya |
|---|---|---|---|---|---|---|---|---|
| Dual read | 3Bh, BBh | same | same | same | same | same | same | same |
| Quad read | 6Bh, EBh | same | same | same | same | same | same, other dummies | same |
| Dual program | - | - | - | A2h | - | - | A2h, D2h | - |
| Quad program | 32h | 32h | **38h** | 32h | 32h | 32h/38h | 32h, 38h | 32h |
| QPI | 38h/FFh (-M, JW) | LQ: 38h/FFh | 35h/F5h; R, 3233F: - | 32H, 32SH, 128H: 38h/FFh | 38h/FFh | yes | 35h/F5h | Zbit, XMC 38h |
| QE bit | S9 | S9 | SR bit 6 | S9 | S9 | SR bit 6 | none | S9 |
| Protection scheme | rule A + CMP | rule A + CMP | rule B, TB is OTP | rule A + CMP | rule A + CMP | rule B, TBS is OTP | rule B, TB rewritable | rule A + CMP |
| Individual locks | WPS: 36h 39h 3Dh 7Eh 98h | - | OTP switch 68h, then DPB/SPB; R, 3233F: - | 32H, 32SH, 128H: WPS; others - | WPS | DYB/PPB | E8h/E5h, E2h-E4h | WPS / - / - |
| Lock: WP# pin | yes | yes | SRWD | yes | yes | SRWD | yes | yes |
| Lock: until power-off | yes | yes ("special order") | - | yes | yes | freeze bit | per sector | yes |
| Lock: permanent | special sequence | special order (Q64H: sequence) | SPB freeze, OTP lock | special order | special order | OTP bits | OTP and ASP bits | as Winbond [M] |
| Volatile status write 50h | yes | yes | - (DC, ODS, L/H always volatile) | yes | yes | - | - | yes |
| Failure bit | - | - | P_FAIL, E_FAIL | **32SH: EP_FAIL**; others - | EP_FAIL | three bits | flag register | - |
| Security area | 3 x 256 | 3 x 1024; Q16E 2 x 1024 | 512 + 512, or 512 | 3 x 512 / 3 x 1024 | 3 x 1024 | 4 x 256 | 64 | 3 x 1024 / 256 / 256 |
| Security erase | 44h | 44h | **impossible** | 44h | 44h | 64h | impossible | 44h |
| Unique id | 64 bit | 128 bit | - | 128 bit | 128 bit | 128 bit | in 9Fh | 128 / 64 / 64 |
| Erase sizes | 4K 32K 64K chip | same | same | **256 B (81h)** + same; page 512/1024 by a register bit | 4K 32K 64K chip (no 81h) | same | same | same |
| Own functions | burst wrap 77h | wrap 77h | factory mode 41h, wrap C0h; **R: low power / high performance switch** | **active status interrupt 25h** (busy level on SO), 512/1024 B program buffer, C8h/56h extended address | burst wrap, DTR, data learning | AutoBoot, password, output strength | XIP register, password, CRC | HFM (Zbit) |
| Low power | B9h / ABh | same | L-F ABh; **U-F, R: wake by a CS# pulse** >= 20 ns, then 30-45 us | same | same | same | same | same |
| Top clock: 03h | 50 MHz | 80 | 50 (R: 33) | 55 (40U: 33 at 1.65 V) | 55-80 | 80 | - | 83 / 66 / 55 |
| Top clock: 0Bh | 133 (104 at 2.7 V) | 133; LQ 120 | 133; R 80, **low power 33** | 104-120 (40U: 85 at 1.65 V) | 133 | 166 | 133 | 133 / 133 / 108 |
| Top clock: 6Bh, EBh at default dummies | 133 / 104 | EBh 104; LQ 120 | 104 / 84; R 80, **low power 8** | 16H 104 / 104, 32H 120 / 120 (2.7 V) | 133 / 104 | see 2.1 | register | EBh 104 / 108 / 108 |

Cells are [V] except where marked; the Winbond "until power-off" is SRL.

**MX25R needs care:** the ordering code decides the mode at power-up (..L0 ultra low power, ..H0 high performance); in the low power mode dual and quad reads are limited to **8 MHz**, other commands to 33 MHz. The switch is a *volatile* bit (third byte of 01h, bit 1; takes 20 us) and must be set
again after each power-up (reset: [M]) [V, tables 16, 17].

**32 MiB and more, note** [V W256]: 3-byte commands reach the first 16 MiB; use the 4-byte forms 13h, 0Ch, 6Ch, ECh, 12h, 34h, 21h, DCh (no change of mode, so a reset CPU or boot ROM still reads address 0), or B7h/E9h (a state that a ROM does not expect). Macronix 4-byte
quad program is 3Eh, not 34h [M]. Rule B with TB at bit 6 and CMP.

## 7. How Zephyr and Linux present this

**Zephyr** [V2: `include/zephyr/drivers/flash.h`, `drivers/otp.h`, bindings `jedec,spi-nor`, `jedec,qspi-nor`, `nordic,qspi-nor`]
- `flash_read/write/erase(dev, offset, ...)` work with the physical offset in the chip; no partition needed. `flash_get_parameters()`, page layout calls, `flash_sfdp_read()`, `flash_read_jedec_id()`.
- `flash_ex_op(dev, code, in, out)`: a numbered call for all else; generic codes reset and bad block; codes from 8000h belong to the driver. There is **no common call for protection**: vendor codes only.
- Devicetree: `quad-enable-requirements` (NONE, S2B1v1, S1B6, S2B7, S2B1v4, S2B1v5, S2B1v6), `readoc` (fastread, read2o, read2io, read4o, read4io), `writeoc` (pp, pp2o, pp4o, pp4io), `has-lock` (status bits that the driver clears at start),
  `requires-ulbpr` (send 98h at start), `mxicy,mx25r-power-mode`, `dpd-wakeup-sequence`, `use-flag-status-register`, `sfdp-bfp`.
- `otp_read()`, `otp_program()` (since 4.4; programming is off by default as a sensitive function): a class for fuse-like memory. I found no link from it to SPI NOR security registers, and it has no lock and no erase.

**Linux** [V2: `mtd-abi.h`, `Documentation/driver-api/mtd/spi-nor`, summary of `swp.c`, `otp.c`; no code taken]
- `/dev/mtdN`: read, write, `MEMERASE` by physical offset.
- `MEMLOCK`, `MEMUNLOCK`, `MEMISLOCKED` with start and length. The range must reach an end of the chip; lock never frees an area that was locked, unlock never locks one; a range that cannot be expressed is refused or reduced to what fits, never beyond the request. CMP is used
  if it fits better; SEC is not. SRWD is set with the lock.
- OTP: `OTPSELECT` (user or factory area), `OTPGETREGIONCOUNT`, `OTPGETREGIONINFO` (start, length, **locked**), read, write, `OTPERASE`, `OTPLOCK` (a call of its own). Regions of the security registers are shown as **one area without the holes**; erase needs whole
  regions; a locked region answers "read-only". Tools: `flash_lock`, `flash_otp_info/dump/write/lock/erase` [M].
- Quad: chosen inside the driver from SFDP and controller; the user sees it only in debugfs.

Neither lets a user reach the status register directly. Both keep "lock for ever" apart from normal writing.

## 8. What a chip entry must hold (for derivatives)

1. Key: id (3 bytes) **plus** an optional part name from the devicetree, for the pairs with equal ids (P25Q32H/32SH, P25Q16H/16LE, MX25L12833F/12835F, GD25Q64E/64H) and the invisible options (P25Q32H "D", ISSI "B", Winbond and Puya QE defaults).
2. QE kind: none; SR1 bit 6; S9 by 31h; S9 by 01h with 2 bytes. One bit: "one-byte 01h clears SR2".
3. Protection kind: rule A or rule B; flag "2 MiB rule" follows from the size; where TB is and whether it is OTP; CMP present; WPS register and bit (or none); failure sign (none, S10, 2Bh, 70h).
4. Security kind: 44h/42h/48h, OTP mode, ISSI, Micron; first address, step, size, number; position of the first lock bit.
5. Quad program opcode (32h or 38h), dummy clocks and top clock for 03h, 0Bh, 6Bh, EBh; volatile power mode to set (MX25R).
6. Maximum times: tW, page, 4 KiB, 64 KiB, chip; page erase opcode (or none); wake-up kind.

A derived board with another chip then changes only the entry (or the name in the devicetree). Cases worth a test in the behavioural model: P25Q16H, where 31h is not SR2; GD25Q16E, where the lock bits are S10, S11 and S12 is a timing bit; a Macronix part, where
35h would enter QPI and the OTP has no erase; P25Q32H and P25Q32SH with the same id.

## 9. Not found, not certain

- Data sheets of P25Q16U/32U/80U (only the 40U family is public) and of GD25Q32E; W25Q16/32JV and JW-IQ ids are [M]. GD25LQ64E was found but not reachable.
- QER of Winbond, GigaDevice and Macronix chips: their data sheets refer to separate application notes. Read it on the real chip, and trust the table first.
- What a Macronix part does to CR (TB is OTP) when 01h carries one byte: not stated. Write two bytes with TB copied, or one byte and check.
- Whether 50h followed by a write with LB = 1 locks for ever; whether SRP1,SRP0 = 1,1 works on parts that are not "special order".
- No chip was measured here.
