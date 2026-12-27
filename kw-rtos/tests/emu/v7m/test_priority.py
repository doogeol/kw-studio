"""Priorities, preemption, masks and escalation: random scripts of handlers against a model of B1.5.4.

Every exception has a script that its handler carries out once: pend and take back exceptions, change priorities, the
grouping, BASEPRI, FAULTMASK, PRIMASK, call SVC, execute something undefined.  Handlers report entry and end through a
device, so that the order of the reports is the order in which the core ran them; the model says which order is right.
Scripts that end in a lockup are thrown away by the model.
"""
import os
import random

from . import world
from .rig import AIRCR, FAULTS, ICSR, IPR, ISER, ISPR, MSP, SHCSR, SHPR, STIR, attempt
from .world import harness

PORT, SCRIPTS, IRQS = 0x40001000, 0x20008000, 6
NMI, HARD, USAGE, SVC, PENDSV, SYSTICK, IRQ = 2, 3, 6, 11, 14, 15, 16
EVERY = (NMI, USAGE, SVC, PENDSV, SYSTICK) + tuple(range(IRQ, IRQ + IRQS))
FIRMWARE = f"""
    .syntax unified
    .thumb
    .section .vectors, "a"
    .word {MSP:#x}, thread + 1
    .rept 62
    .word handler + 1
    .endr
    .text
thread:
    movs r6, #0
    push {{r6, lr}}
    b.w script
handler:                            @ r6 = the number, reported with ICSR
    mrs r0, ipsr
    ldr r1, ={ICSR:#x}
    ldr r1, [r1]
    push {{r4-r7, lr}}
    sub sp, #4
    mov r6, r0
    ldr r2, ={PORT:#x}
    str r1, [r2]
    cmp r6, #{HARD}
    it ne
    cmpne r6, #{USAGE}
    bne script
    ldr r0, [sp, #48]               @ step over UDF, or an SVC that became a HardFault and is stacked itself
    ldrh r1, [r0]
    lsrs r2, r1, #8
    cmp r2, #0xDE
    it ne
    cmpne r2, #0xDF
    itt eq
    addeq r0, #2
    streq r0, [sp, #48]
script:                             @ r5: the script of this exception, only the first time
    ldr r1, ={SCRIPTS:#x}
    ldr r5, [r1, r6, lsl #2]
    movs r0, #0
    str r0, [r1, r6, lsl #2]
    cmp r5, #0
    beq over
next:
    ldmia r5!, {{r0, r1, r2}}
    tbb [pc, r0]
0:  .byte (over - 0b) / 2, (word - 0b) / 2, (byte - 0b) / 2, (basepri - 0b) / 2, (basepri_max - 0b) / 2, (primask - 0b) / 2
    .byte (faultmask - 0b) / 2, (call - 0b) / 2, (wrong - 0b) / 2, (mark - 0b) / 2
word:
    str r2, [r1]
    b done
byte:
    strb r2, [r1]
    b done
basepri:
    msr basepri, r2
    b done
basepri_max:
    msr basepri_max, r2
    b done
primask:
    msr primask, r2
    b done
faultmask:
    msr faultmask, r2
    b done
call:
    svc #0
    nop
    b done
wrong:
    udf #0
    b done
mark:
    ldr r0, ={PORT:#x}
    str r2, [r0, #4]
done:
    dsb
    isb
    b next
over:
    ldr r0, ={PORT:#x}
    str r6, [r0, #8]
    cbz r6, forever
    add sp, #4
    pop {{r4-r7, pc}}
forever:
    b forever
"""
OP = {name: number for number, name in enumerate(('end', 'word', 'byte', 'basepri', 'basepri_max', 'primask', 'faultmask', 'svc', 'udf', 'mark'))}


class Lockup(Exception):
    pass


