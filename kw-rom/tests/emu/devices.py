"""kw-rom: the hardware around the ROM for the tests that run its machine code: models of the devices, and Rig, a complete
board with one or more simulated Cortex-M0 cores.

Written from the boot contract (sections 3.1 to 3.3), the register use documented at the top of the drivers in drivers/mmc,
drivers/spi and drivers/serial, and the eMMC and SPI NOR command sets. Time is Machine.steps: one step
is one clock at the reset clock of the chip.

The models are strict: whatever the ROM must never do raises Broken and ends the test. Above all, every command that could
write or erase a medium."""
import hashlib
import os
import re
import runpy
import struct
import sys
import zlib
from collections import deque

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))
from kwemu import Machine                       # noqa: E402

BOOT_AREAS, USER_AREA, NOR, STREAM = 1, 2, 3, 4                     # medium codes of the contract
    # 규약의 매체 코드
SLOTS = {USER_AREA: (0x100000, 0x110000, 0x120000, 0x190000), NOR: (0x000000, 0x010000, 0x020000, 0x090000)}
REQ_MAGIC = 0x3151524B
BAUD = 115200                                                       # line format of the stream: contract 9.3
    # 스트림의 회선 형식은 규약 9.3을 따른다


class Broken(AssertionError):
    """The ROM did something that it must never do."""


class Numbers:
    """The numbers of the SoC and the board under test, as the C preprocessor sees them: chip.KW_DT_CHIP_ID and so on.
    CMakeLists.txt makes the file from devicetree_facts.h.

    What the preprocessor cannot know comes from the SoC and the board themselves. The directory of each may hold a sim.py,
    which stands to the hooks as the hardware stands to the program:
        MEDIA = (1, 3)          the order of the media when board_media() is a function that reads a strap
        def devices(rig):       maps the registers that the hooks use: rig.map(base, size, Registers({0: 0}))
    Both may be missing. devices() of every level of a derivation is called, base first, SoC before board; of MEDIA the
    level nearest to the chosen board counts."""

    def __init__(self, path):
        self._functions, self._levels = {}, []
        with open(path, encoding='utf-8') as f:
            for name, value in re.findall(r'^"(\w+)"[ \t]*(.*)$', f.read(), flags=re.M):
                value = re.sub(r'\b(0[xX][0-9A-Fa-f]+|\d+)[uU]?\b', r'\1', value.strip())
                if name == 'level':                     # a directory of the SoC or the board
                                                        # SoC 또는 보드의 디렉터리
                    file = os.path.join(value.strip('"'), 'sim.py')
                    if os.path.exists(file):
                        self._levels.append(runpy.run_path(file))
                elif value == name:
                    raise ValueError('%s: devicetree_facts.h does not define %s' % (path, name))
                elif re.fullmatch(r'[0-9A-Fa-fxX()|&<>+* -]+', value):
                    setattr(self, name, eval(value))    # nothing but digits and operators gets here
                                                        # 숫자와 연산자만 여기에 도달한다
                else:
                    self._functions[name] = value
        if 'board_media' in self._functions:
            for level in self._levels:
                if 'MEDIA' in level:
                    self.board_media = sum(medium << 8 * i for i, medium in enumerate(level['MEDIA']))

    def __getattr__(self, name):
        if name in self.__dict__.get('_functions', ()):
            raise Broken('%s of this SoC or board is no constant but "%s": %s' % (
                name, self._functions[name], 'its directory needs a sim.py that says MEDIA = (first medium, next, ...)'
                if name == 'board_media' else 'no test can use it'))
        raise AttributeError('%s is not in the list of numbers in tests/emu/CMakeLists.txt' % name)

    def add_devices(self, rig):
        for level in self._levels:
            if 'devices' in level:
                level['devices'](rig)

    @property
    def reset_twice(self):
        """1 when the eMMC host of this chip has the erratum "must be reset twice", whichever host it is."""
        return self.KW_DT_DW_MSHC_ERRATUM_RESET_TWICE | self.KW_DT_DWCMSHC_ERRATUM_RESET_TWICE

    @property
    def input_hz(self):
        """The clock that the dividers of the eMMC host divide: that of the CPU, unless soc.dtsi names another."""
        return self.KW_DT_DW_MSHC_INPUT_HZ or self.KW_DT_DWCMSHC_INPUT_HZ or self.KW_DT_RESET_HZ

    @property
    def media(self):
        """The storage media in the order in which the ROM tries them."""
        order = self.board_media
        return [order >> shift & 0xFF for shift in range(0, 32, 8) if order >> shift & 0xFF]


# ---- what the ROM does on the bus --------------------------------------------------------------------------------------
# 버스에서 ROM이 수행하는 동작

STARTS = []                                     # one hash for each start of the running case: Rig.boot() adds it
                                                # 실행 중인 사례의 부팅마다 Rig.boot()가 해시 하나를 추가한다


