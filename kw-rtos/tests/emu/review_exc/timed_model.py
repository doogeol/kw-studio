"""SysTick, interrupts from outside and sleep, checked clock by clock against an eager reference model.

The programs consist of single instructions with constant operands, so that the model can execute them one per
clock: accesses to the SysTick registers, ICSR and SCR, CPS, WFI, WFE, SEV and nothing else.  The model counts
SysTick down on every clock (DDI 0419E, B3.3.1), where the simulator computes it lazily.  A program reports
through 'str r1, [r7]'; the pair (machine step, value) of every report has to be the same in the model, when the
simulator is driven step by step, and when run() may use its fast path.

Conventions that the model shares with the simulator.  Lockstep schedule: one instruction per clock, exception entry
and return take no clock, SysTick advances before the instruction of the clock takes effect, an exception that
becomes pending in a clock is recognised at the next one, and within a clock the cores run in the order of their
numbers.  Cycle-weighted schedule: an instruction takes effect in its first cycle and then occupies the core, and an
exception entry occupies it for 16 cycles (Cortex-M0+: 15).

One point is open in the architecture (B1.5.12): whether an exception that becomes pending in the clock of an
exception return still competes with those that were pending before.  It does not: the return instruction itself
decides about tail-chaining, and a tail-chained entry takes as long as any other.
"""
import random

from .support import HANDLERS, LOG, STACK_TOP, Checks, Rig, assemble, program

SVCALL, PENDSV, SYSTICK = 11, 14, 15
IRQS = (16, 17, 47)                               # IRQ0, IRQ1 and IRQ31
                                                  # IRQ0, IRQ1과 IRQ31
CSR, RVR, CVR, ICSR, SCR = range(5)
BASE = {CSR: ('r0', 0), RVR: ('r0', 4), CVR: ('r0', 8), ICSR: ('r3', 0), SCR: ('r3', 12)}


class Program:
    def __init__(self, seed):
        self.rng = rng = random.Random(seed)
        self.prio = {n: rng.randrange(4) for n in (SVCALL, PENDSV, SYSTICK, *IRQS)}
        reload = rng.choice((0, 1, 2, 5, 13, 40, 200))
        self.values = {                           # the constants in r2, r4, r5 and r6, used for every kind of store
                                                  # 모든 종류의 저장에 쓰는 r2, r4, r5, r6의 상수
            'r2': rng.choice((1 << 25, 1 << 26, 1 << 27, 1 << 28, 1 << 25 | 1 << 28, 1 << 26 | 1 << 27)) |
            rng.choice((0, 0, 0x10, 0x12, 2)),
            'r4': rng.choice((7, 7, 7, 3)), 'r5': rng.choice((0, 1, 2, 5, 6, 16, 18)), 'r6': reload}
        self.handler_length = rng.choice((0, 1, 4, 12))
        self.code = {'thread': self.ops(rng.randrange(10, 50), 0.12)}
        for n in (PENDSV, SYSTICK, *IRQS):
            self.code[n] = [('ipsr',), ('log',)] + self.ops(rng.randrange(self.handler_length + 1), 0.02) + [('return',)]
        self.code['thread'].append(('loop',))
        # interrupts from outside: step -> exception numbers
        # 외부 인터럽트에 대응하는 단계별 예외 번호
        self.outside = {}
        for _ in range(rng.choice((0, 3, 25))):
            self.outside.setdefault(rng.randrange(3000), []).append(rng.choice(IRQS + (PENDSV, SYSTICK)))

    def ops(self, count, sleepy):
        rng, ops = self.rng, []
        for _ in range(count):
            roll = rng.random()
            if roll < sleepy:
                ops.append(rng.choice((('wfi',), ('wfi',), ('wfe',), ('sev',))))
            elif roll < 0.25:
                ops.append(('nop',))
            elif roll < 0.50:
                ops += [('load', rng.choice((CSR, CVR, CVR, ICSR, RVR, SCR))), ('log',)]
            elif roll < 0.60:
                ops.append(rng.choice((('cps', 0), ('cps', 0), ('cps', 1))))
            elif roll < 0.72:
                ops.append(('store', CSR, rng.choice(('r4', 'r4', 'r4', 'r5'))))
            elif roll < 0.78:
                ops.append(('store', RVR, rng.choice(('r6', 'r6', 'r4', 'r5'))))
            elif roll < 0.84:
                ops.append(('store', CVR, rng.choice(('r4', 'r5'))))
            elif roll < 0.90:
                ops.append(('store', ICSR, 'r2'))
            elif roll < 0.93:
                ops.append(('store', SCR, rng.choice(('r5', 'r6', 'r2'))))
            else:
                ops.append(('nop',))
        return ops

    def source(self, stack):
        text = {'nop': 'nop', 'wfi': 'wfi', 'wfe': 'wfe', 'sev': 'sev', 'log': 'str r1, [r7]', 'ipsr': 'mrs r1, ipsr',
                'return': 'bx lr', 'loop': 'b thread'}

        def line(op):
            if op[0] in ('load', 'store'):
                base, offset = BASE[op[1]]
                return f"    {'ldr r1' if op[0] == 'load' else 'str ' + op[2]}, [{base}, #{offset}]"
            return f"    cpsi{'d' if op[1] else 'e'} i" if op[0] == 'cps' else f"    {text[op[0]]}"
        prio = self.prio
        body = f"""
reset:
    WRITE SHPR2, {prio[SVCALL] << 30:#x}
    WRITE SHPR3, {prio[SYSTICK] << 30 | prio[PENDSV] << 22:#x}
    WRITE NVIC_IPR0, {prio[16] << 6 | prio[17] << 14:#x}
    WRITE NVIC_IPR0+28, {prio[47] << 30:#x}
    WRITE NVIC_ISER, 0x80000003
    LI r0, SYST_CSR
    LI r3, ICSR
    LI r7, LOG
""" + "".join(f"    LI {reg}, {value:#x}\n" for reg, value in self.values.items()) + "    movs r1, #0\n"
        for key, ops in self.code.items():
            body += f"{key if key == 'thread' else HANDLERS[key]}:\n" + "\n".join(map(line, ops)) + "\n"
        return program(body, {HANDLERS[n] for n in self.code if n != 'thread'}, stack=stack)