class Model:
    """Which handler runs when.  A step is an action of a script; what becomes possible by it happens at once."""

    def __init__(self, bits, scripts):
        self.mask = 0xFF << (8 - bits) & 0xFF
        self.scripts = {number: list(script) for number, script in scripts.items()}
        self.priority = dict.fromkeys(EVERY, 0)
        self.priority.update({NMI: -2, HARD: -1})
        self.pending, self.enabled = set(), {NMI, HARD, USAGE, SVC, PENDSV, SYSTICK}
        self.active, self.group = [], 0             # active: innermost last
                                                    # 활성 목록은 가장 안쪽이 마지막이다.
        self.basepri = self.primask = self.faultmask = 0
        self.log = []

    def grouped(self, priority):
        """The part that decides about preemption: without the PRIGROUP + 1 lowest bits."""
        return priority if priority < 0 else priority >> (self.group + 1) << (self.group + 1)

    def execution(self):
        level = min([256] + [self.grouped(self.priority[number]) for number in self.active])
        if self.basepri:
            level = min(level, self.grouped(self.basepri))
        if self.primask:
            level = min(level, 0)
        return min(level, -1) if self.faultmask else level

    def next(self):
        """The pending exception that comes first: lowest priority with its subpriority, then the lowest number."""
        ready = self.pending & self.enabled
        return min(ready, key=lambda number: (self.priority[number], number)) if ready else None

    def settle(self):
        """Takes pending exceptions as long as one may preempt."""
        while True:
            first = self.next()
            if first is None or self.grouped(self.priority[first]) >= self.execution():
                return
            self.pending.discard(first)
            self.take(first)

    def take(self, number):
        self.active.append(number)
        first = self.next()
        masked = self.basepri or self.faultmask
        self.log.append(('in', number, len(self.active) == 1, None if masked else first or 0))
        self.settle()                               # nothing can, but a mistake in the model would show here
                                                    # 가능한 것이 없어야 한다. 모델에 실수가 있으면 여기서 드러난다.
        self.run(number)
        self.active.remove(number)
        if number != NMI:
            self.faultmask = 0
        self.log.append(('out', number))

    def synchronous(self, number):
        if self.grouped(self.priority[number]) < self.execution():
            self.take(number)
        elif self.execution() <= -1:
            raise Lockup
        else:
            self.take(HARD)

    def run(self, number):
        for action, *values in self.scripts.pop(number, ()):
            getattr(self, 'do_' + action)(*values)
            self.settle()

    def do_pend(self, number, _way):
        self.pending.add(number)

    def do_unpend(self, number):
        self.pending.discard(number)

    def do_enable(self, number, on):
        (self.enabled.add if on else self.enabled.discard)(number)

    def do_priority(self, number, value):
        self.priority[number] = value & self.mask

    def do_group(self, value):
        self.group = value

    def do_basepri(self, value):
        self.basepri = value & self.mask

    def do_basepri_max(self, value):
        if value & self.mask and (not self.basepri or value & self.mask < self.basepri):
            self.basepri = value & self.mask

    def do_primask(self, value):
        self.primask = value

    def do_faultmask(self, value):
        if self.execution() > -1 or not value:
            self.faultmask = value

    def do_svc(self):
        self.synchronous(SVC)

    def do_udf(self):
        self.synchronous(USAGE)

    def do_mark(self, value):
        self.log.append(('mark', value))


def encode(action, values):
    """An action as (operation, address, value) for the firmware."""
    if action == 'pend':
        number, way = values
        special = {NMI: 31, PENDSV: 28, SYSTICK: 26}
        if number in special:
            return OP['word'], ICSR, 1 << special[number]
        return (OP['word'], STIR, number - IRQ) if way else (OP['word'], ISPR, 1 << number - IRQ)
    if action == 'unpend':
        special = {PENDSV: 27, SYSTICK: 25}
        return (OP['word'], ICSR, 1 << special[values[0]]) if values[0] in special else (OP['word'], ISPR + 0x80, 1 << values[0] - IRQ)
    if action == 'enable':
        return OP['word'], ISER if values[1] else ISER + 0x80, 1 << values[0] - IRQ
    if action == 'priority':
        return OP['byte'], IPR + values[0] - IRQ if values[0] >= IRQ else SHPR + values[0], values[1]
    if action == 'group':
        return OP['word'], AIRCR, 0x05FA0000 | values[0] << 8
    return OP[action], 0, values[0] if values else 0


def random_scripts(rng, bits):
    """What Thread mode (0) and every handler do."""
    levels = [rng.randrange(256) for _ in range(rng.randrange(1, 6))]
    mask = 0xFF << (8 - bits) & 0xFF

    def action(number):
        kind = rng.random()
        if kind < 0.42:
            return 'pend', rng.choice(EVERY[3:] * 3 + (NMI,)), rng.randrange(2)
        if kind < 0.47:
            return 'unpend', rng.choice(EVERY[3:])
        if kind < 0.58:
            return 'priority', rng.choice(EVERY[1:]), rng.choice(levels)
        if kind < 0.62:
            return 'group', rng.randrange(8)
        if kind < 0.72:
            return rng.choice(('basepri', 'basepri_max', 'basepri')), rng.choice([0] + levels) & mask
        if kind < 0.79:
            return 'primask', rng.randrange(2)
        if kind < 0.83:
            return 'faultmask', rng.randrange(2)
        if kind < 0.88:
            return ('svc',)
        if kind < 0.92:
            return ('udf',)
        if kind < 0.95:
            return 'enable', rng.randrange(IRQ, IRQ + IRQS), rng.randrange(2)
        return 'mark', 0x100 * number + rng.randrange(256)

    scripts = {number: [action(number) for _ in range(rng.randrange(5))] for number in EVERY + (HARD,)}
    first = [('group', rng.randrange(8))] + [('priority', number, rng.choice(levels)) for number in EVERY[1:]]
    first += [('enable', number, 1) for number in range(IRQ, IRQ + IRQS)]
    rest = [action(0) for _ in range(rng.randrange(6, 16))]
    scripts[0] = first + rest + [('faultmask', 0), ('basepri', 0), ('primask', 0), ('mark', 0xFFFF)]
    return scripts


