"""Stands in for the ROM in the simulator tests: puts bl1.bin where a ROM loads it, writes an information block, and enters
BL1 with the registers of the boot contract (sections 5 and 7).  It reads no storage and chooses nothing: it is no boot
loader.  It also builds firmware images and puts them into the slots of the device models.

Every start is also reduced to one number, the hash of its bus accesses: two builds of BL1 with the same hashes did the same
to the hardware, in the same order, however different their code is.
"""
import hashlib
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'scripts'))
from bl1img import Elf                                                          # noqa: E402
from kwemu import Fault, Machine                                                # noqa: E402

from devices import SLOT_BLOCK, Clock, DwMshc, EmmcCard, NorFlash, Sdhci, Uart  # noqa: E402

K_CONFIRM, K_TRIAL, K_TRIED = 0x4B4F4B4F, 0x4C495254, 0x44495254                # contract 2.5
    # 규약 2.5
JUMP_MAGIC, REQ_MAGIC = 0x4342574B, 0x3151524B
INFO = struct.Struct('<2I12B2I')                                                # contract 5.2 without its CRC
    # 규약 5.2에서 CRC를 제외한 부분
INFO_FIELDS = ('version', 'rom', 'medium', 'reset', 'cores', 'flags', 'bl1_slot', 'bl1_how', 'fw_slot', 'fw_how',
               'reject1', 'reject2', 'reject3', 'reject4', 'bl1_version', 'clk_hz')
EMMC_BOOT, EMMC_USER, NOR = 1, 2, 3
CUT = 'cut-by-the-clock'                 # in place of a hash
                                         # 해시 대신 사용한다.
FILL = 0xA5                             # RAM after power-on: BL1 must not take it for zeros
                                        # 전원을 켠 직후의 RAM이다. BL1은 모두 0이라고 가정하면 안 된다.

# Vector table of the ROM: every exception goes to the relay behind it, which hands it to the table that the word at the
# start of data RAM names (contract 5.5).  A word of 0 would be the ROM's own business: the relay then stays at "beq .".
# On a chip with a vector base register the ROM has its table elsewhere, so that BL1 cannot confuse "put back" with 0.
# ROM의 벡터 테이블이다. 모든 예외는 표 바로 뒤의 중계 코드로 가며 이 코드가 데이터 RAM 맨 앞의 워드가 지정한 표로 넘긴다(규약
# 5.5). 워드가 0이면 ROM이 직접 처리할 일이므로 중계 코드는 "beq ."에 머문다. 벡터 기준 주소 레지스터가 있는 칩에서는 ROM의 표를
# 다른 위치에 두어 BL1이 복원을 0으로 설정하는 것과 혼동하지 않게 한다.
RELAY_AT, VTOR_TABLE = 0xC0, 0x200
RELAY = (0xF3EF, 0x8005,                # mrs  r0, ipsr
                                        # mrs r0, ipsr 명령
         0x0080,                        # lsls r0, r0, #2
                                        # lsls r0, r0, #2 명령
         0x4903,                        # ldr  r1, =start of data RAM
                                        # ldr r1, =데이터 RAM 시작 주소
         0x6809,                        # ldr  r1, [r1]
                                        # ldr r1, [r1] 명령
         0x2900,                        # cmp  r1, #0
                                        # cmp r1, #0 명령
         0xD0FE,                        # beq  .
                                        # beq . 명령
         0x5809,                        # ldr  r1, [r1, r0]
                                        # ldr r1, [r1, r0] 명령
         0x4708,                        # bx   r1
                                        # bx r1 명령
         0xBF00)                        # nop, so that the literal is aligned
                                        # 리터럴을 정렬하기 위한 nop


class WatchedMachine(Machine):
    """A Machine that tells the start it belongs to about the system registers; their addresses are fixed in the CPU."""

    def __init__(self, vtor, note):
        self.note = note
        super().__init__(vtor)

    def _scs_read(self, addr, size):
        value = super()._scs_read(addr, size)
        self.note('r', addr, size, value)
        return value

    def _scs_write(self, addr, size, value):
        self.note('w', addr, size, value)
        super()._scs_write(addr, size, value)


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF


