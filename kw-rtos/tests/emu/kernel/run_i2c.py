#!/usr/bin/env python3
"""The I2C target role as machine code: firmware tests/target/i2c on scripts/kwemu, the C model of the placeholder controller
(tests/models/xi2c_model.c, kwsim.py) as the hardware, and this program as the other controller of the bus.

  run_i2c.py STUB FIRMWARE [--out DIR] [--exchanges N] [--schedule S] [--table]

Runs the examples of samples/i2c_target, then N random exchanges against a copy of the memory; counts the cycles of the
interrupt handler in between and compares them with LIMITS. Exit status: 0 good, 1 bad, 77 no compiler for the model."""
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
ENTRY = 12                                                  # cycles from the interrupt to the first instruction, Cortex-M3
# Most cycles of the handler of the driver, first instruction to return, and of the whole interrupt: what was measured with
# GCC 13.3, + 5 %; with another compiler they are printed, not tested. (kind of the CPU, cores of the image): {path: cycles}.
# Paths with a call into the kernel, and those of two cores, whose locks are most of the time, are printed only.
CM3 = 0x03                                                  # KW_CPU_KIND_CM3
LIMITS = {
    (CM3, 1): {
        'address, write: START event of a map': 346, 'last sub-address byte, table of 1 line': 602,
        'last sub-address byte, table of 4 lines': 556, 'last sub-address byte, table of 256 lines': 738,
        'byte stored inside a block': 123, 'byte stored inside a block, whole interrupt': 179,
        'byte sent inside a block': 129, 'byte sent inside a block, whole interrupt': 191,
        'repeated START and address, read': 658, 'emergency: entry to its function': 454,
        'byte with a call of a raw handler': 258, 'byte with a call of a raw handler, whole interrupt': 313,
        'byte of a line of 1 byte, next line': 637, 'byte of a line of 1 byte, next line, whole interrupt': 692},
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


def known_compiler():
    r = subprocess.run(['arm-none-eabi-gcc', '-dumpfullversion'], capture_output=True, text=True, timeout=60)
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
        self.sim = Levels(self.m, library, cycles_per_us=6)
        self.model = self.sim.attach('xi2c', facts['REG_BASE'], facts['REG_SIZE'], irqs=[facts['IRQ']], params=[6_000_000])
        self.lib = self.sim.lib
        self.result = ctypes.c_int()
        self.isr, self.entry, self.runs = self.m.fw.symbol('xi2c_isr') & ~1, None, []
        self.marks = {}                                     # address: name, for the first time it is reached in a run
        self.exception, self.begin, self.whole = 16 + facts['IRQ'], None, []
        self.m.trace = self.trace
        self.until(lambda: self.m.var('ready') == 1, 'the start of the firmware')

    # Cycles on core 0. runs: of the handler of the driver, from its first instruction to its return, with {mark: cycles from
    # the first instruction}. whole: of the exception, from the interrupt to the next instruction of the thread.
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


SEEN = ('ctrl', 'limits', 'buffers', 'work', 'jobs', 'job_sum', 'emergencies', 'measured', 'late', 'bytes', 'frames', 'lost')


class Failed(Exception):
    pass


def check(ok, what):
    if not ok:
        raise Failed(what)


def frame(command, data=b''):
    body = bytes([command, len(data), *data])
    return body + bytes([-sum(body) & 0xFF])


def examples(bus):
    """The examples E1 to E7, as in tests/drivers/i2c/test_i2c_examples.c."""
    seen = bus.seen_count
    bus.want(1)
    check(bus.get(0x48, [0], 2) == b'\xA5\x00', 'E1 identity')
    check(bus.put(0x48, [1, 0x5A]) == 2 and bus.ram('e1_ctrl', 1) == b'\x5A', 'E1 control byte')
    bus.until(lambda: seen('ctrl') == 1, 'E1: the notified thread')
    check(bus.put(0x49, [0x11, 0x78, 0x56, 0x34, 0x12]) == 5 and bus.ram('e1_limit', 4, 4) == b'\x78\x56\x34\x12', 'E1 value')
    bus.until(lambda: seen('limits') == 1, 'E1: the semaphore')
    check(bus.put(0x48, [0, 1]) == 1 and bus.put(0x48, [0x33]) == 0, 'E1 refusals')
    data = bytes((5 * i + 1) & 0xFF for i in range(62))
    check(bus.put(0x50, b'\x0F\x80' + data) == 64 and bus.ram('e2_buf', 62, 0xF80) == data, 'E2 write')
    check(bus.get(0x50, [0x0F, 0x82], 3) == data[2:5], 'E2 read')
    bus.until(lambda: seen('buffers') >= 1, 'E2: the notified thread')
    check(seen('buffers') == 1, 'E2: one event for a write')

    check(bus.put(0x60, frame(0x10, b'\x2C\x01')) == 5 and bus.ram('e3_speed', 2) == b'\x2C\x01', 'E3 run')
    bus.until(lambda: seen('work') > 3, 'E3: the worker')
    check(bus.put(0x60, frame(0x11)) == 3, 'E3 halt')
    bus.steps(20_000)
    work = seen('work')
    bus.steps(60_000)
    check(seen('work') == work, 'E3: the worker is stopped')
    check(bus.put(0x60, frame(0x10, b'\x01')) == 3 and bus.put(0x60, b'\x11\x00\x00') == 2, 'E3 refusals')
    check(bus.put(0x60, frame(0x12, b'\x01\x02\x03')) == 6, 'E3 job')
    bus.until(lambda: seen('jobs') == 1, 'E3: the job')
    check(seen('job_sum') == 6 and bus.m.var('e4_outputs') == 1, 'E3: the sum of the job')
    check(bus.start(0x60) and bus.command(WRITE, 0xE0) and bus.m.var('e4_outputs') == 0, 'E4: before STOP')
    bus.command(STOP)
    check(seen('emergencies') == 1, 'E4: once')

    check(bus.put(0x48, [0x80, 0x31]) == 0, 'E6: no such line yet')
    bus.want(2)
    bus.steps(20_000)
    check(bus.get(0x49, [2], 2) == b'\xEF\xBE', 'E1: a value that a thread has set')
    check(bus.put(0x48, [0x80, 0x31]) == 2, 'E6: the added line')
    bus.until(lambda: bus.m.var('e6_result') == 0x31, 'E6: the waiting thread')
    check(bus.put(0x48, [0x80, 0x31]) == 0, 'E6: the line is gone')


def answers(bus):
    seen = bus.seen_count
    bus.want(3)
    for channel in range(4):
        check(bus.get(0x61, [0x40 + channel], 16) == bytes(channel << 4 | i for i in range(16)), f'E5 channel {channel}')
    check(bus.get(0x61, [0x47], 1) is None, 'E5: the time is up')
    check(bus.get(0x61, [0x42], 2) == b'\x20\x21', 'E5: the late answer goes nowhere')
    check((seen('measured'), seen('late')) == (5, 1), 'E5 counts')
    check(bus.put(0x62, b'abc') == 3 and bus.start(0x62, 1), 'E7 write')
    check(bytes(bus.command(READ, i != 2) for i in range(3)) == b'abc', 'E7 read')
    bus.command(STOP)
    check(bus.start(0x62, 1) == 0, 'E7: nothing there')
    bus.command(STOP)


def random_exchanges(bus, n):
    """Bytes and values at random places of E1 and E2 against a copy; nothing may be lost, doubled or out of order."""
    rng = random.Random(1)
    buf, limits = bytearray(bus.ram('e2_buf', 4096)), bytearray(bus.ram('e1_limit', 16))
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
            data = rng.randbytes(4)
            check(bus.put(rng.choice((0x48, 0x49)), bytes([0x10 + count % 4]) + data) == 5, f'value {i}')
            limits[count % 4 * 4:count % 4 * 4 + 4] = data
        else:
            check(bus.get(rng.choice((0x48, 0x49)), [0x10], 16) == limits, f'values {i}')
    check(bus.ram('e2_buf', 4096) == buf and bus.ram('e1_limit', 16) == limits, 'the memory at the end')


def cycles(bus, second, table):
    """Adds {what: cycles of the handler of the driver}, the shorter one if it is there. second: set 3 is served."""
    mark = {bus.m.fw.symbol(name) & ~1: name for name in ('e4_emergency', 'kw_i2c_map_reply') if bus.m.fw.symbol(name)}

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
        note('address, write: START event of a map')
        bus.command(WRITE, 1)
        bus.command(WRITE, 0x20)
        note('last sub-address byte, table of 1 line')
        every('byte stored inside a block', WRITE, range(6))
        bus.command(STOP)
        note('STOP, notification of a thread')
        bus.start(0x50)
        bus.command(WRITE, 1)
        bus.command(WRITE, 0x20)
        bus.start(0x50, 1)
        note('repeated START and address, read')
        every('byte sent inside a block', READ, (1, 1, 1, 1, 1))
        bus.command(STOP)
        bus.start(0x49)
        bus.command(WRITE, 0x11)
        note('last sub-address byte, table of 4 lines')
        for b in (1, 2, 3):
            bus.command(WRITE, b)
        bus.command(WRITE, 4)
        note('last byte of a value of 4, semaphore')
        bus.command(STOP)
        bus.start(0x60)
        for b in frame(0x10, b'\x01\x02')[:-1]:
            bus.command(WRITE, b)
        bus.command(WRITE, frame(0x10, b'\x01\x02')[-1])
        note('check byte of a frame, a thread resumed')
        bus.command(STOP)
        bus.start(0x60)
        bus.command(WRITE, 0xE0)
        name, n = 'emergency: entry to its function', bus.runs[0][1]['e4_emergency']
        table[name] = min(n, table.get(name, n))
        bus.command(STOP)
    else:
        bus.start(0x62)
        every('byte with a call of a raw handler', WRITE, range(5))
        bus.command(STOP)
        bus.start(0x51)
        bus.command(WRITE, 0)
        bus.command(WRITE, 0x36)
        note('last sub-address byte, table of 256 lines')
        every('byte of a line of 1 byte, next line', WRITE, range(5))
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
            cycles(bus, False, table)
        random_exchanges(bus, a.exchanges)
        answers(bus)
        for _ in range(3):
            cycles(bus, True, table)
        bus.m.set_var('want', 4)
        why = bus.sim.run(4_000_000, 64)
    except (EmuError, Failed) as e:
        return verdict(False, f'{text}: {str(e)[:1500]}')
    finally:
        os.remove(library)
    limits = LIMITS.get((bus.cpu, image.cores), {}) if a.schedule == 'cycles' and known_compiler() else {}
    slow = [f'{name}: {n} cycles, at most {limits[name]}' for name, n in table.items() if n > limits.get(name, n)]
    if a.table:
        for name, n in table.items():
            print(f'  {name:<56} {n:>5}')
    return verdict(why == 'exit' and bus.m.exit_code == 0,
                   f'{text}: {why}, exit code {bus.m.exit_code}, {a.exchanges} random exchanges, {bus.m.steps} steps',
                   slow + bus.sim.violations)


if __name__ == '__main__':
    sys.exit(main())
