#!/usr/bin/env python3
"""The I2C target role as machine code: firmware tests/target/i2c on scripts/kwemu, the C model of the placeholder controller
(tests/models/xi2c_model.c, kwsim.py) as the hardware, and this program as the other controller of the bus.

  run_i2c.py STUB FIRMWARE [--out DIR] [--exchanges N] [--schedule S] [--table]

Runs the examples of samples/i2c_target, then N random frames whose PARA and DATA have 0 to n bytes, against a copy of what was
sent; counts the cycles of the interrupt handler in between and compares them with LIMITS. Exit status: 0 good, 1 bad, 77 no
compiler for the model."""
import argparse
import ctypes
import os
import random
import re
import shutil
import subprocess
import sys

from kwrun import EmuError, Board, Image, verdict
from kwsim import KwSim

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
START, WRITE, READ, STOP = 1, 2, 3, 4                       # enum xi2c_model_ext
                                                            # enum xi2c_model_ext 열거형
ENTRY = 12                                                  # cycles from the interrupt to the first instruction, Cortex-M3
                                                            # Cortex-M3에서 인터럽트부터 첫 명령까지 걸리는 사이클 수
# Most cycles of the handler of the driver, first instruction to return, and of the whole interrupt: what was measured with
# GCC 13.3, + 5 %; with another compiler they are printed, not tested. (kind of the CPU, cores of the image): {path: cycles}.
# Paths with a call into the kernel, and those of two cores, whose locks are most of the time, are printed only.
# 드라이버 핸들러(첫 명령부터 반환까지)와 전체 인터럽트의 최대 사이클 수다. GCC 13.3에서 측정한 값에 5%를 더했다. 다른
# 컴파일러에서는 출력만 한다. (CPU 종류, 이미지의 코어 수)마다 {경로: 사이클 수}를 둔다. 커널을 호출하는 경로와 잠금에 대부분의
# 시간을 쓰는 듀얼 코어 경로도 출력만 한다.
CM3 = 0x03                                                  # KW_CPU_KIND_CM3
                                                            # KW_CPU_KIND_CM3 종류
LIMITS = {
    (CM3, 1): {
        'address, write': 358, 'last SUB byte, one unit, function gives the room': 807, 'byte stored inside a block': 103,
        'byte stored inside a block, whole interrupt': 159, 'repeated START and address, read, a function': 806,
        'byte sent inside a block': 107, 'byte sent inside a block, whole interrupt': 163,
        'address, write, a unit without SUB passes': 746, 'SUB byte, first of 3 units, a register': 718,
        'repeated START and address, read of a register': 855, 'SUB byte, third of 3 units': 963, 'byte with a function': 477,
        'byte with a function, whole interrupt': 532, 'emergency: entry to its function': 393, 'read alone, a function': 878,
        'byte sent by a function': 395, 'byte sent by a function, whole interrupt': 450,
        'byte with a call of a raw handler': 236, 'byte with a call of a raw handler, whole interrupt': 292},
}


def model(out):
    """The shared library with the model, or None without a compiler."""
    cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not cc:
        return None
    os.makedirs(out, exist_ok=True)
    library = os.path.join(out, f'libxi2c-{os.getpid()}.so')
    sources = [os.path.join(ROOT, 'tests', 'models', f) for f in ('xi2c_model.c', 'kw_regfile.c')]
    include = ['-I' + os.path.join(ROOT, *d.split('/')) for d in ('include', 'arch/sim', 'tests/models')]
    subprocess.run([cc, '-shared', '-fPIC', '-O1', '-std=c11', '-DKW_CPU_KIND=KW_CPU_KIND_HOST', '-DKW_CFG_SIM_BUS=1',
                    '-DKW_CFG_NUM_CORES=1', *include, *sources, '-o', library], check=True, timeout=120)
    return library


def known_compiler(cc):
    r = subprocess.run([cc, '-dumpfullversion'], capture_output=True, text=True, timeout=60)
    return r.stdout.startswith('13.3')


