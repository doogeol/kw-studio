"""A firmware of tests/target/ on scripts/kwemu, started through the stub that stands for whatever runs before a firmware
(tests/target/kernel/stub.S). Used by the scripts beside it.

What the machine looks like follows from the files that the build leaves beside the ELF: gen/devicetree_facts.h (memory
map, number of cores) and kw_autoconf.cmake (options)."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', '..', '..', 'scripts'), os.path.join(HERE, '..')]
import cmsdk                                                                    # noqa: E402
from kwemu import EmuError, Machine, bootstub, devices                          # noqa: E402,F401
from kwemu.elf import Elf                                                       # noqa: E402,F401

STOP, SEEN, GO = 0x53544F50, 0x5345454E, 0x474F4F4F                             # include/kw/boot_share.h
GATES, GATE_SIZE = 48, 12
CONSOLE, SMP, LOCK_CELL = 0x40000000, 0x40001000, 0x40002000                    # soc/emu_m0/kw_soc.h
TEST_LINE = 3                                                                   # tests/target/kernel/test_image.h
FILL = 0xA5                                                                     # of RAM before the start
NO_TABLE = 0xFFFFFF00                                                           # in VTOR: shows who writes it
STKALIGN = 0x200                                                                # in the register CCR of ARMv7-M
SLEEP_CHECK = 1009                                                              # steps between two looks at sleeping cores
HOSTILE = 1 << 28 | 31 << 1 | 1                                                 # RASR: all 4 GB, no access, execute never
GUARD = 1 << 28 | 6 << 24 | 3 << 16 | 1                                         # RASR: execute never, read-only, C, B, on
TEX_RAM = 1 << 19                                                               # with C and B: write-allocate; not ARMv6-M
STACKS = ('kw_arch_hstack', 'kw_arm_istack')                                    # handler and idle stacks, one per core


def cpu_of(facts, options):
    """The arguments of Machine() that describe the CPU: that of the devicetree, with what the image was built for. An ARMv6-M
    interrupt controller has 2 priority bits, one of ARMv7-M at least 3."""
    if facts['KW_DT_IRQ_PRIO_BITS'] == 2:
        return {'mpu': bool(options['MPU_STACK_GUARD']), 'vtor': options['VECTOR_MODE'] == 'KW_VECTOR_VTOR'}
    return {'cpu': 'cortex-m3', 'irqs': facts['KW_DT_IRQ_LINES'], 'prio_bits': facts['KW_DT_IRQ_PRIO_BITS'], 'mpu': True,
            'ici': True,                                                        # the frame of a faulting STM says so
            # Only for an image that needs it: with every other lock the image works on a bus without.
            'global_monitor': options['ATOMIC_BACKEND'] == 'KW_ATOMIC_NATIVE' and options['NUM_CORES'] > 1}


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
    """The chip of soc/emu_m0, or of a board derived from it, with the stub at address 0 and the firmware in code RAM, ready
    to run from reset."""

    def __init__(self, stub, image, cores=None, schedule='lockstep', seed=1, direct=False, acknowledge=False,
                 **cpu):
        """cores: of the chip; default: as many as the devicetree has. direct: no stub, every core starts at the image.
        acknowledge: the interrupt between cores is a request that the handler takes back (devices.Smp). cpu: arguments of Machine() that differ from those of cpu_of()."""
        o, f = image.options, image.facts
        super().__init__(cores or f['KW_DT_NUM_CPUS'], schedule=schedule, seed=seed, **{**cpu_of(f, o), **cpu})
        self.image, self.share, self.direct = image, f['KW_DT_DATA_RAM_BASE'], direct
        self.map_rom(f['KW_DT_ROM_BASE'], f['KW_DT_ROM_SIZE'])
        self.map_ram(f['KW_DT_CODE_RAM_BASE'], f['KW_DT_CODE_RAM_SIZE'], fill=FILL)
        self.map_ram(self.share, f['KW_DT_DATA_RAM_SIZE'], fill=FILL)
        self.console = devices.Console(CONSOLE).attach(self)
        devices.Smp(f['KW_DT_IPI_REG_BASE'], irq=f['KW_DT_IPI_IRQ'], acknowledge=acknowledge).attach(self)
        self.cell = LockCell(self)
        self.map_more(f)
        if not direct:
            self.load_elf(stub)
        self.fw = self.load_elf(image.path)
        self.idle_seen, self.idle_wrong = [0] * len(self.cores), []             # see look_at_idle()
        if o['MPU_STACK_GUARD']:
            self.at(SLEEP_CHECK, self.look_at_idle)
        self.start(bootstub.POWER_ON)

    def start(self, reason):
        """Every core leaves reset; RAM stays. The stub or, without one, bootstub.py writes the information block."""
        self.reset(vector_table=self.fw.symbol('kw_vectors') if self.direct else 0)
        for core in self.cores:
            if self.cpu == 'cortex-m3':
                core.ccr &= ~STKALIGN                                           # clear after a reset before revision r2p0
            if self.mpu:                                                        # off, but with regions of somebody else:
                core.mpu_rasr[:] = [HOSTILE] * 8                                # switched on as they are they forbid everything
                core.mpu_rnr = 5
                core._mpu_changed()
        if self.direct:
            if self.image.options['VECTOR_MODE'] == 'KW_VECTOR_VTOR':
                for core in self.cores:
                    core.vtor = NO_TABLE
            bootstub.prepare(self, len(self.cores), reason)

    def map_more(self, facts):
        """For a runner that needs more memory or devices."""
        cmsdk.attach(self, facts)

    def look_at_idle(self):
        """Every SLEEP_CHECK steps: a core that sleeps in its idle thread has the stack guard in the idle stack of its own,
        32 read-only bytes behind the word at the bottom, which nobody may execute. The memory type is that of the RAM below:
        with another one a Cortex-M7 would read past its data cache, which no simulator shows."""
        size = self.fw.sizes['kw_arm_istack'] // self.image.cores
        for i, core in enumerate(self.cores[:self.image.cores]):
            bottom = self.fw.symbol('kw_arm_istack') + i * size
            if not core.sleeping or not bottom <= core.psp <= bottom + size:
                continue
            self.idle_seen[i] += 1
            base, rasr, want = core.mpu_rbar[0], core.mpu_rasr[0], bottom + 35 & ~31
            if self.cpu != 'cortex-m3':                                         # 256 bytes, all but one eighth switched off
                want, own = want & ~255, 7 << 1 | (0xFF & ~(1 << (want >> 5 & 7))) << 8
            else:
                own = 4 << 1 | TEX_RAM
            if (base, rasr) != (want, own | GUARD) and len(self.idle_wrong) < 3:
                self.idle_wrong.append(f'core {i} is idle with region 0 at {base:#x}, RASR {rasr:#x}; expected {want:#x}, '
                                       f'{own | GUARD:#x}')
        self.at(self.steps + SLEEP_CHECK, self.look_at_idle)

    def guard_problems(self, i):
        """The protection unit of a core that the firmware has: only the stack guard, and off in HardFault and NMI, which
        have to work with whatever stack is left. Without the option the firmware leaves the unit alone."""
        core, want = self.cores[i], 5 if self.image.options['MPU_STACK_GUARD'] else 0       # PRIVDEFENA, ENABLE
        if core.mpu_ctrl != want:
            yield f'core {i}: MPU_CTRL is {core.mpu_ctrl}, expected {want}'
        if want:
            on = [n for n in range(1, 8) if core.mpu_rasr[n] & 1]
            if on:
                yield f'core {i}: the MPU regions {on} of somebody else are still on'
            if not self.idle_seen[i]:
                yield f'core {i} was never seen in its idle thread: its guard there is not checked'

    def var(self, name, index=0, offset=0):
        """A 32-bit variable of the firmware, or None: the image has no such symbol."""
        at = self.fw.symbol(name)
        return None if at is None else self.read32(at + 4 * index + offset)

    def set_var(self, name, value):
        self.write32(self.fw.symbol(name), value)

    def gate(self, core, word, value):
        """word: 0 cmd, 1 ack, 2 entry."""
        self.write32(self.share + GATES + GATE_SIZE * (core - 1) + 4 * word, value)

    def change_info(self, **fields):
        """The stub writes its information block, then the image finds one with other values in these fields."""
        if not self.direct and self.run(100_000, until=self.fw.symbol('kw_reset')) != 'until':
            raise EmuError('the stub has not entered the image')
        bootstub.write_info(self, self.share, self.read_bytes(self.share + bootstub.INFO, bootstub.INFO_SIZE), **fields)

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
        has its handler stack, aligned to 8 bytes in every handler, with VTOR the vector table of the image, and in an MPU
        nothing but the stack guard; any other core has not left its loop."""
        out, table = list(self.idle_wrong), self.fw.symbol('kw_vectors')
        if self.image.options['VECTOR_MODE'] == 'KW_VECTOR_VTOR':
            # The base of this image may be aligned to more than the file asks for; that of the next one need not be.
            size, have = 128, self.fw.alignments['kw_vectors']
            while size < self.fw.sizes['kw_vectors']:
                size *= 2
            if have < size:
                out.append(f'the section of kw_vectors is aligned to {have} bytes, but VTOR takes multiples of {size}')
        size = self.image.options['HANDLER_STACK_SIZE']
        for i, core in enumerate(self.cores):
            if started >> i & 1:
                if self.mpu:
                    out += self.guard_problems(i)
                top = self.fw.symbol('kw_arch_hstack') + (i + 1) * size
                if not top - size < core.msp <= top:
                    out.append(f'core {i}: MSP {core.msp:#x} is not in its handler stack {top - size:#x}..{top:#x}')
                if self.image.options['VECTOR_MODE'] == 'KW_VECTOR_VTOR' and core.vtor != table:
                    out.append(f'core {i}: VTOR {core.vtor:#x}, expected {table:#x}')
                if self.cpu == 'cortex-m3' and not core.ccr & STKALIGN:
                    out.append(f'core {i}: CCR.STKALIGN is clear: the stack pointer of a handler may be no multiple of 8')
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
