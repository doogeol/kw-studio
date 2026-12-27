"""The simulator as its users see it: the README taken literally, the helper devices, and what happens after mistakes.

Every check states what the README or the specification promises, or what a user can expect of a test tool: no silent
wrong result, and an error report that says where the program went wrong.
"""
import contextlib
import io
import itertools
import os
import re
import struct
import subprocess
import sys
import zlib

import harness

from . import common
from .common import RAM, Group, attempt

README = os.path.join(harness.ROOT, 'scripts', 'kwemu', 'README.md')
EXIT, AIRCR, DEVICE = 0x40000004, 0xE000ED0C, 0x40002000
WFI, STAY, STORE = 0xBF30, 0xE7FE, 0x6008                                # WFI; B .; STR r0, [r1]
    # WFI, B ., STR r0, [r1] 순서의 명령


def firmware(out):
    return common.compile_c(out, "firmware", ["user_fw.c"], "user_fw.ld")


def booted(out, **options):
    """The firmware of user_fw.c after its run from reset to the exit register."""
    machine = common.Machine(**options)
    machine.map_rom(0, 0x4000)
    machine.map_ram(RAM, 0x20000, fill=0xA5)
    console = common.devices.Console().attach(machine)
    elf = machine.load_elf(firmware(out))
    machine.reset()
    return machine, elf, console, machine.run(1_000_000)


def small(code, ncores=1, **options):
    """A machine with a few halfwords of code at the reset vector; every exception ends in an endless loop."""
    machine = common.Machine(ncores, **options)
    image = struct.pack("<2I", RAM + 0x1000, 0x101) + struct.pack("<I", 0x201) * 46
    machine.map_rom(0, image + bytes(0x100 - len(image)) + struct.pack(f"<{len(code)}H", *code).ljust(0x100, b"\0") +
                    struct.pack("<H", STAY) + bytes(0x100))
    machine.map_ram(RAM, 0x1000)
    machine.reset()
    return machine


def test_readme(out, quick):
    """The examples in the README, word for word: they have to print what their comments say."""
    group = Group("README taken literally")
    with open(README) as file:
        examples = re.findall(r"```python\n(.*?)```", file.read(), re.S)
    text = "".join(examples).replace(".../kw-rtos/scripts", os.path.join(harness.ROOT, 'scripts'))
    promised = re.findall(r"^print\(.*\) +# (.*)$", text, re.M)
    group.equal(len(promised), 2, "the README has two examples with their output")
    os.replace(firmware(out), os.path.join(out, "firmware.elf"))
    os.replace(common.compile_c(out, "locks", ["locks.c"], "bare.ld", defines=["-DNCORES=3"]), os.path.join(out, "locks.elf"))
    text = text.replace("crc = ", "print(__import__('zlib').crc32(m.read_bytes(0x20001000, 64)))\ncrc = ") + "print(crc)\n"
    script = harness.write_if_changed(os.path.join(out, "readme_example.py"), text)
    result = subprocess.run([sys.executable, '-B', script], cwd=out, capture_output=True, text=True, timeout=600)
    lines = result.stdout.splitlines()
    group.equal(lines[::2], promised, f"the examples print what their comments say {result.stderr}")
    group.check(len(lines) == 4 and lines[1] == lines[3], f"the call of crc32() in the example returns the CRC: {lines}")

    machine, elf, console, reason = booted(out)
    cpu = machine.cores[0]
    group.equal((reason, machine.exit_code, console.text), ('exit', 0, "hello"), "a firmware from reset to the exit register")
    machine.write_bytes(RAM + 0x1000, bytes(range(100)))
    group.equal(cpu.call(elf.symbol("crc32"), RAM + 0x1000, 100), zlib.crc32(bytes(range(100))), "a C function through call()")
    group.equal(cpu.call(elf.symbol("count_calls")), 1, "its static counter: .bss was cleared by the start code")
    group.check("reset_handler" in cpu.report("now"), "the report names the function")
    # "reset(vector_table=0): every core"
    # "reset(vector_table=0)"을 모든 코어에 적용한다.
    machine.write32(0x3000, RAM + 0x800)
    machine.write32(0x3004, elf.symbol("count_calls"))
    machine.reset(0x3000)
    group.equal(cpu.pc, elf.symbol("count_calls") & ~1, "reset(address) starts from the table at that address")
    machine.reset()
    group.equal(cpu.pc, elf.symbol("reset_handler") & ~1, "reset() without an argument starts from the table at 0")
    return group


