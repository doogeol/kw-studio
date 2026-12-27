"""Models of what is outside the chip: the eMMC device, the SPI NOR flash and the person at the other end of the UART.

Written from the JEDEC command set (e.MMC 5.1), from what every 25-series SPI NOR has in common, and from contract 3. The models
answer every legal command sequence, so a loader may change its driver and still pass. An illegal one is noted as a violation, and a
violation fails the scenario.

A `world` object is handed to every model:
    world.stage             who runs now: "rom", "bl1", "fw", or "tool" when the test itself writes
    world.now               a clock that never goes back, in CPU cycles
    world.violation(text)   notes a broken rule
    world.touched()         called at every command that reaches a medium
    world.on_write(area, offset, old, new)   called after every change of the content of a medium
"""
from contract import BLOCK

ERASED_BLOCK = {0x00: bytes(BLOCK), 0xFF: b"\xFF" * BLOCK}


class Store:
    """The content of one area as a sparse set of blocks. `fill` = what an erased place reads."""

    def __init__(self, world, area, size, fill):
        self.world, self.area, self.size, self.fill, self.blocks = world, area, size, fill, {}
        self.lost = set()                                # blocks that cannot be read until somebody writes them [4.4]
                                                         # 다시 쓸 때까지 읽을 수 없는 블록 [4.4]

    def read(self, offset, size):
        out = bytearray()
        while size:
            block, at = divmod(offset, BLOCK)
            part = self.blocks.get(block, ERASED_BLOCK[self.fill])[at:at + size]
            out += part
            offset, size = offset + len(part), size - len(part)
        return bytes(out)

    def write(self, offset, data):
        old, where = self.read(offset, len(data)), offset
        while data:
            block, at = divmod(offset, BLOCK)
            now = bytearray(self.blocks.get(block, ERASED_BLOCK[self.fill]))
            part = data[:BLOCK - at]
            now[at:at + len(part)] = part
            self.blocks[block] = bytes(now)
            offset, data = offset + len(part), data[len(part):]
        self.world.on_write(self.area, where, old, self.read(where, len(old)))
        self.lost -= set(range(where // BLOCK, (where + len(old) - 1) // BLOCK + 1))


# ---- eMMC -------------------------------------------------------------------------------------------------------------------------
# eMMC 매체

OUT_OF_RANGE, MISALIGN, BLOCK_LEN_ERROR = 1 << 31, 1 << 30, 1 << 29
ECC_FAILED = 1 << 21
WP_VIOLATION, ILLEGAL, SWITCH_ERROR = 1 << 26, 1 << 22, 1 << 7
STATES = {"idle": 0, "ready": 1, "ident": 2, "stby": 3, "tran": 4, "data": 5, "rcv": 6, "prg": 7}


class Emmc:
    """An e.MMC 5.1 device with two boot areas and a user area (512-byte sectors).

    The host controller calls `clock()` when it changes the card clock, `command()`, `read_block()`, `write_block()` and `dat0_low()`.
    Time passes for the device only while the card clock runs, as for a real one: a device that was busy when the clock stopped still
    holds DAT0 low when somebody looks, however long that takes.
    """

    POWER_UP_CLOCKS = 74                                 # clocks before the first command
                                                         # 첫 명령 전 클록 수
    INIT_CLOCKS = 2000                                   # CMD1 answers "busy" for so long after CMD0
                                                         # CMD0 후 이 시간 동안 CMD1에 "busy"로 응답한다.
    WRITE_CLOCKS = 400
    SWITCH_CLOCKS = 100

    def __init__(self, world, sector=True, boot_size=0x80000, user_size=0x400000, fill=0x00):
        self.world, self.sector = world, sector
        self.areas = {"boot1": Store(world, "boot1", boot_size, fill), "boot2": Store(world, "boot2", boot_size, fill),
                      "user": Store(world, "user", user_size, fill)}
        self.present = True
        self.mute = None                                 # the device executes this command, but its answer is always lost
                                                         # 장치는 이 명령을 실행하지만 응답은 항상 유실된다.
        self.log = []                                    # (stage, index, argument, card clock in Hz)
                                                         # (단계, 인덱스, 인자, Hz 단위 카드 클록)
        self.reads = []                                  # (stage, area, byte offset) of every block that was sent
                                                         # 보낸 블록마다 (단계, 영역, 바이트 오프셋)을 기록한다.
        self.power_cycle()

    def power_cycle(self):
        self.clocks = self.busy_until = 0                # card clocks since power-on
                                                         # 전원을 켠 뒤의 카드 클록 수
        self.hz, self.since = 0, self.world.now
        self.first_command = True
        self.cid = 0x15010000_6B775F65_6D6D1012_3456C501   # any value
                                                           # 아무 값이나 가능하다.
        self._reset()

    def _reset(self):
        """CMD0: everything a software reset puts back. A cell that is being programmed is not stopped by it."""
        self.state, self.rca, self.errors, self.count, self.transfer = "idle", 1, 0, None, None
        self.modes = {179: 0, 183: 0, 185: 0}            # PARTITION_CONFIG access bits, BUS_WIDTH, HS_TIMING
                                                         # PARTITION_CONFIG의 접근 비트, BUS_WIDTH, HS_TIMING
        self.ready_at = max(self.clocks, self.busy_until) + self.INIT_CLOCKS

    # -- time
    # 시간

    def clock(self, hz):
        """The host drives the card clock with `hz` from now on; 0 = stopped."""
        self._advance()
        self.hz = hz

    def _advance(self):
        now = self.world.now
        if self.hz:
            self.clocks += (now - self.since) * self.hz / self.world.cpu_hz
        self.since = now
        if self.state == "prg" and self.clocks >= self.busy_until:
            self.state = "tran"

    def extra_clocks(self, n):
        """Clocks the host sends without a time in the model (the initialisation sequence of a controller)."""
        self._advance()
        self.clocks += n

    def dat0_low(self):
        self._advance()
        return self.clocks < self.busy_until

    # -- commands
    # 명령

    def command(self, index, arg):
        """One command. Returns None (no answer), ("R1", index, status), ("R3", 0x3F, ocr) or ("R2", 0x3F, 128-bit register)."""
        self._advance()
        self.world.touched()
        self.log.append((self.world.stage, index, arg, self.hz))
        if not self.present or not self.hz:
            return None
        if self.first_command and self.clocks < self.POWER_UP_CLOCKS:
            self.world.violation(f"CMD{index} after {self.clocks:.0f} card clocks, the device needs {self.POWER_UP_CLOCKS}")
        self.first_command = False
        if self.hz > 400_000 and self.state in ("idle", "ready", "ident", "stby") and index not in (0, 7):
            self.world.violation(f"CMD{index} with {self.hz:.0f} Hz during identification")
        if self.hz > 26_000_000 and not self.modes[185]:
            self.world.violation(f"CMD{index} with {self.hz:.0f} Hz without high-speed timing")
        if index == 0:
            self._reset()
            return None
        handler = getattr(self, f"_cmd{index}", None)
        if handler is None:
            self.world.violation(f"CMD{index} is not in this model")
            return None
        answer = handler(arg)
        return None if index == self.mute else answer

    def _r1(self, index, extra=0, before=None):
        status = self.errors | extra | STATES[before or self.state] << 9 | (0 if self.dat0_low() else 1 << 8)
        self.errors = 0
        return "R1", index, status

    def _illegal(self, index, arg):
        self.errors |= ILLEGAL
        self.world.violation(f"CMD{index} {arg:08X} in state {self.state}")

    def _addressed(self, index, arg, *states):
        if self.state not in states:
            return self._illegal(index, arg)
        return arg >> 16 == self.rca

    def _cmd1(self, arg):
        if self.state != "idle":
            return self._illegal(1, arg)
        window = 0x40FF8080 if self.sector else 0x00FF8080
        if self.dat0_low() or self.clocks < self.ready_at:
            return "R3", 0x3F, window
        if self.sector and arg and not arg & 0x40000000:
            self.present = False                         # inactive state: only a power cycle ends it
                                                         # 비활성 상태는 전원을 껐다 켜야 끝난다.
            self.world.violation(f"CMD1 {arg:08X} does not allow sector addressing")
            return None
        if arg:
            self.state = "ready"
        return "R3", 0x3F, window | 1 << 31

    def _cmd2(self, arg):
        if self.state != "ready":
            return self._illegal(2, arg)
        self.state = "ident"
        return "R2", 0x3F, self.cid

    def _cmd3(self, arg):
        if self.state != "ident":
            return self._illegal(3, arg)
        answer = self._r1(3)
        self.rca, self.state = arg >> 16, "stby"
        return answer

    def _cmd6(self, arg):
        if self.state != "tran":
            return self._illegal(6, arg)
        if self.dat0_low():
            self.world.violation("CMD6 while the device is busy")
        answer = self._r1(6)
        access, index, value = arg >> 24 & 3, arg >> 16 & 0xFF, arg >> 8 & 0xFF
        old = self.modes.get(index)
        new = {0: old, 1: (old or 0) | value, 2: (old or 0) & ~value, 3: value}[access]
        if old is None or index == 179 and new & 7 > 2:  # only the bytes a loader has a reason to touch
                                                         # 로더가 접근할 이유가 있는 바이트만 다룬다.
            self.errors |= SWITCH_ERROR
        else:
            self.modes[index] = new
        self._busy(self.SWITCH_CLOCKS)
        return answer

    def _cmd7(self, arg):
        if arg >> 16 != self.rca:                        # deselect: no answer
                                                         # 선택을 해제하면 응답하지 않는다.
            if self.state in ("tran", "data"):
                self.state = "stby"
            return None
        if self.state != "stby":
            return self._illegal(7, arg)
        answer = self._r1(7)
        self.state = "tran"
        return answer

    def _cmd9(self, arg):
        return ("R2", 0x3F, 0xD04F0132_0F5903FF_FFFFFFEF_8A400001) if self._addressed(9, arg, "stby") else None

    def _cmd10(self, arg):
        return ("R2", 0x3F, self.cid) if self._addressed(10, arg, "stby") else None

    def _cmd12(self, arg):
        if self.state not in ("data", "rcv"):
            return self._illegal(12, arg)
        answer, writing = self._r1(12), self.state == "rcv"
        self.transfer, self.state = None, "tran"
        if writing:
            self._busy(self.WRITE_CLOCKS)
        return answer

    def _cmd13(self, arg):
        return self._r1(13) if self._addressed(13, arg, "stby", "tran", "data", "rcv", "prg") else None

    def _cmd16(self, arg):
        if self.state != "tran":
            return self._illegal(16, arg)
        return self._r1(16, 0 if arg == BLOCK else BLOCK_LEN_ERROR)

    def _cmd23(self, arg):
        if self.state != "tran":
            return self._illegal(23, arg)
        self.count = arg & 0xFFFF
        return self._r1(23)

    def _cmd8(self, arg):
        ext = bytearray(BLOCK)
        ext[192], ext[194], ext[196], ext[226], ext[248], ext[199], ext[167] = 8, 2, 0x57, 4, 10, 10, 0x1F
        ext[212:216] = (self.areas["user"].size // BLOCK).to_bytes(4, "little")
        for index, value in self.modes.items():
            ext[index] = value
        return self._start(8, arg, "data", 1, bytes(ext))

    def _cmd17(self, arg):
        return self._start(17, arg, "data", 1)

    def _cmd18(self, arg):
        return self._start(18, arg, "data", self.count)

    def _cmd24(self, arg):
        return self._start(24, arg, "rcv", 1)

    def _cmd25(self, arg):
        return self._start(25, arg, "rcv", self.count)

    def _start(self, index, arg, state, count, fixed=None):
        """Begin a data phase. `count` None or 0 = until CMD12."""
        if self.state != "tran":
            return self._illegal(index, arg)
        if self.dat0_low():
            self.world.violation(f"CMD{index} while the device is busy")
        area = self.areas[("user", "boot1", "boot2")[self.modes[179] & 7]]
        offset, error = arg * BLOCK if self.sector else arg, 0
        if fixed is None and offset % BLOCK:
            error = MISALIGN
        elif fixed is None and offset + BLOCK > area.size:
            error = OUT_OF_RANGE
        if error:
            return self._r1(index, error)
        answer = self._r1(index)
        self.state, self.transfer, self.count = state, [area, offset, count or None, fixed], None
        return answer

    # -- data
    # 데이터

    def read_block(self):
        """The next block the device sends, or None."""
        if self.state != "data" or not self.transfer:
            return None
        area, offset, left, fixed = self.transfer
        if fixed is None and offset + BLOCK > area.size:
            self.errors |= OUT_OF_RANGE
            return None
        if fixed is None and offset // BLOCK in area.lost:
            self.errors |= ECC_FAILED                    # it stays in the state data, as behind the end of an area
                                                         # 영역 끝을 넘었을 때처럼 data 상태에 머문다.
            return None
        if fixed is None:
            self.reads.append((self.world.stage, area.area, offset))
        data = fixed or area.read(offset, BLOCK)
        self._next(left, "tran")
        return data

    def write_block(self, data):
        """Take a block; True = the device accepted it."""
        if self.state != "rcv" or not self.transfer:
            return False
        area, offset, left, _ = self.transfer
        if offset + BLOCK > area.size:
            self.errors |= OUT_OF_RANGE
            return False
        area.write(offset, data)
        self._next(left, "prg")
        self._busy(self.WRITE_CLOCKS)
        return True

    def _next(self, left, end):
        self.transfer[1] += BLOCK
        if left == 1:
            self.transfer, self.state = None, end
        elif left:
            self.transfer[2] = left - 1

    def _busy(self, clocks):
        self._advance()
        self.busy_until = self.clocks + clocks
        if self.state == "tran":
            self.state = "prg"

    # -- what the test does behind the back of the chip
    # 칩이 모르게 테스트가 하는 일

    def leave_writing(self, area, offset, data, clocks):
        """The state in which a firmware leaves the device when a reset hits it in the middle of a write: other partition, other bus
        width and timing, DAT0 low for `clocks` more card clocks, nobody driving the clock."""
        self._advance()
        self.areas[area].write(offset, data)
        self.state, self.rca, self.errors, self.transfer = "prg", 1, 0, None
        self.modes = {179: 0, 183: 2, 185: 1}
        self.busy_until, self.hz, self.first_command = self.clocks + clocks, 0, False

    def leave_sending(self, area, offset):
        """The same for an open-ended read: the device is in the data state and DAT0 carries a 0 bit."""
        self._advance()
        self.state, self.rca, self.errors = "data", 1, 0
        self.modes = {179: 0, 183: 2, 185: 1}
        self.transfer, self.hz, self.first_command = [self.areas[area], offset, None, None], 0, False
        self.busy_until = self.clocks + 1000             # the block in flight; the level of DAT0 stays as long as no clock runs
                                                         # 전송 중인 블록이다. 클록이 동작하지 않는 동안 DAT0 레벨은 유지된다.


# ---- SPI NOR ----------------------------------------------------------------------------------------------------------------------
# SPI NOR 매체

class Nor:
    """A 25-series SPI NOR: 256-byte pages, 4 KiB sectors (0x20), ECC over units of 16 bytes [2.5], status registers 1 to 3.

    `select()` and `transfer()` are the wires. Time is that of `world.now`. With the quad enable bit (register 2, bit 1), which this
    part has set when it is new, it also knows the reads 6B and EB and the program 32. It looks at the number of data lines of every
    phase.
    """

    PAGE, SECTOR, UNIT = 256, 4096, 16
    RESET_US, PROGRAM_US, ERASE_US = 30, 50, 400          # shorter than real parts: long enough to notice who does not wait
                                                          # 실제 부품보다 짧지만 대기하지 않는 코드를 발견할 수 있을 만큼 길다.
    QE = 2
    PROGRAMS = {0x02: (3, 0, 1, 1), 0x32: (3, 0, 1, 4)}
    #        bytes of address, bytes between address and data; lines of these two phases, lines of the data
    # 주소 바이트 수와 주소와 데이터 사이의 바이트 수, 이 두 단계의 신호선 수와 데이터 신호선 수
    READS = {0x03: (3, 0, 1, 1), 0x0B: (3, 1, 1, 1), 0x5A: (3, 1, 1, 1), 0x6B: (3, 1, 1, 4), 0xEB: (3, 3, 4, 4)}
    REGISTERS = {0x05: 0, 0x35: 1, 0x15: 2}
    KNOWN = {0xAB, 0xB9, 0x66, 0x99, 0x06, 0x04, 0x9F, 0x20, 0xFF, *PROGRAMS, *READS, *REGISTERS}     # FF ends a continuous read
        # FF로 연속 읽기를 끝낸다.

    def __init__(self, world, size=0x100000, ident=(0xEF, 0x40, 0x14)):
        self.world, self.SIZE, self.ident, self.store = world, size, tuple(ident), Store(world, "nor", size, 0xFF)
        self.status = [0, self.QE, 0]
        words = [0xFFF120E5, size * 8 - 1] + [0xFFFFFFFF] * 7           # 5A: header, pointer to the basic table, the basic table
            # 5A의 헤더, 기본 테이블 포인터, 기본 테이블
        self.parameters = b"SFDP\x06\x01\x00\xFF" + b"\x00\x06\x01\x09\x10\x00\x00\xFF"
        self.parameters += b"".join(word.to_bytes(4, "little") for word in words)
        self.present, self.frames, self.reads = True, [], []    # frames: (stage, first byte, address); reads: (stage, "nor", offset)
                                                                # 프레임은 (단계, 첫 바이트, 주소), 읽기는 (단계, "nor",
                                                                # 오프셋)이다.
        self.programmed = set()                          # 16-byte units that were programmed since their last erase
                                                         # 마지막으로 지운 뒤 프로그램한 16바이트 단위 영역
        self.power_cycle()

    def power_cycle(self):
        self.selected, self.sleeping, self.write_enabled, self.reset_armed = False, False, False, False
        self.busy_until, self.frame = 0, b""

    def _wait(self, us):
        self.busy_until = self.world.now + us * self.world.cpu_hz / 1e6

    @property
    def busy(self):
        return self.world.now < self.busy_until

    def select(self, on):
        if on and not self.selected:
            self.frame, self.op, self.address, self.data = b"", None, 0, bytearray()
            self.ignored = False
        elif not on and self.selected and self.op is not None:
            self._end()
        self.selected = on

    def transfer(self, out, lines=1, one_way=False):
        """One byte out, one byte in. lines: how many carry it; one_way: the controller drives them all and listens to none."""
        if not self.selected or not self.present:
            return 0xFF
        n = len(self.frame) if self.op is None else self.count
        if self.op is None:
            self.world.touched()
            self.op, self.count = out, 1
            self.frames.append([self.world.stage, out, None])
            self.ignored = self.sleeping and out != 0xAB or self.busy and out != 0x05
            if self.busy and out not in (0x05, 0xAB, 0x66, 0x99):   # these three are how the ROM finds a busy part [3.2]
                # ROM은 이 세 가지로 작업 중인 부품을 찾는다 [3.2].
                self.world.violation(f"NOR command {out:02X} while the device is busy")
            elif self.sleeping and out != 0xAB:
                self.world.violation(f"NOR command {out:02X} in deep power-down")
            elif out not in self.KNOWN:
                self.world.violation(f"NOR command {out:02X} is not in this model")
            if lines != 1:
                self.world.violation(f"NOR command {out:02X} on {lines} lines")
            return 0xFF
        self.count += 1
        if self.ignored:
            return 0xFF
        op = self.op
        between, before, after = (self.READS.get(op) or self.PROGRAMS.get(op) or (3, 0, 1, 1))[1:]
        head = n <= 3 + between
        if lines != (before if head else after) or lines > 1 and one_way != (head or op in self.PROGRAMS):
            self.world.violation(f"NOR command {op:02X}: byte {n} on {lines} lines")
        if after == 4 and not self.status[1] & self.QE:
            self.world.violation(f"NOR command {op:02X} without the quad enable bit")
        if op in self.REGISTERS:
            return self.status[self.REGISTERS[op]] | (int(self.busy) | self.write_enabled << 1 if op == 0x05 else 0)
        if op == 0x9F:
            return self.ident[(n - 1) % 3]
        if op in self.READS or op in self.PROGRAMS or op == 0x20:
            if n <= 3:
                self.address = (self.address << 8 | out) & 0xFFFFFF
                if n == 3:
                    self.frames[-1][2] = self.address
                    if op in self.READS and op != 0x5A:
                        self.reads.append((self.world.stage, "nor", self.address))
                        self._ahead = b""
                return 0xFF
            if op in self.PROGRAMS:
                self.data.append(out)
                return 0xFF
            if op == 0xEB and n == 4 and out & 0x30 == 0x20:
                self.world.violation(f"NOR command EB with mode byte {out:02X}: continuous read, which the ROM cannot end [3.2]")
            if op == 0x20 or head:
                return 0xFF
            if op == 0x5A:
                self.address += 1
                return (self.parameters[self.address - 1:self.address] or b"\xFF")[0]
            if not self._ahead:                          # the array is read one block at a time, for speed
                                                         # 속도를 위해 배열은 한 번에 한 블록씩 읽는다.
                size = BLOCK - self.address % BLOCK
                self._ahead = self.store.read(self.address % self.SIZE, size)
                self.address += size
            byte, self._ahead = self._ahead[0], self._ahead[1:]
            return byte
        return 0x13 if op == 0xAB else 0xFF

    def _end(self):
        """The rising edge of chip select: what the command does."""
        op, armed = self.op, self.reset_armed
        if self.ignored:
            return
        self.reset_armed = op == 0x66
        if op == 0xAB:
            self.sleeping = False
        elif op == 0xB9:
            self.sleeping = True
        elif op == 0x99:
            if armed:
                self.write_enabled = False
                self._wait(self.RESET_US)
            else:
                self.world.violation("NOR command 99 without 66 right before it")
        elif op in (0x06, 0x04):
            self.write_enabled = op == 0x06
        elif op in self.PROGRAMS or op == 0x20:
            if not self.write_enabled:
                self.world.violation(f"NOR command {op:02X} without write enable")
                return
            self.write_enabled = False
            if op == 0x20:
                self.erase(self.address)
                self._wait(self.ERASE_US)
            elif self.data:
                self.program(self.address, bytes(self.data[-self.PAGE:]))
                self._wait(self.PROGRAM_US)

    def erase(self, address):
        base = address % self.SIZE // self.SECTOR * self.SECTOR
        self.programmed -= set(range(base // self.UNIT, (base + self.SECTOR) // self.UNIT))
        self.store.write(base, b"\xFF" * self.SECTOR)

    def program(self, address, data):
        """Bits only go from 1 to 0, inside one page, and every 16-byte unit once between two erases. The one exception is step (1) of
        contract 4.2: a firmware destroys a header by programming it to 0."""
        page = address % self.SIZE // self.PAGE * self.PAGE
        now, at = bytearray(self.store.read(page, self.PAGE)), address % self.PAGE
        units = {(page + (at + i) % self.PAGE) // self.UNIT for i in range(len(data))}
        if units & self.programmed and (any(data) or self.world.stage != "fw"):
            self.world.violation(f"NOR unit at {min(units & self.programmed) * self.UNIT:06X} programmed twice without an erase")
        self.programmed |= units
        for i, byte in enumerate(data):
            now[(at + i) % self.PAGE] &= byte
        low = min((at + i) % self.PAGE for i in range(len(data)))
        high = max((at + i) % self.PAGE for i in range(len(data)))
        self.store.write(page + low, bytes(now[low:high + 1]))


# ---- the other end of the UART ----------------------------------------------------------------------------------------------------
# UART의 반대편

class Sender:
    """Contract 3.3: waits for each `?`, then sends exactly the next 512 bytes of the file. Never sends unasked.

    Before the firmware runs, `heard()` gets every byte of the loaders. Once `console` is True the line belongs to the firmware: its
    output is only kept, and `type_line()` is a person who types. `send_file()` is a program that sends a file to the firmware: the
    line has no flow control, so the bytes keep their pace whether they are taken or not.
    """

    def __init__(self, world):
        self.world = world
        self.files, self.asked, self.answers, self.queue, self.output = [], 0, [], bytearray(), bytearray()
        self.console, self._error, self.paced = False, False, False
        self.on_ask = None                               # called for a `?` that nobody answers with a block
                                                         # 아무도 블록으로 응답하지 않은 `?`에 대해 호출한다.

    def offer(self, data):
        """Send this file next. It has whole blocks (contract 2.1)."""
        self.files.append([data, 0])

    def heard(self, byte):
        if self.console:
            self.output.append(byte)
        elif self._error:
            self.answers.append(f"E{byte:02X}")
            self._error = False
            if self.files:
                self.files.pop(0)
        elif byte == 0x3F:
            self.asked += 1
            if self.files and self.files[0][1] < len(self.files[0][0]):
                entry = self.files[0]
                if self.queue:
                    self.world.violation("`?` before the last block was taken from the line")
                self.queue += entry[0][entry[1]:entry[1] + BLOCK]
                entry[1] += BLOCK
            elif self.on_ask:
                self.on_ask()
        elif byte == 0x45:
            self._error = True
        elif byte == 0x4B:
            self.answers.append("K")
            if not self.files or self.files[0][1] < len(self.files[0][0]):
                self.world.violation("`K` before the end of the file")
            else:
                self.files.pop(0)
        else:
            self.world.violation(f"a loader sent the byte {byte:02X} on the UART")

    def type_line(self, text):
        self.paced = False
        self.queue += text.encode() + b"\r"

    def send_file(self, data):
        self.paced = True
        self.queue += data
