# MIPI SPMI (System Power Management Interface) v2.0: protocol reference from public sources, and a minimal RTOS abstraction

Research notes for the kw-rtos restructuring, phase "Research", topic "spmi".
Written 2026-12-23. Everything is paraphrased in my own words. No GPL code is reproduced
(constants and interface shapes are facts; the C sketches in section 4 are mine).

**Read this first.** The MIPI SPMI specification (v1.0 of 2008, v2.0 of 2012) is a
members-only document. It was NOT read. Everything below was assembled from public
material: one MIPI overview deck, one MIPI DevCon talk that shows figures of the v1.0
specification, vendor documents (Tektronix, Gowin, TI), Qualcomm patents that describe the
standard as background, and open-source interfaces (Linux, U-Boot, Fuchsia). The command
set, opcodes, frame formats, parity, byte counts and ACK/NACK polarity are covered well.
Timing values, the device descriptor block, the authentication sequence and the exact list
of commands that carry an ACK/NACK bit are NOT covered: see section 5.

No specific SPMI controller IP is chosen for kw-rtos, so no controller registers are
described anywhere in this file.

## 0. Tags

| Tag | Meaning |
|---|---|
| **[V]** | Read by me in this session, directly: the PDF pages (text and figures) were opened with the file reader. |
| **[V2]** | Fetched in this session, but seen only through the fetch tool's summarising model (I never saw the raw page). Counts as "found in a source this session", lower confidence than [V]. |
| **[A]** | My inference from [V]/[V2] facts. Not stated by a source. |
| **[M]** | From memory only. Not confirmed this session. Never the only basis for a number you must rely on. |
| **[D]** | Design proposal for kw-rtos (mine). |
| **UNKNOWN** | Looked for it; the public sources do not say. |

## 1. Sources actually fetched

