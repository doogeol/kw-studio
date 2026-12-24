"""A firmware of tests/target/ on scripts/kwemu, started through the stub that stands for whatever runs before a firmware
(tests/target/kernel/stub.S). Used by the scripts beside it.

What the machine looks like follows from the files that the build leaves beside the ELF: gen/devicetree_facts.h (memory
map, number of cores) and kw_autoconf.cmake (options)."""
import os
import re
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', '..', '..', 'scripts'), os.path.join(HERE, '..')]
from kwemu import EmuError, Machine, devices                                    # noqa: E402,F401
from kwemu.elf import Elf                                                       # noqa: E402,F401

STOP, SEEN, GO = 0x53544F50, 0x5345454E, 0x474F4F4F                             # include/kw/boot_share.h
GATES, GATE_SIZE = 48, 12
INFO = 4                                                                        # the information block, 32 bytes with its CRC
INFO_FIELDS = {'version': (0, 4), 'rom': (4, 4), 'medium': (8, 1), 'reset': (9, 1), 'cores': (10, 1), 'flags': (11, 1),
               'bl1_how': (13, 1), 'fw_how': (15, 1), 'clk_hz': (24, 4), 'crc': (28, 4)}
CONSOLE, SMP, LOCK_CELL = 0x40000000, 0x40001000, 0x40002000                    # soc/emu_m0/kw_soc.h
TEST_LINE = 3                                                                   # tests/target/kernel/test_image.h
FILL = 0xA5                                                                     # of RAM before the start
NO_TABLE = 0xFFFFFF00                                                           # in VTOR: shows who writes it
STACKS = ('kw_arch_hstack', 'kw_arm_istack')                                    # handler and idle stacks, one per core


