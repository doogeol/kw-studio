"""Random programs against an independent reference model of the exception model (DDI 0419E, B1.5).

The model executes whole operations - a write to ICSR or the NVIC, CPS, MSR, SVC, UDF, WFI ... - in thread mode
and in handlers.  While it runs it picks the next operation at random, so that every operation makes sense in the
state it meets, and records it.  The recorded operations then become machine code, and the simulator has to
produce the log of the model: for every exception entry EXC_RETURN, IPSR, CONTROL, MSP, PSP and the stacked
xPSR; the values of all registers that are read; and r2, r3, r12 and the flags after every write, because that
is where exceptions strike.
"""
import random

from .support import HANDLERS, M32, Checks, Rig, assemble, program

NMI, HARDFAULT, SVCALL, PENDSV, SYSTICK = 2, 3, 11, 14, 15
ALWAYS = {NMI, HARDFAULT, SVCALL, PENDSV, SYSTICK}
IPRS = [f"NVIC_IPR0+{4 * i}" for i in range(8)]
ADDRESS = {'NVIC_ISER': 0xE000E100, 'NVIC_ICER': 0xE000E180, 'NVIC_ISPR': 0xE000E200, 'NVIC_ICPR': 0xE000E280,
           'ICSR': 0xE000ED04, 'SCR': 0xE000ED10, 'SHPR2': 0xE000ED1C, 'SHPR3': 0xE000ED20, 'SHCSR': 0xE000ED24,
           **{name: 0xE000E400 + 4 * i for i, name in enumerate(IPRS)}}


class Idle(Exception):
    """The core sleeps and nothing will wake it."""


class Lockup(Exception):
    """A fault or SVC at priority -1 or -2."""