| Key | Document | Identification | URL | How read |
|---|---|---|---|---|
| S1 OV | MIPI Alliance, "MIPI SPMI System Power Management Interface" overview deck | file `MIPI_SPM_Interface_Overview_r01.pdf`, (c) 2012, 5 slides; states v1.00.00 adopted 4Q 2008, v2.0 adopted Q3 2012 | https://www.mipi.org/hubfs/MIPI_SPM_Interface_Overview_r01.pdf | [V] all 5 slides. Published openly by MIPI (linked from its public SPMI page) although the slide footer carries a "Confidential" stamp. |
| S2 WEB | MIPI Alliance web page "MIPI SPMI" | lists v2.0 (August 2012), PICS v1.0, FAQ v1.0 | https://www.mipi.org/specifications/system-power-management-interface | [V2] |
| S3 TEK | Tektronix application note "Debugging SPMI Power Management Buses with an Oscilloscope" | 48W-61436-0, 07/18, 8 pages | https://download.tek.com/document/Debugging-SPMI_App-Note_48W-61436-0_02.pdf | [V] all pages including the decoder screenshots. (The HTML version on tek.com returned HTTP 403.) |
| S4 GOWIN | Gowin Semiconductor "Gowin SPMI User Guide" | IPUG529-1.0E, 1/9/2019, 28 pages | https://cdn.gowinsemi.com.cn/IPUG529E.pdf | [V] all pages. Only protocol-level statements are used here; the IP's ports and state outputs are deliberately not described. |
| S5 DEVCON | MIPI DevCon Bangalore 2017, Qualcomm India, "MIPI-SPMI 1.0 Multi-master Verification" | 14 slides; reproduces figures 18, 25-28, 30-34, 46 of the SPMI **v1.0** specification (27 October 2008) | https://2384176.fs1.hubspotusercontent-na1.net/hubfs/2384176/Bangalore-Qualcomm-SPMI-1.0-Multi-master-Verification.pdf | [V] all slides (figures read as images). |
| S6 PAT-ACK | US 12,164,460 B2, Qualcomm (Graif et al.), "Providing acknowledgements for system power management interface" | granted Dec. 10, 2024; PCT filed Apr. 16, 2021 | https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/12164460 (text also at https://patents.google.com/patent/US12164460) | [V] whole patent, 33 pages, figures 3-10 read as images. |
| S7 PAT-MRW | US 10,521,392 B2, Qualcomm (Mishra et al.), "Slave master-write/read datagram payload extension" | granted Dec. 31, 2019; filed Apr. 30, 2018 | https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/10521392 | [V] whole patent, 45 pages; FIG. 14 is the standard master read / master write datagram. |
| S8 PAT-R0 | US 10,496,568 B2, Qualcomm (Mishra et al.), "Technique for RFFE and SPMI register-0 write datagram functional extension" | granted Dec. 3, 2019 | https://patents.google.com/patent/US10496568B2/en | [V2] |
| S9 PAT-GSID | US 11,360,916 B2, Qualcomm (Graif et al.), "Group slave identifier time-multiplexed acknowledgment for system power management interface" | granted June 14, 2022 | https://patents.google.com/patent/US11360916B2/en | [V2] |
| S10 PAT-BOM | US 11,327,922 B2, Qualcomm (Graif et al.), "Bus ownership for a system power management interface (SPMI) bus" | granted May 10, 2022 | https://patents.google.com/patent/US11327922 | [V2] |
| S11 PAT-ARB | US 10,592,441 B2, Qualcomm (Mishra et al.), "Bus communication enhancement based on identification capture during bus arbitration" | granted Mar. 17, 2020 | https://patents.google.com/patent/US10592441B2/en | [V2] |
| S12 LNX | Linux kernel (master): `include/linux/spmi.h`, `drivers/spmi/spmi.c`, `drivers/base/regmap/regmap-spmi.c`, `include/dt-bindings/spmi/spmi.h` | GPL-2.0; facts and interface shapes only | https://raw.githubusercontent.com/torvalds/linux/master/include/linux/spmi.h (and the sibling paths) | [V2] |
| S13 DT | kernel.org devicetree bindings `spmi.yaml` and the older `spmi.txt` | generic SPMI controller binding | https://www.kernel.org/doc/Documentation/devicetree/bindings/spmi/spmi.yaml , https://kernel.org/doc/Documentation/devicetree/bindings/spmi/spmi.txt | [V2] |
| S14 FUCHSIA | Fuchsia: SPMI driver guide and `fuchsia.hardware.spmi/spmi.fidl` | HEAD | https://fuchsia.googlesource.com/fuchsia/+/HEAD/docs/development/drivers/driver_guides/spmi/overview.md , https://fuchsia.googlesource.com/fuchsia/+/HEAD/sdk/fidl/fuchsia.hardware.spmi/spmi.fidl | [V2] |
| S15 UBOOT | U-Boot `include/spmi/spmi.h` | master | https://raw.githubusercontent.com/u-boot/u-boot/master/include/spmi/spmi.h | [V2] |
| S16 TI | TI TPS6593-Q1 data sheet SLVSE83B, sections 8.4.2.1, 8.4.2.2, 8.4.2.3.1 and Table 8-21 (multi-PMIC link built on SPMI 2.0) | document viewer pages | https://ti.com/document-viewer/TPS6593-Q1/datasheet/GUID-04915EBB-5FAE-4A80-9226-C69DDA4737E3 , .../GUID-A0BF3D4C-3FEF-468B-9BB3-58E3D604BDA1 , .../GUID-F91E50E4-0CEA-4F17-B748-4E3A03F33999 , .../GUID-10F6C8CC-7E9A-445E-A8A2-30652C47DAE2 | [V2]. Two further TI facts (retry limit, lost arbitration not counted) were seen only in a search-result summary; they are marked "snippet". |
| S17 PRODIGY | Prodigy Technovations web page "SPMI Protocol" | protocol analyser vendor | https://prodigytechno.com/?p=19673 | [V2] |
| S18 misc | rfwireless-world SPMI page; Wikipedia "System Power Management Interface" (a stub) | repeat S1 | https://www.rfwireless-world.com/terminology/spmi-interface-advantages-disadvantages , https://en.wikipedia.org/wiki/System_Power_Management_Interface | [V2]; add nothing beyond S1 |

Tried and not available: the MIPI specification itself (members only); Prodigy's SPMI
application note PDF (HTTP 404); CAST SPMI core brief (403); Microchip SPMI IP page (403);
a CSDN article (521); kernel patchwork (bot wall); Justia patent pages (403). A copy of the
MIPI RFFE specification that someone posted on a vendor forum appeared in search results;
it was deliberately NOT opened (members-only text, and a different protocol).

Zephyr has no SPMI driver class (sibling note `zephyr-structure.md`, its source L7; my own
search found none either [V2]). There is nothing to copy from Zephyr.

How much to trust what: S1 and S5 are MIPI-hosted. S3, S4, S16 are vendors implementing or
decoding the standard. The patents describe the standard only as background and contain at
least one obvious slip (noted in 2.6). S5 shows v1.0 figures; arbitration in v2.0 is
assumed to be the same except where S1 says otherwise ([A]).

## 2. Findings

### 2.1 Bus at a glance

| Item | Fact | Source |
|---|---|---|
| Purpose | Two-wire serial bus between the power controller of an SoC (the "master" functions) and power-management ICs (the "slave" functions); also usable as a general-purpose bus. | S1, S3, S5 [V] |
| Wires | SCLK: clock, one direction, driven only by the master that currently owns the bus (the "bus owner master", BOM). SDATA: bidirectional data. | S1, S3, S5 (legend of Fig. 33) [V] |
| Electrical | CMOS levels; 1.2 V and 1.8 V signalling defined; up to 50 pF load on each wire; a pull-down resistor (in a device or on the board), high-resistance, at or near the slaves. Lines may be held by a keeper (weak latch) or pull-down when nobody drives. | S1, S3, S6 col. 8 [V] |
| Bus length | The standard asks for less than 15 cm between the furthest points. | S10 [V2] |
| Population | Up to 4 masters, up to 16 slaves. Several logical masters/slaves may live in one chip. | S1, S3, S4 s3.1, S5, S6 [V] |
| Speed classes | Two device classes. Low Speed (LS): 32 kHz to 15 MHz. High Speed (HS): 32 kHz to 26 MHz. SCLK runs only during a transaction. | S1, S3 [V] |
| Idle state | Between sequences both SCLK and SDATA are low. | S3 [V] |
| Versions | v1.00.00 adopted 4Q 2008 (document dated 27 October 2008); v2.0 adopted Q3 2012 (August 2012). v2.0 is the current release. | S1, S5 [V]; S2 [V2] |
| New in v2.0 | An ACK/NACK bit on certain commands. No other difference is stated in the public material. | S1 [V] |
| Compatibility | v2.0 devices do not interoperate with v1.0 masters or v1.0 request-capable slaves. A v2.0 master can drive v1.0 non-request-capable slaves provided it ignores whatever is on SDATA during the ACK/NACK cycle. | S1 [V] |
| Data features | 8-bit or 16-bit register addressing; burst access of up to 16 bytes with 8-bit addresses and up to 8 bytes with 16-bit addresses; odd parity on every frame; group identifiers for writing to several slaves at once. | S1 [V] |

### 2.2 Devices and identifiers

| Term | Meaning | Source |
|---|---|---|
| Master | Can own the bus and drive SCLK. Identified by a 2-bit master identifier, MID (values 0..3). | S4 Table 2-1 (range 0-3), S7 FIG. 14 (2-bit master address) [V] |
| BOM (bus owner master) | The one master that currently supplies SCLK and runs the arbitration. The role moves between masters (SCLK handover) when another master wins arbitration or through the Transfer Bus Ownership command. | S4 s1.4/s3.1, S5 slides 7, 10 [V]; S10 [V2] |
| Slave | Identified by a 4-bit unique slave identifier, USID (0..15). | S4 Table 2-3, S6 FIG. 4 (SA[3:0]) [V]; S12 (limit 16) [V2] |
| GSID (group slave identifier) | A 4-bit value shared by a group of slaves so that one write reaches all of them. It travels in the same 4-bit address field as a USID (S9). Since the command frame has no other address bits, nothing on the wire marks a value as a group value: unit and group IDs must be distinct numbers in one 16-value space [A] (the TI allocation below is an example). | S1, S6 col. 9 [V]; S9 [V2] |
| How IDs are assigned | The system integrator assigns USIDs and GSIDs in advance. A slave has exactly one USID and may have GSIDs. Example of a real allocation (TI multi-PMIC): unit IDs 0101, 0011, 1100, 1001, 0110, 1010 and group ID 1111. Mechanism for programming a GSID into a slave: UNKNOWN. | S13 (`spmi.txt`), S16 s8.4.2.1 [V2] |
| RCS / NRCS | Request-capable slave: may request the bus, win arbitration and send a command sequence itself (for example a write to a master). Non-request-capable slave: only answers. | S1, S4 s3.3.1, S7 col. 18 [V] |
| Who can talk to whom | Master to slave, slave to master, master to master, slave to slave read/write commands exist. | S1, S3 [V] |
| Address field for a master | When a command targets a master, the 4-bit address field is `0 0 MID[1] MID[0]`. | S7 FIG. 14 [V] |

### 2.3 Anatomy of a command sequence

A transaction is called a command sequence. Its parts, in order [V S3 p.3, S6 FIG. 4/5/10,
S7 FIG. 14]:

```
bus idle -> arbitration -> SSC -> command frame -> [address frame(s)] -> [data frame(s)]
         -> bus park -> [ACK/NACK bit -> bus park] -> bus idle
```

| Element | Definition | Source |
|---|---|---|
| Arbitration | Always precedes a sequence. A requester raises SDATA while SCLK is low on an idle bus; the BOM then clocks an arbitration phase (2.7). The Qualcomm datagram figures label this phase "18 cycles" without explanation. | S6 col. 8, FIG. 4/5/10 [V] |
| SSC (sequence start condition) | A positive pulse on SDATA while SCLK stays low: two bit times, "1" then "0". Sent by the device that won arbitration. | S3, S6 FIG. 4, S7 FIG. 14, S5 Fig. 18 [V]; S17 [V2] |
| Command frame | 13 bits: 4-bit address (slave address SA[3:0], or `00`+MID for a master), 8-bit command, 1 parity bit. | S3, S6 FIG. 4 [V]; S17 [V2] |
| Address frame / data frame | 9 bits: 8 bits of register address or data, 1 parity bit. The two differ only in what the 8 bits mean. | S3, S6 FIG. 4/5 [V] |
| Bit order | Most significant bit first everywhere: SA3..SA0, command bit 7..0, A7..A0, D7..D0. A 16-bit register address is sent as two address frames, upper byte (A15..A8) first, each with its own parity bit. | S6 FIG. 4, FIG. 5 timing diagrams [V] |
| Parity | Odd, one bit at the end of every frame. | S1, S3 [V] |
| Bus park | Ends a transmission phase: the device that was driving SDATA drives it low and then releases it; the pull-down/keeper holds it low. After the park the bus goes idle or another device starts driving. | S3, S6 col. 9 and FIG. 4 [V] |
| ACK/NACK bit (v2.0) | One bit after the first bus park, driven by the receiver(s), followed by a second bus park. Only some commands have it. | S6 col. 9, S7 FIG. 14 [V]; S8 [V2] |
| No-response frame | What the bus shows when the addressed device does not answer: a frame whose bits are all 0, parity bit included. Because parity is odd, an all-zero frame is a parity error by construction [A]. | S3 p.3 [V]; S5 Fig. 28 [V] |

Parity details and a worked example:

- Rule used below: the parity bit makes the number of ones in the whole frame, parity bit
  included, odd. For a 9-bit frame that covers the 8 payload bits [V S1/S3 "odd parity",
  frame definition]. For the command frame I take it to cover all 12 bits (address +
  command): this is the natural reading of S3/S17, and it is what I remember of the
  specification [M]. The two worked examples drawn in S6 (FIG. 6: address 0011, command
  0x00 -> P = 1; command 0x01 -> P = 0; FIG. 7: command 0x30 -> P = 1; 0x31 -> P = 0) [V]
  agree with it, but they would also agree with "parity over the 8 command bits only",
  because the example address has an even number of ones. Only a bit-level model or a
  bit-banged controller cares.
- Worked example [A], built from a decoded line shown in S3 (extended register write,
  slave 3, register 0xB5, two bytes 0x87 0xBC):
  `SSC 1 0 | 0011 0000 0001 P=0 | 1011 0101 P=0 | 1000 0111 P=1 | 1011 1100 P=0 | BP | A/N | BP`

### 2.4 Command set

Opcode ranges: [V] S4 Table 4-1 (all rows), cross-checked with the constants in Linux
`spmi.h` [V2 S12] and with the command names in S3's trigger list [V]. Bit patterns marked
(fig) were read off a figure; the others follow from the opcode range [A].

| Command | Opcode (8-bit command field) | Bit pattern | Register address | Data bytes | Direction of data | Sources for layout |
|---|---|---|---|---|---|---|
| Extended Register Write | 0x00-0x0F | `0000 BBBB` (fig) | 8 bit, 1 address frame | BBBB + 1 = 1..16 | initiator -> slave | S6 FIG. 4, FIG. 6 [V] |
| Reset | 0x10 | `0001 0000` | none | 0 | - | S4 [V], S12 [V2] |
| Sleep | 0x11 | `0001 0001` | none | 0 | - | S4 [V], S12 [V2] |
| Shutdown | 0x12 | `0001 0010` | none | 0 | - | S4 [V], S12 [V2] |
| Wakeup | 0x13 | `0001 0011` | none | 0 | - | S4 [V], S12 [V2] |
| Authenticate | 0x14 | `0001 0100` | none | 4 from the master interleaved with 4 from the slave (master byte, slave byte, repeated 4 times), per Gowin's description | both | S4 s6.2 [V]; not confirmed elsewhere |
| Master Read | 0x15 | `0001 0101` (fig) | 8 bit, in a master's register space | 1 | master -> initiator | S7 FIG. 14 [V] |
| Master Write | 0x16 | `0001 0110` (fig) | 8 bit, in a master's register space | 1 | initiator -> master | S7 FIG. 14 [V] |
| (0x17-0x19) | not listed anywhere | | | | | UNKNOWN / presumably reserved [A] |
| Transfer Bus Ownership (TBO) | 0x1A | `0001 1010` (fig), address field 0000 | none | 1 response frame from the master taking over | other master -> bus | S5 Fig. 46 [V] |
| Device Descriptor Block Master Read | 0x1B | `0001 1011` | none | 10 in the one decoded example | master -> initiator | S3 results table [V]; length rule UNKNOWN |
| Device Descriptor Block Slave Read | 0x1C | `0001 1100` | none | 10 in the one decoded example | slave -> initiator | S3 results table [V]; length rule UNKNOWN |
| (0x1D-0x1F) | not listed anywhere | | | | | UNKNOWN |
| Extended Register Read | 0x20-0x2F | `0010 BBBB` | 8 bit, 1 address frame | BBBB + 1 = 1..16 | slave -> initiator | S4 [V]; S3 example (count field 3 = 4 bytes) [V] |
| Extended Register Write Long | 0x30-0x37 | `0011 0BBB` (fig) | 16 bit, 2 address frames (high, low) | BBB + 1 = 1..8 | initiator -> slave | S6 FIG. 5, FIG. 7 [V] |
| Extended Register Read Long | 0x38-0x3F | `0011 1BBB` | 16 bit, 2 address frames | BBB + 1 = 1..8 | slave -> initiator | S4 [V]; S3 example (count field 6 = 7 bytes) [V] |
| Register Write | 0x40-0x5F | `010A AAAA` | 5 bit (0x00-0x1F), inside the command | 1 | initiator -> slave | S4 [V]; S12 (5-bit address, one byte) [V2] |
| Register Read | 0x60-0x7F | `011A AAAA` | 5 bit (0x00-0x1F), inside the command | 1 | slave -> initiator | S4 [V]; S12 [V2] |
| Register 0 Write | 0x80-0xFF | `1DDD DDDD` (fig) | fixed: register 0 | 7 data bits inside the command, no data frame | initiator -> slave | S6 FIG. 10 [V]; S8 [V2] |

Notes on the table:

- **Byte count encoding**: the count field holds (number of bytes - 1). Stated for the
  value 0 (one byte) and 1 (two bytes) in S6 col. 10 [V]; the S3 decoder prints "3 (4)",
  "1 (2)", "6 (7)" [V].
- Register 0 Write is the shortest sequence and the only command whose top bit is 1; it
  exists for low latency [V S1, S6 col. 15].
- The 5-bit, 8-bit and 16-bit commands address one register space of up to 65,536 one-byte
  registers: the short commands reach the first 32, the extended ones the first 256, the
  long ones all of it. This is spelled out in S8 for the sibling protocol RFFE, which that
  patent treats together with SPMI [V2]; for SPMI itself it is [A]. Which command types a
  given slave implements is device specific.
- Within a burst the register address advances by one per data byte ([A]: S8 says a
  16-byte extended access spans 16 registers [V2]). What a slave does when an 8-bit-address
  burst runs past 0xFF is UNKNOWN.
- Meaning of the power commands as described in Linux's interface comments [V2 S12]: Reset
  re-initialises the slave and returns its registers to reset values; Sleep puts it in a
  device-defined SLEEP state; Wakeup moves it from SLEEP to ACTIVE; Shutdown puts it in
  SHUTDOWN. What register access does in SLEEP/SHUTDOWN: UNKNOWN (device specific [A]).
- Master Read / Master Write let another device, typically a request-capable slave, read
  or write one byte in a master's 8-bit register space [V S7 col. 18-19, S4 s4.2 example].
  Fuchsia's API has a matching "watch for writes from the slave to the controller" call
  [V2 S14], so slave-to-master notification over SPMI is a real use.
- TBO, see 2.8. DDB contents and Authenticate algorithm: UNKNOWN.

### 2.5 Sequence layout per command

`ARB` = arbitration, `P` = odd parity bit, `BP` = bus park, `A/N` = ACK/NACK bit (v2.0),
`{..}` = driven by the responder. Rows tagged (fig) are drawn in a figure I read; the
others are built by analogy and are [A].

| Command | Layout after `ARB, SSC(1,0)` | Tag |
|---|---|---|
| Extended Register Write | `SA[3:0] 0000 BC[3:0] P` , `A[7:0] P` , (BC+1) x `D[7:0] P` , `BP` , `A/N` , `BP` | (fig) S6 FIG. 4 [V]; A/N position S6 col. 9 [V] |
| Extended Register Write Long | `SA[3:0] 00110 BC[2:0] P` , `A[15:8] P` , `A[7:0] P` , (BC+1) x `D[7:0] P` , `BP` , `A/N` , `BP` | (fig) S6 FIG. 5 [V] |
| Register 0 Write | `SA[3:0] 1 D[6:0] P` , `BP` , `A/N` , `BP` | (fig) S6 FIG. 10 [V]; A/N S8 [V2] |
| Master Write | `00 MID[1:0] 0001 0110 P` , `A[7:0] P` , `D[7:0] P` , `BP` , `A/N` , `BP` | (fig) S7 FIG. 14 [V] |
| Master Read | `00 MID[1:0] 0001 0101 P` , `A[7:0] P` , `BP` , `{D[7:0] P}` , `BP` | (fig) S7 FIG. 14 [V] |
| Register Write | `SA[3:0] 010 A[4:0] P` , `D[7:0] P` , `BP` , `A/N` , `BP` | [A] |
| Register Read | `SA[3:0] 011 A[4:0] P` , `BP` , `{D[7:0] P}` , `BP` | [A], by analogy with Master Read |
| Extended Register Read | `SA[3:0] 0010 BC[3:0] P` , `A[7:0] P` , `BP` , (BC+1) x `{D[7:0] P}` , `BP` | [A] |
| Extended Register Read Long | `SA[3:0] 00111 BC[2:0] P` , `A[15:8] P` , `A[7:0] P` , `BP` , (BC+1) x `{D[7:0] P}` , `BP` | [A] |
| Reset / Sleep / Shutdown / Wakeup | `SA[3:0] 0001 00cc P` , `BP` , `A/N` , `BP` | [A]; S3 p.4 shows a decoded Reset to slave 9 with parity 0 followed by a one-bit field of value 1, which fits an ACK |
| Transfer Bus Ownership | `0000 0001 1010 P` , `BP` , then one response frame, see 2.8 | (fig) S5 Fig. 46 [V] |

The pattern to remember [V for the figures, A for the generalisation]:

- Writes: the initiator sends everything, then bus park, then the receiver gives the
  ACK/NACK bit, then a second bus park.
- Reads: after the last frame sent by the initiator there is a bus park (line turnaround),
  then the responder sends the data frames with its own parity bits, then a bus park.
  **A read has no ACK/NACK bit**; the parity bit of each returned frame is the only check.

Decoded examples printed in S3 (results table screenshot, [V]); useful as model test data:

| Command | Address field | Register | Count field (frames) | Data |
|---|---|---|---|---|
| Master Read | 2 | 0xEB | - | B1 |
| Master Write | 0 | 0x01 | - | B6 |
| Register Read | 3 | 0x01 | - | D8 |
| Register Write | A | 0x0F | - | 38 |
| Extended Register Read | C | 0x0E | 3 (4) | 97 28 91 69 |
| Extended Register Write | 3 | 0xB5 | 1 (2) | 87 BC |
| Extended Register Read Long | F | 0x4744 | 6 (7) | 49 CE B7 57 12 CE 1C |
| Extended Register Write Long | 9 | 0xD58D | 1 (2) | 71 BA |
| DDB Master Read | 3 | - | - | 03 C3 CF FD 01 AD CE 13 B6 13 |
| DDB Slave Read | 8 | - | - | 26 5B 8F EC 23 34 F9 E1 8C CE |
| Register 0 Write | 8 | - | - | 25 |
| Transfer Bus Ownership | - | - | - | 50 |

### 2.6 ACK/NACK and error rules

| Rule | Detail | Source |
|---|---|---|
| Exists only in v2.0 | v1.x devices have no ACK/NACK cycle. | S1, S6 col. 9 [V] |
| Position | After the first bus park at the end of the sequence; followed by a second bus park. | S6 col. 9, S7 FIG. 14 [V]; S8, S9 [V2] |
| Addressed by USID or MID | The addressed device drives the bit: **1 = ACK** (sequence received correctly), **0 = NACK**. A missing device also reads as 0, because the pull-down holds the line low [A]. | S6 col. 9, col. 11 [V] (the first passage in S6 says "received correctly" for both values, an evident slip; the later passage, about driving SDATA high to acknowledge and leaving it low on error, removes the doubt) |
| Addressed by GSID | Sense is reversed: a slave that received correctly keeps its driver off; a slave that saw an error drives **1 = NACK**. So 0 = everybody happy (or nobody there), 1 = at least one member failed. The initiator cannot tell which member complained. | S6 col. 9 [V]; S9 [V2] |
| v1.0 slave on a v2.0 bus | Never drives the bit; the master must ignore it. | S1 [V] |
| Which commands have the bit | Confirmed by a figure or text: Extended Register Write, Extended Register Write Long, Master Write, Register 0 Write. Confirmed absent: Master Read. Everything else: UNKNOWN from public sources; the reasonable reading is "every sequence whose data flows only towards the receiver, including Register Write and the four power commands, has it, and no read has it" [A]/[M]. | S6, S7 [V]; S8 [V2]; S1 only says "certain commands" [V] |
| Parity error at the receiver | A receiver that finds a parity error answers NACK (TI, "per SPMI standard"). | S16 snippet [V2] |
| No answer to a read | Shows as a no-response frame (all zeros, parity 0), i.e. a parity error at the initiator. | S3 [V] + [A] |
| What masters do next | Not defined by the bus as far as the sources go. TI's devices retry up to a programmed limit and treat exhaustion as a bus failure; losing arbitration does not count as a failed attempt. Fuchsia reports a NACK to the client as a refused I/O that may be retried. | S16 snippet, S14 [V2] |
| Command-frame parity error and masters | A parity error in a command frame can lead to a master being disconnected from the bus (listed as a verification case). | S5 slide 7, 11 [V] |
| Beyond the standard | One parity bit per frame is weak, so at least one vendor adds its own check on top: TI's multi-PMIC link sends a 2-byte Extended Register Write to the group ID, with the second byte a CRC-8 (polynomial x^8 + x^2 + x + 1) over the payload bits of the command, address and first data frames, parity bits excluded. This is TI's convention, not SPMI. | S16 s8.4.2.2 [V2] |

### 2.7 Arbitration and priority

Source: S5 (v1.0 figures) [V], S4 [V], S1 [V], S16 [V2]. This is the controller
hardware's job; software only sees its effects (latency, and possibly a choice between
"priority" and "secondary" requests).