class Image:
    """An ELF file of the build with its facts (KW_DT_*) and options (without KW_CFG_)."""

    def __init__(self, path):
        folder = os.path.dirname(os.path.abspath(path))
        self.path, self.name = path, os.path.basename(path)
        with open(os.path.join(folder, 'gen', 'devicetree_facts.h'), encoding='utf-8') as f:
            self.facts = {n: int(v, 0) for n, v in re.findall(r'^#define (KW_DT_\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
        with open(os.path.join(folder, 'kw_autoconf.cmake'), encoding='utf-8') as f:
            text = dict(re.findall(r'set\(CFG_(\w+) "([^"]*)"\)', f.read()))
        self.options = {n: int(v) if re.fullmatch(r'-?\d+', v) else v for n, v in text.items()}
        self.cores = self.options['NUM_CORES']


class LockCell:
    """The hardware lock of soc/emu_m0/kw_soc.h: a read claims the free cell (1) or fails (0), a write frees it. With
    `open` it is out of order and lets everybody in."""

    def __init__(self, machine):
        self.owner, self.open = None, False
        machine.map_mmio(LOCK_CELL, 4, self.read, self.write)

    def read(self, addr, size, core):
        if self.open:
            return 1
        if self.owner == core:
            raise EmuError(f'core {core} claims the lock cell twice')
        if self.owner is not None:
            return 0
        self.owner = core
        return 1

    def write(self, addr, size, value, core):
        if self.open:
            return
        if self.owner != core:
            raise EmuError(f'core {core} frees the lock cell of core {self.owner}')
        self.owner = None


class Board(Machine):
    """The chip of soc/emu_m0 with the stub at address 0 and the firmware in code RAM, ready to run from reset."""

    def __init__(self, stub, image, cores=None, schedule='lockstep', seed=1, direct=False):
        """cores: of the chip; default: as many as the devicetree has. direct: no stub, every core starts at the image."""
        o, f = image.options, image.facts
        super().__init__(cores or f['KW_DT_NUM_CPUS'], schedule=schedule, seed=seed, mpu=bool(o['MPU_STACK_GUARD']),
                         vtor=o['VECTOR_MODE'] == 'KW_VECTOR_VTOR')
        self.image, self.share = image, f['KW_DT_DATA_RAM_BASE']
        self.map_rom(f['KW_DT_ROM_BASE'], f['KW_DT_ROM_SIZE'])
        self.map_ram(f['KW_DT_CODE_RAM_BASE'], f['KW_DT_CODE_RAM_SIZE'], fill=FILL)
        self.map_ram(self.share, f['KW_DT_DATA_RAM_SIZE'], fill=FILL)
        self.console = devices.Console(CONSOLE).attach(self)
        devices.Smp(f['KW_DT_IPI_REG_BASE'], irq=f['KW_DT_IPI_IRQ']).attach(self)
        self.cell = LockCell(self)
        self.map_more(f)
        if not direct:
            self.load_elf(stub)
        self.fw = self.load_elf(image.path)
        self.reset(vector_table=self.fw.symbol('kw_vectors') if direct else 0)
        for core in self.cores if direct else ():
            core.vtor = NO_TABLE
        if direct:                                          # whoever has loaded the image has written the block, too
            self.write_info(version=1, rom=0x4B7F0001, medium=4, reset=1, cores=len(self.cores), fw_how=4)

    def map_more(self, facts):
        """For a runner that needs more memory or devices."""

    def var(self, name, index=0, offset=0):
        """A 32-bit variable of the firmware, or None: the image has no such symbol."""
        at = self.fw.symbol(name)
        return None if at is None else self.read32(at + 4 * index + offset)

    def set_var(self, name, value):
        self.write32(self.fw.symbol(name), value)

    def gate(self, core, word, value):
        """word: 0 cmd, 1 ack, 2 entry."""
        self.write32(self.share + GATES + GATE_SIZE * (core - 1) + 4 * word, value)

    def write_info(self, base=bytes(32), **fields):
        """Writes the information block: `base`, 32 bytes, with other values in the fields. The CRC fits unless `crc` is
        given."""
        block = bytearray(base)
        for name, value in fields.items():
            at, size = INFO_FIELDS[name]
            block[at:at + size] = value.to_bytes(size, 'little')
        if 'crc' not in fields:
            block[28:] = zlib.crc32(block[:28]).to_bytes(4, 'little')
        for i in range(0, 32, 4):
            self.write32(self.share + INFO + i, int.from_bytes(block[i:i + 4], 'little'))

    def change_info(self, **fields):
        """The stub writes its information block, then the image finds one with other values in these fields."""
        if self.run(100_000, until=self.fw.symbol('kw_reset')) != 'until':
            raise EmuError('the stub has not entered the image')
        self.write_info(self.read_bytes(self.share + INFO, 32), **fields)

    def stack_use(self):
        """{stack: [(bytes that are no longer the fill pattern, size) of core 0, ...]}"""
        out = {}
        for name in STACKS:
            at, size = self.fw.symbol(name), self.fw.sizes[name] // self.image.cores
            out[name] = []
            for core in range(self.image.cores):
                data = self.read_bytes(at + core * size, size)
                free = next((i for i, x in enumerate(data) if x != FILL), size)
                out[name].append((size - free, size))
        return out

    def problems(self, started):
        """What must hold for every core at the end of a run. started: mask of the cores that the firmware has. Such a core
        has its handler stack and, with VTOR, the vector table of the image; any other core has not left its loop."""
        out, table = [], self.fw.symbol('kw_vectors')
        size = self.image.options['HANDLER_STACK_SIZE']
        for i, core in enumerate(self.cores):
            if started >> i & 1:
                top = self.fw.symbol('kw_arch_hstack') + (i + 1) * size
                if not top - size < core.msp <= top:
                    out.append(f'core {i}: MSP {core.msp:#x} is not in its handler stack {top - size:#x}..{top:#x}')
                if self.image.options['VECTOR_MODE'] == 'KW_VECTOR_VTOR' and core.vtor != table:
                    out.append(f'core {i}: VTOR {core.vtor:#x}, expected {table:#x}')
            elif not core.halted:
                where = self.symbolize(core.pc)
                if not where.startswith(('park', 'kw_arch_park')):
                    out.append(f'core {i} should be parked, but is at {where}')
        for name, use in self.stack_use().items():
            for i, (used, whole) in enumerate(use):
                if started >> i & 1 and used > 0.75 * whole:
                    out.append(f'core {i}: {used} of {whole} bytes of {name} were used')
        return out


def verdict(good, text, problems=()):
    """Prints the line of a run and returns the exit status."""
    for problem in problems:
        print(f'  {problem}')
    print(('ok    ' if good and not problems else 'FAILED ') + text)
    return 0 if good and not problems else 1