class Model:
    def __init__(self, seed, budget=70, ram=0x20000000, events=True, lockups=True, sleepy=False, extension=False):
        self.rng, self.budget, self.events, self.lockups = random.Random(seed), budget, events, lockups
        self.sleepy = sleepy                      # many WFE, WFI, SEV and SCR operations
                                                  # WFE, WFI, SEV, SCR 연산을 많이 수행한다.
        self.extension, self.npriv = extension, 0                         # Unprivileged/Privileged Extension
            # 비특권/특권 확장
        rng = self.rng
        self.top, self.psp_top = ram + 0x8000, ram + 0x3000
        self.prio = {n: rng.randrange(4) for n in (SVCALL, PENDSV, SYSTICK, *range(16, 48))}
        self.enabled = {16 + i for i in range(32) if rng.random() < 0.6}
        self.pending, self.active, self.primask, self.ipsr, self.spsel = set(), set(), 0, 0, 0
        self.scr, self.event, self.thread_on_psp, self.base = 0, False, 0, 0
        self.sp = [self.top, self.psp_top - 4 * rng.randrange(2)]         # SP_main, SP_process
            # 메인 스택 포인터 SP_main과 프로세스 스택 포인터 SP_process
        self.log, self.scripts, self.calls = [], {}, {}
        self.init = self.prio.copy(), self.enabled.copy(), self.sp[1]
        try:
            self.context('thread', [])
            self.outcome = 'done'
        except Idle:
            self.outcome = 'idle'
        except Lockup:
            self.outcome = 'EmuError: lockup'

    # ---- the pseudo-code --------------------------------------------------------------------------------
    # ---- 의사 코드

    def priority(self, n):
        return {NMI: -2, HARDFAULT: -1}.get(n) or self.prio[n]

    def execution_priority(self, primask=None):
        highest = min([4] + [self.priority(n) for n in self.active])
        return min(highest, 0 if (self.primask if primask is None else primask) else 4)

    def candidate(self):
        """The highest priority pending exception that is enabled, or 0."""
        ready = [n for n in self.pending if n in ALWAYS or n in self.enabled]
        return min(ready, key=lambda n: (self.priority(n), n), default=0)

    def poll(self):
        while (n := self.candidate()) and self.priority(n) < self.execution_priority():
            self.exception(n)

    def exception(self, n):
        self.pending.discard(n)
        bank = int(self.spsel and not self.ipsr)
        before, aligned = self.sp[bank], self.sp[bank] >> 2 & 1
        self.sp[bank] = frame = (before - 0x20) & ~4
        exc_return = 0xFFFFFFF1 if self.ipsr else 0xFFFFFFFD if self.spsel else 0xFFFFFFF9
        saved = self.ipsr, self.spsel
        if not self.ipsr:
            self.thread_on_psp = self.spsel
        xpsr = 1 << 24 | aligned << 9 | self.ipsr
        self.ipsr, self.spsel, self.event = n, 0, True
        self.active.add(n)
        self.log += [exc_return, n, self.npriv, self.sp[0], self.sp[1], xpsr]
        self.sp[0] -= 8                                                   # the prologue pushes r4 and LR
            # 함수 진입부에서 r4와 LR을 스택에 넣는다.
        call = self.calls[n] = self.calls.get(n, -1) + 1
        self.context((n, call), saved)
        self.sp[0] += 8
        self.active.discard(n)
        self.ipsr, self.spsel = saved
        assert self.sp[bank] == frame
        self.sp[bank], self.event = before, True
        if not self.ipsr and self.scr & 2 and not self.wakes(0):          # SLEEPONEXIT
            # SLEEPONEXIT 비트
            raise Idle

    def wakes(self, primask):
        n = self.candidate()
        return n and self.priority(n) < self.execution_priority(primask)

    def privileged(self):
        return self.ipsr or not self.npriv

    def synchronous(self, n):
        """SVC, or a fault of an instruction."""
        if n == SVCALL and self.priority(SVCALL) < self.execution_priority():
            self.pending.add(SVCALL)
        elif self.execution_priority() < 0:
            raise Lockup
        else:
            self.exception(HARDFAULT)
        self.poll()

    # ---- one context: the thread, or one call of a handler ----------------------------------------------
    # ---- 문맥 하나는 스레드 또는 핸들러 호출 한 번이다.

    def context(self, key, saved):
        """Pick, record and execute operations.  'saved' is the state the handler returns to."""
        script = self.scripts[key] = []
        outer, self.base = self.base, self.sp[0]
        while self.budget > 0 and (not saved or self.rng.random() < 0.75):
            self.budget -= 1
            name, args = self.choose(saved)
            script.append((name, args))
            getattr(self, 'do_' + name)(*args)
        if saved:                                                         # drop what is left on the stack
            # 스택에 남은 내용을 버린다.
            script.append(('end', (self.base - self.sp[0], self.rng.randrange(2))))
            self.sp[0] = self.base
        self.base = outer

    def choose(self, saved):
        rng, thread = self.rng, not saved
        roll = rng.randrange(100)
        word = rng.getrandbits(32)
        if self.extension and rng.random() < 0.06 or not self.privileged() and rng.random() < 0.3:
            return ('msr', ('control', word)) if self.privileged() else ('svc', ())
        few = sum({1 << rng.randrange(32) for _ in range(rng.randrange(1, 4))})
        if self.sleepy and rng.random() < 0.4:
            return self.choose_sleep(word)
        if roll < 14:
            return 'write', ('ICSR', self.icsr_value(rng), word)
        if roll < 42:
            return 'write', (rng.choice(('NVIC_ISPR', 'NVIC_ISPR', 'NVIC_ICPR', 'NVIC_ISER', 'NVIC_ICER')), few, word)
        if roll < 55:
            return 'read', (rng.choice(['ICSR', 'NVIC_ISPR', 'NVIC_ICPR', 'NVIC_ISER', 'NVIC_ICER', 'SHPR2', 'SHPR3', 'SCR',
                                        'SHCSR', rng.choice(IPRS)]),)
        if roll < 63:
            return 'mrs', (rng.choice(('ipsr', 'epsr', 'iepsr', 'primask', 'control', 'msp', 'psp')),)
        if roll < 73:
            return rng.choice((('cps', (0,)), ('cps', (0,)), ('cps', (1,)), ('msr', ('primask', word))))
        if roll < 76:
            return 'msr', (rng.choice(('ipsr', 'epsr', 'iepsr')), word)   # ignored
                # 무시한다.
        if roll < 84 and (self.execution_priority() >= 0 or self.lockups and rng.random() < 0.1):
            return rng.choice((('svc', ()), ('svc', ()), ('svc', ()), ('udf', ()), ('bkpt', ())))
        if roll < 88:
            return 'msr', ('control', word)
        if roll < 92:
            bank = int(self.spsel and not self.ipsr)
            limit = self.base if saved else (self.top, self.psp_top)[bank]
            return 'move_sp', (4 if self.sp[bank] < limit and rng.random() < 0.5 else -4,)
        if roll < 94 and not (self.spsel if thread else self.thread_on_psp):
            return 'msr', ('psp', self.psp_top - rng.randrange(0x100))    # no frame is on the process stack
                # 프로세스 스택에 프레임이 없다.
        if roll < 95 and thread and self.spsel:
            return 'msr', ('msp', self.top - rng.randrange(0x100))        # nothing is on the main stack
                # 메인 스택이 비어 있다.
        if roll < 97 and thread and not self.pending & {SVCALL, PENDSV, SYSTICK}:
            return 'write', (rng.choice(('SHPR2', 'SHPR3')), word, word ^ M32)
        if roll < 98:
            return 'write', ('SHCSR', word, word >> 1)
        return self.choose_sleep(word)

    def choose_sleep(self, word):
        """An operation around sleeping; seldom one that sleeps for ever."""
        rng = self.rng
        choices = [('cps', (1,)), ('cps', (rng.randrange(2),))]
        if self.events:
            choices += [('sev', ()), ('write', ('SCR', word & (M32 if rng.random() < 0.1 else ~2), word))]
            if self.event or rng.random() < 0.02:
                choices += [('wfe', ())] * 3
        if self.wakes(0) or rng.random() < 0.02:
            choices += [('wfi', ())] * 2
        return rng.choice(choices)

    def icsr_value(self, rng):
        value = rng.choice((0, 0, 1 << 28, 1 << 27)) | rng.choice((0, 0, 1 << 26, 1 << 25))
        return value | (1 << 31 if rng.random() < 0.12 else 0) | rng.getrandbits(25) & 0x01FFFFFF

    # ---- effects of the operations ----------------------------------------------------------------------
    # ---- 연산별 효과

    def do_write(self, reg, value, word):
        if self.privileged():
            self.write(reg, value)
            self.poll()
        else:                                     # the HardFault handler skips the store
                                                  # HardFault 핸들러가 저장 명령을 건너뛴다.
            self.synchronous(HARDFAULT)
        a, b, c = self.operands(word)
        self.log.append(flags(a, b) + a + b + c & M32)

    def write(self, reg, value):
        irqs = {16 + i for i in range(32) if value >> i & 1}
        if reg == 'NVIC_ISER':
            self.enabled |= irqs
        elif reg == 'NVIC_ICER':
            self.enabled -= irqs
        elif reg == 'NVIC_ISPR':
            self.pend(irqs)
        elif reg == 'NVIC_ICPR':
            self.pending -= irqs
        elif reg == 'ICSR':
            self.pend({n for bit, n in ((31, NMI), (28, PENDSV), (26, SYSTICK)) if value >> bit & 1})
            self.pending -= {n for bit, n in ((27, PENDSV), (25, SYSTICK)) if value >> bit & 1}
        elif reg == 'SHPR2':
            self.prio[SVCALL] = value >> 30
        elif reg == 'SHPR3':
            self.prio[PENDSV], self.prio[SYSTICK] = value >> 22 & 3, value >> 30
        elif reg == 'SCR':
            self.scr = value & 0x16
        elif reg == 'SHCSR':
            if value >> 15 & 1:
                self.pend({SVCALL})
            else:
                self.pending.discard(SVCALL)

    def pend(self, numbers):
        if self.scr & 0x10 and numbers - self.pending:                    # SEVONPEND
            # SEVONPEND 비트
            self.event = True
        self.pending |= numbers

    @staticmethod
    def operands(word):
        """Contents of r2, r3 and r12 around a write; their comparison sets the flags."""
        return word, word * 0x9E3779B1 & M32 if word & 1 else word, word * 0x85EBCA6B + 1 & M32

    def do_read(self, reg):
        if not self.privileged():                 # the HardFault handler skips the load: r0 is still the address
                                                  # HardFault 핸들러가 읽기 명령을 건너뛰어 r0에 주소가 그대로 남아 있다.
            self.synchronous(HARDFAULT)
            self.log.append(ADDRESS[reg])
            return
        number = lambda n: sum(1 << i for i in range(32) if 16 + i in n)  # noqa: E731
        pending = self.pending
        self.log.append({
            'NVIC_ISER': number(self.enabled), 'NVIC_ICER': number(self.enabled),
            'NVIC_ISPR': number(pending), 'NVIC_ICPR': number(pending),
            'SHPR2': self.prio[SVCALL] << 30, 'SHPR3': self.prio[SYSTICK] << 30 | self.prio[PENDSV] << 22,
            'SCR': self.scr, 'SHCSR': (SVCALL in pending) << 15,
            'ICSR': (NMI in pending) << 31 | (PENDSV in pending) << 28 | (SYSTICK in pending) << 26 |
                    any(n >= 16 for n in pending) << 22 | self.candidate() << 12 | self.ipsr,
            **{name: sum(self.prio[16 + 4 * i + j] << 8 * j + 6 for j in range(4)) for i, name in enumerate(IPRS)},
        }[reg])

    def do_mrs(self, reg):
        self.log.append({'control': self.spsel << 1 | self.npriv}.get(reg, 0) if not self.privileged() else
                        {'ipsr': self.ipsr, 'epsr': 0, 'iepsr': self.ipsr, 'primask': self.primask,
                         'control': self.spsel << 1 | self.npriv, 'msp': self.sp[0], 'psp': self.sp[1]}[reg])

    def do_msr(self, reg, value):
        if not self.privileged():
            return
        if reg == 'primask':
            self.primask = value & 1
        elif reg == 'control':
            self.npriv = value & 1 if self.extension else 0
            if not self.ipsr:                                             # SPSEL is ignored in handler mode
                # 핸들러 모드에서는 SPSEL을 무시한다.
                self.spsel = value >> 1 & 1
        elif reg == 'psp':
            self.sp[1] = value & ~3
        elif reg == 'msp':
            self.sp[0] = value & ~3
        self.poll()

    def do_cps(self, disable):
        if self.privileged():
            self.primask = disable
            self.poll()

    def do_svc(self):
        self.synchronous(SVCALL)

    def do_udf(self):
        self.synchronous(HARDFAULT)

    do_bkpt = do_udf

    def do_wfi(self):
        if not self.wakes(0):
            raise Idle
        self.poll()

    def do_wfe(self):
        if self.event:
            self.event = False
        elif not self.wakes(None):
            raise Idle

    def do_sev(self):
        self.event = True

    def do_move_sp(self, delta):
        self.sp[int(self.spsel and not self.ipsr)] += delta