def test_clock(out, quick):
    """"steps: exact also inside callbacks and call()", and devices that act later: a timer, a DMA, a watchdog."""
    group = Group("the clock and the events of devices")
    machine, elf, _, _ = booted(out)
    machine.map_mmio(DEVICE, 4, lambda addr, size, core: machine.steps)
    cpu = machine.cores[0]
    result = attempt(lambda: cpu.call(elf.symbol("delay"), DEVICE, 100, max_steps=100000))
    group.check(isinstance(result, int) and 100 <= result < 130, f"delay(100) on a timer that returns machine.steps: {result}")

    # A device that is started by a store in step 1 and interrupts 100 steps later, while everybody sleeps.
    # 1단계에서 저장 명령으로 시작해 100단계 뒤 모두 잠든 동안 인터럽트를 일으키는 장치다.
    for ncores, schedule, trace in itertools.product((1, 2), ('lockstep', 'cycles', 'random'), (None, lambda core, pc, text: None)):
        machine = small([STORE, WFI, STAY], ncores, schedule=schedule)
        cpu, started = machine.cores[0], []
        for other in machine.cores[1:]:
            other.halted = True

        def start(addr, size, value, core, machine=machine, cpu=cpu, started=started):
            started.append(machine.steps)
            machine.at(machine.steps + 100, lambda: cpu.set_pending(0))
        machine.map_mmio(DEVICE, 4, None, start)
        machine.trace = trace
        cpu.enabled |= 1 << 16
        cpu.regs[1] = DEVICE
        while not started:
            machine.run(1)
        reason = machine.run(started[0] + 99 - machine.steps)
        group.equal((reason, cpu.sleeping, cpu.ipsr), ('max_steps', 'wfi', 0), f"{ncores} cores, {schedule}: not idle, but asleep "
                    "until the device interrupts")
        machine.run(1 if schedule == 'lockstep' else 60)                 # exception entry, or until the core is picked
            # 예외에 진입하거나 해당 코어가 선택될 때까지
        group.equal((cpu.sleeping, cpu.ipsr), (False, 16), f"{ncores} cores, {schedule}: the interrupt wakes the core in its step")
    return group


def test_exit(out, quick):
    """The end of a run must not turn a failure into a success."""
    group = Group("exit codes")
    # Both cores write their result to EXIT in the same step: core 0 failed (1), core 1 passed (0).
    # 두 코어가 같은 단계에서 EXIT에 결과를 쓴다. 코어 0은 실패(1), 코어 1은 성공(0)이다.
    for codes in ((1, 0), (0, 1)):
        machine = small([STORE, STAY], 2)
        common.devices.Console().attach(machine)
        for cpu, code in zip(machine.cores, codes):
            cpu.regs[0], cpu.regs[1] = code, EXIT
        group.equal((machine.run(100), machine.exit_code), ('exit', 1), f"two cores exit in the same step with {codes}")
    # Core 0 exits while core 1 asks for a system reset.
    # 코어 0이 종료되는 동안 코어 1이 시스템 리셋을 요청한다.
    machine = small([STORE, STAY], 2)
    common.devices.Console().attach(machine)
    machine.on_sysreset = lambda m: None
    for cpu, (value, address) in zip(machine.cores, ((7, EXIT), (0x05FA0004, AIRCR))):
        cpu.regs[0], cpu.regs[1] = value, address
    group.equal(machine.run(100), 'exit', "one core exits, another one requests a reset in the same step")
    # The next program on the same machine hangs: the exit code of the last one must not be there any more.
    # 같은 머신의 다음 프로그램이 멈춘다. 이전 종료 코드가 남아 있으면 안 된다.
    machine = small([STORE, STAY])
    console = common.devices.Console().attach(machine)
    machine.cores[0].regs[1] = EXIT
    group.equal((machine.run(100), machine.exit_code), ('exit', 0), "a program that ends well")
    machine.write16(0x100, STAY)
    machine.reset()
    group.equal((machine.run(100), machine.exit_code, console.exit_code), ('max_steps', None, None),
                "after reset() a program that hangs has no exit code")
    machine = small([STORE, STAY])
    common.devices.Console().attach(machine)
    machine.cores[0].regs[1] = EXIT
    machine.run(100)
    group.equal((machine.run(100), machine.exit_code), ('max_steps', None), "nor has a run that goes on after an exit and hangs")
    return group


