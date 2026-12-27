"""Exception entry and return: frames with and without alignment, each EXC_RETURN value, the masks and CONTROL.  B1.5.6 to B1.5.8."""
from .rig import CCR, FAULTS, ISER, MSP, PSP, SHCSR, SHPR, Rig, attempt, run_all

NONBASE, STKALIGN = 1, 1 << 9
CODE = """
call:                               @ thread: r4 the value for LR, r5 the way to return
    svc #0
after:
    b.w finish
wide_call:                          @ through an interrupt inside SVCall
    svc #0
    b.w finish
leave:                              @ handler: return with r4, in the way r5
    tbb [pc, r5]
0:  .byte (10f - 0b) / 2, (11f - 0b) / 2, (12f - 0b) / 2, (13f - 0b) / 2, (14f - 0b) / 2, (15f - 0b) / 2
10: bx r4
11: push {r4}
    pop {pc}
12: push {r4, r5, r6}
    ldr r4, [sp], #4
    str r4, [sp, #4]
    pop.w {r10, pc}
13: ldr r6, =0x20008000
    str r4, [r6]
    ldr pc, [r6]
14: ldr r6, =0x20008000
    str r4, [r6, #4]
    ldmia r6, {r7, pc}
15: mov pc, r4                      @ not a return: a branch
    .ltorg
nest:                               @ handler of SVCall: an interrupt inside it, which returns with r4
    ldr r0, =0xE000E200
    movs r1, #1
    str r1, [r0]
    dsb
    isb
    ldr r12, =0x40001000
    str r1, [r12]                   @ the mark 1: back in the outer handler
    mvn lr, #2
    bx lr
forge:                              @ the inner handler makes its frame one of a thread that goes on at `outside`
    ldr r0, =outside
    str r0, [sp, #24]
    ldr r0, =0x01000000
    str r0, [sp, #28]
    bx r4
outside:
    mrs r0, ipsr
    ldr r1, =0xE000ED24
    ldr r1, [r1]
    ldr r12, =0x40001000
    str r0, [r12]
    str r1, [r12]
    b.w finish
wait:                               @ an interrupt by the host comes here
    adds r0, #0
    b wait
in_it:                              @ and here in the middle of an IT block: r0 to r3 become 1 to 4 on this way only
    movs r0, #0
    cmp r0, #0
    itett eq
    moveq r0, #1
    movne r1, #99
    moveq r2, #3
    moveq r3, #4
    b wait
peek_masks:
    mrs r0, primask
    mrs r1, faultmask
    orr r0, r0, r1, lsl #1
    mrs r1, basepri
    orr r0, r0, r1, lsl #8
    ldr r12, =0x40001000
    str r0, [r12]
    bx lr
control:                            @ handler: CONTROL.SPSEL cannot be changed here, CONTROL.nPRIV can
    mrs r0, control
    lsrs r1, r0, #1
    bcs peek_masks                  @ the second call, without privilege
    ldr r12, =0x40001000
    str r0, [r12]
    movs r1, #3
    msr control, r1
    isb
    mrs r0, control
    str r0, [r12]
    bx lr
read_control:
    svc #0
    ldr r12, =0x40001000
    mrs r0, control
    str r0, [r12]
    movs r1, #0x40                  @ unprivileged now: these have no effect, and the masks read as zero
    msr control, r1
    msr basepri, r1
    msr basepri_max, r1
    msr primask, r12
    movs r1, #1
    msr faultmask, r1
    msr primask, r1
    cpsid i
    cpsid f
    mrs r0, primask
    mrs r1, faultmask
    orrs r0, r1
    str r0, [r12]
    svc #0                          @ the handler shows what they are
    ldr r12, =0x40001000
    mrs r0, control
    str r0, [r12]
    mrs r0, msp                     @ reads as zero
    str r0, [r12]
    b.w finish
masks:                              @ handler: FAULTMASK is cleared by the return, PRIMASK and BASEPRI stay
    cpsid if
    movs r0, #0x40
    msr basepri, r0
    bx lr
read_masks:
    svc #0
    ldr r12, =0x40001000
    mrs r0, faultmask
    str r0, [r12]
    mrs r0, primask
    str r0, [r12]
    mrs r0, basepri
    str r0, [r12]
    movs r0, #0
    msr basepri, r0
    cpsie i
    movs r0, #0x80                  @ BASEPRI_MAX: only up in urgency, and 0 is no value
    msr basepri_max, r0
    movs r0, #0xC0
    msr basepri_max, r0
    mrs r0, basepri
    str r0, [r12]
    movs r0, #0x40
    msr basepri_max, r0
    movs r0, #0
    msr basepri_max, r0
    mrs r0, basepri
    str r0, [r12]
    movs r0, #0
    msr basepri, r0
    mrs r0, basepri
    str r0, [r12]
    b.w finish
special_state:                      @ writes to EPSR and IPSR are ignored, xPSR writes set the flags only
    ldr r12, =0x40001000
    mov r0, #-1
    msr xpsr_nzcvq, r0
    mrs r0, xpsr
    str r0, [r12]
    movs r0, #0
    msr apsr_nzcvq, r0
    mrs r0, apsr
    str r0, [r12]
    b.w finish
psp_switch:
    ldr r12, =0x40001000
    ldr r0, =0x20002F03
    msr psp, r0                     @ bits 1:0 do not exist
    mrs r1, psp
    str r1, [r12]
    movs r0, #2
    msr control, r0
    isb
    mov r1, sp
    str r1, [r12]
    sub sp, #8
    mrs r1, psp
    str r1, [r12]
    mrs r1, msp
    str r1, [r12]
    b.w finish
"""
WAYS = {0: 'bx', 1: 'pop', 2: 'pop.w', 3: 'ldr', 4: 'ldm'}