def execute(m, elf, scripts):
    """The log of the core for the same scripts."""
    log = []

    def report(address, size, value, core):
        kind = address - PORT
        if kind == 0:
            log.append(('in', value & 0x1FF, bool(value >> 11 & 1), value >> 12 & 0x1FF))
        elif kind == 4:
            log.append(('mark', value))
        elif value:
            log.append(('out', value))
        else:
            m.stop('over')
    m.report = report
    m.reset()
    at = SCRIPTS + 0x100
    for number in range(64):
        m.write32(SCRIPTS + 4 * number, 0)
    for number, script in scripts.items():
        if script:
            m.write32(SCRIPTS + 4 * number, at)
            for action, *values in script:
                for word in encode(action, values):
                    m.write32(at, word)
                    at += 4
            for _ in range(3):
                m.write32(at, 0)
                at += 4
    # What a boot would set up: UsageFault enabled.
    # 부팅할 때처럼 UsageFault를 활성화한다.
    m.cores[0].call(elf.symbol('poke'), SHCSR, FAULTS, sp=MSP)
    log.clear()
    reason = m.run(60000)
    return log, reason


def same(got, want):
    """VECTPENDING is compared where neither BASEPRI nor FAULTMASK hides something (None in the model)."""
    return len(got) == len(want) and all(g == w or g[0] == w[0] == 'in' and w[3] is None and g[:3] == w[:3] for g, w in zip(got, want))


def test_bits(group, out, bits, count, rng):
    elf_path = world.assemble(out, 'priority', FIRMWARE + "\npoke:\n str r1, [r0]\n dsb\n bx lr\n")
    m = world.machine(priority_bits=bits)
    m.map_rom(world.ROM, 0x10000)
    m.map_ram(world.RAM, world.RAM_SIZE)
    m.map_mmio(PORT, 16, lambda address, size, core: 0, lambda *access: m.report(*access))
    m.report = lambda *access: None
    elf = m.load_elf(elf_path)
    entries, deepest, tried = 0, 0, 0
    while tried < count:
        scripts = random_scripts(rng, bits)
        model = Model(bits, scripts)
        try:
            model.run(0)
        except Lockup:
            continue
        tried += 1
        depth = 0
        for event in model.log:
            depth += {'in': 1, 'out': -1}.get(event[0], 0)
            deepest = max(deepest, depth)
            entries += event[0] == 'in'

        def case():
            log, reason = execute(m, elf, scripts)
            if group.check(reason == 'over' and same(log, model.log), ''):
                return
            at = next((i for i, (g, w) in enumerate(zip(log, model.log)) if not same([g], [w])), min(len(log), len(model.log)))
            group.messages[-1] = f"{bits} bits, script {tried}: {reason}; event {at}: core {log[at:at + 2]}, model {model.log[at:at + 2]}, " \
                f"before {model.log[max(0, at - 4):at]}, scripts {scripts}"
        attempt(group, f"{bits} bits, script {tried}", case)
    return entries, deepest


def test_registers(group, out, bits):
    """Priority fields keep their upper bits only."""
    from .rig import Rig
    rig = Rig(out, 'bits', '', priority_bits=bits)
    mask = 0xFF << (8 - bits) & 0xFF
    for address in SHPR + 4, SHPR + 11, SHPR + 14, IPR, IPR + 5:
        rig.poke(address, 0xFF, 1)
        group.equal(rig.peek(address & ~3) >> 8 * (address & 3) & 0xFF, mask, f"{bits} bits: {address:#x} after writing 0xff")
    rig.poke(AIRCR, 0x05FA0500)
    group.equal(rig.peek(AIRCR), 0xFA050500, "AIRCR: key, PRIGROUP, little endian")
    rig.poke(AIRCR, 0x00000700)
    group.equal(rig.peek(AIRCR) >> 8 & 7, 5, "AIRCR: a write without the key is ignored")


def run(out, quick, seed=1):
    os.makedirs(out, exist_ok=True)
    group = harness.Group("v7m priorities, preemption, masks")
    rng = random.Random(f"priority {seed}")
    entries = deepest = 0
    for bits in range(3, 9):
        attempt(group, f"{bits} bits", lambda: test_registers(group, out, bits))
        more, depth = test_bits(group, out, bits, 25 if quick else 800, rng)
        entries, deepest = entries + more, max(deepest, depth)
    group.note(f"{entries} exceptions, up to {deepest} inside each other")
    return [group]