1. **Request.** On an idle bus any connected master, a master that wants to connect, or a
   request-capable slave raises SDATA while SCLK is low [V S5 Fig. 18, S6 col. 8].
2. **Arbitration clock.** The BOM starts SCLK; requesters release SDATA on the falling
   edge; the BOM performs a bus park [V S5 Fig. 18]. The slots that follow, one SCLK
   period each, in this order [V S5 Fig. 26, Fig. 28]:

   | Slot | Who may drive a 1 | What happens when it is 1 |
   |---|---|---|
   | C bit | a master that wants to connect to the bus | the BOM gives 3 more clocks and sends its own MID[1], MID[0], then a bus park; arbitration continues |
   | A bit | a request-capable slave with a priority ("alert") request | slave arbitration: bus park, then the contenders send SA3, SA2, SA1, SA0, each followed by a bus park; the survivor sends SSC and its sequence |
   | master priority slots 0, 1, 2, 3 | a master with a priority request, in the slot of its current priority level | that master wins, takes over as BOM (SCLK handover) and sends SSC and its sequence |
   | SR bit | a request-capable slave with a secondary request | slave arbitration as above |
   | master secondary slots 0, 1, 2, 3 | a master with a secondary request | as for the priority slots |
   | (nobody) | | bus returns to idle |