def test_values(group, out):
    rig = Rig(out, 'returns', CODE)

    def fresh(ccr=STKALIGN, **hooks):
        rig.reset()
        rig.poke(SHCSR, FAULTS)
        rig.poke(CCR, ccr)
        rig.poke(ISER, 1)
        rig.poke(SHPR + 11, 0x80, 1)
        for name, label in hooks.items():
            rig.hook(int(name[1:]), label)

    def simple(low, way, control):
        """Thread, SVCall, return with 0xFFFFFFF<low>."""
        value, right = 0xFFFFFFF0 | low, 0xD if control & 2 else 9

        def case():
            fresh(x11='leave')
            if low != right:                        # the return would pop the other stack: a frame of a thread is there
                                                    # 반환하면 다른 스택에서 꺼내게 된다. 그곳에는 스레드 프레임이 있다.
                rig.m.write_bytes(MSP if control & 2 else PSP, bytes(24) + rig.address('after').to_bytes(4, 'little') +
                                  (0x01000000).to_bytes(4, 'little'))
            record = rig.go('call', {4: value, 5: way}, control=control)
            what = f"return with {value:#x} by {WAYS[way]}, CONTROL {control}"
            if low in (9, 13):
                group.check(record.done is not None, f"{what}: {record}")
                group.equal(rig.cpu.control & 2, 2 if low == 13 else 0, f"{what}: CONTROL.SPSEL")
                return
            # With 1 the frame of a thread is popped for Handler mode, and pushed again.
            # 1이면 핸들러 모드로 돌아가면서 스레드 프레임을 꺼냈다가 다시 넣는다.
            group.equal((record.ipsr, record.cfsr), (6, 1 << 18), f"{what}: exception, CFSR (INVPC)")
            group.equal(record.lr, value, f"{what}: LR in the handler")
            group.equal(record.shcsr & 0x88, 8, f"{what}: SVCall is not active any more, UsageFault is")
            group.equal((record.msp, record.psp), (MSP, PSP - 32) if control & 2 else (MSP - 32, PSP), f"{what}: the stacks are as before the return")
        attempt(group, f"return {value:#x} {WAYS[way]}", case)

    for low in range(16):
        for way in WAYS:
            for control in (0, 2):
                simple(low, way, control)

    def no_return():
        fresh(x11='leave')
        record = rig.go('call', {4: 0xFFFFFFFD, 5: 5})
        group.equal((record.ipsr, record.cfsr, rig.frame(record)[6]), (4, 1, 0xFFFFFFFC), "mov pc is no return: exception, CFSR, stacked PC")

    def nested():
        for low in range(16):
            for ccr in STKALIGN, STKALIGN | NONBASE:
                what = f"inner return with 0xfffffff{low:x}, NONBASETHRDENA {ccr & 1}"
                fresh(ccr, x11='nest', x16='leave')
                record = rig.go('call', {4: 0xFFFFFFF0 | low, 5: 0})
                if low == 1:
                    group.equal((record.done is not None, record.marks), (True, [1]), f"{what}: goes on in the outer handler")
                elif low == 13 and ccr & NONBASE:   # the process stack has the frame of the thread that called
                                                    # 프로세스 스택에는 호출한 스레드의 프레임이 있다.
                    group.equal((record.done is not None, record.marks), (True, []), f"{what}: to the thread")
                else:                               # 9 also with NONBASETHRDENA: the frame says Handler mode
                                                    # NONBASETHRDENA가 있어도 9다. 프레임이 핸들러 모드를 가리킨다.
                    group.equal((record.ipsr, record.cfsr), (6, 1 << 18), f"{what}: exception, CFSR (INVPC)")

    def to_thread():
        """NONBASETHRDENA: a handler returns to Thread mode while another one is active."""
        fresh(STKALIGN | NONBASE, x11='nest', x16='forge')
        record = rig.go('call', {4: 0xFFFFFFF9, 5: 0})
        group.check(record.done is not None and record.marks[0] == 0, f"NONBASETHRDENA: {record}")
        group.equal(record.marks[-1] & 0x80, 0x80, "NONBASETHRDENA: SVCall is still active in Thread mode")
        fresh(STKALIGN, x11='nest', x16='forge')
        record = rig.go('call', {4: 0xFFFFFFF9, 5: 0})
        group.equal((record.ipsr, record.cfsr), (6, 1 << 18), "without NONBASETHRDENA: INVPC")

    for case in no_return, nested, to_thread:
        attempt(group, case.__name__, case)


