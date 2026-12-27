"""Software locks on clock-synchronous cores: which ones make progress, and is the counter exact?

The programs are in locks.c.  Without SysTick, devices or random numbers a machine is a finite deterministic system,
so 'livelock' is not a guess after a long wait: when the complete state of the machine (registers of all cores and
RAM, clocks excluded) comes back after some steps and nobody has entered the critical section in between, it will
come back for ever.
"""
import itertools

from . import common, refmodel
from .common import RAM, Group

NCORES, RAM_SIZE = 3, 0x1000
LEVELS = ('-O0', '-Os', '-O2')


def build(out, level, ncores=NCORES):
    return common.compile_c(out, f"locks{ncores}", ["locks.c"], "bare.ld", level, defines=[f"-DNCORES={ncores}"])


def start(elf_path, worker, rounds, ncores=NCORES, delays=None, **options):
    """All cores at the first instruction of the same worker function; core i starts delays[i] steps later."""
    machine = common.Machine(ncores, **options)
    machine.map_rom(0, 0x8000)
    machine.map_ram(RAM, RAM_SIZE)
    machine.map_mmio(0x40002000, 4)               # ignored, see test_semaphore()
                                                  # 무시한다. test_semaphore()를 본다.
    elf = machine.load_elf(elf_path)
    machine.write32(4, elf.symbol("worker_" + worker))
    machine.write32(elf.symbol("rounds"), rounds)
    machine.reset()
    for cpu in machine.cores:
        cpu.regs[0], cpu.sp = cpu.index, RAM + RAM_SIZE - 0x100 * cpu.index
    if delays:
        for step in range(max(delays)):
            for cpu, delay in zip(machine.cores, delays):
                cpu.halted = delay > step
            machine.step()
        for cpu in machine.cores:
            cpu.halted = False
    return machine, elf


def snapshot(machine):
    return [common.core_state(cpu) for cpu in machine.cores], machine.read_bytes(RAM, RAM_SIZE)


def find_livelock(machine, limit):
    """(first step of the endless loop, its length in steps), or None when all cores have gone to sleep."""
    seen = {}
    while machine.steps < limit:
        if all(cpu.sleeping for cpu in machine.cores):
            return None
        key = hash(repr(snapshot(machine)))
        if key in seen:                           # confirm it with the states themselves, not only their hashes
                                                  # 해시뿐 아니라 상태 자체도 확인한다.
            before, period = snapshot(machine), machine.steps - seen[key]
            for _ in range(period):
                machine.step()
            if snapshot(machine) == before:
                return seen[key], period
        seen[key] = machine.steps
        machine.step()
    raise RuntimeError(f"neither finished nor periodic after {limit} steps")


def describe(machine, elf):
    where = ', '.join(f"core {cpu.index} at {machine.symbolize(cpu.pc)}" for cpu in machine.cores)
    flags = [machine.read32(elf.symbol('flag') + 4 * i) for i in range(len(machine.cores))]
    return f"{where}; flag[] = {flags}"


def test_livelock(out, quick):
    """The lock 'set my flag, look, retreat if another flag is set, retry' with every core starting in step 0."""
    group = Group("lock: retreat and retry")
    for level in LEVELS:
        path = build(out, level)
        for schedule in ('lockstep', 'cycles'):
            for worker in ('sum', 'naive', 'early'):
                machine, elf = start(path, worker, 10000, schedule=schedule)
                found = find_livelock(machine, 200000) if worker == 'sum' else None
                counter = elf.symbol("counter")
                if worker == 'sum':               # identical path on every core: must never make progress
                                                  # 모든 코어의 경로가 같아 절대 진행되면 안 된다.
                    group.check(found and machine.read32(counter) == 0, f"{worker} {level} {schedule}: {found}")
                    prefix, period = found
                    group.note(f"{worker} {level} {schedule}: livelock from step {prefix} on, period {period} steps, counter 0 of "
                               f"{NCORES * 10000}; {describe(machine, elf)}")
                    machine.run(200000 if quick else 1000000)
                    group.equal(machine.read32(counter), 0, f"{worker} {level} {schedule}: no progress in {machine.steps} steps")
                else:
                    # The path depends on the core: look what the compiler made of it.  Whether these two locks make progress is
                    # informational, no outcome of that is a failure: a livelock (from which step, how long), the end after so many
                    # steps, neither of the two within the limit.  Checked is what holds in all cases: the lock excludes, and if
                    # the cores finish, no increment is lost.
                    # 경로가 코어마다 달라 컴파일러가 만든 코드를 살펴본다. 두 잠금이 진행되는지는 참고용이다. 라이브락(시작
                    # 단계와 지속 시간), 일정 단계 후 종료, 한도 안에 둘 다 발생하지 않음 중 어떤 결과도 실패로 보지 않는다. 모든
                    # 경우에 성립해야 할 상호 배제와, 코어가 끝났다면 증가분 손실이 없는지를 검사한다.
                    try:
                        small, elf = start(path, worker, 20, schedule=schedule)
                        found = find_livelock(small, 100000)
                    except RuntimeError as error:
                        found = str(error)
                    count, violations = (small.read32(elf.symbol(name)) for name in ("counter", "violations"))
                    group.check(not violations and (found is not None or count == NCORES * 20),
                                f"{worker} {level} {schedule}: {found}, counter {count}, {violations} violations")
                    group.note(f"{worker} {level} {schedule}: " + (found if isinstance(found, str) else
                               f"livelock from step {found[0]} on, period {found[1]}, counter "
                               f"{count} of {NCORES * 20}; {describe(small, elf)}" if found else
                               f"finishes in step {small.steps} (by luck of the path lengths), counter {count}"))
    return group