def rnd(n):
    return n + 511 & ~511


class Build:
    """What one build of BL1 produced: numbers of chip and board, code, symbols."""

    def __init__(self, folder, config):
        with open(config) as f:
            for line in f:
                if line.startswith('@'):
                    name, value = line[1:].split(None, 1)
                    setattr(self, name, self.number(value))
        self.host = 'dw' if self.dw_mshc else 'sdhci'
        with open(os.path.join(folder, 'bl1.elf'), 'rb') as f:
            elf = Elf(f.read())
        self.symbols = {name: value for name, value, _ in elf.symbols if name and name[0] != '$' and value >= self.code_base}
        with open(os.path.join(folder, 'bl1.bin'), 'rb') as f:
            self.bin = f.read()
        self.stack_top = self.symbols['__stack_top']
        self.media = ([self.emmc] if self.emmc else []) + ([NOR] if self.nor else [])

    @staticmethod
    def number(text):
        """A constant expression of a header: numbers with or without suffix, + - * and parentheses."""
        words = text.replace('(', ' ( ').replace(')', ' ) ').split()
        return eval(' '.join(w.rstrip('uUlL') if w[0].isdigit() else w for w in words), {'__builtins__': {}})


def firmware(build, version, state='', size=3000, board=None, min_bl1=0):
    """A firmware image as a file for a slot.  state: '', 'confirmed' or 'trial'.  Its vector table lies 0x40 behind the load
    address; its first instructions put 0x5A into r2 and then loop."""
    load = build.code_base
    entry, first = load + 0x40, load + 0x80
    payload = bytearray(i * 7 & 0xFF for i in range(size))
    struct.pack_into('<2I', payload, 0x40, build.data_base + 0x4000, first | 1)
    struct.pack_into('<2H', payload, 0x80, 0x225A, 0xE7FE)      # movs r2, #0x5A; b .
                                                                # movs r2, #0x5A 뒤에 b . 실행
    head = struct.pack('<I4B2H6I2H2I', 0x474D494B, 1, 2, build.cpu, 1, 0, 0, size, load, entry, version, 0, min_bl1, 0, 0,
                       version, crc32(payload))
    head += struct.pack('<2H', build.chip, build.board if board is None else board)
    head = head.ljust(124, b'\0')
    crc = crc32(head)
    record = bytearray(b'\xff' * 512)
    if state == 'confirmed':
        struct.pack_into('<I', record, 0, crc ^ K_CONFIRM)
    elif state == 'trial':
        struct.pack_into('<I', record, 16, crc ^ K_TRIAL)
    return (head + struct.pack('<I', crc)).ljust(512, b'\xff') + record + b'\xff' * 3072 + \
        bytes(payload).ljust(rnd(size), b'\0')


