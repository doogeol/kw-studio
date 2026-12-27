"""Decode-cache invalidation: code that is copied to RAM, executed, and then replaced or patched."""
import itertools

import harness
from kwemu.bus import PAGE
from kwemu.cpu import CALL_RETURN
from test_exc import finish, start

RAM_CODE = 0x20003000
GUEST = """
reset:
    MODE
    ldr r0, =buffer                 @ run f1 from RAM, twice
    ldr r1, =f1
    ldr r2, =f1_end
    bl copy
    ldr r7, =buffer + 1
    blx r7
    mov r4, r0
    blx r7
    add r4, r0
    ldr r0, =buffer                 @ the same buffer now holds f2
    ldr r1, =f2
    ldr r2, =f2_end
    bl copy
    blx r7
    mov r5, r0
    ldr r0, =buffer                 @ patch its first instruction to MOVS r0, #99
    ldr r1, =0x2063
    strh r1, [r0]
    blx r7
    mov r6, r0
    ldr r0, =buffer + 32            @ a function with its own variable right behind it
    ldr r1, =f3
    ldr r2, =f3_end
    bl copy
    ldr r7, =buffer + 33
    movs r3, #200
1:  blx r7                          @ every call writes to the page its code is on
    subs r3, #1
    bne 1b
    mov r8, r0
    ldr r0, =buffer + 44            @ change the literal the function loads
    ldr r1, =0x1000
    str r1, [r0]
    blx r7
    mov r9, r0
    EXIT r6

copy:                               @ bytes from r1 up to r2 to r0
    cmp r1, r2
    bhs 1f
    ldrb r3, [r1]
    strb r3, [r0]
    adds r0, #1
    adds r1, #1
    b copy
1:  bx lr

    .balign 4
f1: movs r0, #111
    bx lr
f1_end:
    .balign 4
f2: ldr r0, 1f                      @ position independent: the literal moves with the code
    adds r0, #1
    bx lr
    .balign 4
1:  .word 0x1234
f2_end:
    .balign 4
f3: ldr r0, 1f                      @ counter += 1; return counter
    adds r0, #1
    adr r1, 1f
    str r0, [r1]
    bx lr
    nop
1:  .word 0
f3_end:
    .bss
    .balign 256
buffer: .space 256
"""


# Every access mode has a decode cache of its own: name, code that enters the mode, options of the machine.
# 접근 모드마다 별도 디코드 캐시가 있다. 이름, 모드 진입 코드, 머신 옵션 순이다.
MODES = (("privileged", "", {}),
         ("unprivileged", "movs r0, #1\n    msr control, r0", {'unprivileged': True}),
         ("MPU on", "ldr r0, =0xE000ED94\n    movs r1, #5\n    str r1, [r0]", {'mpu': True}))


def test_guest(group, out):
    """The program itself copies functions into a RAM buffer and overwrites them, in every access mode."""
    for name, mode, options in MODES:
        machine, elf, console = start(out, "cache", GUEST.replace("MODE", mode), **options)
        cpu = machine.cores[0]
        finish(group, f"cache ({name})", machine, console)
        group.equal(cpu.regs[4], 222, f"cache ({name}): the function copied to RAM runs, also a second time (from the cache)")
        group.equal(cpu.regs[5], 0x1235, f"cache ({name}): after the buffer is overwritten the new function runs")
        group.equal(cpu.regs[6], 100, f"cache ({name}): a single patched instruction takes effect")
        group.equal(cpu.regs[8], 200, f"cache ({name}): a variable on the same page as its code is updated on every call")
        group.equal(cpu.regs[9], 0x1001, f"cache ({name}): a changed literal is seen (data is never cached)")
        page = elf.symbol("buffer") >> PAGE
        group.check(page in machine.bus.code_pages and (elf.symbol("buffer") + 32 in cpu._code),
                    f"cache ({name}): data writes next to code do not throw the decoded code away")


LOOP = """
reset:
    MODE
    ldr r4, =variable
    b loop
    .balign 256                     @ the loop, its function and its handler are on one page
loop:
    ldr r0, [r4]
    adds r0, #1
    str r0, [r4]
    bl leaf
    svc #0                          @ to handler mode and back
    adds r5, #1
    b loop
leaf:
    bx lr
svcall:
    bx lr
    .bss
variable: .space 4
"""
LOOP_INSTRUCTIONS = 9