def test_phases(out, quick):
    """Do the cores have to start in the same step for that?  All start phases within one round of the retry loop."""
    group = Group("lock: start phases")
    span = 5 if quick else 13
    for level in ('-Os', '-O2'):
        path = build(out, level)
        for worker in ('sum', 'naive', 'early', 'burns_lynch'):
            dead, late, total = 0, 0, 0
            for delays in itertools.product((0,), range(span), range(span)):
                machine, elf = start(path, worker, 3, delays=delays)
                total += 1
                if find_livelock(machine, 50000):
                    dead += 1
                    late += machine.read32(elf.symbol("counter")) > 0
                else:
                    group.equal(machine.read32(elf.symbol("counter")), NCORES * 3, f"{worker} {level} {delays}: counter")
            group.note(f"{worker} {level}: {dead} of {total} start phases end in a livelock ({late} of them after the lock has "
                       "worked at least once)")
            if worker == 'burns_lynch':
                group.equal(dead, 0, f"{worker} {level}: progress from every start phase")
            if worker == 'sum':
                group.check(dead > 0, f"{worker} {level}: some start phases must livelock")
    return group


def test_random_escape(out, quick):
    """With an irregular interleaving the same lock does make progress, and it does exclude."""
    group = Group("lock: random schedule")
    path, rounds = build(out, '-Os'), 200 if quick else 2000
    for seed in (1, 2, 3):
        machine, elf = start(path, 'sum', rounds, schedule='random', seed=seed)
        reason = machine.run(50_000_000)
        group.equal((reason, machine.read32(elf.symbol("counter")), machine.read32(elf.symbol("violations"))),
                    ('idle', NCORES * rounds, 0), f"sum -Os random, seed {seed}: finishes with an exact counter")
        group.note(f"sum -Os random, seed {seed}: {NCORES * rounds} increments in {machine.steps} steps")
    return group


def test_burns_lynch(out, quick):
    """Retreat only for lower numbered cores, wait for higher ones: progress and an exact counter, always."""
    group = Group("lock: Burns-Lynch")
    rounds = 1000 if quick else 10000
    for level in LEVELS:
        path = build(out, level)
        for schedule, seed in (('lockstep', 1), ('cycles', 1), ('random', 1), ('random', 2), ('random', 0xC0FFEE)):
            if level != '-Os' and seed != 1:
                continue
            machine, elf = start(path, 'burns_lynch', rounds, schedule=schedule, seed=seed)
            reason = machine.run(100_000_000)
            words = [machine.read32(elf.symbol(name)) for name in ('counter', 'violations')]
            group.equal((reason, *words), ('idle', NCORES * rounds, 0),
                        f"burns_lynch {level} {schedule} (seed {seed}): {NCORES} x {rounds} increments, none lost")
            group.note(f"burns_lynch {level} {schedule} (seed {seed}): {words[0]} increments, {words[1]} violations, "
                       f"{machine.steps} steps")
    # The same harness without a lock has to lose updates, or the checks above prove nothing.
    # 같은 테스트 환경에서 잠금을 빼면 갱신이 유실돼야 한다. 그렇지 않으면 위 검사로 아무것도 입증할 수 없다.
    path = build(out, '-Os')
    for schedule in ('lockstep', 'cycles', 'random'):
        machine, elf = start(path, 'none', rounds, schedule=schedule)
        machine.run(100_000_000)
        count, violations = (machine.read32(elf.symbol(name)) for name in ('counter', 'violations'))
        group.check(rounds <= count < NCORES * rounds and violations, f"no lock, {schedule}: updates must get lost ({count})")
        group.note(f"no lock, {schedule}: {count} of {NCORES * rounds} increments survive")
    # From outside: never two cores between the entry of critical_section() and its return.
    # 외부에서 볼 때 critical_section() 진입과 반환 사이에 코어 두 개가 동시에 있으면 안 된다.
    machine, elf = start(path, 'burns_lynch', 100)
    first = elf.symbol("critical_section") & ~1
    last, inside, worst = first + elf.sizes["critical_section"], set(), 0

    def watch(core, pc, text):
        nonlocal worst
        (inside.add if first <= pc < last else inside.discard)(core)
        worst = max(worst, len(inside))
    machine.trace = watch
    machine.run(10_000_000)
    group.equal((worst, machine.read32(elf.symbol("counter"))), (1, 300), "burns_lynch: at most one core is inside at any time")
    return group