3. **Resulting priority order**, highest first: A-bit slave request, master priority
   request, SR-bit slave request, master secondary request [V S4 s3.4; S16 Table 8-21 V2;
   order of the flow diagram S5 Fig. 18 V].
4. **Among slaves**: decided by the 4-bit address sent during slave arbitration; the larger
   address wins [V S4 s3.4]. All devices can see the winner's address during arbitration,
   but the sequence that follows does not carry the sender's identity [V2 S11].
5. **Among masters**: a round-robin scheme rotates the masters' priority levels so that
   each gets equal access [V S1, S4 s3.4]. The level in use is visible to analysers as
   "MPL" (S3 screenshot shows "MPL:2" in front of a sequence) [V]. The exact rotation rule
   is UNKNOWN; S10 mentions that a master computes its level and that a wrong computation
   makes two masters believe they own the bus [V2].
6. Noise is an explicit design concern: a spike on SDATA during idle starts a phantom
   arbitration that ends with all slots empty; a spike in the A slot produces a phantom
   slave arbitration followed by a no-response frame [V S5 Fig. 26-28].
7. Real use of the levels (TI multi-PMIC): A-bit for state-change messages from targets to
   the controller, priority arbitration for state-change messages from the controller,
   SR-bit for a target reporting its ID, secondary arbitration for the controller polling
   IDs [V2 S16 Table 8-21].