def test_reuse(group, out):
    """An instruction is decoded once, and not again until its page is written: on every path through the simulator.  This
    counts the calls of the slow path; perf_sys.py would not notice a cache without effect, that is still fast enough."""
    ways = (("run", 1, {}, None), ("run", 2, {}, None), ("run", 2, {'schedule': 'cycles'}, None), ("run", 2, {'schedule': 'random'}, None),
            ("run", 1, {}, lambda core, pc, text: None), ("step", 1, {}, None))
    for (mode_name, mode, options), (how, ncores, schedule, trace) in itertools.product(MODES, ways):
        machine, elf, _ = start(out, "cache_reuse", LOOP.replace("MODE", mode), ncores=ncores, **options, **schedule)
        what = f"reuse ({mode_name}, {how}, {ncores} core(s), {machine.schedule}{', trace' if trace else ''})"
        machine.trace, fetched = trace, []
        for cpu in machine.cores:
            cpu.sp -= 0x100 * cpu.index
            cpu._fetch = lambda pc, cpu=cpu, fetch=cpu._fetch: fetched.append((cpu.index, pc)) or fetch(pc)

        def advance(steps):
            """How often the loop has gone round on every core meanwhile."""
            before = [cpu.regs[5] for cpu in machine.cores]
            if how == "run":
                machine.run(steps)
            else:
                for _ in range(steps):
                    machine.step()
            return min(cpu.regs[5] - old for cpu, old in zip(machine.cores, before))
        advance(1000)
        fetched.clear()
        rounds = advance(3000)
        group.check(rounds > 50 and not fetched, f"{what}: {len(fetched)} instructions decoded again in {rounds} rounds of a loop")
        machine.write16(elf.symbol("leaf"), 0x4770)         # BX lr, as before: the whole page is forgotten
                                                            # 앞과 같은 BX lr이다. 페이지 전체를 캐시에서 버린다.
        rounds = advance(3000)
        group.check(rounds > 50 and len(set(fetched)) == len(fetched) == ncores * LOOP_INSTRUCTIONS,
                    f"{what}: {len(fetched)} instructions decoded in {rounds} rounds after a write to their page, not "
                    f"{LOOP_INSTRUCTIONS} per core")


def bl(offset):
    """Encoding of BL with a positive offset below 4 MiB: hw1 = 11110:S:imm10, hw2 = 11:J1:1:J2:imm11."""
    return 0xF000 | offset >> 12, 0xF800 | offset >> 1 & 0x7FF