class Bus:
    """SHA-256 over the accesses of one start to the devices, in their order: read or write, address, size, value. Two ROMs
    with equal hashes have treated the hardware alike, whatever their code looks like.

    Accesses that are repeated until something has happened are left out, because their number depends on the speed of the
    code: each model names such registers in STATUS (reads) and SERVICE (writes), as offsets."""

    def __init__(self):
        self.record = None                      # no start is running
                                                # 부팅이 진행 중이지 않다

    def begin(self):
        self.record = bytearray()

    def end(self):
        STARTS.append(hashlib.sha256(self.record).hexdigest())
        self.record = None

    def watch(self, device, base, read, write):
        """The two functions for Machine.map_mmio(), which note what passes through them."""
        status, service = getattr(device, 'STATUS', ()), getattr(device, 'SERVICE', ())

        def noted_read(addr, size, core):
            value = read(addr, size, core)
            if self.record is not None and addr - base not in status:
                self.record += struct.pack('<BBII', 0, size, addr, value)
            return value

        def noted_write(addr, size, value, core):
            if self.record is not None and addr - base not in service:
                self.record += struct.pack('<BBII', 1, size, addr, value)
            write(addr, size, value, core)
        return noted_read, noted_write


# ---- eMMC ------------------------------------------------------------------------------------------------------------
# eMMC 처리

class Emmc:
    """The device: identification, area switch, single block read, one data line. It survives a reset of the SoC in the
    state it had."""
    IDLE, READY, IDENT, STANDBY, TRAN = range(5)

    def __init__(self, hz):
        self.hz = hz
        self.areas = [bytearray(b'\xFF' * 0x200000), bytearray(b'\xFF' * 0x80000), bytearray(b'\xFF' * 0x80000)]
        self.absent, self.ramp_ms, self.never_ready = False, 35, False
        self.garble = set()             # numbers (0..) of the commands whose answer arrives with a CRC error
                                        # 응답에 CRC 오류가 있는 명령 번호(0부터)
        self.start_again = False        # such an answer was the last one: nothing but CMD0 may follow
                                        # 직전 응답에 이런 오류가 있어 다음에는 CMD0만 올 수 있다
        self.switch_ms = 0.25           # how long a CMD6 keeps DAT0 low
                                        # CMD6가 DAT0을 낮게 유지하는 시간
        self.powered = None             # clock at which the supply came on
                                        # 전원이 들어온 클럭 시점
        self.first_command = None       # clock of the first command
                                        # 첫 명령의 클럭 시점
        self.state, self.area, self.log = self.IDLE, 0, []

    def power(self, now):
        if self.powered is None:
            self.powered = now

    def command(self, now, index, arg, rate):
        """Returns None for silence, else (answer, answer is damaged, clocks of busy, block or None)."""
        number = len(self.log)
        if not number:
            self.first_command = now
        self.log.append((index, arg))
        if self.start_again and index:
            raise Broken('CMD%d after a damaged answer' % index)
        self.start_again = number in self.garble
        if self.absent or self.powered is None or now - self.powered < self.ramp_ms * self.hz // 1000:
            return None
        limit = 400_000 if self.state <= self.STANDBY else 20_000_000          # contract 3.1
            # 규약 3.1 참고
        if rate > limit:
            raise Broken('CMD%d at %d Hz in state %d' % (index, rate, self.state))
        answer, busy, block, state = self.state << 9 | 0x100, 0, None, self.state
        if index == 0:
            self.state, self.area = self.IDLE, 0
            return None
        if index == 1 and state == self.IDLE:
            if arg != 0x40FF8080:
                raise Broken('CMD1 with argument %08X' % arg)
            answer = 0x40FF8080 if self.never_ready else 0xC0FF8080
            self.state = self.IDLE if self.never_ready else self.READY
        elif index == 2 and state == self.READY:
            self.state = self.IDENT
        elif index == 3 and state == self.IDENT and arg == 0x10000:
            self.state = self.STANDBY
        elif index == 7 and state == self.STANDBY and arg == 0x10000:
            self.state = self.TRAN
        elif index == 6 and state == self.TRAN:
            access, byte, value = arg >> 24, arg >> 16 & 0xFF, arg >> 8 & 0xFF
            if arg & 0xFF or byte != 0xB3 or value & ~7 or access not in (1, 2):
                raise Broken('CMD6 with argument %08X: only the access bits of PARTITION_CONFIG may change' % arg)
            self.area = self.area | value if access == 1 else self.area & ~value
            busy = int(self.switch_ms * self.hz / 1000)
        elif index == 13 and state == self.TRAN and arg == 0x10000:
            pass
        elif index == 17 and state == self.TRAN:
            data = self.areas[self.area]
            if (arg + 1) * 512 > len(data):
                raise Broken('CMD17 of block %d in area %d' % (arg, self.area))
            block = bytes(data[arg * 512:arg * 512 + 512])
        else:
            raise Broken('CMD%d, argument %08X, in state %d' % (index, arg, state))
        return answer, number in self.garble, busy, block


