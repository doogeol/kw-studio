"""A machine for the system cases: short pieces of code with a recorder behind every vector.

The recorder keeps to registers and one device: it works with a broken stack, inside the fault that is examined, and with an
MPU that forbids nearly everything.  It writes what it sees and ends the run.  Every case starts from a reset.
"""
import os

from . import world
from .world import EmuError, harness

PORT = 0x40001000                                   # +0 a mark, +4 the start of a record, +8 its values, +12 the normal end
                                                    # +0은 표시, +4는 레코드 시작, +8은 레코드 값, +12는 정상 종료다.
FIELDS = {'ipsr': None, 'lr': None, 'msp': None, 'psp': None, 'control': None, 'cfsr': 0xE000ED28, 'hfsr': 0xE000ED2C, 'dfsr': 0xE000ED30,
          'mmfar': 0xE000ED34, 'bfar': 0xE000ED38, 'shcsr': 0xE000ED24, 'icsr': 0xE000ED04}
SHCSR, CCR, AIRCR, VTOR, ICSR, CFSR, SHPR = 0xE000ED24, 0xE000ED14, 0xE000ED0C, 0xE000ED08, 0xE000ED04, 0xE000ED28, 0xE000ED14
ISER, ISPR, IPR, STIR = 0xE000E100, 0xE000E200, 0xE000E400, 0xE000EF00
FAULTS = 0x00070000                                 # SHCSR: UsageFault, BusFault, MemManage enabled
                                                    # SHCSR에서 UsageFault, BusFault, MemManage를 활성화한다.
MSP, PSP, AREA = 0x20004000, 0x20003000, 0x20008000
RAM_END = world.RAM + world.RAM_SIZE
BAD = 0x30000000                                    # no memory, but not execute-never either
                                                    # 메모리가 없지만 실행 금지로 설정된 곳도 아니다.
EXCEPTIONS = {2: 'NMI', 3: 'HardFault', 4: 'MemManage', 5: 'BusFault', 6: 'UsageFault', 11: 'SVCall', 14: 'PendSV', 15: 'SysTick'}

HEAD = f"""
    .syntax unified
    .thumb
    .section .vectors, "a"
    .word {MSP:#x}, idle + 1
    .rept 254
    .word through + 1
    .endr
    .text
idle:
    b idle
poke:                               @ r0 address, r1 value, r2 size
    cmp r2, #1
    ite eq
    strbeq r1, [r0]
    strne r1, [r0]
    dsb
    isb
    bx lr
peek:
    ldr r0, [r0]
    bx lr
through:                            @ a handler of the case, or the recorder
    mrs r12, ipsr
    ldr r3, =hooks
    ldr r3, [r3, r12, lsl #2]
    cbz r3, record
    bx r3
record:
    ldr r12, ={PORT:#x}
    str r0, [r12, #4]
    mrs r0, ipsr
    str r0, [r12, #8]
    str lr, [r12, #8]
    mrs r0, msp
    str r0, [r12, #8]
    mrs r0, psp
    str r0, [r12, #8]
    mrs r0, control
    str r0, [r12, #8]
""" + ''.join(f"""    ldr r0, ={address:#x}
    ldr r0, [r0]
    str r0, [r12, #8]
""" for address in FIELDS.values() if address) + """
1:  b 1b
finish:                             @ the case has come through without an exception that it did not expect
    ldr r12, =%#x
    str r0, [r12, #12]
1:  b 1b
    .ltorg
    .bss
hooks: .space 1024
    .text
""" % PORT


class CaseError(Exception):
    """A case that did not come to a record."""


class Record:
    """The state at the entry of a handler, or .done if the code came to its end."""

    def __init__(self, values, marks, done):
        self.done, self.marks = done, marks
        for name in FIELDS:
            setattr(self, name, None)
        for name, value in zip(FIELDS, values):
            setattr(self, name, value)

    def __str__(self):
        if self.done is not None:
            return f"no exception (r0 = {self.done:#x})"
        return f"{EXCEPTIONS.get(self.ipsr, self.ipsr)} CFSR {self.cfsr:#x} HFSR {self.hfsr:#x} LR {self.lr:#x}"


class Rig:
    def __init__(self, out, name, code, **options):
        self.elf_path = world.assemble(out, name, HEAD + code)
        self.m = m = world.machine(**options)
        m.map_rom(world.ROM, 0x20000)
        m.map_ram(world.RAM, world.RAM_SIZE)
        m.map_mmio(PORT, 16, lambda address, size, core: 0, self.device)
        self.elf = m.load_elf(self.elf_path)
        self.cpu = m.cores[0]
        self.reset()

    def device(self, address, size, value, core):
        at = address - PORT
        if at == 0:
            self.marks.append(value)
            self.times.append(self.m.steps)
        elif at == 4:
            self.values = []
        elif at == 8:
            self.values.append(value)
            if len(self.values) == len(FIELDS):
                self.m.stop('record')
        else:
            self.done = value
            self.m.stop('done')

    def address(self, name):
        return self.elf.symbol(name) & ~1

    def reset(self):
        self.marks, self.times, self.values, self.done = [], [], [], None
        self.m.reset()
        self.m.write_bytes(self.address('hooks'), bytes(1024))

    def poke(self, address, value, size=4):
        """A store by the core itself: the only way to its system registers."""
        self.cpu.call(self.address('poke'), address, value, size, sp=MSP)

    def peek(self, address):
        return self.cpu.call(self.address('peek'), address, sp=MSP)

    def hook(self, exception, label):
        self.m.write32(self.address('hooks') + 4 * exception, self.address(label) | 1)

    def go(self, label, registers=(), psp=PSP, control=2, steps=2000):
        """Runs from `label` in Thread mode up to the first record.  `control` 2: on the process stack."""
        cpu = self.cpu
        cpu.control = 0                             # regs[13] is the main stack pointer now
                                                    # 이제 regs[13]이 메인 스택 포인터다.
        cpu.regs = [0x1111 * i for i in range(13)] + [MSP, 0xFFFFFFFF, self.address(label) if isinstance(label, str) else label]
        for number, value in dict(registers).items():
            cpu.regs[number] = value
        cpu.psp = psp
        cpu.control = control
        cpu.xpsr = 0x01000000
        reason = self.m.run(steps)
        if reason not in ('record', 'done'):
            raise CaseError(f"the case ended with {reason} at {cpu.pc:#x}")
        return self.record()

    def record(self):
        return Record(self.values, self.marks, self.done)

    def frame(self, record):
        """The eight words that the hardware has stacked: r0-r3, r12, LR, PC, xPSR."""
        base = record.psp if record.lr & 4 else record.msp
        return [self.m.read32(base + 4 * i) for i in range(8)]


def attempt(group, what, action):
    """An EmuError in a case is a failure of this case and not of the module."""
    try:
        action()
    except (CaseError, EmuError) as error:
        group.check(False, f"{what}: {type(error).__name__}: {getattr(error, 'reason', error)}")


def run_all(name, out, *tests):
    os.makedirs(out, exist_ok=True)
    return harness.run_tests(name, out, *tests)