def test_reports(out, quick):
    """Where did it go wrong?"""
    group = Group("error reports")
    machine, elf, _, _ = booted(out)
    cpu = machine.cores[0]
    error = None
    try:
        cpu.call(elf.symbol("buggy"), RAM + 0x1001, max_steps=100000)
    except common.EmuError as caught:
        error = caught
    text = error.report if error else ''
    group.check("unaligned word read at 0x20001001" in text, "a function reads through an unaligned pointer: the report has the reason")
    place = elf.symbol("dereference") & ~1
    group.check("dereference" in text or any(f"{place + 2 * i:08x}" in text for i in range(4)),
                "... and the address or the name of the function in which it happened")
    machine.on_fault = lambda core, reason: machine.stop(reason)
    before = cpu.steps
    error = attempt(lambda: cpu.call(elf.symbol("buggy"), RAM + 0x1001))
    group.check("the machine was stopped (unaligned word read at 0x20001001)" in str(error) and cpu.steps - before < 20,
                f"with an on_fault hook the call ends at the fault, not after millions of steps in the fault handler: {error}")

    machine = small([0x6800, STAY])                                      # LDR r0, [r0] from nowhere, no HardFault vector
        # LDR r0, [r0]이 없는 주소를 읽는다. HardFault 벡터도 없다.
    machine.write32(4 * 3, 0)
    machine.cores[0].regs[0] = 0x70000000
    try:
        machine.run(100)
    except common.EmuError as caught:
        error = caught
    group.check(error.reason.startswith("lockup") and "0x70000000" in error.report, "a lockup in the fault handler: the "
                f"report still tells the first fault, a read of 0x70000000 ({error.reason})")

    # A test catches the error of one function and goes on with the next one.
    # 테스트가 한 함수의 오류를 잡고 다음 함수로 넘어간다.
    machine = small([0x6800, 0x4770])                                    # LDR r0, [r0]; BX lr
        # LDR r0, [r0] 다음 BX lr을 실행한다.
    machine.write_bytes(0x140, struct.pack("<4H", 0x2700, 0x2F00, 0xD0FD, 0x4770))       # waits until the SysTick handler ...
        # SysTick 핸들러가 처리할 때까지 기다린다.
    machine.write32(4 * 15, 0x151)
    machine.write_bytes(0x150, struct.pack("<2H", 0x2701, 0x4770))                       # ... has set r7
        # 핸들러가 r7을 설정했다.
    cpu = machine.cores[0]
    cpu._scs_write(0xE000E014, 4, 50)
    cpu._scs_write(0xE000E010, 4, 3)
    group.equal(attempt(lambda: cpu.call(0x140, 5, max_steps=1000)), 5, "a function that waits for the next tick returns")
    stack = cpu.sp
    attempt(lambda: cpu.call(0x100, RAM + 1, max_steps=1000))            # HardFault: never returns
        # HardFault에서 반환하지 않는다.
    group.equal((attempt(lambda: cpu.call(0x140, 5, max_steps=1000)), stack - cpu.sp), (5, 0),
                "after another function has failed, the same call behaves as before and no stack is lost")
    return group


