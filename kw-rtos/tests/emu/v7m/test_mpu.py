"""The protection unit: random regions against a model of B3.5, and the faults that it raises on stacking and unstacking.

Eight regions, sub-regions, all access rights, with and without the default map behind them; loads, stores and jumps, with
and without privilege, and LDRT / STRT, which have no privilege in either case.
"""
import os
import random

from . import world
from .rig import AREA, EXCEPTIONS, FAULTS, IPR, ISER, MSP, PORT, PSP, SHCSR, SHPR, CaseError, Rig, attempt
from .world import EmuError, harness

TYPE, CTRL, RNR, RBAR, RASR = 0xE000ED90, 0xE000ED94, 0xE000ED98, 0xE000ED9C, 0xE000EDA0
WINDOW, WINDOW_SIZE = AREA, 0x4000                  # filled with BX LR; the random regions lie around it
                                                    # BX LR로 채우며 주변에 무작위 영역을 둔다.
ENABLE, HFNMIENA, PRIVDEFENA = 1, 2, 4
NONE, READ, WRITE = 0, 1, 3
RIGHTS = {0: (NONE, NONE), 1: (WRITE, NONE), 2: (WRITE, READ), 3: (WRITE, WRITE), 5: (READ, NONE), 6: (READ, READ), 7: (READ, READ)}
CODE = """
load:
    ldr r0, [r4]
    b.w finish
store:
    str r0, [r4]
    b.w finish
load_t:
    ldrt r0, [r4]
    b.w finish
store_t:
    strt r0, [r4]
    b.w finish
jump:
    ldr lr, =finish + 1
    orr r5, r4, #1
    bx r5
pend:
    ldr r5, =0xE000E200
    movs r4, #1
    str r4, [r5]
    dsb
    isb
    b.w finish
return_to:                          @ handler: PSP to r4 and back
    msr psp, r4
    bx lr
call:
    svc #0
    b.w finish
masked:                             @ at priority -1; r4 an address that the regions forbid
    cpsid f
    ldr r0, [r4]
    cpsie f
    b.w finish
"""


class Region:
    def __init__(self, base, size, rights, never=0, off=0):
        """`size`: the exponent; `off`: the sub-regions that do not belong to it."""
        self.base, self.size, self.rights, self.never, self.off = base >> size << size, size, rights, never, off

    def registers(self, number):
        return self.base | 1 << 4 | number, self.never << 28 | self.rights << 24 | 1 << 17 | self.off << 8 | self.size - 1 << 1 | 1

    def holds(self, address):
        if address >> self.size != self.base >> self.size:
            return False
        return self.size < 8 or not self.off >> (address >> self.size - 3 & 7) & 1


FIXED = {5: Region(0x20000000, 14, 3), 6: Region(PORT, 5, 3, 1), 7: Region(0, 17, 6)}   # stacks, the recorder's device, the code
    # 스택, 기록 장치, 코드


def allowed(regions, control, address, privileged, kind):
    """`kind`: 'r', 'w' or 'x'.  The region with the highest number counts."""
    if not control & ENABLE:
        return True
    for number in sorted(regions, reverse=True):
        region = regions[number]
        if region.holds(address):
            right = RIGHTS[region.rights][0 if privileged else 1]
            return right == WRITE if kind == 'w' else right != NONE and not (kind == 'x' and region.never)
    return bool(control & PRIVDEFENA) and privileged


def program(rig, regions, control, alias=False):
    """Writes the regions, with RBAR.VALID and also through the alias registers."""
    for number in range(8):
        if number in regions:
            base, attributes = regions[number].registers(number)
            shift = 8 * (number % 4) if alias else 0
            rig.poke(RBAR + shift, base)
            rig.poke(RASR + shift, attributes)
        else:
            rig.poke(RNR, number)
            rig.poke(RASR, 0)
    rig.poke(CTRL, control)