def test_host(group, out):
    """The host replaces code with write_bytes / write16 between calls."""
    machine, elf, console = start(out, "cache_host", """
reset:
    b .
poke16:                             @ poke16(address, value)
    strh r1, [r0]
    bx lr
poke8:
    strb r1, [r0]
    bx lr
one:
    movs r0, #1
    bx lr
one_end:
two:
    movs r0, #2
    adds r0, #40
    bx lr
two_end:
""")
    cpu = machine.cores[0]
    code = {name: machine.read_bytes(elf.symbol(name), elf.symbol(name + "_end") - elf.symbol(name))
            for name in ("one", "two")}
    machine.write_bytes(RAM_CODE, code["one"])
    group.equal(cpu.call(RAM_CODE), 1, "cache (host): code written by the host runs")
    machine.write_bytes(RAM_CODE, code["two"])
    group.equal(cpu.call(RAM_CODE), 42, "cache (host): write_bytes over executed code")
    machine.write16(RAM_CODE + 2, 0x3050)               # ADDS r0, #80
                                                        # ADDS r0, #80 명령
    group.equal(cpu.call(RAM_CODE), 82, "cache (host): write16 patches one instruction")
    machine.write8(RAM_CODE, 7)                         # MOVS r0, #7
                                                        # MOVS r0, #7 명령
    group.equal(cpu.call(RAM_CODE), 87, "cache (host): write8 patches half an instruction")
    machine.write8(RAM_CODE + 1, 0x30)                  # the other half: ADDS r0, #7
                                                        # 나머지 반쪽은 ADDS r0, #7이다.
    group.equal(cpu.call(RAM_CODE, 1), 88, "cache (host): write8 at an odd address")
    cpu.call(elf.symbol("poke8"), RAM_CODE + 1, 0x20)
    group.equal(cpu.call(RAM_CODE, 1), 87, "cache (guest): STRB at an odd address")

    # A BL that straddles two pages: PUSH {lr} at ..FC, BL at ..FE/..100, POP {pc} at ..102.
    # BL이 두 페이지에 걸친다. ..FC에 PUSH {lr}, ..FE/..100에 BL, ..102에 POP {pc}가 있다.
    base = RAM_CODE + 0x100
    machine.write16(base - 4, 0xB500)
    machine.write16(base + 2, 0xBD00)
    machine.write_bytes(base + 0x10, code["one"])       # BL offset is relative to base + 2
                                                        # BL 오프셋의 기준은 base + 2다.
    machine.write_bytes(base + 0x20, code["two"])
    for i, half in enumerate(bl(0x10 - 2)):
        machine.write16(base - 2 + 2 * i, half)
    group.equal(cpu.call(base - 4), 1, "cache (host): BL across a page boundary")
    machine.write16(base, bl(0x20 - 2)[1])              # only the second half, on the second page
                                                        # 두 번째 페이지의 뒷부분만 해당한다.
    group.equal(cpu.call(base - 4), 42, "cache (host): rewriting the second half of a straddling BL")
    cpu.call(elf.symbol("poke16"), base, bl(0x10 - 2)[1])
    group.equal(cpu.call(base - 4), 1, "cache (guest): the same change made by a store instruction")
    group.equal(cpu.call(elf.symbol("one")), 1, "cache: code in ROM is unaffected")

    # Once more with a BL that is the only decoded instruction on both of its pages: it is called directly, and
    # its callees do not return to it, but through r5.  Both halves have to be watched.
    # 두 페이지에서 유일하게 디코딩한 명령이 BL일 때 한 번 더 검사한다. BL을 직접 호출하며 호출된 함수들은 그곳으로 돌아오지 않고
    # r5를 통해 반환한다. 양쪽 절반을 모두 감시해야 한다.
    base = RAM_CODE + 0x300
    callees = {base + 0x200: 1, base + 0x220: 2, base + 0x1220: 3}      # address -> result
        # 주소별 결과
    for addr, result in callees.items():
        machine.write16(addr, 0x2000 | result)              # MOVS r0, #result
                                                            # MOVS r0, #result 명령
        machine.write16(addr + 2, 0x4728)                   # BX r5
                                                            # BX r5 명령
    poke16 = elf.symbol("poke16")
    first, second, third = (bl(addr - (base + 2)) for addr in callees)
    machine.write16(base - 2, first[0])
    machine.write16(base, first[1])
    for what, change, result in (("as written", None, 1),
                                 ("second half changed by the host", lambda: machine.write16(base, second[1]), 2),
                                 ("second half changed by a store", lambda: cpu.call(poke16, base, first[1]), 1),
                                 ("... and back", lambda: cpu.call(poke16, base, second[1]), 2),
                                 ("first half changed by a store", lambda: cpu.call(poke16, base - 2, third[0]), 3),
                                 ("first half changed by the host", lambda: machine.write16(base - 2, second[0]), 2)):
        if change:
            change()
        cpu.regs[5] = CALL_RETURN | 1
        group.equal(cpu.call(base - 2), result, f"cache: a lone BL across a page boundary, {what}")

    # Replacing one function turns the page into plain RAM again; the others on it must be forgotten as well.
    # 함수 하나를 교체하면 페이지가 다시 일반 RAM이 된다. 같은 페이지의 다른 함수도 캐시에서 버려야 한다.
    page = RAM_CODE + 0x800
    machine.write_bytes(page, code["one"])
    machine.write_bytes(page + 0x40, code["two"])
    group.equal((cpu.call(page), cpu.call(page + 0x40)), (1, 42), "cache: two functions on one page")
    cpu.call(poke16, page + 0x40, 0x2003)               # MOVS r0, #3
                                                        # MOVS r0, #3 명령
    cpu.call(poke16, page, 0x2009)                      # MOVS r0, #9
                                                        # MOVS r0, #9 명령
    group.equal((cpu.call(page), cpu.call(page + 0x40)), (9, 43), "cache: both are replaced by stores, one after the other")


def run(out, quick):
    return harness.run_tests("decode cache", out, test_guest, test_reuse, test_host)