def test_mistakes(out, quick):
    """Misuse is reported, or does what one would think; it never gives a silent wrong result."""
    group = Group("misuse")
    machine = small([0x3001, 0x3001, 0x3001, STAY])                      # ADDS r0, #1 three times
        # ADDS r0, #1을 세 번 실행한다.
    cpu = machine.cores[0]
    snapshot = list(cpu.regs)
    machine.run(2)

    def restore():
        cpu.regs = snapshot
        machine.run(3)
        return cpu.regs[0]
    result = attempt(restore)
    group.check(result == 3 or "Error" in str(result), f"cpu.regs = [...]: three additions after restoring a snapshot give "
                f"r0 = {result}, pc = {cpu.pc:#x}")
    machine = small([0x1840, 0x4152, STAY])                              # ADDS r0, r0, r1; ADCS r2, r2
        # ADDS r0, r0, r1 다음 ADCS r2, r2를 실행한다.
    cpu = machine.cores[0]
    cpu.regs[0], cpu.regs[1], cpu.regs[2] = -1, 0, 0
    result = attempt(lambda: machine.run(2))
    group.check(cpu.regs[2] == 0 or "EmuError" in str(result), f"cpu.regs[0] = -1; -1 + 0 has no carry, but the next "
                f"ADCS gives {cpu.regs[2]:#x} instead of 0 ({result})")
    machine = small([STORE, STAY])
    machine.cores[0].regs[0], machine.cores[0].regs[1] = -1, RAM
    result = attempt(lambda: machine.run(1))
    group.equal((result, machine.read32(RAM)), ('max_steps', 0xFFFFFFFF), "a store of a register that was set to -1")

    machine, elf, _, _ = booted(out)
    cpu = machine.cores[0]
    group.equal((cpu.call(elf.symbol("scale"), 2, 1, 3), cpu.regs[1]), (6, 3), "a 64-bit argument as two words")
    result = attempt(lambda: cpu.call(elf.symbol("scale"), 0x1_0000_0002, 3))
    group.check("EmuError" in str(result) or (result, cpu.regs[1]) == (6, 3),
                f"a 64-bit argument as one number is refused or passed on, not cut off silently: {result!r}")

    # Two source files, each with a static variable 'count': which one does symbol() mean?
    # 두 소스 파일에 각각 정적 변수 'count'가 있다. symbol()이 어느 쪽을 가리키는지 본다.
    sources = [harness.write_if_changed(os.path.join(out, f"twice_{i}.c"), f"static volatile int count;\n"
                                        f"void set_{i}(void) {{ count = {i}; }}\n") for i in (1, 2)]
    path = os.path.join(out, "twice.elf")
    harness.tool(harness.ARM_CC, *harness.CPU_FLAGS, '-Os', '-ffreestanding', '-nostdlib', f"-Wl,-T,{common.HERE}/bare.ld", '-o', path, *sources)
    machine = common.Machine()
    machine.map_rom(0, 0x8000)
    machine.map_ram(RAM, 0x1000)
    elf = machine.load_elf(path)
    for i in (1, 2):
        machine.cores[0].call(elf.symbol(f"set_{i}"), sp=RAM + 0x1000)
    result = attempt(lambda: machine.read32(elf.symbol("count")))
    group.check("EmuError" in str(result), f"symbol('count') with two static variables of that name (1 and 2) silently "
                f"means one of them: {result}")

    # A call() while a program is stopped in the middle of something: "save them first".
    # 프로그램이 실행 도중 멈췄을 때 call()을 호출하면 "먼저 저장하라"는 메시지가 나온다.
    machine, elf, _, _ = booted(out)
    cpu, results = machine.cores[0], []
    machine.write16(0x3F00, STAY)
    for how in ("undisturbed", "saved", "not saved"):
        cpu.regs[0], cpu.regs[1], cpu.lr, cpu.pc = RAM + 0x1000, 64, 0x3F01, elf.symbol("crc32")
        machine.run(777)
        saved = cpu.regs[:], cpu.xpsr
        if how != "undisturbed":
            cpu.call(elf.symbol("load_word"), RAM)
        if how == "saved":
            cpu.regs, cpu.xpsr = saved
        results.append((machine.run(20000, until=0x3F00), cpu.regs[0]))
    group.equal(results[0], ('until', zlib.crc32(b"\xA5" * 64)), "crc32() stopped after 777 steps and continued")
    group.equal(results[1], results[0], "with a call() of another function in between, and the registers saved as the README says")
    group.check(results[2] != results[0], "without saving them the result is wrong: the README warns with a reason")

    for name, action in (("run()", lambda machine: machine.run(100)), ("call()", lambda machine: machine.cores[0].call(0x100))):
        machine = common.Machine()
        machine.map_rom(0, struct.pack("<2I", RAM + 0x1000, 0x101) + b"\xFF" * 0xF8 + struct.pack("<3H", 0xB510, 0x2007, 0xBD10))
        machine.map_ram(RAM, 0x1000)
        result = attempt(lambda: action(machine))
        group.check("reset" in str(result) or result == 7, f"{name} before reset() says what is missing: {result}")
    return group