def random_regions(rng):
    regions = dict(FIXED)
    for number in range(5):
        if rng.random() < 0.7:
            size = rng.choice((5, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 29))
            regions[number] = Region(WINDOW + rng.randrange(WINDOW_SIZE), size, rng.choice(tuple(RIGHTS)), rng.randrange(2),
                                     rng.choice((0, 0, rng.randrange(256))) if size >= 8 else 0)
    return regions


def interesting(rng, regions):
    """An address near an edge of a region or a sub-region."""
    own = [region for number, region in regions.items() if number < 5]
    if own and rng.random() < 0.8:
        region = rng.choice(own)
        address = region.base + rng.randrange(9) * max(1 << region.size - 3, 4) + rng.choice((-4, 0, 4))
        if WINDOW <= address < WINDOW + WINDOW_SIZE:
            return address
    return WINDOW + 4 * rng.randrange(WINDOW_SIZE // 4)


def test_model(group, rig, count, probes, rng):
    refused = 0
    for number in range(count):
        regions, control = random_regions(rng), rng.choice((ENABLE, ENABLE, ENABLE | PRIVDEFENA, ENABLE | PRIVDEFENA, PRIVDEFENA))
        rig.reset()
        rig.m.write_bytes(WINDOW, b'\x70\x47' * (WINDOW_SIZE // 2))
        rig.poke(SHCSR, FAULTS)
        program(rig, regions, control, number % 2)
        for _ in range(probes):
            address, label = interesting(rng, regions), rng.choice(('load', 'store', 'load_t', 'store_t', 'jump', 'load', 'store', 'jump'))
            privileged = rng.randrange(2)
            kind = {'l': 'r', 's': 'w', 'j': 'x'}[label[0]]
            want = allowed(regions, control, address, privileged and not label.endswith('_t'), kind)
            refused += not want
            what = f"{label} {address:#x}, privileged {privileged}, CTRL {control}, regions " + \
                ', '.join(f"{n}: {r.base:#x} 2^{r.size} AP {r.rights} XN {r.never} SRD {r.off:#x}" for n, r in regions.items() if n < 5)
            rig.values, rig.done = [], None
            try:
                record = rig.go(label, {0: 0x47704770, 4: address}, control=2 | (not privileged))
            except (EmuError, CaseError) as error:
                group.check(False, f"{what}: {error}")
                break
            cause = (4, 1, address) if kind == 'x' else (4, 0x82, address)
            got = None if record.done is not None else (record.ipsr, record.cfsr, rig.frame(record)[6] if kind == 'x' else record.mmfar)
            group.check(got == (None if want else cause), f"{what}: {'allowed' if got is None else got}, expected "
                        f"{'allowed' if want else cause}")
            if got is not None:                     # out of the handler: a new start, the regions stay
                                                    # 핸들러를 빠져나와 새로 시작한다. 영역은 그대로 둔다.
                rig.cpu.reset()
                rig.poke(SHCSR, FAULTS)
                rig.poke(0xE000ED28, 0xFFFFFFFF)
                program(rig, regions, control, number % 2)
    return refused


def test_directed(group, rig):
    def fresh(regions, control=ENABLE, shcsr=FAULTS):
        rig.reset()
        rig.poke(SHCSR, shcsr)
        rig.poke(ISER, 1)
        program(rig, {**FIXED, **regions}, control)

    def registers():
        rig.reset()
        group.equal(rig.peek(TYPE), 0x800, "MPU_TYPE: eight regions, unified")
        group.equal(rig.peek(CTRL), 0, "MPU_CTRL after reset")
        rig.poke(RNR, 3)
        rig.poke(RBAR, AREA | 0x15)                 # VALID: selects region 5
                                                    # VALID로 영역 5를 선택한다.
        group.equal((rig.peek(RNR), rig.peek(RBAR)), (5, AREA | 5), "RBAR with VALID changes RNR; VALID reads as 0")
        rig.poke(RBAR, 0x20001000)
        group.equal(rig.peek(RBAR), 0x20001005, "RBAR without VALID: the region in RNR")
        rig.poke(RNR, 3)
        group.equal(rig.peek(RBAR) & ~31, 0, "the other region is as it was")

    def stacking():
        for shcsr, exception, hfsr in (FAULTS, 4, 0), (0, 3, 0x40000000):
            fresh({0: Region(AREA, 8, 6)}, shcsr=shcsr)
            rig.poke(IPR, 0x80, 1)
            record = rig.go('pend', psp=AREA + 0x80)
            group.equal((record.ipsr, record.cfsr, record.hfsr), (exception, 0x10, hfsr), "stacking into a read-only region: MSTKERR")
            fresh({0: Region(AREA, 8, 0)}, shcsr=shcsr)
            rig.hook(11, 'return_to')
            record = rig.go('call', {4: AREA + 0x80})
            group.equal((record.ipsr, record.cfsr, record.hfsr), (exception, 0x08, hfsr), "unstacking from a closed region: MUNSTKERR")

    def unprivileged_stack():
        fresh({0: Region(AREA, 8, 1)})              # the frame is pushed with the rights of the thread
                                                    # 스레드 권한으로 프레임을 스택에 쌓는다.
        record = rig.go('pend', psp=AREA + 0x80, control=2)
        group.equal(record.ipsr, 16, "stacking of a privileged thread into a privileged region")
        fresh({0: Region(AREA, 8, 1)})
        rig.hook(11, 'return_to')
        record = rig.go('call', {4: AREA + 0x80}, control=3)
        group.equal((record.ipsr, record.cfsr), (4, 0x08), "unstacking for an unprivileged thread from a privileged region")

    def fault_masked():
        fresh({0: Region(AREA, 8, 0)}, ENABLE)
        record = rig.go('masked', {4: AREA})
        group.check(record.done is not None, f"HFNMIENA 0: no protection at priority -1: {record}")
        fresh({0: Region(AREA, 8, 0)}, ENABLE | HFNMIENA)
        group.raises(lambda: rig.go('masked', {4: AREA}), 'ockup', "HFNMIENA 1: a refused load at priority -1")

    def system_code():
        fresh({0: Region(0xE0200000, 21, 3, 0)})    # from 0xE0000000 up no region can allow execution
                                                    # 0xE0000000부터는 어떤 영역도 실행을 허용할 수 없다.
        record = rig.go('jump', {4: 0xE0200800})
        group.equal((record.ipsr, record.cfsr), (4, 1), f"jump into system memory with XN = 0: {EXCEPTIONS[4]}, IACCVIOL")

    def overlap():
        """Halves of an unaligned word on both sides of an edge: either one refuses it."""
        for address in AREA + 0xFE, AREA + 0x1FE:
            fresh({0: Region(AREA + 0x100, 8, 3)})
            record = rig.go('load', {4: address})
            group.equal((record.ipsr, record.cfsr & 0x7F), (4, 2), f"unaligned load at {address:#x} over the edge of a region")

    def priority():
        """MemManage no more urgent than the running handler: HardFault."""
        fresh({0: Region(AREA, 8, 0)})
        rig.poke(SHPR + 4, 0x80, 1)
        rig.poke(SHPR + 11, 0x80, 1)
        rig.hook(11, 'load')
        record = rig.go('call', {4: AREA})
        group.equal((record.ipsr, record.cfsr, record.hfsr, record.mmfar), (3, 0x82, 0x40000000, AREA), "MemManage escalated")

    for case in registers, stacking, unprivileged_stack, fault_masked, system_code, overlap, priority:
        attempt(group, case.__name__, case)


def run(out, quick, seed=1):
    os.makedirs(out, exist_ok=True)
    group = harness.Group("v7m memory protection")
    assert MSP < WINDOW and PSP < WINDOW
    rig = Rig(out, 'mpu', CODE, mpu=True)
    test_directed(group, rig)
    refused = test_model(group, rig, 12 if quick else 500, 12, random.Random(f"mpu {seed}"))
    group.note(f"{refused} refused accesses")
    return [group]