def costs(refill):
    """Cycles per operation of the Cortex-M0 (refill = 2) and M0+ (refill = 1); 'entry' is an exception entry."""
    return {'nop': 1, 'cps': 1, 'sev': 1, 'wfi': 2, 'wfe': 2, 'load': 2, 'store': 2, 'log': 2, 'loop': 1 + refill,
            'return': 1 + refill, 'ipsr': 2 + refill, 'entry': 14 + refill}


class Timed:
    """The reference model of one core: one call of step() is one clock."""

    def __init__(self, prog, cost=None):
        self.p, self.pc, self.r1, self.stack = prog, ('thread', 0), 0, []
        self.cost, self.busy, self.cores = cost, 0, [self]
        self.pending, self.active, self.primask = set(), set(), 0
        self.csr, self.rvr, self.count, self.flag, self.scr = 0, 0, 0, 0, 0
        self.event, self.sleeping, self.clock, self.log = False, None, 0, []

    def execution_priority(self, primask):
        highest = min([4] + [self.p.prio[n] for n in self.active])
        return min(highest, 0) if primask else highest

    def best(self):
        return min(self.pending, key=lambda n: (self.p.prio[n], n), default=0)

    def ready(self, primask):
        return self.pending and self.p.prio[self.best()] < self.execution_priority(primask)

    def pend(self, n):
        if self.scr & 0x10 and n not in self.pending:
            self.event = True
        self.pending.add(n)

    def step(self):
        self.clock += 1
        fired = False
        if self.csr & 1:
            if self.count:
                self.count -= 1
                if self.count == 0:
                    self.flag, fired = 1, bool(self.csr & 2)
            else:
                self.count = self.rvr
        if self.busy:
            self.busy -= 1
        elif not self.asleep():
            self.take_exceptions()
            if self.busy:
                self.busy -= 1
            else:
                op = self.p.code[self.pc[0]][self.pc[1]]
                self.busy = self.cost[op[0]] - 1 if self.cost else 0
                self.execute(*op)
        if fired:
            self.pend(SYSTICK)

    def take_exceptions(self):
        while self.ready(self.primask):
            n = self.best()
            self.stack.append((self.pc, self.r1, n))
            self.pending.discard(n)
            self.active.add(n)
            self.pc, self.event = (n, 0), True
            self.busy += self.cost['entry'] if self.cost else 0

    def asleep(self):
        if self.sleeping == 'wfe' and (self.event or self.ready(self.primask)):
            self.event = False
        elif self.sleeping is None or self.sleeping == 'wfe' or not self.ready(0):
            return self.sleeping is not None
        self.sleeping = None
        return False

    def execute(self, name, *args):
        key, at = self.pc
        self.pc = key, at + 1
        if name == 'loop':
            self.pc = 'thread', 0
        elif name == 'return':
            self.pc, self.r1, n = self.stack.pop()
            self.active.discard(n)
            self.event = True
            if self.ready(self.primask):          # tail-chaining
                                                  # 예외 꼬리 연결(tail-chaining)
                self.take_exceptions()
            elif not self.stack and self.scr & 2 and not self.ready(0):
                self.sleeping = 'wfi'
        elif name == 'log':
            self.log.append((self.clock, self.r1))
        elif name == 'ipsr':
            self.r1 = self.stack[-1][2]
        elif name == 'cps':
            self.primask = args[0]
        elif name == 'sev':
            for core in self.cores:
                core.event = True
        elif name == 'wfi':
            self.sleeping = None if self.ready(0) else 'wfi'
        elif name == 'wfe':
            if self.event:
                self.event = False
            elif not self.ready(self.primask):
                self.sleeping = 'wfe'
        elif name == 'load':
            self.r1 = self.read(args[0])
        elif name == 'store':
            self.write(args[0], self.p.values[args[1]])

    def read(self, reg):
        if reg == CSR:
            value, self.flag = self.flag << 16 | 4 | self.csr, 0
            return value
        if reg == ICSR:
            irqs = any(n >= 16 for n in self.pending)
            return (PENDSV in self.pending) << 28 | (SYSTICK in self.pending) << 26 | irqs << 22 | \
                self.best() << 12 | (self.stack[-1][2] if self.stack else 0)
        return {RVR: self.rvr, CVR: self.count, SCR: self.scr}[reg]

    def write(self, reg, value):
        if reg == CSR:
            self.csr = value & 3
        elif reg == RVR:
            self.rvr = value & 0xFFFFFF
        elif reg == CVR:
            self.count = self.flag = 0
        elif reg == SCR:
            self.scr = value & 0x16
        else:
            for bit, n in ((28, PENDSV), (26, SYSTICK)):
                if value >> bit & 1:
                    self.pend(n)
            for bit, n in ((27, PENDSV), (25, SYSTICK)):
                if value >> bit & 1:
                    self.pending.discard(n)


