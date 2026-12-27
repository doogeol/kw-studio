"""Device models for the machine code of BL1: an eMMC device, the two Synopsys hosts in front of it, a SPI NOR behind the
placeholder SPI controller, the placeholder UART with the sender of the recovery stream, the placeholder clock controller.

They model what BL1 uses, with time: an answer, a data word, a busy phase takes the cycles it needs at the card clock
that BL1 has set, so every poll loop really waits.  Wrong use (a locked register, an empty FIFO, a command the device
must never get) ends the run with a SimError instead of a guess at what silicon would do.  What a refused write or a
power cut does is tested on the build machine (tests/models); here everything works unless a test says otherwise.

A device object (EmmcCard, NorFlash) holds the content and lives over many starts; a host object belongs to one machine.
The input clock of the eMMC hosts is taken to be the CPU clock, as on the PLACEHOLDER chips.
STATUS of a model holds the offsets of its status registers: how often a loop reads them, and what it sees there, depends on
the speed of the code, so these reads do not count when the accesses of two builds are compared (stub.py).
"""
from kwemu import SimError

ANSWER_BITS = 100                       # command and short answer on the wire, about
                                        # 선에서 명령과 짧은 응답에 드는 대략적인 시간
FIFO_WORDS = 64                         # DW MSHC: smaller than a block, so BL1 has to keep up with a level
                                        # DW MSHC는 FIFO가 한 블록보다 작아 BL1이 레벨 변화에 맞춰 처리해야 한다.
EMMC_PROGRAM, EMMC_SWITCH = 8000, 800   # busy phases in CPU cycles
                                        # CPU 사이클 단위의 사용 중 구간
NOR_PROGRAM, NOR_RESET = 5600, 240
SLOT_BLOCK = {1: 0, 2: 128, 3: 256, 4: 1152}            # contract section 3: first block of a slot in SPI NOR
                                                        # 규약 3절의 SPI NOR slot 첫 블록