def flags(a, b):
    """APSR after CMP a, b."""
    r = a - b & M32
    return r >> 31 << 31 | (r == 0) << 30 | (a >= b) << 29 | ((a ^ b) & (a ^ r)) >> 31 << 28


# ---- machine code ------------------------------------------------------------------------------------------
# ---- 기계어 코드

def emit(name, args):
    if name == 'write':
        reg, value, word = args
        a, b, c = Model.operands(word)
        return f"""    LI r0, {reg}
    LI r1, {value:#x}
    LI r2, {c:#x}
    mov r12, r2
    LI r2, {a:#x}
    LI r3, {b:#x}
    cmp r2, r3
    str r1, [r0]
    mrs r0, apsr
    add r0, r0, r2
    add r0, r0, r3
    add r0, r12
    OUT r0"""
    if name == 'read':
        return f"    LI r0, {args[0]}\n    ldr r0, [r0]\n    OUT r0"
    if name == 'mrs':
        return f"    mrs r0, {args[0]}\n    OUT r0"
    if name == 'msr':
        return f"    LI r0, {args[1] & M32:#x}\n    msr {args[0]}, r0\n    isb"
    if name == 'cps':
        return f"    cpsi{'d' if args[0] else 'e'} i"
    if name in ('svc', 'udf', 'bkpt'):
        return f"    {name} #0x31\n    nop"
    if name == 'move_sp':
        return f"    {'add' if args[0] > 0 else 'sub'} sp, #{abs(args[0])}"
    if name == 'end':
        drop = f"    add sp, #{args[0]}\n" if args[0] else ""
        return drop + ("    pop {r4, pc}" if args[1] else "    pop {r2, r3}\n    mov r4, r2\n    bx r3")
    return f"    {name}"


