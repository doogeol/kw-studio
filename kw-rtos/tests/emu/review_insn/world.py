"""The same small system for the simulator and for the reference interpreter, and a complete comparison of the two.

  0x00000000  ROM: vector table, handlers, code of the test
  0x0A5C3000  the reset stack, which load() uses to enter handlers and then clears; not compared
  0x20000000  RAM, 1 KB for data; tests may add more
  0x40000000  a device: every access is recorded, reads return a value that depends on the address and size
"""
import collections
import re

import harness
from kwemu import EmuError, Machine

from .refmodel import Core, Lockup, MemFault, Unpredictable

ROM, SETUP, RAM, DEVICE = 0x00000000, 0x0A5C3000, 0x20000000, 0x40000000
SETUP_SIZE, RAM_SIZE, DEVICE_SIZE = 0x100, 0x400, 0x100


class Outside(Exception):
    """The program touched the system control space, which the reference does not model."""


def device_value(addr, size):
    return (addr * 0x9E3779B1 ^ size * 0x7F4A7C15) >> 7 & (1 << 8 * size) - 1


class Memory:
    """Memory system of the reference: only what is mapped answers, ROM refuses writes, the device records accesses."""

    def __init__(self, *regions):                 # (base, bytearray, writable)
                                                  # (시작 주소, 바이트 배열, 쓰기 가능 여부)
        self.regions, self.log = regions, []

    def _find(self, address, size, what):
        if 0xE000E000 <= address < 0xE000F000:
            raise Outside
        for base, data, writable in self.regions:
            if base <= address and address + size <= base + len(data):
                return data, address - base, writable
        raise MemFault(f"{what} {address:#x}")

    def read(self, address, size):
        if DEVICE <= address < DEVICE + DEVICE_SIZE:
            self.log.append(('r', address, size, device_value(address, size)))
            return device_value(address, size)
        data, offset, _ = self._find(address, size, "read of")
        return int.from_bytes(data[offset:offset + size], 'little')

    def write(self, address, size, value):
        if DEVICE <= address < DEVICE + DEVICE_SIZE:
            self.log.append(('w', address, size, value))
            return
        data, offset, writable = self._find(address, size, "write to")
        if not writable:
            raise MemFault(f"write to ROM {address:#x}")
        data[offset:offset + size] = value.to_bytes(size, 'little')

    def fetch(self, address):
        if address >> 29 in (0b010, 0b101, 0b110, 0b111):                 # DefaultPermissions(): XN
            # DefaultPermissions()에서 XN으로 설정한다.
            raise MemFault(f"execute never {address:#x}")
        return int.from_bytes(self.read_code(address), 'little')

    def read_code(self, address):
        data, offset, _ = self._find(address, 2, "fetch from")
        return data[offset:offset + 2]


class World:
    """A machine and a reference core with identical memory.  load() gives both the same state."""

    def __init__(self, rom, ram_size=RAM_SIZE, **options):
        self.machine, self.log = Machine(1, **options), []
        self.machine.map_rom(ROM, bytes(rom))
        self.machine.map_ram(SETUP, SETUP_SIZE)
        self.machine.map_ram(RAM, ram_size)
        self.machine.map_mmio(DEVICE, DEVICE_SIZE, self._read, lambda a, s, v, c: self.log.append(('w', a, s, v)))
        self.cpu, self.ram = self.machine.cores[0], bytearray(ram_size)
        self.setup = bytearray(SETUP_SIZE)
        self.memory = Memory((ROM, bytes(rom), False), (RAM, self.ram, True), (SETUP, self.setup, True))
        self.core = Core(self.memory, extension=bool(options.get('unprivileged')))

    def _read(self, addr, size, core):
        self.log.append(('r', addr, size, device_value(addr, size)))
        return device_value(addr, size)

    def fill(self, data):
        self.ram[:] = data
        self.machine.write_bytes(RAM, data)

    def load(self, core):
        """Bring the simulator into the state of the reference core.  Only the public interface is used; exceptions are
        made active by taking them (the first instruction of every handler has to be harmless)."""
        cpu = self.cpu
        self.machine.reset()
        for number in sorted(core.active, reverse=True):                  # ascending priority: SVCall, then NMI
            # 우선순위가 낮은 순으로 SVCall, NMI다.
            cpu.set_pending(number - 16)
            self.machine.step()
        cpu.control = core.nPRIV | core.SPSEL << 1
        cpu.msp, cpu.psp, cpu.lr, cpu.pc, cpu.primask = core.SP_main, core.SP_process, core.LR, core.PC, core.PRIMASK
        cpu.regs[:13] = core.r
        cpu.xpsr, cpu.event = core.xpsr(), bool(core.event)
        self.setup[:] = bytes(SETUP_SIZE)
        self.machine.write_bytes(SETUP, self.setup)
        self.log.clear()
        self.memory.log.clear()

    def differences(self):
        """What differs between the simulator and the reference: {name: (simulator, reference)}."""
        cpu, core = self.cpu, self.core
        got = (*cpu.regs[:13], cpu.msp, cpu.psp, cpu.lr, cpu.pc, cpu.xpsr, cpu.primask, cpu.control, bool(cpu.event),
               cpu.sleeping or None)
        want = (*core.r, core.SP_main, core.SP_process, core.LR, core.PC, core.xpsr(), core.PRIMASK,
                core.SPSEL << 1 | core.nPRIV, bool(core.event), core.sleeping)
        result = {} if got == want else {name: (g, w) for name, g, w in zip(NAMES, got, want) if g != w}
        if self.log != self.memory.log:
            result['device'] = self.log[:], self.memory.log[:]
        ram = self.machine.read_bytes(RAM, len(self.ram))
        if ram != self.ram:
            at = next(i for i, (a, b) in enumerate(zip(ram, self.ram)) if a != b) & ~3
            result[f"[{RAM + at:#x}]"] = (int.from_bytes(ram[at:at + 4], 'little'), int.from_bytes(self.ram[at:at + 4], 'little'))
        return result