### 2.8 Bus initialisation, connecting, ownership transfer (multi-master only)

All [V] from S5 unless noted; v1.0 figures.

- A master is not connected after power-up; it listens first [V S4 s3.2]. To connect it
  watches for an SSC, for bus idle, or for an arbitration in progress (three flow charts).
  If it sees SCLK activity a BOM exists and it joins through the C bit. If the bus stays
  silent for (MID + 1) x T_BT it assumes the BOM role itself and starts the arbitration
  clock; so master 0 may start after 1 x T_BT, master 3 after 4 x T_BT. T_BT is a time
  constant of the specification (the name suggests "bus time-out" [A]); its value is
  UNKNOWN. In the figure for "initialisation with a pending slave request" it is drawn
  after a 64 us limit by which waking masters must have released SCLK, and the
  monitoring period is drawn as longer than 5 x T_BT.
- **SCLK handover**: after the arbitration clock the losing BOM stops driving; the winner
  waits one period of its internal clock and must produce the SSC within T_BT.
- **Transfer Bus Ownership (0x1A)**: sent by the BOM with address field 0000. After the
  command frame and bus park, the other masters answer in priority-level order inside one
  frame: empty levels leave a 0, the first present master sends a 1 followed by its
  MID[1:0], the rest of the frame, parity and a bus park, and becomes the BOM. If nobody
  answers the bus becomes "not initialised". (The decoded TBO in S3 carries data 0x50 =
  `0101 0000`: first level empty, a master answers in the second, MID = 01 [A].)