COMMON = """
handler:                            @ every exception: log the state after the entry, then run the next script
    mov r0, lr
    OUT r0
    mrs r0, ipsr
    OUT r0
    mrs r0, control
    OUT r0
    mrs r0, msp
    OUT r0
    mrs r0, psp
    OUT r0
    mrs r2, psp
    mov r0, lr
    lsrs r0, r0, #3                 @ C = EXC_RETURN bit 2: the frame is on the process stack
    bcs 1f
    mov r2, sp
1:  ldr r0, [r2, #28]
    LI r1, 0x0100033F
    ands r0, r1
    OUT r0
    mrs r3, ipsr
    cmp r3, #3
    bne 3f
    ldr r1, [r2, #24]               @ HardFault: if the stacked PC is the SVC, UDF, BKPT, STR or LDR, step over it
    ldrh r0, [r1]
    lsrs r0, r0, #8
    .irp code, 0xDF, 0xDE, 0xBE, 0x60, 0x68
    cmp r0, #\\code
    beq 2f
    .endr
    b 3f
2:  adds r1, #2
    str r1, [r2, #24]
3:  push {r4, lr}
    LI r0, counters
    lsls r3, r3, #2
    ldr r1, [r0, r3]
    adds r2, r1, #1
    str r2, [r0, r3]
    LI r0, scripts
    ldr r0, [r0, r3]
    lsls r1, r1, #2
    ldr r0, [r0, r1]
    bx r0
surplus:                            @ more calls than the model has seen
    MARK 0xDEAD0000
    EXIT
    .bss
counters: .space 4 * 48
    .text
"""