class EmmcHost:
    """What both controllers share: time of a command and of a block on one line."""
    LATENCY = 1000                                  # clocks from the answer to a CMD17 to its data
                                                    # CMD17 응답부터 데이터까지의 클럭 수

    def __init__(self, chip, device, clock):
        self.chip, self.device, self.clock, self.resets = chip, device, clock, 0
        self.line_clocks = 0            # time that commands and data have taken on the line so far
                                        # 지금까지 회선에서 명령과 데이터에 걸린 시간
        self.power_on_reset()

    def power_on_reset(self):
        """A reset of the SoC: the controller forgets everything, the device does not notice."""
        self.reg, self.pending, self.status = {}, [], 0
        self.clock_on, self.divider, self.locked_until, self.busy_until, self.data = False, 0, 0, 0, None
        self.answer = 0

    def bit_time(self):
        """Clocks of the CPU for one clock of the card. The dividers divide the input clock of the host."""
        periods, cpu, host = 2 * self.divider or 1, self.chip.KW_DT_RESET_HZ, self.chip.input_hz
        return periods if host == cpu else periods * cpu / host

    def issue(self, index, arg, wants_answer, wants_data):
        """Sends a command. Returns (clock of its end, answer arrived, answer is damaged, block or None)."""
        if not self.clock_on:
            raise Broken('CMD%d without a card clock' % index)
        now = self.clock()
        reply = self.device.command(now, index, arg, self.chip.input_hz // (2 * self.divider or 1))
        end = now + 100 * self.bit_time()
        self.line_clocks += end - now
        if wants_answer != (index != 0) or wants_data != (index == 17):
            raise Broken('CMD%d is sent as a command of another kind' % index)
        if reply is None:
            return end, False, False, None
        self.answer, damaged, busy, block = reply
        if busy:
            self.busy_until = end + busy
        if block:
            self.line_clocks += self.LATENCY + (512 * 8 + 17) * self.bit_time()
        return end, True, damaged, None if damaged else block

    def new_clock(self, on, divider):
        """The divider must only change while the card clock is off: it may glitch otherwise."""
        if self.clock_on and divider != self.divider:
            raise Broken('the divider changes from %d to %d while the card clock runs' % (self.divider, divider))
        self.clock_on, self.divider = on, divider

    def raise_at(self, clock, bits):
        self.pending.append((clock, bits))

    def latch(self, enabled=0xFFFFFFFF):
        """Status bits whose time has come."""
        now = self.clock()
        for event in [e for e in self.pending if e[0] <= now]:
            self.pending.remove(event)
            self.status |= event[1] & enabled


class DwHost(EmmcHost):
    """Synopsys DW MSHC: the registers and bits that drivers/mmc/dw_mshc.c uses."""
    DEPTH = 32                                      # words of the FIFO
                                                    # FIFO의 워드 수
    STATUS = (0x00, 0x2C, 0x44, 0x48)               # reset bits, start bit, interrupts, busy and fill count
                                                    # 리셋 비트, 시작 비트, 인터럽트, busy와 채워진 개수

    def read(self, addr, size, core):
        o, now = addr - self.chip.KW_DT_EMMC0_BASE, self.clock()
        if size != 4:
            raise Broken('%d byte read of the DW MSHC' % size)
        self.latch()
        self.pump(now)
        if o == self.chip.KW_DT_EMMC0_FIFO:
            if not self.data or not self.data['fifo']:
                raise Broken('read of an empty FIFO')
            if len(self.data['fifo']) == self.DEPTH:
                self.data['next'] = max(self.data['next'], now + 32 * self.bit_time())      # the card clock had stopped
                    # 카드 클럭이 멈춰 있었다
            return self.data['fifo'].popleft()
        if o == 0x00 or o == 0x2C:                  # reset bits, start bit
                                                    # 리셋 비트와 시작 비트
            return self.reg.get(o, 0) if now < self.locked_until else self.reg.get(o, 0) & (~7 if o == 0 else 0x7FFFFFFF)
        if o == 0x30:
            return self.answer
        if o == 0x44:
            return self.status
        if o == 0x48:
            return (now < self.busy_until) << 9 | (len(self.data['fifo']) if self.data else 0) << 17
        raise Broken('read of DW MSHC register 0x%X' % o)

    def write(self, addr, size, value, core):
        o, now = addr - self.chip.KW_DT_EMMC0_BASE, self.clock()
        self.latch()
        if now < self.locked_until or size != 4:
            raise Broken('write to DW MSHC register 0x%X while a command is being taken' % o)
        if o == 0x44:
            self.status &= ~value
            return
        if o not in (0x00, 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C):
            raise Broken('write to DW MSHC register 0x%X' % o)      # 0x4C = FIFOTH among them: contract with later stages
                # 그중 0x4C는 FIFOTH다. 이후 단계와의 규약이다.
        self.reg[o] = value
        if o == 0x04 and value & 1:
            self.device.power(now)
        elif o == 0x00 and value & 1:
            self.resets += 1
            self.power_on_reset()
            self.reg[0], self.locked_until = value, now + 20
        elif o == 0x2C:
            self.command(value, now)

    def command(self, value, now):
        if not value & 0x80000000:
            raise Broken('CMD register written without the start bit')
        self.locked_until = now + 20
        if value & 0x00200000:                      # takes over divider and clock enable, sends nothing
                                                    # 분주기와 클럭 활성화 설정을 적용하며 아무것도 보내지 않는다
            self.new_clock(bool(self.reg.get(0x10, 0) & 1), self.reg.get(0x08, 0) & 0xFF)
            return
        if not value & 0x20000000 or self.reg.get(0x24) or self.reg.get(0x18) or self.status:
            raise Broken('CMD register written with %08X: hold register, interrupt mask, bus width or old status' % value)
        if self.reg.get(0x14) != 0xFFFFFFFF:        # a stage before may have left short ones
                                                    # 앞 단계에서 짧은 값들이 남았을 수 있다
            raise Broken('a command before the longest time-outs were set')
        data = bool(value & 0x200)
        end, arrived, damaged, block = self.issue(value & 63, self.reg.get(0x28, 0), bool(value & 0x40), data)
        self.raise_at(end, 0x4 | (0x100 if value & 0x40 and not arrived else 0) | (0x40 if damaged else 0))
        self.data = None
        if data and (self.reg.get(0x1C), self.reg.get(0x20)) != (512, 512):
            raise Broken('a block with BLKSIZ %s, BYTCNT %s' % (self.reg.get(0x1C), self.reg.get(0x20)))
        if block:
            self.data = {'words': deque(struct.unpack('<128I', block)), 'fifo': deque(),
                         'next': end + self.LATENCY + 32 * self.bit_time()}

    def pump(self, now):
        """Words that have arrived since the last look; a full FIFO stops the card clock."""
        d = self.data
        while d and d['words'] and d['next'] <= now and len(d['fifo']) < self.DEPTH:
            d['fifo'].append(d['words'].popleft())
            d['next'] += 32 * self.bit_time()
            if not d['words']:
                self.raise_at(now + 17 * self.bit_time(), 0x8)


class SdhciHost(EmmcHost):
    """Synopsys DWC_mshc: the SDHCI registers that drivers/mmc/dwcmshc.c uses. Status bits latch only when enabled. Data that
    does not come and a device that stays busy end in a data time-out: 2^(13 + n) periods of the time-out clock, n =
    register 0x2E, 0 after a reset."""
    TMCLK = 1_000_000
    STATUS = (0x24, 0x2C, 0x2F, 0x30)               # inhibit bits, clock stable, reset bits, interrupts
                                                    # 억제 비트, 클럭 안정 상태, 리셋 비트, 인터럽트

    def read(self, addr, size, core):
        o, now = addr - self.chip.KW_DT_EMMC0_BASE, self.clock()
        self.latch(self.reg.get(0x34, 0))
        if o == 0x2F and size == 1:
            return self.reg.get(o, 0) if now < self.locked_until else 0
        if o == 0x2C and size == 2:
            value = self.reg.get(o, 0)
            return value | 2 if value & 1 and now >= self.stable else value
        if size != 4:
            raise Broken('%d byte read of DWC_mshc register 0x%X' % (size, o))
        if o == 0x10:
            return self.answer
        if o == 0x20:
            if not self.data:
                raise Broken('read of an empty buffer')
            word = self.data.popleft()
            if not self.data:
                self.raise_at(now, 0x2)
            return word
        if o == 0x24:
            return (now < self.line_until) | (now < self.busy_until or bool(self.data)) << 1 | 0x000F0000
        if o == 0x30:
            return self.status | (0x8000 if self.status >> 16 else 0)
        raise Broken('read of DWC_mshc register 0x%X' % o)

    def power_on_reset(self):
        super().power_on_reset()
        self.stable = self.line_until = 0

    def write(self, addr, size, value, core):
        o, now = addr - self.chip.KW_DT_EMMC0_BASE, self.clock()
        self.latch(self.reg.get(0x34, 0))
        if {0x04: 4, 0x08: 4, 0x0C: 4, 0x29: 1, 0x2C: 2, 0x2E: 1, 0x2F: 1, 0x30: 4, 0x34: 4, 0x38: 4}.get(o) != size:
            raise Broken('%d byte write to DWC_mshc register 0x%X' % (size, o))
        if now < self.locked_until:
            raise Broken('write to DWC_mshc register 0x%X during a reset' % o)
        if o == 0x30:
            self.status &= ~value
            return
        if o == 0x2F:
            if value & 1:
                self.resets += 1
                self.power_on_reset()
            self.data, self.pending, self.line_until, self.busy_until = None, [], 0, 0
            self.locked_until = now + 20
        self.reg[o] = value
        if o == 0x29 and value & 1:
            if value != self.chip.KW_DT_EMMC0_PWR:
                raise Broken('power register = %02X' % value)
            self.device.power(now)
        elif o == 0x2C:
            if value & 1 and not value & 4:
                self.stable = now + 200
            elif value & 4 and now < self.stable:
                raise Broken('card clock on before the internal clock is stable')
            self.new_clock(value & 5 == 5, value >> 8 & 0xFF | (value >> 6 & 3) << 8)
        elif o == 0x38 and value:
            raise Broken('the ROM must not enable an interrupt')
        elif o == 0x0C:
            self.command(value, now)

    def command(self, value, now):
        if now < self.line_until or self.data or (now < self.busy_until and value >> 16 & 3 == 3):
            raise Broken('a command while the lines are in use')
        kind, data = value >> 16 & 3, bool(value & 0x200000)
        end, arrived, damaged, block = self.issue(value >> 24 & 63, self.reg.get(0x08, 0), bool(kind), data)
        self.line_until = end
        if kind and not arrived:
            self.raise_at(end, 0x10000)
        elif damaged:
            self.raise_at(end, 0x20000)
        else:
            self.raise_at(end, 0x1)
            if kind == 3:
                self.finish_at(end, self.busy_until, 0x2)
        self.data = None
        if data and (self.reg.get(0x04) != 0x00010200 or value & 0xFFFF != 0x10):
            raise Broken('a block with register 0x04 = %08X, transfer mode %04X' % (self.reg.get(0x04, 0), value & 0xFFFF))
        if block:
            self.data = deque(struct.unpack('<128I', block))
            self.finish_at(end, end + self.LATENCY + (512 * 8 + 17) * self.bit_time(), 0x20)

    def finish_at(self, start, clock, bits):
        """The data line has done its work at `clock`, or the data time-out counter ends before that."""
        limit = start + (0x2000 << self.reg.get(0x2E, 0)) * self.chip.KW_DT_RESET_HZ // self.TMCLK
        self.raise_at(*((clock, bits) if clock < limit else (limit, 0x100000)))


# ---- SPI NOR on the placeholder controller of drivers/spi/xspi.c -------------------------------------------------------
# drivers/spi/xspi.c의 임시 컨트롤러에 연결된 SPI NOR

class SpiNor:
    """Registers of the controller: 0x00 control, 0x04 divider, 0x08 data, 0x0C status. Its FIFOs hold one byte each here: nobody
    told the ROM how deep they are. One byte takes 16 x (divider + 1) clocks."""
    EN, SELECTED = 1, 1 << 16                       # of control; bits 10:8 = 0 are the number of the chip select
                                                    # 제어용이다. 비트 10:8 = 0은 칩 선택 번호다.
    BUSY, RXVALID, TXNF = 1, 2, 4                   # of status
                                                    # 상태용
    STATUS = (0x0C,)

    def __init__(self, chip, clock):
        self.chip, self.clock = chip, clock
        self.memory, self.absent, self.busy_polls = bytearray(b'\xFF' * 0x200000), False, 3
        self.never_ready, self.codes, self.line_clocks = False, [], 0
        self.power_on_reset()

    def power_on_reset(self):
        self.control, self.divider, self.sent, self.ready_at, self.shifted = 0, None, None, 0, None

    @property
    def selected(self):
        return bool(self.control & self.SELECTED)

    def read(self, addr, size, core):
        o = addr - self.chip.KW_DT_SPI0_BASE
        busy = self.clock() < self.ready_at
        if o == 0x0C:
            return self.TXNF | (self.BUSY if busy else self.RXVALID if self.shifted is not None else 0)
        if o == 8:
            if busy or self.shifted is None:
                raise Broken('SPI data read before the byte is finished, or twice')
            byte, self.shifted = self.shifted, None
            return byte
        raise Broken('read of SPI register 0x%X' % o)

    def write(self, addr, size, value, core):
        o = addr - self.chip.KW_DT_SPI0_BASE
        if self.clock() < self.ready_at:
            raise Broken('SPI register 0x%X written inside a byte' % o)
        if o == 0:
            if value not in (0, self.EN, self.EN | self.SELECTED):
                raise Broken('SPI control %08X: a mode that the flash does not know' % value)
            if value and self.divider is None:
                raise Broken('SPI controller switched on without a divider')
            if value & self.SELECTED and not self.selected:
                self.sent = []
            if self.selected and self.shifted is not None:
                raise Broken('the SPI chip select changes with a byte that nobody took')
            self.control = value
        elif o == 4:
            if self.control:
                raise Broken('the SPI divider changes while the controller is on')
            if value != self.chip.KW_DT_SPI0_DIV:
                raise Broken('SPI divider %d' % value)
            self.divider = value
        elif o == 8:
            if not self.selected:
                raise Broken('a byte without chip select')
            if self.shifted is not None:
                raise Broken('a byte before the last one was taken')
            self.shifted = self.exchange(value & 0xFF)
            clocks = 16 * (self.divider + 1)
            self.ready_at = self.clock() + clocks
            self.line_clocks += clocks
        else:
            raise Broken('write to SPI register 0x%X' % o)

    def exchange(self, byte):
        """One byte in each direction. The opcodes are those of contract 3.2, everything else is forbidden."""
        self.sent.append(byte)
        op, n = self.sent[0], len(self.sent)
        if n == 1:
            self.codes.append(byte)
            if byte not in (0xAB, 0x66, 0x99, 0x05, 0x03):
                raise Broken('SPI NOR opcode 0x%02X: the ROM only reads' % byte)
            if byte == 0x99 and self.codes[-2:] != [0x66, 0x99]:
                raise Broken('reset without reset enable')
            return 0xFF
        if self.absent:
            return 0xFF
        if op == 0x05:
            self.busy_polls -= self.busy_polls > 0
            return int(self.never_ready or self.busy_polls > 0)
        if op == 0x03 and n > 4:
            if self.busy_polls:
                raise Broken('SPI NOR read while it is busy')
            del self.sent[5:]
            at = int.from_bytes(bytes(self.sent[1:4]), 'big')
            self.sent[1:4] = list((at + 1 & 0xFFFFFF).to_bytes(3, 'big'))
            return self.memory[at] if at < len(self.memory) else 0xFF
        return 0xFF


# ---- UART on the placeholder controller of drivers/serial/xuart.c ------------------------------------------------------
# drivers/serial/xuart.c의 임시 컨트롤러에 연결된 UART

class Uart:
    """Registers: 0x00 data, 0x04 status, 0x08 control, 0x0C divider. Real byte timing, a receiver that holds one byte, a
    transmitter that takes one beside the one it is sending: nobody told the ROM how deep the FIFOs are. `sender` is the other end of the line: feed(byte) gets what the
    ROM has sent and returns the bytes of the answer, which arrive back to back after `latency` seconds."""
    ON_8N1 = 0x301                                  # control: on, 8 data bits, no parity, one stop bit, no interrupt
                                                    # 제어 설정은 켜짐, 데이터 8비트, 패리티 없음, 정지 비트 하나, 인터럽트
                                                    # 없음이다
    STATUS = (0x04,)

    def __init__(self, chip, clock, sender=None, latency=0.0005):
        self.chip, self.clock, self.sender, self.latency = chip, clock, sender, latency
        self.char = chip.KW_DT_RESET_HZ * 10 / BAUD               # clocks of one character, 8N1
            # 8N1에서 문자 하나의 클럭 수
        self.output, self.lost, self.first_use = bytearray(), 0, None
        self.power_on_reset()

    def power_on_reset(self):
        self.divider = self.control = 0
        self.line, self.held, self.ready_at = deque(), None, 0

    def pump(self, now):
        while self.line and self.line[0][0] <= now:
            byte = self.line.popleft()[1]
            if self.held is not None:
                self.lost += 1                      # overrun: the ROM was too slow, or the sender did not wait
                                                    # 오버런이다. ROM이 너무 느렸거나 송신자가 기다리지 않았다.
            self.held = byte

    def read(self, addr, size, core):
        o, now = addr - self.chip.KW_DT_UART0_BASE, self.clock()
        self.pump(now)
        if o == 4:
            return (self.held is not None) | (now + self.char >= self.ready_at) << 1 | (now >= self.ready_at) << 2
        if o == 0:
            if self.held is None:
                raise Broken('read of an empty receiver')
            byte, self.held = self.held, None
            return byte
        raise Broken('read of UART register 0x%X' % o)

    def write(self, addr, size, value, core):
        o, now = addr - self.chip.KW_DT_UART0_BASE, self.clock()
        self.pump(now)
        if self.first_use is None:
            self.first_use = now
        if o in (8, 12) and now < self.ready_at:
            raise Broken('the UART is set up again while a byte is being sent')
        if o == 12:
            self.divider = value
        elif o == 8:
            self.control = value
        elif o == 0:
            baud = self.chip.KW_DT_RESET_HZ / self.divider if self.divider else 0
            if self.control != self.ON_8N1 or abs(baud / BAUD - 1) > 0.02:
                raise Broken('UART used with control %d at %d baud' % (self.control, baud))
            if now + self.char < self.ready_at:
                raise Broken('UART written while the transmitter has no room')
            self.ready_at = max(now, self.ready_at) + self.char
            self.output.append(value & 0xFF)
            if self.sender:
                at = max([self.ready_at + self.latency * self.chip.KW_DT_RESET_HZ] + [t for t, _ in list(self.line)[-1:]])
                for i, byte in enumerate(self.sender.feed(value & 0xFF)):
                    self.line.append((at + (i + 1) * self.char, byte))
        else:
            raise Broken('write to UART register 0x%X' % o)


# ---- watchdog of wdt/test_wdt.c --------------------------------------------------------------------------------------
# wdt/test_wdt.c의 watchdog

class Watchdog:
    """Invented registers: 0x00 a write serves it, 0x04 a write of n starts it with n seconds, a read says 1 when it
    runs. With period_ms it runs from reset. When it is not served in time it calls fire()."""
    SERVICE = (0x00,)

    def __init__(self, machine, bus, base, hz, fire, period_ms=None):
        self.base, self.size = base, 0x100
        self.machine, self.hz, self.fire, self.from_reset = machine, hz, fire, period_ms
        self.longest, self.armed, self.kicks = 0, [], 0
        machine.map_mmio(base, self.size, *bus.watch(self, base, self.read, self.write))
        self.power_on_reset()

    def power_on_reset(self):
        self.period = None
        if self.from_reset:
            self.start(self.from_reset * self.hz // 1000)

    def start(self, period):
        self.period, self.last = period, self.machine.steps
        self.generation = object()
        self.watch(self.generation)

    def watch(self, generation):
        """One event at a time: at the end of the period it looks when the watchdog was last served."""
        if generation is self.generation and self.period:
            if self.machine.steps - self.last >= self.period:
                self.period = None
                self.fire()
            else:
                self.machine.at(self.last + self.period, lambda: self.watch(generation))

    def read(self, addr, size, core):
        return int(self.period is not None)

    def write(self, addr, size, value, core):
        now = self.machine.steps
        if addr - self.base == 4:
            self.armed.append(value)
            self.start(value * self.hz)
        elif self.period:
            self.longest = max(self.longest, now - self.last)
            self.last, self.kicks = now, self.kicks + 1


# ---- registers of hooks ----------------------------------------------------------------------------------------------
# 훅에서 쓰는 레지스터

class Registers:
    """Plain registers for the sim.py of a chip or board: offset -> value after a reset. A read gives what was written last
    (.now); any other offset is an error of the ROM or a gap in the sim.py."""

    def __init__(self, values):
        self.values = dict(values)
        self.power_on_reset()

    def power_on_reset(self):
        self.now = dict(self.values)

    def read(self, addr, size, core):
        return self.now[self.offset(addr, size)]

    def write(self, addr, size, value, core):
        self.now[self.offset(addr, size)] = value

    def offset(self, addr, size):
        if size != 4 or addr - self.base not in self.now:
            raise Broken('a hook uses 0x%08X with %d bytes: not in the sim.py of the chip or board' % (addr, size))
        return addr - self.base


# ---- the board -------------------------------------------------------------------------------------------------------
# 보드

class Rig:
    """The chip under test with the ROM in place, all RAM filled with 0xA5, empty media, and its devices."""

    def __init__(self, rom, chip, ncores=1, sender=None, wdt_ms=None, with_wdt=False):
        self.chip = c = chip
        self.m = m = Machine(ncores=ncores, schedule='cycles')
        m.map_rom(0, c.KW_DT_ROM_SIZE)            # a Cortex-M0 fetches its vectors at 0
                                                  # Cortex-M0는 주소 0에서 벡터를 가져온다
        if c.KW_DT_ROM_BASE:
            raise ValueError('a ROM at another address than 0 needs its own memory map here')
        m.map_ram(c.KW_DT_CODE_RAM_BASE, c.KW_DT_CODE_RAM_SIZE, fill=0xA5)
        m.map_ram(c.KW_DT_DATA_RAM_BASE, c.KW_DT_DATA_RAM_SIZE, fill=0xA5)
        self.bus = Bus()
        m.map_mmio(c.KW_DT_COREID_REG, 0x100, *self.bus.watch(
            None, 0, lambda addr, size, core: core, lambda *a: self.broken('write to the core number register')))

        def clock():
            return m.steps
        self.devices = []
        self.emmc = self.host = self.nor = self.uart = self.wdt = None
        if c.KW_DT_BOOT_EMMC:                           # devices the board does not have are not mapped: a stray access faults
                                                        # 보드에 없는 장치는 매핑하지 않아 잘못 접근하면 결함이 난다
            self.emmc = Emmc(c.KW_DT_RESET_HZ)
            self.host = (DwHost if c.KW_DT_HAS_DW_MSHC else SdhciHost)(c, self.emmc, clock)
            self.map(c.KW_DT_EMMC0_BASE, 0x1000, self.host)
        if c.KW_DT_BOOT_NOR:
            self.nor = SpiNor(c, clock)
            self.map(c.KW_DT_SPI0_BASE, 0x100, self.nor)
        if c.KW_DT_BOOT_STREAM:
            self.uart = Uart(c, clock, sender)
            self.map(c.KW_DT_UART0_BASE, 0x100, self.uart)
        if with_wdt or wdt_ms:
            self.watchdog(0x40040000, wdt_ms)           # the node of wdt/wdt.overlay
                                                        # wdt/wdt.overlay의 노드
        self.fired = 0
        self.reset_reason = 0                       # what soc_reset_reason() finds: a sim.py may set it
                                                    # soc_reset_reason()이 읽는 값으로 sim.py에서 설정할 수 있다
        own = len(self.devices)
        c.add_devices(self)
        self.hook_devices = self.devices[own:]
        self.elf = m.load_elf(rom)
        self.jump = self.elf.symbol('rom_jump') & ~1
        self.depth = 0
        m.reset()

    def map(self, base, size, device):
        """Puts a device on the bus and returns it. device.clocked, when a sim.py sets it, is a function that tells whether
        the block has its clock: without one it reads 0 and forgets what is written."""
        device.base, device.size, device.clocked = base, size, None

        def read(addr, width, core):
            return device.read(addr, width, core) if not device.clocked or device.clocked() else 0

        def write(addr, width, value, core):
            if not device.clocked or device.clocked():
                device.write(addr, width, value, core)
        self.devices.append(device)
        self.m.map_mmio(base, size, *self.bus.watch(device, base, read, write))
        return device

    def watchdog(self, base, period_ms=None):
        """Puts a watchdog with the registers of class Watchdog on the bus: for the sim.py of a chip that has one. Test S10 puts
        its own there before and switches that of the chip off. A sim.py with another model sets rig.wdt itself: the tests
        read .period, which is not 0 while the watchdog runs."""
        if not self.wdt:
            self.wdt = Watchdog(self.m, self.bus, base, self.chip.KW_DT_RESET_HZ, self.fire, period_ms)
            self.devices.append(self.wdt)
        return self.wdt

    def broken(self, text):
        raise Broken(text)

    def fire(self):
        """The watchdog asks for a reset of the system."""
        self.fired += 1
        self.m.stop('watchdog')

    def install(self, medium, slot, image):
        """Writes an image file into a slot (1..4) as the updater or a production tool would."""
        file = getattr(image, 'file', image)
        if medium == BOOT_AREAS:
            area, at = self.emmc.areas[2 - (slot & 1)], 0 if slot < 3 else 0x10000
        else:
            area, at = (self.emmc.areas[0] if medium == USER_AREA else self.nor.memory), SLOTS[medium][slot - 1]
        if len(file) > (0x10000 if slot < 3 else 0x70000):
            raise ValueError('the image is larger than slot %d' % slot)
        area[at:at + len(file)] = file

    def reset(self):
        """A system reset that is no power cycle: cores and controllers start again; RAM, eMMC device and media stay."""
        for device in self.devices:
            device.power_on_reset()
        self.m.reset()

    def request(self, word):
        """The request of contract 5.3, as a firmware leaves it in RAM before it resets."""
        self.m.write_bytes(self.chip.KW_DT_DATA_RAM_BASE + 36, struct.pack('<III', REQ_MAGIC, word, word ^ 0xFFFFFFFF))

    def boot(self, seconds=2.0):
        """Runs the ROM until core 0 stands at the first instruction of an image. Returns the shared block."""
        self.bus.begin()
        why = self.m.run(int(seconds * self.chip.KW_DT_RESET_HZ), until=self.jump)
        if why != 'until':
            reason = self.m.cores[0].fault_reason
            raise Broken('no image was started: the run ended with "%s" at %s, stream %r%s' % (
                why, self.m.symbolize(self.m.cores[0].pc), bytes(self.uart.output[-8:]) if self.uart else b'',
                '; exception: %s. A register that a hook uses belongs into a sim.py' % reason if reason else ''))
        self.bus.end()
        self.measure_stack()
        cpu, code = self.m.cores[0], self.chip.KW_DT_CODE_RAM_BASE
        for _ in range(100):
            if code <= cpu.pc < code + self.chip.KW_DT_CODE_RAM_SIZE:
                self.shared = Shared(self.m.read_bytes(self.chip.KW_DT_DATA_RAM_BASE, 48))
                return self.shared
            self.m.run(1)
        raise Broken('rom_jump() did not arrive in code RAM')

    def measure_stack(self):
        """Bytes of stack the ROM has used, from the fill pattern between .bss and the end of data RAM."""
        c = self.chip
        end = c.KW_DT_DATA_RAM_BASE + c.KW_DT_DATA_RAM_SIZE
        bss = self.elf.symbol('__bss_end')
        ram = self.m.read_bytes(bss, end - bss)
        self.depth = max(self.depth, len(ram.lstrip(b'\xA5')))

    def stray_writes(self, *images):
        """Addresses of RAM that changed although the contract (sections 5, 6) does not allow the ROM to write there:
        everything but the first 48 bytes and the last 4096 of data RAM, and the places of the loaded images."""
        c = self.chip
        allowed = [(c.KW_DT_DATA_RAM_BASE, 48), (c.KW_DT_DATA_RAM_BASE + c.KW_DT_DATA_RAM_SIZE - 4096, 4096)]
        allowed += [(i.load, len(i.file) - 4096) for i in images]
        stray = []
        for base, size in ((c.KW_DT_DATA_RAM_BASE, c.KW_DT_DATA_RAM_SIZE), (c.KW_DT_CODE_RAM_BASE, c.KW_DT_CODE_RAM_SIZE)):
            ram = bytearray(self.m.read_bytes(base, size))
            for start, length in allowed:
                if base <= start < base + size:
                    ram[start - base:start - base + length] = b'\xA5' * length
            stray += [hex(base + i) for i, b in enumerate(ram) if b != 0xA5][:4]
        return stray


class Shared:
    """The shared block as the next stage reads it: contract 5."""

    def __init__(self, raw):
        self.raw = raw
        (self.vectors, self.version, self.rom, self.medium, self.reset, self.cores, self.flags, self.bl1_slot, self.bl1_how,
         self.fw_slot, self.fw_how) = struct.unpack_from('<III8B', raw)
        self.reject = tuple(raw[20:24])
        self.bl1_version, self.clk_hz, self.crc, self.req_magic, self.req_cmd, self.req_check = \
            struct.unpack_from('<6I', raw, 24)
        self.valid = self.crc == zlib.crc32(raw[4:32])
        self.req_valid = self.req_magic == REQ_MAGIC and self.req_cmd ^ self.req_check == 0xFFFFFFFF