def test_fairness(out, quick):
    """Burns-Lynch guarantees progress, not fairness: who gets the lock while everybody wants it all the time?"""
    group = Group("lock: fairness of Burns-Lynch")
    rounds = 300 if quick else 2000
    for level, schedule in itertools.product(('-Os', '-O2'), ('lockstep', 'cycles', 'random')):
        machine, elf = start(build(out, level), 'burns_lynch', rounds, schedule=schedule)
        entry, entered, last, longest, first = elf.symbol("critical_section") & ~1, [0] * NCORES, [0] * NCORES, [0] * NCORES, None

        def watch(core, pc, text):
            if pc == entry:
                entered[core] += 1
                longest[core], last[core] = max(longest[core], machine.steps - last[core]), machine.steps
        machine.trace = watch
        while machine.run(1000) != 'idle':
            if first is None and max(entered) == rounds:
                first = machine.steps, entered[:]
        group.equal(entered, [rounds] * NCORES, f"{level} {schedule}: in the end every core has had its turns")
        group.note(f"{level} {schedule}: when the first core is through with its {rounds} rounds (step {first[0]}), the cores have entered "
                   f"{first[1]} times; longest wait of each core: {longest} steps")
    return group


def test_semaphore(out, quick):
    """A device whose read has a side effect: the cores reach it one after the other, also within a step."""
    group = Group("lock: hardware semaphore")
    rounds, path = 500 if quick else 10000, build(out, '-Os')
    for schedule in ('lockstep', 'cycles', 'random'):
        machine, elf = start(path, 'semaphore', rounds, schedule=schedule)
        owner, denied = [None], [0]

        def take(addr, size, core):
            if owner[0] is None:
                owner[0] = core
                return 0
            denied[0] += 1
            return 1

        def give(addr, size, value, core):
            group.check(owner[0] == core, f"{schedule}: core {core} gives back what core {owner[0]} holds") if owner[0] != core else None
            owner[0] = None
        device = machine.bus.find(0x40002000)
        device.read, device.write = take, give
        reason = machine.run(50_000_000)
        group.equal((reason, machine.read32(elf.symbol("counter")), machine.read32(elf.symbol("violations"))),
                    ('idle', NCORES * rounds, 0), f"{schedule}: every increment counts")
        group.note(f"{schedule}: {NCORES * rounds} increments in {machine.steps} steps, {denied[0]} attempts denied")
    return group


def test_against_model(out, quick):
    """The same programs in an interpreter that shares no code with kwemu: identical traces and memory."""
    group = Group("lock: kwemu vs reference model")
    steps = 3000 if quick else 20000
    for level, worker, schedule in itertools.product(LEVELS, ('sum', 'naive', 'early', 'burns_lynch', 'none'), ('lockstep', 'cycles', 'random')):
        machine, elf = start(build(out, level), worker, 50, schedule=schedule, seed=7)
        memory = refmodel.Memory({0: machine.read_bytes(0, 0x8000), RAM: machine.read_bytes(RAM, RAM_SIZE), 0x40002000: bytes(4)})
        cores = [refmodel.Core(memory, cpu.regs) for cpu in machine.cores]
        trace = []
        machine.trace = lambda core, pc, text: trace.append((core, pc))
        for _ in range(steps):
            machine.step()
        if schedule == 'random':
            wrong = refmodel.replay(cores, trace)
        else:
            want = refmodel.run(cores, schedule, steps)
            wrong = None if trace == want else next((i for i, (a, b) in enumerate(zip(trace, want)) if a != b), min(len(trace), len(want)))
        group.equal(wrong, None, f"{worker} {level} {schedule}: {len(trace)} instructions, first difference")
        group.equal([core.r for core in cores], [cpu.regs for cpu in machine.cores], f"{worker} {level} {schedule}: registers")
        group.check(memory.regions[RAM] == machine.read_bytes(RAM, RAM_SIZE), f"{worker} {level} {schedule}: memory")
    return group


def run(out, quick):
    return [test_livelock(out, quick), test_phases(out, quick), test_random_escape(out, quick), test_burns_lynch(out, quick),
            test_fairness(out, quick), test_semaphore(out, quick), test_against_model(out, quick)]