def source(model):
    prio, enabled, psp = model.init
    lines = ["reset:"]
    for reg, value in [('SHPR2', prio[SVCALL] << 30), ('SHPR3', prio[SYSTICK] << 30 | prio[PENDSV] << 22)] + \
            [(name, sum(prio[16 + 4 * i + j] << 8 * j + 6 for j in range(4))) for i, name in enumerate(IPRS)] + \
            [('NVIC_ISER', sum(1 << n - 16 for n in enabled))]:
        lines.append(f"    WRITE {reg}, {value:#x}")
    lines.append(f"    LI r0, {psp:#x}\n    msr psp, r0")
    lines += [emit(*op) for op in model.scripts['thread']]
    lines.append("    EXIT")
    table = {}
    for key, script in model.scripts.items():
        if key != 'thread':
            n, call = key
            label = f"s_{n}_{call}"
            table.setdefault(n, []).append(label)
            lines.append(f"    .thumb_func\n{label}:\n" + "\n".join(emit(*op) for op in script))
    lines.append("    .balign 4")
    lines += [f"t_{n}: .word " + ", ".join(labels + ['surplus + 1']) for n, labels in table.items()]
    lines.append("t_none: .word surplus + 1")
    lines.append("scripts: .word " + ", ".join(f"t_{n}" if n in table else "t_none" for n in range(48)))
    aliases = "\n".join(f"    .equ {name}, handler" for name in HANDLERS.values())
    return program(aliases + "\n" + COMMON + "\n".join(lines), set(HANDLERS.values()), stack=model.top)


def compare(checks, ident, model, rig, core, reason):
    got, want = rig.log[core], model.log
    if got == want and reason.startswith(model.outcome):
        return checks.check(True, ident, "")
    at = next((i for i, (g, w) in enumerate(zip(got, want)) if g != w), min(len(got), len(want)))
    return checks.check(False, ident, f"core {core}: outcome {reason!r}, model {model.outcome!r}; {len(got)} log words, model "
                        f"{len(want)}; first difference at {at}: {[hex(v) for v in got[max(0, at - 3):at + 4]]} instead of "
                        f"{[hex(v) for v in want[max(0, at - 3):at + 4]]}")


def run(out, quick):
    """Single programs in all three schedules, then several cores that run different programs side by side."""
    checks, count, entries, kinds = Checks("random exception programs vs model"), 150 if quick else 900, 0, {}
    for seed in range(count):
        model = Model(seed, sleepy=seed % 4 == 3, extension=seed % 5 > 2)
        extension = {'unprivileged': True} if model.extension else {}
        path = assemble(out, "random", source(model))
        entries += sum(model.calls.values()) + len(model.calls)
        kinds[model.outcome] = kinds.get(model.outcome, 0) + 1
        for options in ({}, {'schedule': 'cycles', 'vtor': True}, {'schedule': 'random', 'seed': seed, 'mpu': True}):
            if options and seed % 3:
                continue
            rig = Rig(path, **options, **extension)
            reason = rig.run(400000)
            compare(checks, f"random-{seed}{'-' + options['schedule'] if options else ''}", model, rig, 0, reason)
    for seed in range(count // 10):
        cores = 2 + seed % 3
        models = [Model(10000 + 10 * seed + i, ram=0x20000000 + 0x10000 * i, events=False, lockups=False) for i in range(cores)]
        paths = [assemble(out, f"random_core{i}", source(model), rom=0x10000 * i, ram=0x20000000 + 0x10000 * i)
                 for i, model in enumerate(models)]
        for schedule in ('lockstep', 'cycles', 'random'):
            rig = Rig(*paths, ncores=cores, bases=[0x10000 * i for i in range(cores)], schedule=schedule, seed=seed + 1)
            reason = rig.run(2000000)
            want = 'done' if all(model.outcome == 'done' for model in models) else 'idle'
            checks.equal(reason, want, f"random-{seed}-{cores}-cores-{schedule}", "end of the run")
            for i, model in enumerate(models):
                compare(checks, f"random-{seed}-{cores}-cores-{schedule}", model, rig, i, model.outcome)
    checks.note(f"{count} random programs, {entries} exceptions, outcomes {kinds}")
    return [checks]