class EmmcCard:
    """States, partition access, single reads and writes of an eMMC device with 512-byte sectors and sector addresses.

    log holds ('cmd', index, argument), ('read', area, lba) and ('write', area, lba, reliable) in their order.
    silent: numbers of commands (0 = the first one since the object was made) that get no answer."""

    def __init__(self, present=True):
        self.present, self.blocks, self.log, self.silent, self.count = present, {}, [], set(), 0
        self.power_on()

    def power_on(self):
        self.state, self.area, self.polls, self.reliable, self.transfer = 'idle', 0, 0, None, None

    def load(self, area, lba, data):
        for i in range(0, len(data), 512):
            self.blocks[area, lba + i // 512] = bytes(data[i:i + 512])

    def command(self, index, arg):
        """The answer as a number, or None for silence."""
        self.count += 1
        if not self.present or self.count - 1 in self.silent:
            return None
        self.log.append(('cmd', index, arg))
        reliable, self.reliable = self.reliable, None           # CMD23 counts for the next command only
                                                                # CMD23은 바로 다음 명령에만 적용된다.
        if index == 0:
            self.power_on()
            return None
        if index == 1 and self.state == 'idle':
            self.polls += 1
            if self.polls < 3:
                return 0x40FF8080                               # still busy with its power-up
                                                                # 아직 전원 켜기 작업 중이다.
            self.state = 'ready'
            return 0xC0FF8080
        if index == 2 and self.state == 'ready':
            self.state = 'ident'
            return 0x4B574B57
        if index == 3 and self.state == 'ident' and arg == 1 << 16:
            self.state = 'stby'
            return 0x0500
        if index == 7 and self.state == 'stby' and arg == 1 << 16:
            self.state = 'tran'
            return 0x0700
        if self.state == 'tran':
            if index == 13 and arg == 1 << 16:
                return 0x0900
            if index == 6:
                return self._switch(arg)
            if index == 17:
                self.transfer = (self.area, arg)
                self.log.append(('read', self.area, arg))
                return 0x0900
            if index == 23:
                if arg != 0x80000001:
                    raise SimError(f'CMD23 {arg:#010x}: BL1 writes one block, reliably')
                self.reliable = True
                return 0x0900
            if index == 24 or index == 25 and reliable:
                self.state, self.transfer = 'rcv', (self.area, arg, bool(reliable))
                return 0x0900
        raise SimError(f'eMMC: CMD{index} {arg:#010x} is not a command BL1 may send in state {self.state}')

    def _switch(self, arg):
        access, index, value = arg >> 24, arg >> 16 & 0xFF, arg >> 8 & 0xFF
        if index != 179 or access not in (1, 2) or value > 7 or arg & 0xFF:
            raise SimError(f'CMD6 {arg:#010x} changes more than the partition access')
        self.area = self.area | value if access == 1 else self.area & ~value
        if self.area > 2:
            raise SimError(f'CMD6 selects partition {self.area}')
        return 0x0900

    def read_block(self):
        return self.blocks.get(self.transfer, bytes(512))

    def write_block(self, data):
        area, lba, reliable = self.transfer
        self.log.append(('write', area, lba, reliable))
        self.blocks[area, lba] = bytes(data)
        self.state = 'tran'


class _Host:
    """What both hosts have in common: the card clock, one command and one block on their way."""

    def __init__(self, machine, base, card, hz):
        self.m, self.card, self.hz = machine, card, hz
        self.bit = None                         # CPU cycles of one bit on the wire, None = card clock off
                                                # 선에서 한 비트를 전송하는 CPU 사이클 수다. None이면 카드 클록이 꺼져 있다.
        self.reset_until = 0
        machine.map_mmio(base, 0x1000, lambda a, s: self.read(a - base, s), lambda a, s, v: self.write(a - base, s, v))

    def set_clock(self, div):
        self.bit = 2 * div or 1

    def send(self, index, arg):
        """(answer or None, time at which the command is over)."""
        if self.bit is None:
            raise SimError(f'CMD{index} without card clock')
        limit = 20_000_000 if self.card.state == 'tran' else 400_000
        if self.hz > limit * self.bit:
            raise SimError(f'CMD{index} at {self.hz // self.bit} Hz in state {self.card.state}, at most {limit}')
        return self.card.command(index, arg), self.m.cycles + ANSWER_BITS * self.bit

    def bad_access(self, what, off, size):
        return SimError(self.m.report(f'eMMC host: {size}-byte {what} at offset {off:#x}'))


class DwMshc(_Host):
    """Synopsys DW MSHC, the registers and bits that a polling driver without DMA uses."""
    STATUS = {0x00, 0x2C, 0x44, 0x48}
    RESET = {0x04: 0, 0x08: 0, 0x0C: 0, 0x10: 0, 0x14: 0, 0x18: 0, 0x1C: 512, 0x20: 512, 0x24: 0, 0x28: 0}

    def __init__(self, machine, base, card, hz, fifo):
        super().__init__(machine, base, card, hz)
        self.fifo_at, self.regs = fifo, dict(self.RESET)
        self.clear()

    def clear(self):
        self.ints = self.resp = 0
        self.done = self.busy_until = self.start_until = 0
        self.answer_ints, self.data, self.out = 0, None, False

    def update(self):
        """Brings the command and the block on their way up to the present."""
        now = self.m.cycles
        if self.answer_ints and now >= self.done:
            self.ints |= self.answer_ints
            self.answer_ints = 0
        if self.data is None or self.answer_ints:
            return
        while self.next_word <= now and self.data is not None:
            if self.out:                                        # FIFO -> device
                                                                # FIFO에서 장치로 전송
                if self.taken == len(self.data):
                    self.next_word = now + 1                    # nothing to send yet: the card clock stands
                                                                # 아직 보낼 것이 없어 카드 클록이 멈춘다.
                    return
                self.taken += 1
                if self.taken == 128:
                    self.card.write_block(b''.join(w.to_bytes(4, 'little') for w in self.data))
                    self.busy_until, self.data = now + EMMC_PROGRAM, None
                    self.ints |= 8
            else:                                               # device -> FIFO
                                                                # 장치에서 FIFO로 전송
                if self.arrived == 128:
                    return
                if self.arrived - self.taken == FIFO_WORDS:
                    self.next_word = now + 1                    # full: the card clock stands
                                                                # 가득 차서 카드 클록이 멈춘다.
                    return
                self.arrived += 1
                if self.arrived == 128:
                    self.ints |= 8
            self.next_word += 32 * self.bit

    def level(self):
        if self.data is None:
            return 0
        return len(self.data) - self.taken if self.out else self.arrived - self.taken

    def read(self, off, size):
        if size != 4:
            raise self.bad_access('read', off, size)
        self.update()
        now = self.m.cycles
        if off == 0x00:
            return 7 if now < self.reset_until else 0
        if off == 0x2C:
            return 1 << 31 if now < self.start_until else 0
        if off == 0x30:
            return self.resp
        if off == 0x44:
            return self.ints
        if off == 0x48:
            n = self.level()
            return n << 17 | (now < self.busy_until) << 9 | (n == FIFO_WORDS) << 3 | (n == 0) << 2
        if off == self.fifo_at:
            if self.data is None or self.out or not self.level():
                raise self.bad_access('read of an empty FIFO', off, size)
            self.taken += 1
            return int.from_bytes(self.data[4 * self.taken - 4:4 * self.taken], 'little')
        if off in self.regs:
            return self.regs[off]
        raise self.bad_access('read', off, size)

    def write(self, off, size, value):
        if size != 4:
            raise self.bad_access('write', off, size)
        self.update()
        if off == 0x00:
            if value != 7:
                raise self.bad_access(f'write of {value:#x}', off, size)
            self.regs.update({r: v for r, v in self.RESET.items() if r != 0x04})
            self.clear()
            self.bit, self.reset_until = None, self.m.cycles + 20
        elif off == 0x44:
            self.ints &= ~value
        elif off == self.fifo_at:
            if self.data is None or not self.out or self.level() == FIFO_WORDS or len(self.data) == 128:
                raise self.bad_access('write to a full or closed FIFO', off, size)
            self.data.append(value)
        elif off == 0x2C:
            self.command(value)
        elif off in self.regs:
            if self.m.cycles < self.start_until:
                raise self.bad_access('write to a locked register', off, size)
            self.regs[off] = value
        else:
            raise self.bad_access('write', off, size)

    def command(self, cmd):
        r, now = self.regs, self.m.cycles
        if not cmd >> 31 or now < self.start_until or now < self.done or not r[0x04] & 1:
            raise SimError(self.m.report(f'DW MSHC: command {cmd:#010x} while the last one runs, or without power'))
        self.start_until = now + 30
        if cmd & 0x00200000:                                    # no command: the clock registers take effect
                                                                # 명령이 없다. 클록 레지스터가 적용된다.
            self.bit = None
            if r[0x10] & 1:
                self.set_clock(r[0x08] & 0xFF)
            return
        index, answer, long, check = cmd & 63, cmd >> 6 & 1, cmd >> 7 & 1, cmd >> 8 & 1
        if (answer, long, check) != {0: (0, 0, 0), 1: (1, 0, 0), 2: (1, 1, 1)}.get(index, (1, 0, 1)):
            raise SimError(f'DW MSHC: CMD{index} with the wrong kind of answer: {cmd:#010x}')
        if now < self.busy_until and index:
            raise SimError(f'DW MSHC: CMD{index} while the device is busy')
        data = index in (17, 24, 25)
        if bool(cmd & 0x200) != data or bool(cmd & 0x400) != (index in (24, 25)) or \
                data and (r[0x1C], r[0x20], r[0x18]) != (512, 512, 0):
            raise SimError(f'DW MSHC: CMD{index} with the wrong data phase: {cmd:#010x}')
        reply, self.done = self.send(index, r[0x28])
        self.data = None
        if index == 0:
            self.answer_ints, self.busy_until = 4, 0
        elif reply is None:
            self.answer_ints = 4 | 0x100                        # response timeout
                                                                # 응답 시간 초과
        else:
            self.answer_ints, self.resp = 4, reply
            if index in (6, 7):
                self.busy_until = self.done + EMMC_SWITCH
            if data:
                self.out, self.taken, self.arrived = index != 17, 0, 0
                self.data = [] if self.out else self.card.read_block()
                self.next_word = self.done + 32 * self.bit


class Sdhci(_Host):
    """Synopsys DWC_mshc, the SDHCI registers that a polling driver without DMA uses."""
    STATUS = {0x24, 0x2C, 0x2F, 0x30}
    SIZES = {0x04: 4, 0x08: 4, 0x0C: 4, 0x10: 4, 0x20: 4, 0x24: 4, 0x29: 1, 0x2C: 2, 0x2E: 1, 0x2F: 1, 0x30: 4, 0x34: 4, 0x38: 4}

    def __init__(self, machine, base, card, hz):
        super().__init__(machine, base, card, hz)
        self.clear()

    def clear(self):
        self.regs = dict.fromkeys(self.SIZES, 0)
        self.bit, self.stable_at, self.events, self.ints = None, 0, [], 0
        self.command_busy = self.data_busy = False
        self.data, self.out, self.pos = None, False, 0

    def later(self, time, action):
        self.events.append((time, action))
        self.events.sort(key=lambda e: e[0])

    def update(self):
        while self.events and self.events[0][0] <= self.m.cycles:
            self.events.pop(0)[1]()

    def signal(self, bits):
        """An event is latched only if its status bit is enabled."""
        self.ints |= bits & (self.regs[0x34] | 0x8000)

    def read(self, off, size):
        if self.SIZES.get(off) != size:
            raise self.bad_access('read', off, size)
        self.update()
        now = self.m.cycles
        if off == 0x20:
            if self.data is None or self.out or self.pos == 128 or not self.ready:
                raise self.bad_access('read of an empty buffer', off, size)
            self.pos += 1
            if self.pos == 128:
                self.later(now + 10, self.over)
            return int.from_bytes(self.data[4 * self.pos - 4:4 * self.pos], 'little')
        if off == 0x24:
            return self.command_busy | self.data_busy << 1
        if off == 0x2C:
            value = self.regs[0x2C]
            return value | (value & 1 and now >= self.stable_at) << 1
        if off == 0x2F:
            return self.regs[0x2F] if now < self.reset_until else 0
        return self.ints if off == 0x30 else self.regs[off]

    def write(self, off, size, value):
        if self.SIZES.get(off) != size or off in (0x10, 0x24):
            raise self.bad_access('write', off, size)
        self.update()
        now = self.m.cycles
        if off == 0x20:
            if self.data is None or not self.out or len(self.data) == 128:
                raise self.bad_access('write to a full or closed buffer', off, size)
            self.data.append(value)
            if len(self.data) == 128:
                self.later(now + 128 * 32 * self.bit, self.programmed)
        elif off == 0x30:
            self.ints &= ~value
        elif off == 0x2F:
            if value == 1:
                self.clear()
            elif value == 6:
                self.events, self.data, self.command_busy, self.data_busy = [], None, False, False
            else:
                raise self.bad_access(f'write of {value:#x}', off, size)
            self.regs[0x2F], self.reset_until = value, now + 20
        elif off == 0x2C:
            if value & 1 and not self.regs[0x2C] & 1:
                self.stable_at = now + 100
            self.regs[0x2C] = value & ~2
            self.bit = None
            if value & 4:
                if not value & 1 or now < self.stable_at:
                    raise self.bad_access('card clock on before the internal clock is stable', off, size)
                self.set_clock(value >> 8 | (value >> 6 & 3) << 8)
        else:
            self.regs[off] = value
            if off == 0x0C:
                self.command(value >> 24 & 63, value >> 16 & 0xFF, value & 0xFFFF)

    def command(self, index, flags, mode):
        data = index in (17, 24, 25)
        want = {0: 0x00, 1: 0x02, 2: 0x09, 6: 0x1B}.get(index, 0x3A if data else 0x1A)
        if flags != want or data and (mode != {17: 0x10, 24: 0, 25: 0x22}[index] or self.regs[0x04] != 0x00010200):
            raise SimError(f'DWC_mshc: CMD{index} with flags {flags:#x}, mode {mode:#x}, block {self.regs[0x04]:#x}')
        if self.command_busy or self.data_busy and (data or index == 6) or not self.regs[0x29] & 1:
            raise SimError(f'DWC_mshc: CMD{index} while the last one runs, or without power')
        reply, done = self.send(index, self.regs[0x08])
        self.command_busy = True
        if index and reply is None:
            self.later(done, lambda: self.signal(0x18000))      # command timeout; the lines stay inhibited until a reset
                                                                # 명령 시간 초과. 리셋할 때까지 선이 금지 상태로 남는다.
            return
        self.data_busy = data or index == 6

        def answered():
            self.command_busy = False
            self.regs[0x10] = reply or 0
            self.signal(1)
            if index == 6:
                self.later(done + EMMC_SWITCH, self.over)
            elif data:
                self.out, self.pos, self.ready = index != 17, 0, False
                self.data = [] if self.out else self.card.read_block()
                self.later(done if self.out else done + 128 * 32 * self.bit, self.buffer_ready)
        self.later(done, answered)

    def buffer_ready(self):
        self.ready = True
        self.signal(0x10 if self.out else 0x20)

    def programmed(self):
        self.card.write_block(b''.join(w.to_bytes(4, 'little') for w in self.data))
        self.later(self.m.cycles + EMMC_PROGRAM, self.over)

    def over(self):
        self.data, self.data_busy = None, False
        self.signal(2)


class NorFlash:
    """SPI NOR of 1 MiB.  Only the opcodes BL1 needs are known; an erase, a program outside the state record of a firmware
    slot, or a second program of a 16-byte unit ends the run.  At every start it is in deep power-down.

    log holds ('read', address), ('program', address, bytes) and ('reset',)."""
    STATUS = {0x0C}

    def __init__(self, present=True):
        self.present, self.mem, self.log, self.units = present, bytearray(b'\xff' * 0x100000), [], set()

    def load(self, addr, data):
        self.mem[addr:addr + len(data)] = data
        self.units -= {u for u in self.units if addr <= u * 16 < addr + len(data)}

    def attach(self, machine, base):
        self.m, self.asleep, self.enabled, self.busy_until, self.unlocked = machine, True, False, 0, False
        self.control, self.divider, self.sent, self.received, self.ready_at = 0, None, None, None, 0
        machine.map_mmio(base, 0x100, lambda a, s: self.read(a - base, s), lambda a, s, v: self.write(a - base, s, v))

    # The PLACEHOLDER controller: control at 0 (bit 0 on, bit 16 selected), divider at 4, data at 8, status at 12 (bit 0 busy, bit 1
    # a byte came in, bit 2 room).  One byte takes 16 * (divider + 1) cycles; BL1 has to take each before it sends the next.
    # 가상 컨트롤러다. 오프셋 0은 제어(비트 0은 켜기, 비트 16은 선택됨), 4는 분주기, 8은 데이터, 12는 상태(비트 0은 사용 중, 비트
    # 1은 한 바이트 수신, 비트 2는 여유 있음)다. 한 바이트에 16 * (분주값 + 1)사이클이 걸린다. BL1은 각 바이트를 읽은 뒤 다음
    # 바이트를 보내야 한다.
    ON, SELECTED = 1, 0x10001

    def read(self, off, size):
        if size != 4 or off not in (8, 12):
            raise SimError(self.m.report(f'SPI: {size}-byte read at offset {off:#x}'))
        busy = self.m.cycles < self.ready_at
        if off == 12:
            return 4 | busy | (not busy and self.received is not None) << 1
        if busy or self.received is None:
            raise SimError(self.m.report('SPI: data read before the byte was exchanged, or twice'))
        byte, self.received = self.received, None
        return byte

    def write(self, off, size, value):
        if size != 4 or off not in (0, 4, 8) or off == 0 and value not in (0, self.ON, self.SELECTED) or off == 4 and value > 0xFFFF:
            raise SimError(self.m.report(f'SPI: {size}-byte write of {value:#x} at offset {off:#x}'))
        if self.m.cycles < self.ready_at or self.received is not None:
            raise SimError(self.m.report(f'SPI: write at offset {off:#x} before the last byte was exchanged and taken'))
        if off == 0:
            if value and self.divider is None:
                raise SimError(self.m.report('SPI: controller on without a divider'))
            if value != self.SELECTED and self.control == self.SELECTED:
                self.deselect()
            self.control, self.sent = value, bytearray()
        elif off == 4:
            if self.control:
                raise SimError(self.m.report('SPI: divider written while the controller is on'))
            self.divider = value
        else:
            if self.control != self.SELECTED:
                raise SimError(self.m.report('SPI: byte sent without chip select'))
            self.ready_at = self.m.cycles + 16 * (self.divider + 1)
            self.received = self.exchange(value) if self.present else 0xFF

    def exchange(self, value):
        if self.asleep and self.sent[:1] != b'\xab' and value != 0xAB:
            return 0xFF
        self.sent.append(value)
        n, op, busy = len(self.sent), self.sent[0], self.m.cycles < self.busy_until
        if op not in (0x02, 0x03, 0x05, 0x06, 0x66, 0x99, 0xAB):
            raise SimError(self.m.report(f'NOR: opcode {op:#04x} is not one BL1 may send'))
        if op == 5 and n > 1:
            return self.enabled << 1 | busy
        if busy and op != 5:
            raise SimError(self.m.report(f'NOR: opcode {op:#04x} while the device is busy'))
        if op == 3 and n > 4:
            addr = int.from_bytes(self.sent[1:4], 'big') + n - 5
            if n == 5:
                self.log.append(('read', addr))
            return self.mem[addr]
        return 0xFF

    def deselect(self):
        sent, self.sent = bytes(self.sent), bytearray()
        op = sent[0] if sent else None
        if op == 0xAB:
            self.asleep = False
        elif op == 0x06:
            self.enabled = True
        elif op == 0x99:
            if not self.unlocked:
                raise SimError('NOR: 0x99 without 0x66 before it')
            self.busy_until, self.enabled = self.m.cycles + NOR_RESET, False
            self.log.append(('reset',))
        elif op == 0x02:
            self.program(int.from_bytes(sent[1:4], 'big'), sent[4:])
        self.unlocked = op == 0x66

    def program(self, addr, data):
        state = [512 * SLOT_BLOCK[s] + 512 for s in (3, 4)]
        if not self.enabled or len(data) != 4 or not any(s + 32 <= addr <= s + 80 for s in state) or addr // 16 in self.units:
            raise SimError(f'NOR: program of {len(data)} bytes at {addr:#x}: not enabled, no tried word, or a used unit')
        self.units.add(addr // 16)
        for i, byte in enumerate(data):
            self.mem[addr + i] &= byte
        self.log.append(('program', addr, data))
        self.enabled, self.busy_until = False, self.m.cycles + NOR_PROGRAM


class Uart:
    """The PLACEHOLDER UART (data at 0, status at 4, control at 8, divider at 12) with the sender of the recovery stream
    behind it (contract 3.3): it waits for each '?' and then sends the next 512 bytes of the image file without a pause.
    The transmitter takes one byte beside the one it is sending.  The receiver holds one byte; a byte that comes before the last one was read ends the run.  An 'E' makes the sender
    begin again, with the next of its files if there is one.  No files: nobody sends.

    sent holds the bytes BL1 sent, times the cycle at which each was written."""
    STATUS = {0x04}

    def __init__(self, machine, base, divider, files=()):
        self.m, self.divider, self.files = machine, divider, list(files)
        self.byte = 10 * divider                                # cycles of a byte: start bit, 8 data bits, stop bit
                                                                # 한 바이트의 사이클 수는 시작 비트, 데이터 8비트, 정지 비트를
                                                                # 포함한다.
        self.set_up, self.right, self.free_at, self.place = {}, {8: 0x301, 12: divider}, 0, 0
        self.block, self.first_at, self.taken = b'', 0, 0       # what is on its way, when its first byte is there
                                                                # 전송 중인 내용과 첫 바이트가 도착할 때
        self.sent, self.times = bytearray(), []
        machine.map_mmio(base, 0x100, lambda a, s: self.read(a - base, s), lambda a, s, v: self.write(a - base, s, v))

    def room(self):
        return self.m.cycles + self.byte >= self.free_at

    def quiet(self):
        """Nothing will change here until BL1 sends something."""
        return self.taken == len(self.block) and self.m.cycles >= self.free_at

    def waiting(self):
        """Bytes in the receiver: 0 or 1."""
        arrived = min(len(self.block), max(0, (self.m.cycles - self.first_at) // self.byte + 1)) if self.block else 0
        if arrived - self.taken > 1:
            raise SimError(self.m.report(f'UART: byte {self.taken} of a block was overwritten by the next one'))
        return arrived - self.taken

    def read(self, off, size):
        if size != 4 or off not in (0, 4) or self.set_up != self.right:
            raise SimError(self.m.report(f'UART: {size}-byte read at offset {off:#x}, or before the set-up'))
        if off == 4:
            return self.waiting() | self.room() << 1 | (self.m.cycles >= self.free_at) << 2
        if not self.waiting():
            raise SimError(self.m.report('UART: data read without a byte'))
        self.taken += 1
        return self.block[self.taken - 1]

    def write(self, off, size, value):
        if size == 4 and off in (8, 12) and self.m.cycles >= self.free_at and (off == 12 or 12 in self.set_up):
            self.set_up[off] = value
            return
        if size != 4 or off != 0 or self.set_up != self.right or not self.room():
            raise SimError(self.m.report(f'UART: {size}-byte write at offset {off:#x} without set-up or room, or while it sends'))
        self.free_at = max(self.m.cycles, self.free_at) + self.byte
        reject_code = self.sent[-1:] == b'E'
        self.sent.append(value)
        self.times.append(self.m.cycles)
        if reject_code:
            self.files, self.place = self.files[1:] or self.files, 0
        elif value == ord('?'):
            if self.taken != len(self.block):
                raise SimError(self.m.report("UART: '?' before the last block was read"))
            data = self.files[0] if self.files else b''
            self.block, self.taken = data[self.place:self.place + 512], 0
            self.place += 512
            self.first_at = self.free_at + 2 * self.byte
        elif value == ord('E'):
            self.block, self.taken = b'', 0
        elif value != ord('K'):
            raise SimError(self.m.report(f'UART: BL1 has no reason to send {value:#04x}'))


class Clock:
    """The PLACEHOLDER clock controller: control at 0 (bit 0 PLL on, bit 1 the CPU runs from it), status at 4 (bit 0 locked).
    control keeps the last value.  The CPU keeps its speed: the simulator counts cycles, not time."""
    STATUS = {0x04}
    LOCK = 2000                                                 # cycles
                                                                # 사이클 수

    def __init__(self, machine, base):
        self.m, self.control, self.locked_at = machine, 0, None
        machine.map_mmio(base, 0x100, lambda a, s: self.read(a - base, s), lambda a, s, v: self.write(a - base, s, v))

    def locked(self):
        return self.locked_at is not None and self.m.cycles >= self.locked_at

    def read(self, off, size):
        if (off, size) != (4, 4):
            raise SimError(self.m.report(f'clock controller: {size}-byte read at offset {off:#x}'))
        return int(self.locked())

    def write(self, off, size, value):
        if (off, size) != (0, 4) or value > 3 or value & 2 and not self.locked():
            raise SimError(self.m.report(f'clock controller: {value:#x} written to {off:#x}, or a PLL used before it locked'))
        if not value & 1:
            self.locked_at = None
        elif not self.control & 1:
            self.locked_at = self.m.cycles + self.LOCK
        self.control = value