class Storage:
    """The devices of a board with the content of the slots."""

    def __init__(self, medium, present=True):
        self.medium = medium
        self.card = EmmcCard(present and medium != NOR)
        self.flash = NorFlash(present and medium == NOR)

    def place(self, slot, block):
        """Where a block of a slot lies (contract section 3): (area, lba) on eMMC, an address on NOR."""
        if self.medium == EMMC_BOOT:
            return 2 - slot % 2, (128 if slot > 2 else 0) + block
        if self.medium == EMMC_USER:
            return 0, 2048 + SLOT_BLOCK[slot] + block
        return 512 * (SLOT_BLOCK[slot] + block)

    def put(self, slot, image):
        if self.medium == NOR:
            self.flash.load(self.place(slot, 0), image)
        else:
            self.card.load(*self.place(slot, 0), image)

    def block(self, slot, block):
        where = self.place(slot, block)
        if self.medium == NOR:
            return bytes(self.flash.mem[where:where + 512])
        return self.card.blocks.get(where, bytes(512))

    def history(self):
        """The reads and writes since the last call: ('read' or 'write', slot, block).  On the NOR the read behind that of a header is
        ('probe', slot, 0) when it goes 0x80000 further: does a flash that is smaller than the slots show the header again?"""
        places = {self.place(slot, block): (slot, block) for slot in (3, 4) for block in range(896)}
        log, out = self.flash.log if self.medium == NOR else self.card.log, []
        for entry in log:
            if entry[0] == 'program':
                out.append(('write',) + places[entry[1] & ~511])
            elif entry[0] == 'read' and self.medium == NOR and out and out[-1][0] == 'read' and out[-1][2] == 0 and \
                    entry[1] == self.place(out[-1][1], 0) ^ 0x80000:
                out.append(('probe', out[-1][1], 0))
            elif entry[0] in ('read', 'write'):
                out.append((entry[0],) + places[entry[1] if self.medium == NOR else entry[1:3]])
        self.commands = [entry[1:] for entry in self.card.log if entry[0] == 'cmd']
        self.resets = sum(entry == ('reset',) for entry in log)
        log.clear()
        return out


def skip_turns(m, build):
    """If the CPU is inside a loop that only counts one register down to 0, goes on to its last few turns.  Right only while
    no device changes by itself.  Returns the reason if the run ended here, else None."""
    head, turns = m.regs[15], []
    for _ in range(3):
        turns.append((m.cycles, m.regs[:], m.flags[:], m.peek(build.data_base, build.data_size)))
        reason = m.run(500, until=head)
        if reason != 'until':
            return None if reason == 'max_cycles' else reason
    (c0, r0, *rest0), (c1, r1, *rest1), (c2, r2, *rest2) = turns
    changed = [i for i in range(16) if r1[i] != r2[i]]
    if len(changed) == 1 and rest0 == rest1 == rest2 and c2 - c1 == c1 - c0:
        i, = changed
        if r0[i] - r1[i] == r1[i] - r2[i] == 1 and r0[:i] + r0[i + 1:] == r2[:i] + r2[i + 1:] and m.regs[i] > 10:
            m.cycles += (m.regs[i] - 10) * (c2 - c1)
            m.regs[i] = 10
    return None


