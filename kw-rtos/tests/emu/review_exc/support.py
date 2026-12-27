"""Shared helpers of the exception tests: program frame, test machine with a log device, checks with an id."""
import harness
from kwemu import EmuError, Machine

M32 = 0xFFFFFFFF
ROM, ROM_SIZE, RAM, RAM_SIZE, LOG = 0x00000000, 0x80000, 0x20000000, 0x40000, 0x40000000
UNMAPPED = 0x30000000
STACK_TOP = 0x20008000                            # main stack of a single-core program
                                                  # 단일 코어 프로그램의 메인 스택
HANDLERS = {2: 'nmi', 3: 'hardfault', 11: 'svcall', 14: 'pendsv', 15: 'systick',
            **{16 + i: f"irq{i}" for i in range(32)}}

PRELUDE = f"""
    .syntax unified
    .cpu cortex-m0
    .thumb
    .equ LOG, {LOG:#x}
    .equ SYST_CSR, 0xE000E010
    .equ SYST_RVR, 0xE000E014
    .equ SYST_CVR, 0xE000E018
    .equ NVIC_ISER, 0xE000E100
    .equ NVIC_ICER, 0xE000E180
    .equ NVIC_ISPR, 0xE000E200
    .equ NVIC_ICPR, 0xE000E280
    .equ NVIC_IPR0, 0xE000E400
    .equ ICSR, 0xE000ED04
    .equ VTOR, 0xE000ED08
    .equ AIRCR, 0xE000ED0C
    .equ SCR, 0xE000ED10
    .equ SHPR2, 0xE000ED1C
    .equ SHPR3, 0xE000ED20
    .equ SHCSR, 0xE000ED24
    .equ MPU_TYPE, 0xE000ED90
    .macro LI reg, value            @ load a constant from a literal of its own; keeps the flags
    ldr \\reg, 9f
    b 8f
    .balign 4
9:  .word \\value
8:
    .endm
    .macro OUT reg                  @ append a register (not r1) to the log; uses r1
    LI r1, LOG
    str \\reg, [r1]
    .endm
    .macro MARK value               @ append a constant to the log; uses r0 and r1
    LI r0, \\value
    OUT r0
    .endm
    .macro WRITE addr, value        @ uses r0 and r1; the write is the last instruction
    LI r0, \\addr
    LI r1, \\value
    str r1, [r0]
    .endm
    .macro EXIT                     @ this core is done
    LI r1, LOG+4
    str r1, [r1]
    b .
    .endm
"""


def program(body, defined, stack=STACK_TOP, vectors=48):
    """A source with a vector table: entries point to the handlers named in 'defined', else to 'unexpected'."""
    table = [f"    .word {stack:#x}", "    .word reset + 1"]
    table += [f"    .word {HANDLERS[n] if HANDLERS.get(n) in defined else 'unexpected'} + 1" for n in range(2, vectors)]
    return PRELUDE + '    .section .vectors, "a"\n' + "\n".join(table) + """
    .text
unexpected:                         @ logs 0xBAD00000 + exception number
    mrs r0, ipsr
    LI r1, 0xBAD00000
    adds r0, r0, r1
    OUT r0
    EXIT
""" + body + "\n    .text\n    .ltorg\n"


def assemble(out, name, source, rom=ROM, ram=RAM, script=None):
    """Assemble and link one source text; returns the path of the ELF file."""
    return harness.assemble(out, name, source, script or f"""
SECTIONS {{ .text {rom:#x} : {{ KEEP(*(.vectors)) *(.text*) *(.rodata*) }}
  .bss {ram:#x} (NOLOAD) : {{ *(.data*) *(.bss*) }} }}
""")


class Rig:
    """A machine with ROM, RAM and the log device.  log[i] collects the words core i wrote to LOG; a write to
    LOG + 4 halts the core, and the run stops with 'done' once every core has written it."""

    def __init__(self, *elf_paths, ncores=1, bases=None, extra_ram=(), rom_size=ROM_SIZE, **options):
        self.machine = m = Machine(ncores, **options)
        m.map_rom(ROM, rom_size)
        m.map_ram(RAM, RAM_SIZE, 0)
        for base, size in extra_ram:
            m.map_ram(base, size)
        m.map_mmio(LOG, 8, None, self._write)
        self.log = [[] for _ in range(ncores)]
        self.done = set()
        self.elfs = [m.load_elf(path) for path in elf_paths]
        for cpu, base in zip(m.cores, bases or [0] * ncores):
            cpu.reset(base)
        self.cpu, self.elf = m.cores[0], self.elfs[0]

    def _write(self, addr, size, value, core):
        if addr == LOG:
            self.log[core].append(value)
        else:
            self.done.add(core)
            self.machine.cores[core].halted = True
            if len(self.done) == len(self.log):
                self.machine.stop('done')

    def run(self, steps=20000):
        """Run and return the reason; a simulator error comes back as 'EmuError: <reason>'."""
        try:
            return self.machine.run(steps)
        except EmuError as error:
            return f"EmuError: {error.reason}"

    def sym(self, name):
        return self.elf.symbol(name)

    def words(self, name, count):
        return [self.machine.read32(self.sym(name) + 4 * i) for i in range(count)]


class Checks(harness.Group):
    """A group whose checks have an id."""

    def check(self, ok, ident, text):
        return super().check(ok, f"{ident}: {text}")

    def equal(self, got, want, ident, text):
        return self.check(got == want, ident, f"{text}\n      simulator: {show(got)}\n      manual:    {show(want)}")


def show(value):
    if isinstance(value, bool) or value is None or isinstance(value, str):
        return repr(value)
    if isinstance(value, int):
        return f"{value:#x}"
    if isinstance(value, dict):
        return '{' + ', '.join(f"{key}: {show(item)}" for key, item in value.items()) + '}'
    if isinstance(value, (list, tuple)):
        return '[' + ', '.join(show(item) for item in value) + ']'
    return repr(value)
