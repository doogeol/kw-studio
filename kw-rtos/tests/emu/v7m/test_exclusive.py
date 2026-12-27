"""LDREX and STREX: the monitor inside a core, two cores with a global monitor on the bus, and two cores without one."""
import os

from . import world
from .rig import attempt, run_all

COUNTER, SCRATCH, ROUNDS = 0x20008000, 0x20009000, 200
FIRMWARE = """
    .syntax unified
    .thumb
    .section .vectors, "a"
    .word 0x20004000, park + 1
    .rept 62
    .word handler + 1
    .endr
    .text
park:
    b park
handler:                            @ its own STREX, without an LDREX: the entry has cleared the monitor
    ldr r12, =0x20009000
    strex r0, r12, [r12]
    str r0, [r12, #4]
    bx lr
%s
one:                                @ single steps of the directed cases; r1 the address, r2 the value
    ldrex r0, [r1]
    strex r3, r2, [r1]
    strex r4, r2, [r1]
cleared:
    ldrex r0, [r1]
    clrex
    strex r3, r2, [r1]
interrupted:
    ldrex r0, [r1]
    nop
    nop
    strex r3, r2, [r1]
offset:
    ldrex r0, [r1, #1020]
    strex r3, r2, [r1, #1020]
bytes:
    ldrexb r0, [r1]
    strexb r3, r2, [r1]
    ldrexh r0, [r1]
    strexh r3, r2, [r1]
plain:
    str r2, [r1]
    b park
load:
    ldr r2, [r1]
    b park
    .ltorg
""" % ''.join(f"""
count{suffix}:                      @ r1 the counter, r5 rounds
    ldrex{suffix} r0, [r1]
    adds r0, #1
    strex{suffix} r2, r0, [r1]
    cmp r2, #0
    bne count{suffix}
    subs r5, #1
    bne count{suffix}
    b park
""" for suffix in ('', 'b', 'h'))


class Pair:
    """Two cores with one memory; the test says which one steps."""

    def __init__(self, out, cores=2, **options):
        self.m = m = world.machine(cores, **options)
        m.map_rom(world.ROM, 0x4000)
        m.map_ram(world.RAM, world.RAM_SIZE)
        self.elf = m.load_elf(world.assemble(out, 'exclusive', FIRMWARE))
        m.reset()

    def address(self, label):
        return self.elf.symbol(label) & ~1

    def place(self, core, label, **registers):
        cpu = self.m.cores[core]
        cpu.pc = self.address(label)
        cpu.xpsr = 0x01000000
        cpu.sp = 0x20004000 - 0x800 * core
        for name, value in registers.items():
            cpu.regs[int(name[1:])] = value

    def step(self, core, count=1):
        for number, cpu in enumerate(self.m.cores):
            cpu.halted = number != core
        for _ in range(count):
            self.m.step()


def test_local(group, out):
    def fresh(label):
        pair = Pair(out, 1)
        pair.m.write32(COUNTER, 5)
        pair.place(0, label, r1=COUNTER, r2=7, r3=99, r4=99)
        return pair, pair.m.cores[0]

    def pairs():
        pair, cpu = fresh('one')
        pair.step(0, 2)
        group.equal((cpu.regs[0], cpu.regs[3], pair.m.read32(COUNTER)), (5, 0, 7), "ldrex, strex: old value, status 0, memory")
        cpu.regs[2] = 8
        pair.step(0)
        group.equal((cpu.regs[4], pair.m.read32(COUNTER)), (1, 7), "a second strex: status 1, memory as it was")

    def clrex():
        pair, cpu = fresh('cleared')
        pair.step(0, 3)
        group.equal((cpu.regs[3], pair.m.read32(COUNTER)), (1, 5), "ldrex, clrex, strex: status 1, nothing stored")

    def interrupt():
        for pend in False, True:
            pair, cpu = fresh('interrupted')
            pair.step(0, 1)
            if pend:
                cpu.set_pending(-2)                 # PendSV needs no enabling
                                                    # PendSV는 따로 활성화하지 않아도 된다.
            pair.m.run(40, until=pair.address('offset'))
            group.equal((cpu.regs[3], pair.m.read32(COUNTER)), (1, 5) if pend else (0, 7),
                        f"ldrex, {'an exception, ' if pend else ''}strex: status, memory")
            if pend:
                group.equal((pair.m.read32(SCRATCH), pair.m.read32(SCRATCH + 4)), (0, 1), "strex in the handler after ldrex in the thread")

    def forms():
        pair, cpu = fresh('offset')
        pair.m.write32(COUNTER + 1020, 0x99887766)
        pair.step(0, 2)
        group.equal((cpu.regs[0], cpu.regs[3], pair.m.read32(COUNTER + 1020)), (0x99887766, 0, 7), "ldrex, strex with an offset")
        pair, cpu = fresh('bytes')
        pair.m.write32(COUNTER, 0xF1F2F3F4)
        cpu.regs[2] = 0xAABBCCDD
        pair.step(0, 2)
        group.equal((cpu.regs[0], cpu.regs[3], pair.m.read32(COUNTER)), (0xF4, 0, 0xF1F2F3DD), "ldrexb, strexb")
        pair.step(0, 2)
        group.equal((cpu.regs[0], cpu.regs[3], pair.m.read32(COUNTER)), (0xF3DD, 0, 0xF1F2CCDD), "ldrexh, strexh")

    for case in pairs, clrex, interrupt, forms:
        attempt(group, case.__name__, case)