NAMES = (*(f"r{i}" for i in range(13)), 'msp', 'psp', 'lr', 'pc', 'xpsr', 'primask', 'control', 'event', 'sleeping')


def boundary(cpu):
    """Let the simulator do its work at the instruction boundary: take exceptions, fault on a clear T bit."""
    if cpu.attn:
        cpu._service()


def outcome(action):
    """How a stretch of execution ended: 'ok', 'unpredictable', 'lockup' or another error, with the reason."""
    try:
        action()
        return 'ok', ''
    except Unpredictable as error:
        return 'unpredictable', str(error)
    except Lockup as error:
        return 'lockup', str(error)
    except EmuError as error:
        return next((kind for kind in ('unpredictable', 'lockup') if kind in error.reason.lower()), 'error'), error.reason


class Report(harness.Group):
    """A group with very many checks: it counts the failures by kind and keeps the first example of each."""

    def __init__(self, name):
        super().__init__(name)
        self.kinds, self.examples = collections.Counter(), {}

    def mismatch(self, kind, example):
        kind = re.sub(r'\b(0x)?[0-9a-f]{4,8}\b', '#', kind)               # numbers belong to the example
            # 예제에서 쓰는 번호다.
        self.failures += 1
        self.kinds[kind] += 1
        self.examples.setdefault(kind, example)

    def failed(self):
        return [f"{count} x {kind}\n      e.g. {self.examples[kind]}" for kind, count in self.kinds.most_common()]


BOUNDARY = (0, 1, 2, 3, 4, 7, 0x1F, 0x20, 0x21, 0x40, 0x7F, 0x80, 0xFF, 0x100, 0x120, 0x7FFF, 0x8000, 0xFFFF, 0x10000,
            0x7FFFFFFE, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFF8000, 0xFFFFFF80, 0xFFFFFFFC, 0xFFFFFFFE, 0xFFFFFFFF)


def any_value(rng, ram_size=RAM_SIZE):
    """A register or memory value: operand boundaries, pointers (also bad ones), code addresses, EXC_RETURN, noise."""
    kind = rng.random()
    if kind < 0.28:
        return rng.choice(BOUNDARY)
    if kind < 0.60:                               # RAM, mostly aligned, sometimes just outside
                                                  # 대부분 정렬된 RAM 주소를 쓰고 가끔 경계를 조금 벗어난다.
        return (RAM + 4 * rng.randrange(-4, ram_size // 4 + 4) + rng.choice((0, 0, 0, 0, 0, 0, 1, 2, 3))) % 2 ** 32
    if kind < 0.68:
        return DEVICE + 4 * rng.randrange(DEVICE_SIZE // 4) + rng.choice((0, 0, 0, 1, 2))
    if kind < 0.76:
        return 0x200 + 2 * rng.randrange(0x400) + (rng.random() < 0.8)
    if kind < 0.80:
        return rng.choice((0xFFFFFFF1, 0xFFFFFFF9, 0xFFFFFFFD, 0xFFFFFFF9, 0xFFFFFFFD, 0xF0000001, 0xFFFFFFE9))
    return rng.getrandbits(32)