def simulate(paths, programs, drive, steps, **options):
    """The report logs [(step, value)] of the cores; 'drive' advances the machine by n steps."""
    ncores = len(programs)
    rig = Rig(*paths, ncores=ncores, bases=[0x10000 * i for i in range(ncores)], **options)
    machine, logs = rig.machine, [[] for _ in programs]
    machine.run(3000, until=rig.sym('thread'))                            # every core is in front of its thread code
        # 모든 코어가 각자의 스레드 코드 바로 앞에 있다.
    start = machine.steps
    machine.bus.find(LOG).write = lambda addr, size, value, core: logs[core].append((machine.steps - start, value))
    done = 0
    for at in sorted({at for prog in programs for at in prog.outside} | {steps}):
        if at > done:
            drive(machine, at - done)
            done = at
        for cpu, prog in zip(machine.cores, programs):
            for n in prog.outside.get(at, ()):
                cpu.set_pending(n - 16)
    return logs


def by_steps(machine, count):
    for _ in range(count):
        machine.step()


def by_run(machine, count):
    end = machine.steps + count
    while machine.steps < end and machine.run(end - machine.steps) != 'idle':
        pass
    while machine.steps < end:                    # 'idle' returns early: let the time pass all the same
                                                  # 'idle'이 일찍 반환해도 시간은 계속 흐르게 한다.
        machine.step()


def by_traced_run(machine, count):
    machine.trace = lambda *_: None
    by_run(machine, count)


def reference(programs, steps, cost=None):
    """The same logs from the model, and the number of clocks the cores have slept."""
    cores = [Timed(prog, cost) for prog in programs]
    slept = 0
    for core in cores:
        core.cores = cores
    for clock in range(steps):
        for core in cores:
            for n in core.p.outside.get(clock, ()):
                core.pend(n)
        for core in cores:
            core.step()
            slept += core.sleeping is not None
    return [core.log for core in cores], slept


def run(out, quick, steps=3000):
    checks, count, reports, slept = Checks("SysTick and sleep, clock by clock vs model"), 60 if quick else 360, 0, 0
    for seed in range(count):
        ncores = 1 + seed % 3
        programs = [Program(10 * seed + i) for i in range(ncores)]
        paths = [assemble(out, f"timed_{i}", prog.source(STACK_TOP + 0x10000 * i), rom=0x10000 * i)
                 for i, prog in enumerate(programs)]
        plus = {'vtor': True} if seed % 2 else {}                         # Cortex-M0+ cycle counts
            # Cortex-M0+의 사이클 수
        for schedule, cost in (('lockstep', None), ('cycles', costs(1 if plus else 2))):
            wanted, asleep = reference(programs, steps, cost)
            reports, slept = reports + sum(map(len, wanted)), slept + asleep
            for drive in (by_steps, by_run, by_traced_run):
                got = simulate(paths, programs, drive, steps, schedule=schedule, **plus)
                for core, (g, w) in enumerate(zip(got, wanted)):
                    at = next((i for i, (a, b) in enumerate(zip(g, w)) if a != b), min(len(g), len(w)))
                    checks.check(g == w, f"timed-{seed}-{schedule}-{drive.__name__}-core{core}",
                                 f"{len(g)} reports, model {len(w)}; at {at}: (step, value) {g[max(0, at - 2):at + 3]} instead of "
                                 f"{w[max(0, at - 2):at + 3]}")
    checks.note(f"{count} programs on 1 to 3 cores, {steps} clocks each, {reports} reports, {slept} clocks asleep")
    return [checks]