class Start:
    """One start of BL1: the hand-over of the ROM, then run()."""

    def __init__(self, build, storage, how=1, slot=1, request=(0, 0, 0), fault_at=None, rom=1, version=1, medium=None,
                 files=(), magic=JUMP_MAGIC, word0=0):
        """how, slot: how and from where the "ROM" started this BL1.  request: the three words at 36.  fault_at: number of
        the device read that ends in a bus error.  version, medium: of the information block; the medium is that of the
        storage unless given.  files: what the sender of the recovery stream has.  magic: in r1.
        word0: what the first word of data RAM holds."""
        self.build, self.storage, self.files = build, storage, files
        self.fault_at, self.reads = fault_at, 0
        self.status, self.data_reads = set(), []        # addresses of status registers; numbers of the reads of others
                                                        # 상태 레지스터의 주소와 나머지 레지스터의 읽기 횟수
        self.accesses = hashlib.sha256()
        d, top = build.data_base, build.data_base + build.data_size
        self.rom_vtor = None if build.vector_relay else VTOR_TABLE
        m = self.m = WatchedMachine(self.rom_vtor, self.note)
        table = struct.pack('<48I', top, *[RELAY_AT | 1] * 47)
        relay = struct.pack('<%dH' % len(RELAY), *RELAY) + struct.pack('<I', d)
        m.map_rom(0, bytes(0x400))
        m.poke(0, b'\xff' * 0x400)
        m.poke(self.rom_vtor or 0, table)
        m.poke(RELAY_AT, relay)
        m.map_ram(build.code_base, build.code_size, FILL)
        m.map_ram(d, build.data_size, FILL)
        m.symbols = dict(build.symbols, rom_relay=RELAY_AT)
        self.map_devices()
        m.poke(build.bl1_base, build.bin)
        self.info = dict(zip(INFO_FIELDS, (version, build.chip << 16 | rom, medium or storage.medium, 1, 2, 0, slot, how,
                                           0, 0, 1, 2, 0, 0, build.version, build.clock_hz)))
        info = INFO.pack(*self.info.values())
        m.poke(d, struct.pack('<I', word0) + info + struct.pack('<I', crc32(info)) + struct.pack('<3I', *request))
        self.before = m.peek(d, build.data_size), m.peek(build.code_base, build.code_size)
        m.start(m.word(build.bl1_base), m.word(build.bl1_base + 4), r0=d, r1=magic)

    def note(self, kind, addr, size, value):
        """An access outside ROM and RAM, for the hash."""
        self.accesses.update(b'%s %x %x %x\n' % (kind.encode(), addr, size, value))

    def map_devices(self):
        b, m, plain = self.build, self.m, self.m.map_mmio

        def map_mmio(base, size, read, write):
            def counted(addr, width):
                self.reads += 1
                if self.reads == self.fault_at:
                    raise Fault('injected')
                value = int(read(addr, width))
                if addr not in self.status:
                    self.data_reads.append(self.reads)
                    self.note('r', addr, width, value)
                return value

            def noted(addr, width, value):
                self.note('w', addr, width, value)
                write(addr, width, value)
            plain(base, size, counted, noted)
        m.map_mmio = map_mmio
        if b.emmc:
            self.storage.card.power_on()
            if b.host == 'dw':
                DwMshc(m, b.emmc_base, self.storage.card, b.clock_hz, b.emmc_fifo)
            else:
                Sdhci(m, b.emmc_base, self.storage.card, b.clock_hz)
        if b.nor:
            self.storage.flash.attach(m, b.spi_base)
        self.uart = Uart(m, b.uart_base, b.uart_div, self.files) if b.stream else None
        self.clock = Clock(m, b.clk_base) if b.pll_hz else None
        for base, model in ((b.emmc_base, DwMshc if b.host == 'dw' else Sdhci), (b.spi_base, NorFlash), (b.uart_base, Uart),
                            (b.clk_base, Clock)):
            self.status |= {base + off for off in model.STATUS}

    def run(self, max_cycles=40_000_000):
        """'until' = the CPU stands at the first instruction of the firmware, else as Machine.run().  With a stream BL1 waits
        for seconds; what is left of a millisecond in which nobody sends is not simulated turn by turn."""
        first = self.build.code_base + 0x80
        if not self.uart:
            return self.m.run(max_cycles, until=first)
        end, reason = self.m.cycles + max_cycles, 'max_cycles'
        while reason == 'max_cycles' and self.m.cycles < end:
            reason = self.m.run(min(2000, end - self.m.cycles), until=first)
            if self.m.regs[15] == first:                    # also when a piece of 2000 cycles ends right there
                                                            # 2000사이클 구간이 바로 그 지점에서 끝나는 경우도 포함한다.
                return 'until'
            if reason == 'max_cycles' and self.uart.quiet() and self.m.where(self.m.regs[15]).startswith('xuart_getc'):
                reason = skip_turns(self.m, self.build) or reason
        return reason

    def bus(self, result):
        """The hash of the accesses.  A run that a limit of cycles ended has none: where it stood then depends on the speed."""
        return CUT if result == 'max_cycles' else self.accesses.hexdigest()

    def after(self):
        """The information block as a dictionary; crc_ok says whether its CRC fits."""
        raw = self.m.peek(self.build.data_base + 4, 32)
        info = dict(zip(INFO_FIELDS, INFO.unpack(raw[:28])))
        info['crc_ok'] = crc32(raw[:28]) == int.from_bytes(raw[28:], 'little')
        return info

    def request(self):
        return struct.unpack('<3I', self.m.peek(self.build.data_base + 36, 12))

    def stack(self):
        return self.build.stack_top - self.m.sp_min