- A master leaves the bus with TBO, or is dropped after a command parity error [V S5
  slide 7; S4 s3.2].

### 2.9 How existing software abstracts SPMI

| Stack | Controller interface | Client interface | Notes | Source |
|---|---|---|---|---|
| Linux | 3 callbacks: `cmd(ctrl, opcode, sid)`, `read_cmd(ctrl, opcode, sid, addr, buf, len)`, `write_cmd(ctrl, opcode, sid, addr, buf, len)`. The core passes the **base opcode** (0x00, 0x20, 0x30, 0x38, 0x40, 0x60, 0x80, 0x10-0x13) and the address/length separately; merging them into the command field is the controller's business. | register read/write (addr <= 0x1F, 1 byte), zero write (7 bits, value not range-checked), extended read/write (1..16 bytes), extended long read/write (1..8 bytes), reset/sleep/wakeup/shutdown. Out-of-range arguments give "invalid argument". | Only USID devices are created from the device tree (`reg = <id type>`, type 0 = USID, 1 = GSID; group entries are skipped). No API for authenticate, master read/write, TBO, DDB. | S12, S13 [V2] |
| Linux regmap over SPMI | - | "base": one short command per byte; the first byte of a write that starts at address 0 uses the register-0 command. "ext": address <= 0xFF uses the 8-bit extended command in chunks of up to 16, otherwise the long command in chunks of up to 8. The test looks only at the chunk's start address, so a chunk starting below 0x100 may run past it. | The chunking rule is worth copying; the boundary behaviour is worth fixing. | S12 [V2] |
| U-Boot | 2 callbacks: `read(bus, usid, pid, reg)` returning the byte, `write(bus, usid, pid, reg, value)`. | `spmi_reg_read`, `spmi_reg_write`: one byte at {slave, peripheral (upper address byte), register (lower byte)}. | The smallest useful shape: one-byte access to a 16-bit address. | S15 [V2] |
| Fuchsia | (driver-internal) | `RegisterRead(address16, size)`, `RegisterWrite(address16, data)`: the implementation chooses the command variant; a NACK surfaces as a distinct error that the client may retry; a watch call reports writes that the slave sends to the controller; "sub-targets" give a client a window of a slave's register space. | Slave ID 0..15. | S14 [V2] |
| Zephyr | none | none | No SPMI class exists. | sibling note; [V2] |

## 3. Facts that drive a software design

1. Software addresses a slave with 4 bits and a register with at most 16 bits; every
   register is one byte.
2. Seven register-access commands differ only in opcode, address width and maximum length
   (table in 4.2). One generic transfer routine plus a 7-row table covers them all.
3. The command byte on the wire is `base | (len - 1)`, `base | addr5` or `0x80 | data7`.
4. Reads are protected by parity only; writes additionally by ACK/NACK when the slave is
   v2.0 and addressed by its unit ID. A write to a v1.0 slave or to an absent slave whose
   ACK is ignored cannot be detected at the bus level; only a read-back can.
5. The meaning of the ACK/NACK bit depends on something the wire does not show (unit ID,
   group ID, or v1.0 slave). The initiator must be told.
6. Sequences are short. Counting SSC 2, command frame 13, address frame 9, data frames
   9 each, and about 3 cycles for park/ACK/park, plus the arbitration phase (labelled 18
   cycles in S6), a one-byte extended write is about 54 SCLK cycles and a 16-byte one about
   190 [A]. That is about 2 us to 7 us at 26 MHz, but 1.7 ms to 6 ms at 32 kHz. Whether a
   controller driver may busy-wait depends entirely on the bus clock.
7. Multi-master features (connect, TBO, round robin), request-capable slaves, DDB and
   authentication never appear in the Linux or U-Boot client interfaces [V2]. A single-
   master PMIC bus does not need them.

## 4. Recommendations for kw-rtos

All of section 4 is [D]. It follows FRAME.md (driver model, generated device tables, host
models for unknown controllers) and keeps the three-slot ops table already proposed in the
sibling note `research/linux-driver-model.md` (3.4, "SPMI controller: 3 slots, 12 bytes").

### 4.1 Controller ops table (class ops of the SPMI controller driver)

```c
/* include/kw/drivers/spmi.h (sketch) */
struct kw_spmi_ops {
    int (*cmd)      (const struct kw_device *dev, uint8_t opcode, uint8_t sid);
    int (*read_cmd) (const struct kw_device *dev, uint8_t opcode, uint8_t sid,
                     uint16_t addr, uint8_t *buf, uint32_t len);
    int (*write_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid,
                     uint16_t addr, const uint8_t *buf, uint32_t len);
};
```

Contract (write it in the header; it is the part controller authors get wrong):

| Point | Rule |
|---|---|
| `opcode` | The **base** value, never the wire byte: 0x00 ext write, 0x20 ext read, 0x30 ext write long, 0x38 ext read long, 0x40 write, 0x60 read, 0x80 register-0 write; for `cmd`: 0x10 reset, 0x11 sleep, 0x12 shutdown, 0x13 wakeup. Real controller blocks usually want "kind, address, count" in separate fields; a block that wants the raw command byte calls the shared encoder below. |
| `sid` | Bits 3:0 = the 4-bit identifier. Bit 7 (`KW_SPMI_SID_GROUP`): the value is a group ID, so the ACK/NACK sense is reversed and only writes are legal. Bit 6 (`KW_SPMI_SID_NOACK`): v1.0 slave, ignore the ACK/NACK bit. Putting the two flags in the spare bits costs nothing and keeps the three-slot table. A controller that cannot honour a flag returns an error. |
| `addr`, `len` | Already range-checked by the bus layer (table 4.2). For 0x80, `addr` is 0, `len` is 1 and `buf[0]` holds the 7-bit value. |
| Result | 0, or a negative `KW_E*`. Proposed mapping: parity error, no-response frame or NACK -> `KW_EIO`; the block never finished (arbitration never granted, clock missing) -> `KW_ETIMEOUT`; opcode not implemented by this block -> `KW_EINVAL` (or a new "not supported" code if the design adds one: `kw.h` has none today). |
| Execution | Synchronous; thread context; the bus layer holds the per-bus lock, so the callback never needs its own. It may poll or sleep (fact 6 in section 3). |
| Unused slots | May be NULL (FRAME.md); the bus layer returns `KW_EINVAL` then. |

Shared encoder and decoder, used by any raw-command controller driver and by the host
model, so that the encoding exists once:

```c
static inline uint8_t kw_spmi_wire_cmd(uint8_t op, uint16_t addr, uint32_t len, uint8_t d0)
{
    if (op & 0x80) return 0x80 | (d0 & 0x7F);                      /* register 0 write        */
    if (op & 0x40) return op | (addr & 0x1F);                      /* register write / read   */
    if (op & 0x20) return op | ((len - 1) & ((op & 0x10) ? 7 : 15)); /* 0x20 ext read; 0x30/0x38 long */
    if (op & 0x10) return op;                                      /* 0x10..0x1F commands     */
    return op | ((len - 1) & 15);                                  /* 0x00 ext write          */
}
/* address frames that follow the command frame: 0x00/0x20 -> 1; 0x30/0x38 -> 2 (high byte
 * first); everything else -> 0.  odd parity bit of a frame f: 1 ^ (popcount(f) & 1).      */
```

Decode by leading bits (for the model): `1xxxxxxx` register-0 write; `011aaaaa` read;
`010aaaaa` write; `00111bbb` ext read long; `00110bbb` ext write long; `0010bbbb` ext
read; `0001xxxx` commands; `0000bbbb` ext write.

Checked in this session (host compiler, scratch directory outside the repository): the
encoder above gives the expected byte for every length, address and data value of every
class; the decode rule partitions the 256 command values into 16 + 16 + 16 + 8 + 8 + 32 +
32 + 128, matching the opcode ranges of 2.4; the parity rule reproduces the four examples
drawn in S6 FIG. 6/7; the S3 examples encode to 0x01 (ext write, 2 bytes), 0x23 (ext read,
4), 0x3E (ext read long, 7), 0x31 (ext write long, 2), 0xA5 (register-0 write of 0x25).

### 4.2 Bus API (class core, `drivers/spmi/spmi_core.c`)

```c
int kw_spmi_read      (dev, sid, uint16_t addr, uint8_t *buf, uint32_t len);       /* any addr, any len */
int kw_spmi_write     (dev, sid, uint16_t addr, const uint8_t *buf, uint32_t len);
int kw_spmi_command   (dev, sid, uint8_t opcode);         /* KW_SPMI_OP_RESET / SLEEP / SHUTDOWN / WAKEUP */
int kw_spmi_update    (dev, sid, uint16_t addr, uint8_t mask, uint8_t value);      /* read-modify-write under one lock */
/* exact-command calls, optional (KW_CFG_SPMI_EXACT): */
int kw_spmi_reg_read  (dev, sid, uint8_t addr5, uint8_t *val);
int kw_spmi_reg_write (dev, sid, uint8_t addr5, uint8_t val);
int kw_spmi_reg0_write(dev, sid, uint8_t val7);
int kw_spmi_ext_read  (dev, sid, uint8_t addr, uint8_t *buf, uint32_t len);        /* 1..16 */
int kw_spmi_ext_write (dev, sid, uint8_t addr, const uint8_t *buf, uint32_t len);
int kw_spmi_extl_read (dev, sid, uint16_t addr, uint8_t *buf, uint32_t len);       /* 1..8  */
int kw_spmi_extl_write(dev, sid, uint16_t addr, const uint8_t *buf, uint32_t len);
```

One out-of-line worker `spmi_xfer(dev, kind, sid, addr, buf, len)` and this const table do
all the checking; the exact-command calls are one-line wrappers:

| kind | base opcode | highest address | lengths | direction | extra check |
|---|---|---|---|---|---|
| REG_READ | 0x60 | 0x1F | 1 | read | - |
| REG_WRITE | 0x40 | 0x1F | 1 | write | - |
| REG0_WRITE | 0x80 | 0 | 1 | write | value <= 0x7F, else `KW_EINVAL` (Linux lets it through; bit 7 cannot be sent) |
| EXT_READ | 0x20 | 0xFF | 1..16 | read | - |
| EXT_WRITE | 0x00 | 0xFF | 1..16 | write | - |
| EXTL_READ | 0x38 | 0xFFFF | 1..8 | read | - |
| EXTL_WRITE | 0x30 | 0xFFFF | 1..8 | write | - |

Rules:

- `sid & 0x0F` must be the whole identifier apart from the two flag bits; a read with
  `KW_SPMI_SID_GROUP` is `KW_EINVAL`.
- `kw_spmi_read/write` choose the command per chunk: start address <= 0xFF -> 8-bit
  extended, chunk = min(remaining, 16, 0x100 - addr); otherwise long, chunk =
  min(remaining, 8). Splitting at 0x100 avoids relying on unknown slave behaviour at the
  8-bit boundary (2.4). They never use the 5-bit or register-0 commands: those save a few
  bit times per access and cost code; offer them only as the explicit calls.
- One mutex per controller instance, taken for each sequence and across the two sequences
  of `kw_spmi_update`. Cores and threads share one bus; without it two cores would both
  program the controller. In BL1 (no scheduler) the lock compiles to nothing.
- Retries: default none (`KW_CFG_SPMI_RETRIES` = 0). A retry after a NACK may repeat a
  write whose first attempt did land (the error may have been in the ACK), which matters
  for write-one-to-clear or toggle registers. Let the PMIC driver decide.
- A slave is a const pair generated from the device tree: `{ const struct kw_device *bus;
  uint8_t sid; }` (sid already carrying the flags). No slave device/driver objects, no
  bus enumeration.

Size: the sibling note measured this style of core at 58 / 66 bytes for each of the read
and write helpers and 18 bytes for the command helper (Cortex-M0 / M3). The generic
chunking pair and the lock add perhaps another 100 bytes [A]. With `KW_CFG_SPMI_EXACT`
off, only `kw_spmi_read`, `kw_spmi_write`, `kw_spmi_update` and `kw_spmi_command` exist.

Leave out until a use appears: authenticate, master read/write, TBO, DDB reads, group-ID
ACK aggregation beyond the flag, reception of slave-initiated writes. If PMIC interrupts
arrive over SPMI on the real chip (a request-capable slave writing to the master), a
fourth optional slot "register a receive callback" will be needed; note it as an open
point rather than building it now.

### 4.3 Driver-model fit