class Levels(KwSim):
    """An interrupt line whose level has fallen is not pending any more."""

    def _sync_irqs(self):
        for line, level in self.levels.items():
            if not level:
                self.machine.cores[0].clear_pending(line)
        super()._sync_irqs()


class Bus:
    def __init__(self, stub, image, library, schedule):
        self.m = Board(stub, image, schedule=schedule)
        with open(os.path.join(os.path.dirname(image.path), 'gen', 'devicetree_generated.h'), encoding='utf-8') as f:
            facts = {n: int(v, 0) for n, v in re.findall(r'^#define KW_DT_I2C0_(\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
        with open(os.path.join(os.path.dirname(image.path), 'kw_autoconf.h'), encoding='utf-8') as f:
            self.cpu = int(re.search(r'^#define KW_CPU_KIND (0x[0-9A-Fa-f]+)', f.read(), re.M)[1], 0)
        self.m.map_ram(0x40010000, 0x20)                    # the clock controller
                                                            # 클록 컨트롤러
        self.sim = Levels(self.m, library, cycles_per_us=6)
        self.model = self.sim.attach('xi2c', facts['REG_BASE'], facts['REG_SIZE'], irqs=[facts['IRQ']], params=[6_000_000])
        self.lib = self.sim.lib
        self.result = ctypes.c_int()
        self.isr, self.entry, self.runs = self.m.fw.symbol('xi2c_isr') & ~1, None, []
        self.marks = {}                                     # address: name, for the first time it is reached in a run
                                                            # 한 번 실행할 때 각 주소에 처음 도달하면 쓸 이름
        self.exception, self.begin, self.whole = 16 + facts['IRQ'], None, []
        self.m.trace = self.trace
        self.until(lambda: self.m.var('ready') == 1, 'the start of the firmware')

    # Cycles on core 0. runs: of the handler of the driver, from its first instruction to its return, with {mark: cycles from
    # the first instruction}. whole: of the exception, from the interrupt to the next instruction of the thread.
    # 코어 0의 사이클 수다. runs는 드라이버 핸들러의 첫 명령부터 반환까지이며 {표시: 첫 명령 이후 사이클 수}도 기록한다. whole은
    # 인터럽트 발생부터 스레드의 다음 명령까지 예외 전체를 잰다.
    def trace(self, index, pc, text):
        if index:
            return
        core = self.m.cores[0]
        if self.begin is None:
            if core.ipsr == self.exception:
                self.begin = core.cycles
        elif core.ipsr != self.exception:
            self.whole.append(core.cycles - self.begin + ENTRY)
            self.begin = None
        if self.entry is None:
            if pc == self.isr and core.ipsr:
                self.entry, self.back, self.seen = core.cycles, core.lr & ~1, {}
        elif pc == self.back:
            self.runs.append((core.cycles - self.entry, self.seen))
            self.entry = None
        elif pc in self.marks:
            self.seen.setdefault(self.marks[pc], core.cycles - self.entry)

    def step(self, n=24):
        why = self.sim.run(n, n)
        if why != 'max_steps':
            raise EmuError(f'the firmware has ended: {why}, exit code {self.m.exit_code}')

    def steps(self, n):
        for _ in range(n // 200):
            self.step(200)

    def until(self, condition, what, limit=4000):
        for _ in range(limit):
            if condition():
                return
            self.step(200)
        raise EmuError(f'waited in vain for {what}')

    def command(self, what, arg=0):
        """One command of the other controller, until the driver has served it. Returns its result."""
        self.runs, self.whole = [], []
        self.lib.xi2c_model_ext_begin(self.model, what, arg)
        for _ in range(40_000):
            self.step()
            if self.lib.xi2c_model_ext_done(self.model, ctypes.byref(self.result)):
                break
        else:
            raise EmuError(f'command {what} of the other controller never ends')
        while any(self.sim.levels.values()) or self.entry is not None or self.begin is not None:
            self.step()
        return self.result.value

    def start(self, addr, read=0):
        return self.command(START, addr << 1 | read)

    def put(self, addr, data):
        """Returns the number of bytes that were acknowledged."""
        n = 0
        if self.start(addr):
            for b in data:
                if not self.command(WRITE, b):
                    break
                n += 1
        self.command(STOP)
        return n

    def get(self, addr, sub, n):
        """Sub-address, repeated START, n bytes. None: refused."""
        if not self.start(addr) or not all(self.command(WRITE, b) for b in sub) or not self.start(addr, 1):
            self.command(STOP)
            return None
        data = bytes(self.command(READ, i != n - 1) for i in range(n))
        self.command(STOP)
        return data

    def ram(self, name, n, offset=0):
        return self.m.read_bytes(self.m.fw.symbol(name) + offset, n)

    def seen_count(self, name):
        return self.m.var('seen', SEEN.index(name))

    def want(self, n):
        self.m.set_var('want', n)
        self.until(lambda: self.m.var('have') == n, f'set {n}')


SEEN = ('limits', 'ctrl', 'commands', 'command_sum', 'vendor', 'vendor_op', 'vendor_block', 'pages', 'images', 'buffers', 'work',
        'jobs', 'job_sum', 'emergencies', 'measured', 'late', 'bytes', 'frames', 'lost')


class Failed(Exception):
    pass


def check(ok, what):
    if not ok:
        raise Failed(what)


def frame(command, data=b''):
    body = bytes([command, len(data), *data])
    return body + bytes([-sum(body) & 0xFF])


def pec(data, crc=0):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc << 1 ^ 0x107 if crc & 0x80 else crc << 1) & 0xFF
    return crc


def alone(bus, addr, n):
    """A read without a write part. None: refused."""
    if not bus.start(addr, 1):
        bus.command(STOP)
        return None
    data = bytes(bus.command(READ, i != n - 1) for i in range(n))
    bus.command(STOP)
    return data


def examples(bus):
    """The commands of the device, the buffer and the control frames, as in tests/drivers/i2c/test_i2c_examples.c."""
    seen = bus.seen_count
    bus.want(1)
    check(bus.get(0x48, [0], 2) == b'KW', 'identity')
    check(bus.put(0x48, [2, 0x34, 0x12]) == 3 and bus.ram('dev_limit', 2) == b'\x34\x12', 'limit')
    bus.until(lambda: seen('limits') == 1, 'the semaphore of the limit')
    check(bus.put(0x48, [2, 0x34, 0x12, 0x99]) == 3, 'one byte too many')
    check(bus.put(0x48, [0x20, 0x5A]) == 2 and bus.ram('dev_ctrl', 1) == b'\x5A', 'control byte')
    bus.until(lambda: seen('ctrl') == 1, 'the notified thread')
    check(bus.put(0x48, [0x12, 1, 2, 3]) == 4 and bus.get(0x48, [0x11], 4) == b'\x00\x01\x02\x03', 'calibration')
    check(bus.put(0x48, [0, 1]) == 1 and bus.put(0x48, [0x77]) == 0, 'refusals')
    check(bus.put(0x48, [0x30, 5, 0xA1, 0xA2, 1, 2, 3]) == 7, 'command with LEN and PARA')
    bus.until(lambda: seen('commands') == 1, 'the thread of the command')
    check(seen('command_sum') == 0xA1 + 0xA2 + 6 and bus.put(0x48, [0x30, 1, 0xA1]) == 1, 'PARA and DATA of the command')

    check(bus.put(0x48, [0x5A, 0xC0, 0xDE, 0x12, 0x34]) == 5 and bus.ram('dev_unlocked', 1) == b'\1', 'the right key')
    check(bus.put(0x48, [0x5A, 0xC0, 0xDF, 0x12, 0x34]) == 2 and bus.ram('dev_unlocked', 1) == b'\0', 'a wrong byte of the key')
    body = bytes([0x40, 0x82, 0x11, 0x22, 0, 3, 7, 8, 9])
    check(bus.put(0x48, body + bytes([pec(b'\x90' + body)])) == 10 and seen('vendor_block') == 3, 'vendor: two arguments, a block')
    check(bus.put(0x48, body + bytes([pec(b'\x90' + body) ^ 1])) == 9 and seen('vendor') == 1, 'vendor: wrong CRC')
    check(bus.put(0x48, [0x40, 0, pec(b'\x90\x40\x00')]) == 3 and seen('vendor') == 2, 'vendor: nothing but the opcode')

    image = bytes((i * 7 + 3) & 0xFF for i in range(45))
    check(bus.put(0x48, [0xD0, len(image), 0, 0, 0]) == 5, 'download: begin')
    check(bus.put(0x48, bytes([0xD1, 0]) + image[:20]) == 22 and bus.put(0x48, bytes([0xD1, 1]) + image[20:]) == 27, 'download')
    check(bus.put(0x48, [0xD2]) == 1 and seen('images') == 1, 'download: end')
    bus.until(lambda: seen('pages') == 3, 'the last page')
    check(bus.ram('dl_image', len(image)) == image, 'the image')
    check(bus.put(0x48, [0xD0, 1, 0, 0, 0]) == 5 and bus.put(0x48, [0xD1, 5, 0]) == 1, 'download: a wrong number')

    data = bytes((5 * i + 1) & 0xFF for i in range(62))
    check(bus.put(0x50, b'\x0F\x80' + data) == 64 and bus.ram('buffer_mem', 62, 0xF80) == data, 'buffer: write')
    check(bus.get(0x50, [0x0F, 0x82], 3) == data[2:5], 'buffer: read')
    bus.until(lambda: seen('buffers') >= 1, 'buffer: the notified thread')
    check(seen('buffers') == 1, 'buffer: one event for a write')

    check(bus.put(0x60, frame(0x10, b'\x2C\x01')) == 5 and bus.ram('control_speed', 2) == b'\x2C\x01', 'control: run')
    bus.until(lambda: seen('work') > 3, 'control: the worker')
    check(bus.put(0x60, frame(0x11)) == 3, 'control: halt')
    bus.steps(20_000)
    work = seen('work')
    bus.steps(60_000)
    check(seen('work') == work, 'control: the worker is stopped')
    check(bus.put(0x60, frame(0x10, b'\x01')) == 3 and bus.put(0x60, b'\x11\x00\x00') == 2, 'control: refusals')
    check(bus.put(0x60, frame(0x12, b'\x01\x02\x03')) == 6, 'control: a job')
    bus.until(lambda: seen('jobs') == 1, 'control: the job')
    check(seen('job_sum') == 6 and bus.m.var('outputs') == 1, 'control: the sum of the job')
    check(bus.start(0x60) and bus.command(WRITE, 0xE0) and bus.m.var('outputs') == 0, 'emergency: before STOP')
    bus.command(STOP)
    check(seen('emergencies') == 1, 'emergency: once')

    check(alone(bus, 0x0C, 1) is None, 'alert: nobody has called')
    check(bus.put(0x48, [0x80, 0x31]) == 0, 'a unit for a while: not there yet')
    bus.want(2)
    bus.steps(20_000)
    check(alone(bus, 0x0C, 1) == b'\x90' and alone(bus, 0x0C, 1) is None, 'alert: who has called, once')
    check(alone(bus, 0x48, 2) == b'\xE0\xE1' and bus.get(0x48, [4], 2) == b'\xEF\xBE', 'queue, and a value of a thread')
    check(alone(bus, 0x48, 4) == b'\xE2\xE3\xE4\x00', 'queue: the rest')
    check(bus.put(0x48, [0x80, 0x31]) == 2, 'a unit for a while')
    bus.until(lambda: bus.m.var('wait_result') == 0x31, 'the waiting thread')
    check(bus.put(0x48, [0x80, 0x31]) == 0, 'a unit for a while: gone')


def answers(bus):
    seen = bus.seen_count
    for channel in range(4):
        check(bus.get(0x61, [0x40 + channel], 16) == bytes(channel << 4 | i for i in range(16)), f'meter: channel {channel}')
    check(bus.get(0x61, [0x47], 1) is None, 'meter: the time is up')
    check(bus.get(0x61, [0x42], 2) == b'\x20\x21', 'meter: the late answer goes nowhere')
    check((seen('measured'), seen('late')) == (5, 1), 'meter: counts')
    check(bus.put(0x62, b'abc') == 3 and bus.start(0x62, 1), 'stream: write')
    check(bytes(bus.command(READ, i != 2) for i in range(3)) == b'abc', 'stream: read')
    bus.command(STOP)
    check(bus.start(0x62, 1) == 0, 'stream: nothing there')
    bus.command(STOP)


def random_buffer(bus, n):
    """Bytes at random places of the buffer and the calibration against a copy; nothing may be lost, doubled or out of place."""
    rng = random.Random(1)
    buf, cal = bytearray(bus.ram('buffer_mem', 4096)), bytearray(bus.ram('dev_cal', 16))
    for i in range(n):
        kind, count = rng.randrange(4), rng.randrange(1, 9)
        at = rng.randrange(4096 - 8)
        if kind == 0:
            data = rng.randbytes(count)
            check(bus.put(0x50, bytes([at >> 8, at & 0xFF]) + data) == count + 2, f'write {i}')
            buf[at:at + count] = data
        elif kind == 1:
            check(bus.get(0x50, [at >> 8, at & 0xFF], count) == buf[at:at + count], f'read {i}')
        elif kind == 2:
            data = rng.randbytes(count)
            check(bus.put(0x48, bytes([0x10 + count]) + data) == count + 1, f'calibration {i}')
            cal[count:2 * count] = data
        else:
            check(bus.get(0x48, [0x10], 16) == cal, f'calibration read {i}')
    check(bus.ram('buffer_mem', 4096) == buf and bus.ram('dev_cal', 16) == cal, 'the memory at the end')


def random_frames(bus, n):
    """Frames with PARA of 0 to 7 and DATA of 0 to 24 bytes: byte by byte, with LEN and in pieces, and reads behind a PARA."""
    rng = random.Random(2)
    for i in range(n):
        p, d, frames = rng.randrange(8), rng.randrange(16), bus.m.var('echo_frames')
        kind = rng.randrange(3)
        if kind == 0:
            data = rng.randbytes(p + d)
            sent = bytes([d << 3 | p]) + data
        elif kind == 1:
            d = rng.randrange(25)
            data = rng.randbytes(p + d)
            sent = bytes([0x80 | p, d]) + data
        else:
            data = rng.randbytes(p)
            check(bus.get(0x51, bytes([d << 3 | p]) + data, p + 1) == data + b'\xFF', f'frame {i}: the answer')
            check(bus.m.var('echo_frames') == frames + 1, f'frame {i}: one STOP')
            continue
        check(bus.put(0x51, sent) == len(sent), f'frame {i}: {len(sent)} bytes acknowledged')
        check((bus.m.var('echo_frames'), bus.m.var('echo_len'), bus.m.var('echo_bytes')) == (frames + 1, p + d, d), f'frame {i}')
        check(bus.ram('echo_mem', p + d) == data, f'frame {i}: its bytes')


def cycles(bus, second, table):
    """Adds {what: cycles of the handler of the driver}, the shorter one if it is there. second: set 3 is served."""
    mark = {bus.m.fw.symbol(name) & ~1: name for name in ('emergency_fn',) if bus.m.fw.symbol(name)}

    def note(name):
        """The first run of the handler since the command; the shortest one if it is noted again: a tick may have come."""
        if not bus.runs or not bus.whole:
            raise EmuError(f'{name}: the handler has not run')
        for key, n in ((name, bus.runs[0][0]), (name + ', whole interrupt', bus.whole[0])):
            if n < table.get(key, n + 1) and (key == name or name.startswith('byte ')):
                table[key] = n

    def every(name, what, data):
        for x in data:
            bus.command(what, x)
            note(name)
    bus.marks = mark
    if not second:
        bus.start(0x50)
        note('address, write')
        bus.command(WRITE, 1)
        bus.command(WRITE, 0x20)
        note('last SUB byte, one unit, function gives the room')
        every('byte stored inside a block', WRITE, range(6))
        bus.command(STOP)
        note('STOP, notification of a thread')
        bus.start(0x50)
        bus.command(WRITE, 1)
        bus.command(WRITE, 0x20)
        bus.start(0x50, 1)
        note('repeated START and address, read, a function')
        every('byte sent inside a block', READ, (1, 1, 1, 1, 1))
        bus.command(STOP)
        bus.start(0x48)
        note('address, write, a unit without SUB passes')
        bus.command(WRITE, 0x04)
        note('SUB byte, first of 3 units, a register')
        bus.start(0x48, 1)
        note('repeated START and address, read of a register')
        bus.command(READ, 0)
        bus.command(STOP)
        bus.start(0x48)
        bus.command(WRITE, 0xD2)
        note('SUB byte, third of 3 units')
        bus.command(STOP)
        bus.start(0x48)
        bus.command(WRITE, 0x5A)
        every('byte with a function', WRITE, (0xC0, 0xDE, 0x12))
        bus.command(STOP)
        bus.start(0x48)
        bus.command(WRITE, 0x02)
        bus.command(WRITE, 0x01)
        bus.command(WRITE, 0x02)
        note('last byte of a register of 2, semaphore')
        bus.command(STOP)
        bus.start(0x60)
        for b in frame(0x10, b'\x01\x02')[:-1]:
            bus.command(WRITE, b)
        bus.command(WRITE, frame(0x10, b'\x01\x02')[-1])
        note('sum byte of a frame, a thread resumed')
        bus.command(STOP)
        bus.start(0x60)
        bus.command(WRITE, 0xE0)
        name, n = 'emergency: entry to its function', bus.runs[0][1]['emergency_fn']
        table[name] = min(n, table.get(name, n))
        bus.command(STOP)
        bus.start(0x48, 1)
        note('read alone, a function')
        every('byte sent by a function', READ, (1, 1, 1))
        bus.command(READ, 0)
        bus.command(STOP)
    else:
        bus.start(0x62)
        every('byte with a call of a raw handler', WRITE, range(5))
        bus.command(STOP)
        bus.start(0x61)
        bus.command(WRITE, 0x41)
        bus.start(0x61, 1)
        note('read given to a thread, clock held')
        bus.command(READ, 0)
        bus.command(STOP)
    bus.marks = {}


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('stub')
    p.add_argument('firmware')
    p.add_argument('--out', default='.')
    p.add_argument('--exchanges', type=int, default=150)
    p.add_argument('--schedule', choices=('lockstep', 'cycles', 'random'), default='cycles')
    p.add_argument('--table', action='store_true', help='print the cycles of every path')
    p.add_argument('--cc', default='arm-none-eabi-gcc', help='the compiler of the firmware: the limits measured with GCC 13.3 hold for that one')
    a = p.parse_args()
    image, library = Image(a.firmware), model(a.out)
    if library is None:
        print('no C compiler of the host')
        return 77
    text = f'{image.name}: {image.cores} cores, {a.schedule}'
    table = {}
    try:
        bus = Bus(a.stub, image, library, a.schedule)
        examples(bus)
        for _ in range(3):                                  # a tick may fall into a run
                                                            # 실행 중에 틱이 끼어들 수 있다.
            cycles(bus, False, table)
        random_buffer(bus, a.exchanges)
        bus.want(3)
        random_frames(bus, a.exchanges)
        answers(bus)
        for _ in range(3):
            cycles(bus, True, table)
        bus.m.set_var('want', 4)
        why = bus.sim.run(4_000_000, 64)
    except (EmuError, Failed) as e:
        return verdict(False, f'{text}: {str(e)[:1500]}')
    finally:
        os.remove(library)
    limits = LIMITS.get((bus.cpu, image.cores), {}) if a.schedule == 'cycles' and known_compiler(a.cc) else {}
    slow = [f'{name}: {n} cycles, at most {limits[name]}' for name, n in table.items() if n > limits.get(name, n)]
    if a.table:
        for name, n in table.items():
            print(f'  {name:<56} {n:>5}')
    return verdict(why == 'exit' and bus.m.exit_code == 0,
                   f'{text}: {why}, exit code {bus.m.exit_code}, 2 x {a.exchanges} random frames, {bus.m.steps} steps',
                   slow + bus.sim.violations)


if __name__ == '__main__':
    sys.exit(main())
