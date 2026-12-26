# Data sheet of the placeholder chip `kwref_arm_m3`

A real chip comes with a data sheet. This one does not exist: **every number here is a PLACEHOLDER**, invented so that the ROM code, the
BL1, the firmware and the chain test can describe the same chip. What the boot contract fixes is marked [C] and holds for every chip.

This document contains no source, and no project reads it when it is built. Each of `kw-rom`, `kw-bl1`, `kw-rtos` (all in
`soc/kwref_arm_m3/`) and `chain-test` (`chips/kwref_arm_m3.json`) holds a copy of its numbers, made by hand. When a number changes, it
changes here first and then in the four copies; a copy that was forgotten shows in the chain test.

## Overview

| Item | Value |
|---|---|
| chip id | 0x4B03 (contract 9.2) |
| ROM version | 4, so the field `rom` of the information block is 0x4B030004 |
| CPU | 2 x Cortex-M3 with VTOR; NVIC with 32 lines and 3 priority bits. MPU and global exclusive monitor: unknown, no program may use them |
| accepted CPU kinds | 0x03 only: the ROM relays no exception, so images of the kinds 0x01 and 0x02 cannot take one |
| oscillator | 24 MHz |
| CPU and bus clock | 8 MHz after a reset |
| reset | pin, SYSRESETREQ or watchdog: it reaches every core and every device, the clock controller included; all cores leave it together |
| RAM | keeps its content over a warm reset; may be read before it is written |
| caches | none |

## Memory map

| Address | Size | Content |
|---|---|---|
| 0x00000000 | 0x4000 | mask ROM |
| 0x10000000 | 0x20000 | code RAM. The last 0x4000 bytes, 0x1001C000 to 0x1001FFFF, are the loader area: BL1 lives there |
| 0x20000000 | 0x10000 | data RAM. First the shared block [C]: 64 bytes with two cores, the gate of core 1 at 0x20000030. The last 4096 bytes, from 0x2000F000, are the loader data area [C] |

Window of an image [C]: the ROM may load to all of code RAM, a BL1 below itself, 0x10000000 to 0x1001BFFF: at most 114,688 bytes of
payload and signature.

| Address | Device | Line | Clock |
|---|---|---:|---|
| 0x40000000 | clock controller | - | - |
| 0x40001000 | UART 0 | 1 | bus, gate 1 |
| 0x40002000 | UART 1 | 2 | bus, gate 2 |
| 0x40003000 | I2C 0 | 3 | bus, gate 3 |
| 0x40004000 | SPI controller 0; NOR at chip select 0 | 4, not used by the unit | SPI clock, gate 4 |
| 0x40005000 | eMMC host, Synopsys DW MSHC: data FIFO at +0x200, 128 words deep, 32 bits wide | 5 | bus, gate 5; card clock from the oscillator, gate 6 |
| 0x40007000 | DMA controller, PL080 | 7 | bus, gate 7 |
| 0x40008000 | watchdog | - | bus, gate 8, for the registers; it counts with a clock of its own |
| 0x40009000 | SPMI 0 | 9 | bus, gate 9 |
| 0x4000A000 | timer 0 | 10 | oscillator, gate 10 |
| 0x4000B000 | system block | 31 of each core | - |
| 0x4000C000 | SPI controller 1, for memory commands | 11 | bus, gate 11 |

An access to any other address is a bus fault. The eMMC host and the DMA controllers are documented by their makers. UART 1, I2C, DMA,
SPMI, timer and SPI controller 1 are used by the firmware alone and described in `kw-rtos`; no loader and no part of the chain test
knows them.

## Boot

| Item | Value |
|---|---|
| media of the ROM | 1 eMMC boot areas, 3 SPI NOR, then the stream on UART 0 |
| stream | 115200 baud, 8N1: divider 69 |
| supply ramp of the eMMC | 35 ms |
| eMMC card clock | 24 MHz / (2 x 30) = 400 kHz during identification, 24 MHz / 2 = 12 MHz afterwards |
| SPI clock of the loaders | 8 MHz / 2 = 4 MHz |
| `clk_hz` in the information block | 8,000,000, flag 5 clear: no loader touches the clock controller |
| watchdog | does not run after a reset. No loader has a driver for it yet: flag 2 is always clear |

| Board | Id | Fitted |
|---|---|---|
| `ref_m3` | 0x0011 | eMMC with the four slots in its boot areas; SPI NOR of 16 MiB for data. Its first MiB stays free, because the ROM knows no board and looks for slots there, too |
| `ref_m3_n` | 0x001A | `ref_m3` without eMMC: the four slots are in the SPI NOR |

## UART (`kw,placeholder-uart`)

Registers of 32 bits, all 0 after a reset. Two FIFOs of 16 bytes on this chip. The same unit is on the other placeholder chips with FIFOs of
unknown depth, and contract 3.3 [C] promises that a ROM needs no receive FIFO: a loader relies on one byte in each direction.