def test_frames(group, out):
    """An interrupt pended by the host at each of the four possible stack pointers modulo 16."""
    rig = Rig(out, 'frames', CODE)
    for align in STKALIGN, 0:
        for control in 0, 2:
            for offset in 0, 4, 8, 12:
                what = f"frame, STKALIGN {align >> 9}, CONTROL {control}, SP + {offset}"

                def case():
                    rig.reset()
                    rig.poke(CCR, align)
                    rig.poke(ISER, 1)
                    cpu, sp = rig.cpu, 0x20002F00 + offset
                    values = [0xA0000000 + i for i in range(13)]
                    cpu.regs = values + [0x20003F00, 0x12345679, rig.address('wait')]
                    cpu.psp = 0x20002000
                    cpu.control = control
                    cpu.sp = sp
                    cpu.xpsr = 0xA9000000
                    other = cpu.msp if control else cpu.psp
                    cpu.set_pending(0)
                    pc = cpu.pc
                    reason = rig.m.run(200)
                    record = rig.record()
                    pad = 4 if align and sp & 4 else 0
                    group.equal(reason, 'record', what)
                    group.equal((record.ipsr, record.lr), (16, 0xFFFFFFFD if control else 0xFFFFFFF9), f"{what}: IPSR, EXC_RETURN")
                    group.equal((record.psp, record.msp) if control else (record.msp, record.psp), (sp - 32 - pad, other), f"{what}: SPs")
                    frame = rig.frame(record)
                    group.equal(record.control, 0, f"{what}: CONTROL in the handler")
                    # The pending interrupt is taken before the next instruction or right after it.
                    # 대기 중인 인터럽트는 다음 명령 직전이나 직후에 처리한다.
                    group.check(frame[6] in (pc, pc + 2), f"{what}: stacked PC {frame[6]:#x}")
                    group.equal(frame[:6], values[:4] + [values[12], 0x12345679], f"{what}: stacked registers")
                    group.equal(frame[7] & 0x07FFFFFF, 0x01000000 | (0x200 if pad else 0), f"{what}: bit 9 of the stacked xPSR")
                attempt(group, what, case)


def test_round_trip(group, out):
    """Entry and return leave everything as it was, at every instruction of an IT block and with each stack alignment."""
    rig = Rig(out, 'round', CODE + "\nback:\n movs r0, #0\n mvns r3, r0\n msr apsr_nzcvq, r3\n bx lr\n")
    for align in STKALIGN, 0:
        for offset in 0, 4:
            for steps in range(8):
                what = f"interrupt after {steps} instructions, STKALIGN {align >> 9}, SP + {offset}"

                def case():
                    rig.reset()
                    rig.poke(CCR, align)
                    rig.poke(ISER, 1)
                    rig.hook(16, 'back')
                    cpu = rig.cpu
                    cpu.regs = [0x55] * 13 + [0x20003F00 + offset, 0x77, rig.address('in_it')]
                    cpu.xpsr = 0x01000000
                    for _ in range(steps):
                        rig.m.step()
                    cpu.set_pending(0)
                    rig.m.run(60)
                    group.equal(cpu.xpsr & 0x1FF, 0, f"{what}: back in Thread mode")
                    group.equal(cpu.regs[:4], [1, 0x55, 3, 4], f"{what}: the IT block has done its work")
                    group.equal((cpu.sp, cpu.lr, cpu.regs[12]), (0x20003F00 + offset, 0x77, 0x55), f"{what}: SP, LR, r12")
                attempt(group, what, case)


def test_state(group, out):
    rig = Rig(out, 'state', CODE)

    def marks(what, label, want, control=2, **hooks):
        def case():
            rig.reset()
            for name, target in hooks.items():
                rig.hook(int(name[1:]), target)
            record = rig.go(label, control=control)
            group.check(record.done is not None, f"{what}: {record}")
            group.equal([hex(v) for v in record.marks], [hex(v) for v in want], what)
            group.equal(rig.cpu.primask, 0, f"{what}: PRIMASK at the end")
        attempt(group, what, case)
    marks("CONTROL in a handler and without privilege", 'read_control', [0, 1, 3, 0, 0, 3, 0], x11='control')
    marks("masks over a return, BASEPRI_MAX", 'read_masks', [0, 1, 0x40, 0x80, 0x40, 0], x11='masks')
    marks("status register writes", 'special_state', [0xF8000000, 0])
    marks("PSP and CONTROL.SPSEL", 'psp_switch', [0x20002F00, 0x20002F00, 0x20002EF8, MSP], control=0)


def run(out, quick, seed=1):
    return run_all("v7m exception entry and return", out, test_values, test_frames, test_round_trip, test_state)