def test_hooks(out, quick):
    """Devices and hooks may use the machine: trace on demand, reset controller, releasing cores."""
    group = Group("hooks and devices")
    for ncores in (1, 2):
        machine, seen = small([STORE, 0x3101, 0x3101, STAY], ncores), []
        machine.cores[0].regs[1] = DEVICE

        def switch_on(addr, size, value, core, machine=machine, seen=seen):
            machine.trace = lambda core, pc, text: seen.append(pc)
        machine.map_mmio(DEVICE, 4, None, switch_on)
        for cpu in machine.cores[1:]:
            cpu.halted = True
        machine.run(20)
        group.equal(len(seen), 19, f"{ncores} core(s): a device switches the trace hook on in step 1; traced instructions")

    # A reset controller.  The program counts its boots in RAM and asks for a reset until it has booted three times.
    # 리셋 컨트롤러다. 프로그램이 RAM에 부팅 횟수를 세고 세 번 부팅할 때까지 리셋을 요청한다.
    program = [0x2220, 0x0612, 0x6813, 0x3301, 0x6013, 0x2140, 0x0609, 0x3120, 0x2B03, 0xD000, STORE, STAY]
    controllers = {"stop('sysresetreq') and the on_sysreset hook": lambda m: m.stop('sysresetreq'),
                   "at(steps + 1, reset)": lambda m: m.at(m.steps + 1, m.reset), "reset() in the callback": lambda m: m.reset(),
                   "reset() of the core in the callback": lambda m: m.cores[0].reset(),
                   "a new PC in the callback": lambda m: setattr(m.cores[0], 'pc', 0x100)}
    for (how, action), schedule in itertools.product(controllers.items(), ('lockstep', 'cycles', 'random')):
        machine = small(program, schedule=schedule)
        machine.on_sysreset = lambda m: m.reset()
        machine.map_mmio(0x40000020, 4, None, lambda addr, size, value, core, m=machine, action=action: action(m))
        result = attempt(lambda: machine.run(200))
        if how.endswith("callback"):
            group.check("EmuError: core 0 is in the middle of an instruction" in str(result), f"{how} is refused, {schedule}: {result}")
        else:
            group.equal((result, machine.read32(RAM)), ('max_steps', 3), f"a reset controller made with {how}, {schedule}: boots")

    # Core 0 releases the other cores: they start in the same step, at the address and with the stack they were given.
    # 코어 0이 다른 코어의 리셋을 해제한다. 다른 코어들은 같은 단계에서 지정받은 주소와 스택으로 시작한다.
    machine, log = small([STORE, 0xBF00, STAY], 3), []

    def release(addr, size, value, core):
        for cpu in machine.cores[1:]:
            cpu.pc, cpu.sp, cpu.halted = 0x102, RAM + 0x400 * cpu.index, False
    machine.map_mmio(DEVICE, 4, None, release)
    machine.cores[0].regs[1] = DEVICE
    for cpu in machine.cores[1:]:
        cpu.halted = True
    machine.trace = lambda core, pc, text: log.append((machine.steps, core, pc))
    machine.run(2)
    group.equal(log, [(1, 0, 0x100), (1, 1, 0x102), (1, 2, 0x102), (2, 0, 0x102), (2, 1, 0x104), (2, 2, 0x104)],
                "a device releases halted cores")

    # The same with reset(): core 0 starts core 1 from a vector table of its own.
    # reset()으로 같은 일을 한다. 코어 0이 별도 벡터 테이블에서 코어 1을 시작한다.
    machine = small([STORE, STAY, 0x3601, STAY], 2)
    machine.write32(0x2F0, RAM + 0x800)
    machine.write32(0x2F4, 0x105)
    machine.map_mmio(DEVICE, 4, None, lambda addr, size, value, core: machine.cores[1].reset(value))
    machine.cores[0].regs[0], machine.cores[0].regs[1], machine.cores[1].halted = 0x2F0, DEVICE, True
    machine.run(10)
    other = machine.cores[1]
    group.equal((other.regs[6], other.pc, other.sp, machine.cores[0].pc), (1, 0x106, RAM + 0x800, 0x102),
                "a device callback may reset another core than the one that it serves")
    machine = small([STORE, STAY])
    machine.cores[0].regs[1] = DEVICE
    machine.map_mmio(DEVICE, 4, None, lambda addr, size, value, core: machine.run(5))
    result = attempt(lambda: machine.run(5))
    group.check("cannot run the machine in the middle of an instruction" in str(result), f"run() in a device callback: {result}")
    return group


def test_loader(out, quick):
    """Files that are not what the user thinks they are."""
    group = Group("loader")
    machine = common.Machine()
    machine.map_rom(0, 0x1000)
    firmware(out)
    for what, path, words in (("the host's own python", sys.executable, "not a 32-bit"), ("a missing file", "/nonexistent.elf", "No such file"),
                              ("a source file", os.path.join(common.HERE, "locks.c"), "not a 32-bit")):
        result = attempt(lambda: machine.load_elf(path))
        group.check(words in str(result), f"load_elf() of {what}: {result}")
    result = attempt(lambda: machine.load_elf(os.path.join(out, "firmware-Os.elf")))
    group.check(not isinstance(result, str), f"a firmware that fits into 4 KiB: {result}")
    machine = common.Machine()
    machine.map_rom(0, 0x80)
    group.check("not inside one RAM/ROM region" in str(attempt(lambda: machine.load_elf(os.path.join(out, "firmware-Os.elf")))),
                "a firmware that does not fit is refused")
    with contextlib.redirect_stdout(io.StringIO()):
        result = attempt(lambda: common.Machine().load_elf(os.path.join(out, "firmware-Os.elf")))
    group.check("EmuError" in str(result), f"a machine without memory: {result}")
    return group


def run(out, quick):
    return [test_readme(out, quick), test_clock(out, quick), test_exit(out, quick), test_reports(out, quick),
            test_mistakes(out, quick), test_hooks(out, quick), test_loader(out, quick)]