| Aspect | Proposal |
|---|---|
| Device tree | Controller node with `#address-cells = <2>`, `#size-cells = <0>`; child `reg = <id type>` with type 0 = unit ID, 1 = group ID, as in the Linux binding, so existing board files look familiar. Optional child property for "v1.0 slave" (sets `KW_SPMI_SID_NOACK`). Optional controller property for the bus clock in Hz (32 kHz .. 15 MHz LS / 26 MHz HS). The generator emits only the 8-byte slave pair. |
| File operations | The owner requires open/close/read/write/ioctl. Map them the POSIX way with no new structures: file position = `(sid << 16) | register address`; `lseek` then `read`/`write` call `kw_spmi_read`/`kw_spmi_write`; one ioctl sends a power command. A shell command or a user module can then poke a PMIC with plain file calls. |
| suspend / resume | Controller: gate its clock. Slaves: the PMIC driver, not the bus, decides whether to send SLEEP/WAKEUP (Linux ties them to runtime PM [V2]; that policy is not needed here). |
| Boot stages | BL0 (16 KB): no SPMI unless a rail must be changed before storage can be read; if so only `write_cmd` with the long command. BL1: polling controller driver, no lock. |

### 4.4 Host-side behavioural model

There is no controller register model to write (no IP chosen). Build two pieces so that
the slave side survives the day a real controller is picked:

1. **Slave/bus model** (`tests/models/spmi_bus_model.c`), entered at sequence level:
   input = address field, wire command byte, address frame bytes, write data, plus the
   "group" hint; output = read data, a per-frame parity flag, "somebody responded", and
   the value of the ACK/NACK bit.
2. **Simulated controller driver** (host board only) that implements `kw_spmi_ops` by
   building the wire command byte with `kw_spmi_wire_cmd()` and calling the model. A
   future register-level controller model on the simulated register bus calls the same
   model.

What the model must emulate:

| # | Behaviour | Why |
|---|---|---|
| 1 | Up to 16 slaves selected by unit ID; each may also list group IDs (writes only). Unit and group IDs share one 4-bit space. | addressing, group writes |
| 2 | Decode of the command byte by the ranges of 2.4, including count = field + 1 and the 5-bit address, 1 or 2 address frames (high byte first). | proves the encoder and the chunking |
| 3 | A register space per slave of up to 64 KiB of bytes (sparse or a few pages), reset values, optional read-only masks, address + 1 per burst byte. Reject (test failure) any burst that crosses 0x100 with the 8-bit command, since the bus layer must never send one. | register semantics |
| 4 | Register-0 write stores the 7-bit value in register 0 (bit 7 written as 0: an assumption, flag it in the model). | optional command |
| 5 | Parity: generate and check odd parity per frame; injectable errors on the command frame, an address frame, the n-th data frame, and on returned read data. Command-frame error -> the slave ignores the sequence. | error paths |
| 6 | ACK/NACK: v2.0 slave on its unit ID drives 1 after a clean write, leaves 0 after an error; group write: 1 only if some member saw an error; v1.0 slave never drives. Absent slave: 0. | the polarity trap of 2.6 |
| 7 | Reads from an absent or shut-down slave return a no-response frame (data 0x00, parity bit 0) -> the driver must report `KW_EIO`, not a valid zero. | absent slave must not read as 0 |
| 8 | Power state per slave: ACTIVE, SLEEP, SHUTDOWN, driven by 0x10-0x13; RESET restores reset values. Whether registers answer in SLEEP is a per-slave option (unknown in general). | command path |
| 9 | Optional delay/"bus busy" injection so the controller driver returns `KW_ETIMEOUT`. | time-out path |
| 10 | A re-entrancy assertion (a sequence starting while another is in flight fails the test) and a trace log of {opcode, sid, addr, len, data, result}. | proves the bus lock on 1/2/4/16 simulated cores and lets tests assert the exact commands chosen |

Not needed in the model: arbitration slots, multiple masters, TBO, SCLK handover, DDB,
authentication, request-capable slaves. Add a bit-level encoder (SSC, 13-bit and 9-bit
frames, parks) only if a bit-banged or raw-frame controller is ever written; the S3 table
in 2.5 and the worked example in 2.3 are ready-made vectors.

Minimum test list: command choice and chunk sizes for lengths 1, 8, 9, 16, 17 at addresses
0x00, 0xF8, 0xFF, 0x100, 0xFFFF; every range error returns `KW_EINVAL` without touching
the controller; absent slave on read and on write, with and without the no-ACK flag;
parity injection on each frame position; group write reaching two slaves and the reversed
NACK; the four power commands; `kw_spmi_update` atomicity under contention; controller
with a NULL slot.

## 5. Open questions / unverified items

| Item | Status |
|---|---|
| The MIPI SPMI v2.0 specification text | Not read (members only). Everything here is second-hand. |
| Parity coverage of the command frame (all 12 bits vs. the 8 command bits) | [M] 12 bits; public examples cannot distinguish (2.3). Matters only at bit level. |
| Layouts of Register Write, Register Read, Extended Register Read, Extended Register Read Long, Reset/Sleep/Shutdown/Wakeup | Built by analogy with the five layouts seen in figures [A]. |
| Complete list of commands that carry ACK/NACK in v2.0 | Confirmed: ext write, ext write long, master write, register-0 write; confirmed absent: master read. Others [A]/[M]. |
| Timing: T_BT, bus-park length, SCLK duty and set-up/hold, sampling edges, the "18 cycles" arbitration label, 64 us limit | UNKNOWN. Only names and relative order were visible. |
| Voltage thresholds, drive strengths, pull-down value | UNKNOWN beyond "1.2 V / 1.8 V, 50 pF". |
| Device descriptor block: length and fields | UNKNOWN. One decoder screenshot shows 10 data bytes. |
| Authenticate: exact sequence and algorithm | Only Gowin's one-line description (4 x master byte + slave byte). |
| Opcodes 0x17-0x19 and 0x1D-0x1F | Not listed in any source. |
| Address auto-increment inside a burst; behaviour past 0xFF or 0xFFFF | [A] increment by one; overflow UNKNOWN. |
| Bit 7 of register 0 after a Register 0 Write | UNKNOWN. |
| Whether the 5-bit, 8-bit and 16-bit commands always address the same register space in SPMI | Stated for RFFE in S8 [V2]; for SPMI [A]. |
| Slave behaviour in SLEEP and SHUTDOWN; what RESET resets | Device specific; only Linux's one-line descriptions [V2]. |
| How a group ID is programmed into a slave; whether reads may use a group ID | UNKNOWN; reads to a group make no electrical sense [A]. |
| Round-robin rule for master priority levels; v2.0 changes to arbitration | UNKNOWN; S5 shows v1.0 figures. |
| Device "classes" beyond the two speed classes | UNKNOWN. |
| TI retry behaviour and "lost arbitration is not a failed attempt" | Seen only in a search-result summary of the TI data sheet. |
| The SPMI controller IP of the target SoC, whether its slaves are v1.0 or v2.0, whether PMIC interrupts arrive over SPMI | Project unknowns (FRAME.md section 9). They decide: flag bit use, need for a receive callback, polling vs. interrupt. |
