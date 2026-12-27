"""Register models of the controllers on the chip: the two Synopsys eMMC hosts, and the PLACEHOLDER SPI controller, UART and clock
controller.

The eMMC hosts are written from the register descriptions of the DesignWare MSHC databook family and of the SDHCI standard. What the
documents leave open is modelled the unfriendly way (an error keeps the command line blocked until it is reset; a command waits for
a busy card if it was told to wait for the previous data). DMA is not modelled: using it is a violation, "not in this model".
SPI controller and UART are invented hardware. Their registers are described at the classes and nowhere else in this folder.

Every device has `read(offset, size)`, `write(offset, size, value)` and `reset()` (the reset of the chip). `world` is the object that
media.py describes; `world.now` counts CPU cycles, `world.fifo(depth)` gives the bytes of a FIFO that the running stage may rely on.
A device with an interrupt line has its name in `LINE` and says `raised()`, the level of the line, and `next_event()`, the time at
which that may change without an access (None: not by itself).
"""
from media import BLOCK

BUSY_SOON = 40                                           # cycles until a register write has its effect: nobody may expect it at once
                                                         # 레지스터 쓰기가 반영되기까지의 사이클 수다. 즉시 반영된다고 가정하면 안
                                                         # 된다.


class DwMshc:
    """DW MSHC ("dw_mmc"), PIO: command engine with a shadow copy of the clock registers, FIFO, RINTSTS."""

    CTRL, PWREN, CLKDIV, CLKSRC, CLKENA, TMOUT, CTYPE, BLKSIZ, BYTCNT = 0x00, 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20
    INTMASK, CMDARG, CMD, RESP0, MINTSTS, RINTSTS, STATUS, FIFOTH = 0x24, 0x28, 0x2C, 0x30, 0x40, 0x44, 0x48, 0x4C
    TCBCNT, TBBCNT, VERID, HCON, BMOD, DATA = 0x5C, 0x60, 0x6C, 0x70, 0x80, 0x200
    LOCKED = (CLKDIV, CLKSRC, CLKENA, TMOUT, CTYPE, BLKSIZ, BYTCNT, CMDARG, CMD)
    RE, DONE, DTO, TXDR, RXDR, RCRC, RTO, FRUN, HLE = 1 << 1, 1 << 2, 1 << 3, 1 << 4, 1 << 5, 1 << 6, 1 << 8, 1 << 11, 1 << 12
    SIZE = 0x1000
    LINE = "emmc"

    def __init__(self, world, card, input_hz, depth=32):
        self.world, self.card, self.input_hz, self.DEPTH = world, card, input_hz, depth
        self.reset()

    def reset(self):
        self.regs = {self.FIFOTH: (self.DEPTH - 1) << 16, self.BLKSIZ: BLOCK, self.BYTCNT: BLOCK}
        self.raw, self.fifo, self.index = 0, [], 0
        self.pending = None                              # (CMD value, time at which the card side takes it)
                                                         # (CMD 값, 카드 쪽에서 받아들이는 시각)
        self.shadow = {self.CLKDIV: 0, self.CLKENA: 0}
        self.reset_until = 0
        self.data = None                                 # [direction, bytes left on the card side, words left for the CPU]
                                                         # [방향, 카드 쪽 남은 바이트 수, CPU 쪽 남은 워드 수]
        self.incoming = b""
        self._drive()

    def _drive(self):
        on = self.regs.get(self.PWREN, 0) & 1 and self.shadow[self.CLKENA] & 1
        divider = self.shadow[self.CLKDIV] & 0xFF
        self.card.clock(self.input_hz / (2 * divider or 1) if on else 0)

    # -- the card side
    # 카드 쪽

    def _sync(self):
        if self.pending and self.world.now >= self.pending[1]:
            cmd = self.pending[0]
            if not (cmd & 1 << 13 and (self.data or self.card.hz and self.card.dat0_low())):
                self.pending = None
                self._take(cmd)
        if self.data:
            self._move()

    def _take(self, cmd):
        if cmd & 1 << 21:
            if self.shadow[self.CLKENA] & 1 and self.regs.get(self.CLKENA, 0) & 1 and \
                    self.shadow[self.CLKDIV] != self.regs.get(self.CLKDIV, 0):
                self.world.violation("DW MSHC: CLKDIV changed while the card clock runs")
            self.shadow = {self.CLKDIV: self.regs.get(self.CLKDIV, 0), self.CLKENA: self.regs.get(self.CLKENA, 0)}
            self._drive()
            return
        if cmd & 0xF << 24:
            self.world.violation("DW MSHC: boot operation mode is not in this model")
        index, arg, answer = cmd & 0x3F, self.regs.get(self.CMDARG, 0), None
        if not self.card.hz:
            self.world.violation(f"DW MSHC: CMD{index} while the card clock is off")
        else:
            if cmd & 1 << 15:
                self.card.extra_clocks(80)
            answer = self.card.command(index, arg)
        if cmd & 1 << 14:                                # stop_abort: the data path ends
                                                         # stop_abort로 데이터 경로가 끝난다.
            self.data, self.incoming = None, b""
            self.raw |= self.DTO
        self.raw |= self.DONE
        if not cmd & 1 << 6:
            return
        if answer is None:
            self.raw |= self.RTO
            return
        kind, echoed, value = answer
        self.index = echoed
        long = bool(cmd & 1 << 7)
        if long != (kind == "R2"):
            self.world.violation(f"DW MSHC: wrong response length for CMD{index}")
        if cmd & 1 << 8 and kind == "R3":
            self.raw |= self.RCRC | self.RE              # an R3 has no CRC and no index
                                                         # R3에는 CRC와 인덱스가 없다.
        for i in range(4 if long else 1):
            self.regs[self.RESP0 + 4 * i] = value >> 32 * i & 0xFFFFFFFF
        if cmd & 1 << 9:
            size = self.regs[self.BYTCNT]
            if self.fifo:
                self.world.violation(f"DW MSHC: CMD{index} starts with a FIFO that is not empty")
            if self.data:
                self.world.violation(f"DW MSHC: CMD{index} during another data transfer")
            if self.regs[self.BLKSIZ] != BLOCK or size % BLOCK or not size:
                self.world.violation(f"DW MSHC: CMD{index} with BLKSIZ {self.regs[self.BLKSIZ]}, BYTCNT {size}")
            if self.regs.get(self.CTRL, 0) & (1 << 25 | 1 << 5) or self.regs.get(self.BMOD, 0) & 0x80:
                self.world.violation("DW MSHC: DMA is not in this model")
            self.data, self.incoming = ["write" if cmd & 1 << 10 else "read", size, size // 4], b""

    def _move(self):
        direction, left, _ = self.data
        if direction == "read":
            while left and len(self.fifo) < self.DEPTH:
                if not self.incoming:
                    self.incoming = self.card.read_block() or b""
                    if not self.incoming:                # nothing comes: data read timeout
                                                         # 아무것도 오지 않아 데이터 읽기 시간이 초과된다.
                        self.raw |= 1 << 9 | self.DTO
                        self.data = None
                        return
                n = min(self.DEPTH - len(self.fifo), len(self.incoming) // 4)
                self.fifo += [int.from_bytes(self.incoming[4 * i:4 * i + 4], "little") for i in range(n)]
                self.incoming, left = self.incoming[4 * n:], left - 4 * n
            if len(self.fifo) > self.regs[self.FIFOTH] >> 16 & 0xFFF:
                self.raw |= self.RXDR
            self.data[1] = left
            if not left:                                 # the card is done; the CPU may still have words to take
                                                         # 카드는 끝났지만 CPU가 가져갈 워드가 남아 있을 수 있다.
                self.raw |= self.DTO
                self.data = None
            return
        while len(self.incoming) + 4 * len(self.fifo) >= BLOCK and left:
            words = (BLOCK - len(self.incoming)) // 4
            block = self.incoming + b"".join(w.to_bytes(4, "little") for w in self.fifo[:words])
            del self.fifo[:words]
            self.incoming, left = b"", left - BLOCK
            if not self.card.write_block(block):
                self.raw |= 1 << 7                       # negative CRC status
                                                         # CRC 실패 상태
        if left and self.fifo:                           # the card side takes words before the block is complete
                                                         # 블록이 완성되기 전에 카드 쪽에서 워드를 가져간다.
            self.incoming += b"".join(w.to_bytes(4, "little") for w in self.fifo)
            self.fifo.clear()
        if left and len(self.fifo) <= self.regs[self.FIFOTH] & 0xFFF:
            self.raw |= self.TXDR
        self.data[1] = left
        if not left:
            self.raw |= self.DTO
            self.data = None

    # -- the interrupt line
    # 인터럽트 라인

    def raised(self):
        return bool(self.regs.get(self.CTRL, 0) & 1 << 4 and self.raw & self.regs.get(self.INTMASK, 0))

    def next_event(self):
        """A command that waits to be taken: its time, then a look now and then for the end of a busy device."""
        if not self.pending or not self.regs.get(self.INTMASK, 0):
            return None
        return self.pending[1] if self.world.now < self.pending[1] else self.world.now + 200

    # -- the bus side
    # 버스 쪽

    def read(self, offset, size):
        if size != 4:
            self.world.violation(f"DW MSHC: read of {size} bytes at {offset:03X}")
        self._sync()
        if offset == self.CTRL:
            value = self.regs.get(self.CTRL, 0)
            return value if self.world.now < self.reset_until else value & ~7
        if offset == self.CMD:
            return self.regs.get(self.CMD, 0) & ~(1 << 31) | bool(self.pending) << 31
        if offset == self.RINTSTS:
            return self.raw
        if offset == self.MINTSTS:
            return self.raw & self.regs.get(self.INTMASK, 0)
        if offset == self.STATUS:
            n, mark = len(self.fifo), self.regs[self.FIFOTH]
            return ((n > mark >> 16 & 0xFFF) | (n <= mark & 0xFFF) << 1 | (not n) << 2 | (n == self.DEPTH) << 3 | 1 << 8
                    | self.card.dat0_low() << 9 | bool(self.data) << 10 | self.index << 11 | n << 17)
        if offset >= self.DATA:
            if not self.fifo:
                self.raw |= self.FRUN
                self.world.violation("DW MSHC: read of an empty FIFO")
                return 0
            return self.fifo.pop(0)
        if offset == self.VERID:
            return 0x5342270A
        if offset == self.HCON:
            return 0x00C43081
        return self.regs.get(offset, 0)

    def write(self, offset, size, value):
        if size != 4:
            self.world.violation(f"DW MSHC: write of {size} bytes at {offset:03X}")
        self._sync()
        if offset in self.LOCKED and self.pending:
            self.raw |= self.HLE
            self.world.violation(f"DW MSHC: write to {offset:03X} while start_cmd is set")
            return
        if offset == self.CTRL:
            self.regs[offset] = value
            if value & 1:
                self.pending = self.data = None
                self.incoming = b""
            if value & 2:
                self.fifo.clear()
            if value & 7:
                self.reset_until = self.world.now + BUSY_SOON
        elif offset == self.RINTSTS:
            self.raw &= ~value
        elif offset == self.CMD:
            self.regs[offset] = value
            if value >> 31:
                if self.world.now < self.reset_until:
                    self.world.violation("DW MSHC: command during the reset of the controller")
                self.pending = value, self.world.now + BUSY_SOON
        elif offset >= self.DATA:
            if len(self.fifo) >= self.DEPTH:
                self.raw |= self.FRUN
                self.world.violation("DW MSHC: write to a full FIFO")
            else:
                self.fifo.append(value)
        elif offset in (self.STATUS, self.MINTSTS, self.VERID, self.HCON) or self.RESP0 <= offset < self.MINTSTS:
            pass                                         # read-only
                                                         # 읽기 전용
        else:
            self.regs[offset] = value
            if offset == self.PWREN:
                self._drive()


class Sdhci:
    """DWC_mshc in SDHCI 3 mode, PIO: byte-wide registers, block buffer of 512 bytes, status bits only if their enable bit is set."""

    CLOCK, RESET, STATUS, ERRORS = 0x2C, 0x2F, 0x30, 0x32
    COMPLETE, TRANSFER, WRITE_READY, READ_READY = 1 << 0, 1 << 1, 1 << 4, 1 << 5
    VENDOR = 0x500
    SIZE = 0x1000
    LINE = None                                          # its line is not in this model
                                                         # 이 모델에는 해당 라인이 없다.

    def __init__(self, world, card, input_hz, depth=None):
        self.world, self.card, self.input_hz = world, card, input_hz
        self.reset()

    def reset(self):
        self.regs = bytearray(self.SIZE)
        self.regs[0x40:0x44] = (0x44 << 24 | 0x04 << 16 | 8 << 8 | 0x81).to_bytes(4, "little")   # embedded slot, 8 bit, 8 MHz
            # 내장 slot, 8비트, 8 MHz
        self.regs[0xE8:0xEA], self.regs[0xFE] = self.VENDOR.to_bytes(2, "little"), 0x05
        self.normal = self.error = 0
        self.stable_at = self.reset_until = 0
        self.reset_bits = 0
        self.cmd_inhibit, self.busy, self.stuck = False, False, False
        self.response_at = None                          # (time, what happens then)
                                                         # (시각, 그때 일어나는 일)
        self.data, self.buffer, self.at = None, b"", 0   # data: [direction, blocks left or None]
                                                         # 데이터는 [방향, 남은 블록 수 또는 None]이다.
        self._drive()

    def _half(self, offset):
        return self.regs[offset] | self.regs[offset + 1] << 8

    def _word(self, offset):
        return int.from_bytes(self.regs[offset:offset + 4], "little")

    def _drive(self):
        clock = self._half(self.CLOCK)
        on = self.regs[0x29] & 1 and clock & 5 == 5
        divider = clock >> 8 | (clock >> 6 & 3) << 8
        self.card.clock(self.input_hz / (2 * divider or 1) if on else 0)

    def _raise(self, normal=0, error=0):
        self.normal |= normal & self._half(0x34)
        self.error |= error & self._half(0x36)

    # -- the card side
    # 카드 쪽

    def _sync(self):
        if self.response_at and self.world.now >= self.response_at[0]:
            action, self.response_at = self.response_at[1], None
            action()
        if self.busy and not self.card.dat0_low():
            self.busy = False
            self._raise(self.TRANSFER)

    def _launch(self):
        command, mode, arg = self._half(0x0E), self._half(0x0C), self._word(0x08)
        index, kind, has_data = command >> 8 & 0x3F, command & 3, bool(command & 0x20)
        if self.cmd_inhibit or self.stuck:
            self.world.violation(f"SDHCI: CMD{index} while the command line is inhibited")
            return
        if (has_data or kind == 3) and command & 0xC0 != 0xC0 and (self.busy or self.data):
            self.world.violation(f"SDHCI: CMD{index} while the data line is inhibited")
            return
        if self.normal & 0xFF or self.error:
            self.world.violation(f"SDHCI: CMD{index} with status bits {self.normal:04X} {self.error:04X} left from before")
        if not self.card.hz or self.world.now < self.stable_at:
            self.world.violation(f"SDHCI: CMD{index} without a stable card clock")
            self.stuck = True
            return
        self.cmd_inhibit = True
        answer = self.card.command(index, arg)
        self.response_at = self.world.now + BUSY_SOON, lambda: self._respond(index, command, mode, kind, has_data, answer)

    def _respond(self, index, command, mode, kind, has_data, answer):
        if command & 0xC0 == 0xC0:
            self.data, self.buffer = None, b""
        if kind and answer is None:
            self.stuck = True                            # until Software Reset For CMD Line
                                                         # Software Reset For CMD Line까지
            self._raise(error=1)
            return
        self.cmd_inhibit = False
        if kind:
            name, _, value = answer
            if (kind == 1) != (name == "R2"):
                self.world.violation(f"SDHCI: wrong response length for CMD{index}")
            if name == "R3" and command & 0x18:
                self.stuck = True
                self._raise(error=(command >> 3 & 1) << 1 | (command >> 4 & 1) << 3)
                return
            if name == "R2" and command & 0x10:
                self.stuck = True
                self._raise(error=1 << 3)
                return
            size = 15 if name == "R2" else 4
            self.regs[0x10:0x10 + size] = (value >> 8 if name == "R2" else value).to_bytes(16, "little")[:size]
        self._raise(self.COMPLETE)
        if kind == 3:
            self.busy = True
            self._sync()
        if has_data:
            if mode & 1:
                self.world.violation("SDHCI: DMA is not in this model")
            if self._half(0x04) & 0xFFF != BLOCK:
                self.world.violation(f"SDHCI: CMD{index} with block size {self._half(0x04) & 0xFFF}")
            blocks = 1 if not mode & 0x20 else self._half(0x06) if mode & 2 else None
            self.data = ["read" if mode & 0x10 else "write", blocks]
            self.buffer, self.at = b"", 0
            if mode & 0x10:
                self._fill()
            else:
                self._raise(self.WRITE_READY)

    def _fill(self):
        self.buffer, self.at = self.card.read_block() or b"", 0
        self._raise(self.READ_READY) if self.buffer else self._raise(error=1 << 4)

    def _block_done(self):
        left = self.data[1]
        if left is not None:
            self.data[1] = left - 1
        if left == 1:
            writing, self.data, self.buffer = self.data[0] == "write", None, b""
            if writing:
                self.busy = True
                self._sync()
            else:
                self._raise(self.TRANSFER)
        elif self.data[0] == "read":
            self._fill()
        else:
            self.buffer, self.at = b"", 0
            self._raise(self.WRITE_READY)

    # -- the bus side
    # 버스 쪽

    def _present(self):
        reading = bool(self.data and self.data[0] == "read")
        writing = bool(self.data and self.data[0] == "write")
        dat = self.busy or bool(self.data)
        return ((self.cmd_inhibit or self.stuck) | dat << 1 | dat << 2 | writing << 8 | reading << 9 | writing << 10
                | (reading and bool(self.buffer)) << 11 | 0x7 << 16 | 1 << 19 | 0xE << 20 | (not self.card.dat0_low()) << 20 | 1 << 24)

    def read(self, offset, size):
        self._sync()
        if offset & ~3 == 0x20:
            if not self.data or self.data[0] != "read" or not self.buffer:
                self.world.violation("SDHCI: read of the data port without a block")
                return 0
            value = int.from_bytes(self.buffer[self.at:self.at + size], "little")
            self.at += size
            if self.at >= BLOCK:
                self._block_done()
            return value
        image = self.regs[offset & ~3:(offset & ~3) + 4]
        if offset & ~3 == 0x24:
            image = self._present().to_bytes(4, "little")
        elif offset & ~3 == 0x2C:
            clock = image[0] & ~2 | (bool(image[0] & 1) and self.world.now >= self.stable_at) << 1
            image[0], image[3] = clock, self.reset_bits if self.world.now < self.reset_until else 0
        elif offset & ~3 == 0x30:
            image = (self.normal | bool(self.error) << 15 | self.error << 16).to_bytes(4, "little")
        return int.from_bytes(image[offset & 3:(offset & 3) + size], "little")

    def write(self, offset, size, value):
        self._sync()
        if self.world.now < self.reset_until:
            self.world.violation(f"SDHCI: write to {offset:03X} during the software reset")
        data, last = value.to_bytes(size, "little"), offset + size - 1
        if offset & ~3 == 0x20:
            if not self.data or self.data[0] != "write" or self.at >= BLOCK:
                self.world.violation("SDHCI: write of the data port without room")
                return
            self.buffer, self.at = self.buffer + data, self.at + size
            if self.at >= BLOCK:
                self.card.write_block(self.buffer)
                self._block_done()
            return
        if offset & ~3 == 0x30:                          # write 1 to clear
                                                         # 1을 쓰면 지워진다.
            bits = value << 8 * (offset & 3)
            self.normal &= ~(bits & 0xFF)
            self.error &= ~(bits >> 16)
            return
        if offset & ~3 in (0x10, 0x14, 0x18, 0x1C, 0x24, 0x40, 0x44) or offset >= 0xFC and offset < 0x100:
            return                                       # read-only
                                                         # 읽기 전용
        before = self._half(self.CLOCK)
        if self.data and 4 <= offset < 8:
            self.world.violation("SDHCI: block size or count written during a transfer")
        self.regs[offset:offset + size] = data
        if offset <= 0x0F <= last:
            self._launch()
        if offset <= 0x29 <= last:
            self._drive()
        if offset < self.CLOCK + 2 and last >= self.CLOCK:
            clock = self._half(self.CLOCK)
            if clock & 1 and not before & 1:
                self.stable_at = self.world.now + BUSY_SOON
            if before & 4 and clock & 4 and (before ^ clock) & 0xFFC0:
                self.world.violation("SDHCI: divider changed while the card clock runs")
            if clock & 4 and self.world.now < self.stable_at:
                self.world.violation("SDHCI: card clock switched on before the internal clock is stable")
            self._drive()
        if offset <= self.RESET <= last:
            self._software_reset(self.regs[self.RESET])
        if offset <= 0x37 and last >= 0x34:              # a status bit without its enable bit does not exist
                                                         # 활성화 비트가 없으면 해당 상태 비트도 없다.
            self.normal &= self._half(0x34)
            self.error &= self._half(0x36)

    def _software_reset(self, bits):
        self.regs[self.RESET] = 0
        if bits & 1:
            self.reset()
        if bits & 2:
            self.cmd_inhibit = self.stuck = False
            self.response_at = None
            self.normal &= ~self.COMPLETE
        if bits & 4:
            self.data, self.buffer, self.busy = None, b"", False
            self.normal &= ~(self.TRANSFER | self.WRITE_READY | self.READ_READY | 0xC)
        self.reset_bits, self.reset_until = bits, self.world.now + BUSY_SOON


class PlaceholderSpi:
    """PLACEHOLDER SPI controller of the reference chips (invented; its description is in the data sheet chip-kwref_arm_m3.md).

        +0  CTRL    0 EN, 1 CPHA, 2 CPOL, 3 LSBF, 4 CSHIGH, 10:8 chip select number, 13:12 data lines (0 one, 1 two, 2 four),
                    14 DIROUT, 15 RXDIS, 16 CSON
        +4  CLKDIV  SCK = input / (2 x (CLKDIV + 1))
        +8  DATA    write: a byte into the transmit FIFO; read: one out of the receive FIFO
        +C  STATUS  0 BUSY, 1 RXVALID, 2 TXNF, 3 RXOVR (write 1 to clear), 13:8 and 21:16 bytes in the FIFOs
        +10 FIFOCFG thresholds and enables of the DMA request lines
        +14 CAPS    7:0 depth of the FIFOs, 9:8 the most data lines, 10 RXDIS is there

    `world.fifo(depth)` says how much of the depth the running stage may rely on.
    """

    SIZE = 0x1000
    EN, CPHA, LSBF, CSHIGH, DIROUT, RXDIS, CSON = 1 << 0, 1 << 1, 1 << 3, 1 << 4, 1 << 14, 1 << 15, 1 << 16
    CS, LINES, SETTLED = 7 << 8, 3 << 12, 0x71F
    LINE = None                                          # no interrupt line
                                                         # 인터럽트 라인 없음

    def __init__(self, world, flash, input_hz=8_000_000, depth=16, lines=4):
        self.world, self.flash, self.input_hz, self.depth, self.lines = world, flash, input_hz, depth, lines
        self.reset()

    def reset(self):
        self.ctrl = self.divider = self.fifocfg = self.overrun = 0
        self.waiting, self.received, self.wire = [], [], None    # wire: [byte that comes in, end of the byte]
            # 회선은 [들어오는 바이트, 바이트 종료 시점]이다.
        self.flash.select(False)

    def _start(self, at):
        """The next byte goes on the wire."""
        byte, lines = self.waiting.pop(0), 1 << (self.ctrl & self.LINES) // (1 << 12)
        came = self.flash.transfer(byte, lines, bool(self.ctrl & self.DIROUT))
        self.wire = [came, at + 8 // lines * 2 * (self.divider + 1) * self.world.cpu_hz / self.input_hz]

    def _sync(self):
        while self.wire and self.world.now >= self.wire[1]:
            came, end = self.wire
            self.wire = None
            if not self.ctrl & (self.RXDIS | self.DIROUT):
                if len(self.received) < self.world.fifo(self.depth):
                    self.received.append(came)
                else:
                    self.overrun = 1
                    self.world.violation("SPI: a received byte was lost, the FIFO was full")
            if self.waiting:
                self._start(end)

    def read(self, offset, size):
        self._sync()
        if offset == 0:
            return self.ctrl
        if offset == 4:
            return self.divider
        if offset == 8:
            if not self.received:
                self.world.violation("SPI: DATA read before a byte was through")
                return 0xEE
            return self.received.pop(0)
        if offset == 0xC:
            n, waits = len(self.received), len(self.waiting)
            return (bool(self.wire or waits) | bool(n) << 1 | (waits < self.world.fifo(self.depth)) << 2 | self.overrun << 3
                    | n << 8 | waits << 16)
        if offset == 0x14:
            return self.depth | self.lines // 2 << 8 | 1 << 10
        return self.fifocfg if offset == 0x10 else 0

    def write(self, offset, size, value):
        self._sync()
        busy = bool(self.wire or self.waiting)
        if offset == 0:
            self._control(value, busy)
        elif offset == 4:
            if self.ctrl & self.CSON or busy:
                self.world.violation("SPI: divider written while the chip is selected")
            self.divider = value & 0xFFFF
        elif offset == 8:
            if self.ctrl & (self.EN | self.CSON) != self.EN | self.CSON:
                self.world.violation("SPI: byte sent while the controller or the chip select is off")
                return
            if len(self.waiting) >= self.world.fifo(self.depth):
                self.world.violation("SPI: byte written into a full FIFO")
                return
            self.waiting.append(value & 0xFF)
            if not self.wire:
                self._start(self.world.now)
        elif offset == 0xC:
            self.overrun &= ~(value >> 3)
        elif offset == 0x10:
            self.fifocfg = value
            if value >> 16 & 3:
                self.world.violation("SPI: DMA is not in this model")

    def _control(self, value, busy):
        change, was = self.ctrl ^ value, bool(self.ctrl & self.CSON)
        if value & (self.CPHA | self.LSBF | self.CSHIGH | self.CS) and value & self.CSON:
            self.world.violation(f"SPI: control {value:08X}: not the mode or the chip select of the flash")
        if value & self.LINES and 1 << (value & self.LINES) // (1 << 12) > self.lines or \
                value & self.DIROUT and not value & self.LINES:
            self.world.violation(f"SPI: control {value:08X}: data lines that are not there")
        if value & self.EN:
            if busy and change & (self.CSON | self.LINES | self.DIROUT | self.RXDIS):
                self.world.violation("SPI: register written while a byte is on the wire")
            if change & self.SETTLED and (self.ctrl | value) & self.CSON:
                self.world.violation("SPI: mode changed, or the controller switched on, together with the chip select")
            if was and not value & self.CSON and self.received:
                self.world.violation("SPI: chip select released with bytes in the receive FIFO")
        else:                                            # everything stops at once
                                                         # 모두 즉시 멈춘다.
            if value & self.CSON:
                self.world.violation("SPI: chip select without the controller")
            self.waiting, self.received, self.wire = [], [], None
        self.ctrl = value
        self.flash.select(value & (self.EN | self.CSON) == self.EN | self.CSON)


class PlaceholderUart:
    """PLACEHOLDER UART of the reference chips (invented; its description is in the data sheet chip-kwref_arm_m3.md).

        +0 DATA     write: a byte into the transmit FIFO; read: the oldest received byte, only while RXNE is set
        +4 STATUS   0 RXNE, 1 TXNF the transmit FIFO has room, 2 TXIDLE FIFO and shift register are empty
        +8 CTRL     0 EN, 1 RXIE, 2 TXIE, 3 PAREN, 4 PARODD, 5 STOP2, 6 FLOW, 9:8 data bits - 5
        +C BAUDDIV  input clock / baud rate

    `world.fifo(depth)` says how much of the depth of the FIFOs the running stage may rely on: contract 3.3 promises that a ROM needs
    no receive FIFO, so a loader gets one byte in each direction.
    """

    SIZE = 0x1000
    EN, RXIE, TXIE = 1, 2, 4
    FORMAT = 0x378                                       # what must be 8N1 without flow control
                                                         # 흐름 제어 없이 8N1이어야 하는 항목
    LINE = "uart"

    def __init__(self, world, sender, input_hz, baud, depth=16):
        self.world, self.sender, self.divider, self.depth = world, sender, input_hz / baud, depth
        self.byte_cycles = 10 * self.divider * world.cpu_hz / input_hz
        self.reset()

    def reset(self):
        self.ctrl = self.set_divider = 0
        self.received, self.next_at, self.sent_at, self.out = [], None, 0, []      # out[0] is in the shift register
            # out[0]은 시프트 레지스터에 있다.

    def _sync(self):
        while self.out and self.world.now >= self.sent_at:
            self.sent_at += self.byte_cycles
            self.sender.heard(self.out.pop(0))
        queue = self.sender.queue
        if not queue:
            self.next_at = None
            return
        if self.next_at is None:                         # the first bit of a block that was just asked for
                                                         # 방금 요청한 블록의 첫 비트
            self.next_at = self.world.now + self.byte_cycles
        while queue and self.world.now >= self.next_at:
            full = len(self.received) >= self.world.fifo(self.depth)
            if self.sender.console and not self.sender.paced and (full or not self.ctrl & self.EN):
                self.next_at = self.world.now + self.byte_cycles      # a person who types waits; a file has a pace of its own
                    # 입력하는 사람은 기다리지만 파일은 정해진 속도로 전송된다.
                return
            byte = queue.pop(0)
            if full:
                self.world.violation("UART: a received byte was lost, the last one was not taken in time")
                self.received.clear()
            if self.ctrl & self.EN:
                self.received.append(byte)
            self.next_at += self.byte_cycles

    def flush(self):
        """The line goes on when the program has moved on without looking at it: the bytes in the transmitter get out."""
        self._sync()

    def sending(self):
        self._sync()
        return bool(self.out)

    # -- the interrupt line
    # 인터럽트 라인

    def raised(self):
        return bool(self.ctrl & self.EN and (self.ctrl & self.RXIE and self.received
                                             or self.ctrl & self.TXIE and len(self.out) <= self.world.fifo(self.depth)))

    def next_event(self):
        """When the line may change without an access, or None."""
        times = [self.sent_at] if self.out and self.ctrl & self.TXIE else []
        if self.sender.queue and self.ctrl & self.RXIE and self.next_at is not None:
            times.append(self.next_at)
        return min(times, default=None)

    # -- the bus side
    # 버스 쪽

    def read(self, offset, size):
        self._sync()
        if offset == 0:
            if not self.received:
                self.world.violation("UART: DATA read while there is no byte")
                return 0
            return self.received.pop(0)
        if offset == 4:
            return bool(self.received) | (len(self.out) <= self.world.fifo(self.depth)) << 1 | (not self.out) << 2
        return {8: self.ctrl, 12: self.set_divider}.get(offset, 0)

    def write(self, offset, size, value):
        self._sync()
        if offset == 0:
            if len(self.out) > self.world.fifo(self.depth):
                self.world.violation("UART: byte written while the transmitter has no room")
                return
            if not self.ctrl & self.EN:
                self.world.violation("UART: byte written while the UART is off")
                return
            if self.ctrl & self.FORMAT != 0x300:
                self.world.violation(f"UART: control {self.ctrl:X}, the line is 8N1")
            if abs(self.set_divider - self.divider) > self.divider * 0.03:
                self.world.violation(f"UART: divider {self.set_divider}, the line needs {self.divider:.1f}")
            if not self.out:
                self.sent_at = self.world.now + self.byte_cycles
            self.out.append(value & 0xFF)
        elif offset == 8:
            if self.out and (self.ctrl ^ value) & (self.EN | self.FORMAT):
                self.world.violation("UART: set up again while a byte is being sent, the byte is cut off")
            if value & self.EN and not self.set_divider:
                self.world.violation("UART: switched on without a divider")
            self.ctrl = value
            if not value & self.EN:
                self.received, self.out = [], []
        elif offset == 12:
            if self.out:
                self.world.violation("UART: set up again while a byte is being sent, the byte is cut off")
            self.set_divider = value & 0xFFFFF


class Clocks:
    """The clock controller of a chip that has one: a register file. What a stage does to it is judged, not simulated: the CPU keeps
    its speed, so a change of a rate is a violation, "not in this model".

        +04 divider of the bus clock, +08 divider and source of the SPI clock, +10 gates (1 = open)
    """

    SIZE, GATES = 0x100, 0x10
    LINE = None

    def __init__(self, world, values):
        self.world, self.values = world, values
        self.reset()

    def reset(self):
        self.regs = dict(self.values)

    def open(self, bits):
        return all(self.regs[self.GATES] >> bit & 1 for bit in bits)

    def read(self, offset, size):
        if offset not in self.regs or size != 4:
            self.world.violation(f"clock controller: read of {size} bytes at {offset:02X}")
            return 0
        return self.regs[offset]

    def write(self, offset, size, value):
        if offset not in self.regs or size != 4:
            self.world.violation(f"clock controller: write of {size} bytes at {offset:02X}")
            return
        if self.world.stage != "fw":
            self.world.violation(f"clock controller: a loader writes {value:08X} to {offset:02X}")
        if offset != self.GATES and value != self.regs[offset]:
            self.world.violation(f"clock controller: {value:08X} to {offset:02X}: another rate is not in this model")
        self.regs[offset] = value