def test_two_cores(group, out):
    """Core 0: LDREX; core 1: something; core 0: STREX.  Only a monitor on the bus sees what core 1 does."""
    def scene(monitor, label, steps, address=COUNTER, own_first=False):
        pair = Pair(out, 2, global_monitor=monitor)
        pair.m.write32(COUNTER, 5)
        pair.place(0, 'one', r1=COUNTER, r2=70, r3=99)
        pair.place(1, label, r1=address, r2=60, r3=99)
        pair.step(0)
        pair.step(1, steps)
        pair.step(0)
        first, second = pair.m.cores
        return first.regs[3], second.regs[3], pair.m.read32(COUNTER)

    cases = [('a store of the other core', 'plain', 1, COUNTER, (1, 99, 60), (0, 99, 70)),
             ('a load of the other core', 'load', 1, COUNTER, (0, 99, 70), (0, 99, 70)),
             ('LDREX of the other core', 'one', 1, COUNTER, (0, 99, 70), (0, 99, 70)),
             ('LDREX and STREX of the other core', 'one', 2, COUNTER, (1, 0, 60), (0, 0, 70)),
             ('a store of the other core far away', 'plain', 1, SCRATCH, (0, 99, 70), (0, 99, 70))]
    for what, label, steps, address, watched, blind in cases:
        for monitor, want in (True, watched), (False, blind):
            attempt(group, what, lambda: group.equal(scene(monitor, label, steps, address), want,
                                                     f"{what}, global monitor {monitor}: status of core 0, of core 1, memory"))


def test_counters(group, out):
    schedules = [('lockstep', 1), ('cycles', 1)] + [('random', seed) for seed in range(1, 5)]
    for suffix, limit in ('', 1 << 32), ('b', 1 << 8), ('h', 1 << 16):
        lost = 0
        for monitor in True, False:
            for schedule, seed in schedules:
                def case():
                    nonlocal lost
                    pair = Pair(out, 2, global_monitor=monitor, schedule=schedule, seed=seed)
                    for core in 0, 1:
                        pair.place(core, 'count' + suffix, r1=COUNTER, r5=ROUNDS)
                    park = pair.address('park')
                    pair.m.run(100_000, until=lambda m: all(cpu.pc == park for cpu in m.cores))
                    total = pair.m.read32(COUNTER)
                    if monitor:
                        group.equal(total, 2 * ROUNDS % limit, f"ldrex{suffix} counter, {schedule} {seed}, with a global monitor")
                    else:
                        lost += total != 2 * ROUNDS % limit
                attempt(group, f"counter{suffix} {schedule} {seed} {monitor}", case)
        group.check(lost, f"ldrex{suffix} counter without a global monitor: some schedule must lose an update")


def run(out, quick, seed=1):
    os.makedirs(out, exist_ok=True)
    return run_all("v7m exclusive access", out, test_local, test_two_cores, test_counters)