| Offset | Register | Bits |
|---|---|---|
| 0x00 | DATA | write: 7:0 one byte into the transmit FIFO, only while TXNF is set. Read: takes the oldest received byte, only while RXNE is set; 8 framing error, 9 parity error, 10 break, 11 a byte before this one was lost |
| 0x04 | STATUS, read only | 0 RXNE: a received byte waits. 1 TXNF: the transmit FIFO has room. 2 TXIDLE: FIFO and shift register are empty, the last stop bit is out |
| 0x08 | CTRL | 0 EN; while it is 0 both FIFOs are empty and the line is idle. 1 RXIE: interrupt while RXNE. 2 TXIE: interrupt while TXNF. 3 PAREN, 4 PARODD, 5 STOP2, 6 FLOW (RTS, CTS), 9:8 data bits - 5 |
| 0x0C | BAUDDIV | 19:0 input clock / baud rate, at least 1. Set it before EN |

A change of BAUDDIV, of EN or of the format while a byte is being sent spoils the byte. The interrupt line is a level.

Use by a loader: BAUDDIV = 69; CTRL = 0x301; read DATA while RXNE; send a byte after TXNF; before a jump, a reset or a new set-up wait for
TXIDLE. It never sets RXIE or TXIE.

## SPI controller 0 (`kw,placeholder-spi`)

Registers of 32 bits, all 0 after a reset except CAPS. A shift register between two FIFOs of 16 bytes, up to four data lines, chip select
under software control. It has request lines to the DMA controller and no interrupt.

| Offset | Register | Bits |
|---|---|---|
| 0x00 | CTRL | 0 EN; while it is 0 the FIFOs are empty, the shift register stands and the chip select is released. 1 CPHA, 2 CPOL, 3 LSBF (lowest bit first), 4 CSHIGH, 10:8 number of the chip select: these change only while CSON is 0. 13:12 LINES (0 one, 1 two, 2 four), 14 DIROUT (with two or four lines: 1 sends, 0 receives; a byte written to DATA then only makes the clocks), 15 RXDIS (received bytes are dropped): these change only while BUSY is 0. 16 CSON: the chip select is asserted |
| 0x04 | CLKDIV | 15:0; SCK = input clock / (2 x (CLKDIV + 1)). Only while CSON is 0 |
| 0x08 | DATA | write: one byte into the transmit FIFO, which must not be full; it starts the clock. Read: one byte from the receive FIFO, which must not be empty |
| 0x0C | STATUS | 0 BUSY: a byte is on the wire or in the transmit FIFO. 1 RXVALID: the receive FIFO is not empty. 2 TXNF: the transmit FIFO is not full. 3 RXOVR, write 1 to clear: a byte came in with a full FIFO and is lost. 13:8 bytes in the receive FIFO, 21:16 bytes in the transmit FIFO |
| 0x10 | FIFOCFG | thresholds and enables of the two DMA requests: 5:0, 13:8, 16, 17 |
| 0x14 | CAPS, read only | 7:0 depth of the FIFOs (16 on this chip), 9:8 the most data lines as in LINES (2), 10 RXDIS exists (1): 0x610 |

The chip select changes only while BUSY is 0 and the receive FIFO is empty. A byte that hangs is stopped by CTRL = 0 alone.

Use by a loader: CTRL = 0; CLKDIV = 0; CTRL = EN. A frame: CTRL = EN + CSON; for each byte write DATA, wait until STATUS shows RXVALID without
BUSY, read DATA; CTRL = EN.

## Clock controller (`kw,reg-clocks`)

| Offset | Register | After a reset |
|---|---|---|
| 0x04 | 3:0 divider of the CPU and bus clock: 24 MHz / (value + 1) | 2: 8 MHz |
| 0x08 | clock of SPI controller 0: 2:0 divider, input / 2^value; 4 input: 0 bus clock, 1 oscillator | 0: 8 MHz |
| 0x10 | gates, 1 = open: bit 1 UART 0, 2 UART 1, 3 I2C 0, 4 SPI 0, 5 eMMC host, 6 eMMC card clock, 7 DMA, 8 watchdog, 9 SPMI, 10 timer 0, 11 SPI 1 | 0xFFE: all open |

A device whose gate is closed does not answer. Loaders leave this unit alone.

## System block

| Offset | Register |
|---|---|
| 0x00 | read only: number of the core that reads, 0 or 1 |
| 0x04 | write 1 << n: raises the interrupt between cores, line 31, of core n. It stays up until it is taken back |
| 0x08 | write 1 << n: takes it back |
| 0x0C | core run. A write changes nothing on this chip: core 1 left the reset with core 0 and waits in the ROM |
| 0x10, 0x14 | belong to other chips with this block (lock unit, vector remap); not here |

A loader reads offset 0x00 and nothing else.

## Watchdog (`kw,placeholder-wdt`)

| Offset | Register |
|---|---|
| 0x00 | CTRL: bit 0 EN, it counts. Goes off only by the write that directly follows KEY |
| 0x04 | LOAD: 11:0 time-out in units of 8 ms, 1 to 4095 |
| 0x08 | FEED, write only: 0xA5 starts the count again; any other value is a mistake |
| 0x0C | COUNT, read only: milliseconds left, 0 when it does not run |
| 0x10 | CAUSE: bit 0 the last reset came from this watchdog; write 1 to clear |
| 0x14 | KEY, write only: 0x57D7 |

All 0 after a power-on. Nothing in the chain uses the unit yet. With a driver in ROM and BL1 a trial start gets a deadline, flag 2 and reset
reason 3 appear, and the stories C2, C4 and C5 of the contract can be shown in full.
