"""The Python API: loader and ELF symbols, memory access, cpu.call(), registers, MMIO callbacks, events, trace, run()."""
import os
import struct

import harness
from kwemu import Elf, Machine, devices
from kwemu.errors import Fault
from test_exc import start

API_C = """
#include "out.h"

uint32_t table[4] = { 1, 2, 3, 4 };
uint32_t counter;

uint32_t add3(uint32_t a, uint32_t b, uint32_t c) { return a + b + c; }
int32_t negate(int32_t a) { return -a; }
uint32_t six(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f;
}
uint64_t mul64(uint64_t a, uint64_t b) { return a * b; }
uint32_t wide(uint32_t a, uint64_t b, uint64_t c)       /* b in r2:r3, c on the stack */
{
    return a + (uint32_t)(b >> 32) + 3 * (uint32_t)(c >> 32) + (uint32_t)c;
}
void poke(uint32_t *p, uint32_t v) { *p = v; counter++; }
uint32_t sum_table(void) { return table[0] + table[1] + table[2] + table[3]; }
void spin(void) { for (;;) counter++; }
void quit(int code) { *(volatile int *)0x40000004 = code; }     /* the console's EXIT register */
void doze(void) { __asm__ volatile ("wfi"); }
int test_main(void) { out_str("api\\n"); return 7; }
"""


def api_machine(out):
    source = harness.write_if_changed(os.path.join(out, "api.c"), API_C)
    return harness.machine_for(harness.build_arm(out, "api", source, "-O2"))


def test_loader(group, out):
    machine, elf, console = api_machine(out)
    fn = elf.symbol
    group.check(fn("add3") & 1 and fn("table") & 3 == 0 and fn("nope") is None and "counter" in elf.symbols,
                "elf: function symbols carry the Thumb bit, data symbols do not, unknown names give None")
    group.equal(elf.entry, fn("reset_handler"), "elf: entry point")
    group.equal([name for name in elf.symbols if name in ("", "api.c") or name.startswith("$")], [],
                "elf: no mapping, section or file symbols")
    group.equal([machine.symbolize(addr) for addr in (fn("add3") & ~1, (fn("six") & ~1) + 2, 0x30000000)],
                ["add3", "six+0x2", None], "elf: addresses are described by the nearest symbol")
    group.equal((machine.read32(fn("__data_load")), machine.read32(fn("table"))), (1, 0),
                "loader: initialised data is placed at its load address in ROM, not in RAM")
    group.equal(machine.read8(0x3FFFF), 0xFF, "loader: ROM that is not programmed reads 0xFF")
    group.equal(machine.cores[0].call(fn("sum_table")), 0, "call: before the start code ran, .data is still empty")
    machine.reset()
    group.equal((machine.run(100000), console.text, machine.exit_code), ('exit', "api\n", 7), "loader: the program runs")
    group.equal(machine.cores[0].call(fn("sum_table")), 10, "call: the start code has copied .data")


def test_call(group, out):
    machine, elf, _ = api_machine(out)
    cpu, fn = machine.cores[0], elf.symbol
    machine.run(100000)
    before = cpu.sp, cpu.lr, cpu.pc
    group.equal(cpu.call(fn("add3"), 1, 2, 3), 6, "call: three arguments in r0-r2")
    group.equal(cpu.call(fn("add3"), 0xFFFFFFFF, 1, 0), 0, "call: the result wraps like the register")
    group.equal((cpu.call(fn("negate"), 5), cpu.call(fn("negate"), -7)), (0xFFFFFFFB, 7),
                "call: negative values go in and come out as 32-bit patterns")
    group.equal(cpu.call(fn("six"), 1, 2, 3, 4, 5, 6), 91, "call: arguments five and six on the stack")
    group.equal((cpu.call(fn("mul64"), 3, 1, 5, 0), cpu.regs[1]), (15, 5), "call: 64-bit arguments and result as word pairs")
    group.equal(cpu.call(fn("wide"), 1, 0, 0, 2, 4, 3), 16, "call: a 64-bit argument on the stack")
    group.equal((cpu.sp, cpu.lr, cpu.pc), before, "call: SP, LR and PC are as before")
    steps = cpu.steps
    group.equal((machine.run(10, until=before[2]), cpu.steps - steps), ('until', 1),
                "call: run() goes on where the program was (its final loop); 'until' addresses work after a call")
    group.equal((machine.run(10), cpu.pc, cpu.steps - steps), ('max_steps', before[2], 11), "run: exactly 10 steps")

    group.equal(cpu.call(fn("add3"), 1, 1, 1, sp=0x20010000), 3, "call: on a stack of the caller's choice")
    machine.write_bytes(0x20018000, bytes.fromhex("6846 7047"))         # MOV r0, sp; BX lr
        # MOV r0, sp 다음 BX lr을 실행한다.
    group.equal([cpu.call(0x20018000, *range(4 + n), sp=0x20010004) for n in range(4)],
                [0x20010000, 0x20010000, 0x2000FFF8, 0x2000FFF8], "call: with 0..3 stack arguments SP is 8-byte aligned")
    group.equal([machine.read32(0x2000FFF8 + 4 * i) for i in range(4)], [4, 5, 6, 0], "call: they end below the stack pointer")
    cpu.call(fn("poke"), 0x20020000, 0xCAFE)
    group.equal((machine.read32(0x20020000), machine.read32(fn("counter"))), (0xCAFE, 1), "call: side effects in memory")

    for name, args, why in (("spin", (), "1000 steps are used up"), ("quit", (3,), "the machine was stopped (exit)"),
                            ("doze", (), "asleep with nothing to wake it")):
        error = group.raises(lambda: cpu.call(fn(name), *args, max_steps=1000), why, f"call: {name}() does not return")
        group.check(error and f" {name}" in error.report, f"call: the report says that the core is in {name}()")
        group.equal(cpu.call(fn("add3"), 1, 2, 3), 6, f"call: works again after {name}()")
    group.raises(lambda: cpu.call(fn("six"), 1, 2, 3, 4, 5, 6, sp=0x30000000), "stack arguments", "call: no memory at the stack")

    texts = []
    hook = machine.trace = lambda core, pc, text: texts.append(text)
    group.check(machine.trace is hook and Machine().trace is None, "trace: the property returns the hook")
    group.equal((cpu.call(fn("negate"), 3), texts), (0xFFFFFFFD, ["rsbs r0, r0", "bx lr"]), "call: the trace hook is called")
    texts.clear()
    group.raises(lambda: cpu.call(fn("spin"), max_steps=100), "100 steps", "call: spin() with a trace hook")
    group.equal(len(texts), 100, "call: max_steps is exact with a trace hook, too")
    group.raises(lambda: cpu.call(fn("doze")), "nothing to wake it", "call: doze() with a trace hook")


def test_errors(group, out):
    """Misuse of the API is reported."""
    machine, elf, _ = api_machine(out)
    for what, action, reason in (
            ("a file that is no ELF", lambda: Elf(os.path.join(out, "api.c")), "not a 32-bit little-endian ELF"),
            ("reset without a vector table", lambda: Machine().reset(), "reset: read of unmapped address 0x00000000"),
            ("overlapping regions", lambda: machine.map_ram(0x2003F000, 0x2000), "overlaps"),
            ("a region over the system control space", lambda: machine.map_ram(0xE0000000, 0x100000), "overlaps"),
            ("a region of size 0", lambda: machine.map_ram(0x50000000, 0), "bad region"),
            ("a region that ends above 4 GiB", lambda: machine.map_ram(0xFFFFFF00, 0x200), "bad region"),
            ("host access to unmapped memory", lambda: machine.read32(0x50000000), "not inside one RAM/ROM region"),
            ("an unknown schedule", lambda: machine.set_schedule('fifo'), "unknown schedule")):
        group.raises(action, reason, f"errors: {what}")


def test_elf_files(group, out):
    """What load_elf() writes: section contents at their load addresses, nothing else."""
    path = harness.assemble(out, "api_elf", """
    .syntax unified
    .cpu cortex-m0
    .thumb
    .text
    movs r0, #7
    bx lr
    .data
    .word 0x12345678
    .bss
    .space 16
""", """
SECTIONS {
  .text 0x20000400 : { *(.text) }
  .data 0x20000800 : AT(0x20000600) { *(.data) }
  .bss  0x20000900 : { *(.bss) }
}
""")
    with open(path, 'rb') as file:
        data = file.read()
    phoff, = struct.unpack_from('<I', data, 28)
    group.equal(struct.unpack_from('<3I', data, phoff)[1:], (0, 0x20000000),
                "elf: the first segment of this file starts with the ELF header, below .text")

    def load(patch_at=None):
        """RAM after loading a copy of the file, the halfword at patch_at replaced by 0."""
        copy = path
        if patch_at:
            copy = path.replace(".elf", "_patched.elf")
            with open(copy, 'wb') as file:
                file.write(data[:patch_at] + b"\0\0" + data[patch_at + 2:])
        machine = Machine()
        machine.map_ram(0x20000000, 0x1000, fill=0xA5)
        machine.load_elf(copy)
        return machine
    machine = load()
    group.equal((machine.read_bytes(0x20000000, 0x400), machine.cores[0].call(0x20000400, sp=0x20001000)), (b"\xA5" * 0x400, 7),
                "elf: only the section contents are loaded, not the header")
    group.equal([machine.read32(addr) for addr in (0x20000600, 0x20000800, 0x20000900)], [0x12345678, 0xA5A5A5A5, 0xA5A5A5A5],
                "elf: .data goes to its load address; its run address and .bss are left to the start-up code")
    machine = load(patch_at=44)                         # e_phnum = 0
                                                        # e_phnum이 0이다.
    group.equal((machine.read32(0x20000400), machine.read32(0x20000800)), (0x47702007, 0x12345678),
                "elf: without program headers the sections are loaded at their addresses")
    machine = load(patch_at=48)                         # e_shnum = 0
                                                        # e_shnum이 0이다.
    group.equal((machine.read32(0x20000400), machine.read32(0x20000600)), (0x47702007, 0x12345678),
                "elf: without a section table the segments are loaded")
    group.raises(lambda: machine.load_elf(path.replace(".elf", ".o")), "relocatable", "elf: an object file")

    # Static symbols of the same name: 'both' is hidden by a global one, 'same' has one address, 'many' is ambiguous.
    # 이름이 같은 정적 심벌이다. 'both'는 전역 심벌에 가려지고 'same'은 주소가 하나이며 'many'는 모호하다.
    sources = [harness.write_if_changed(os.path.join(out, f"statics_{i}.S"), f"""
    .syntax unified
    .thumb
    .text
    .global only_{i}
only_{i}:
many: .word {i}
{'both: .word 1' if i else '.global both; both: .word 0'}
    .set same, 0x20000000
""") for i in range(3)]
    path = os.path.join(out, "statics.elf")
    harness.tool(harness.ARM_CC, *harness.CPU_FLAGS, '-nostdlib', '-Wl,-Ttext=0x100', '-Wl,-e,0', '-o', path, *sources)
    elf = Elf(path)
    group.equal((elf.symbol("both"), elf.symbol("same"), "many" in elf.symbols), (0x104, 0x20000000, False),
                "elf: a global symbol hides static ones; a name with one value is fine; a name with several is not in 'symbols'")
    group.raises(lambda: elf.symbol("many"), "several static symbols 'many', at 0x100, 0x108, 0x110", "elf: ... and is an error")


def test_memory(group, out):
    machine = Machine()
    machine.map_ram(0x20000000, 0x1000)
    machine.map_rom(0x1000, b"\x01\x02\x03\x04\x05")
    machine.map_rom(0x2000, 0x100, fill=0)
    machine.write32(0x20000010, 0x11223344)
    group.equal((machine.read8(0x20000010), machine.read16(0x20000012), machine.read_bytes(0x20000010, 4)),
                (0x44, 0x1122, b"\x44\x33\x22\x11"), "memory: little endian")
    machine.write16(0x20000011, 0xAABB)                 # the host may write at any alignment
                                                        # 호스트는 정렬에 관계없이 쓸 수 있다.
    machine.write8(0x20000013, 0x1FF)
    group.equal(machine.read32(0x20000010), 0xFFAABB44, "memory: write8 / write16 keep their size")
    machine.write_bytes(0x20000FFC, bytes(range(4)))
    group.equal(machine.read32(0x20000FFC), 0x03020100, "memory: write_bytes up to the end of a region")
    group.equal((machine.read_bytes(0x1000, 5), machine.read8(0x2000)), (b"\x01\x02\x03\x04\x05", 0),
                "memory: ROM made from bytes, or of a size with a fill value")
    machine.write32(0x2004, 0xDEADBEEF)
    group.equal(machine.read32(0x2004), 0xDEADBEEF, "memory: the host can write ROM")
    group.raises(lambda: machine.read32(0x20000FFE), "not inside one", "memory: a read across the end of a region")
    group.raises(lambda: machine.write_bytes(0x1004, b"12"), "not inside one", "memory: a write across the end of a region")

    # Regions that do not fill whole lookup pages take the slow path of the bus; they behave the same.
    # 조회 페이지 전체를 채우지 않는 영역은 버스의 느린 경로를 쓴다. 동작은 같다.
    first, size = 0x20100014, 0x1E2
    machine.map_ram(first, size + 1)                # one more byte: not enough for an instruction
                                                    # 바이트가 하나 더 있어도 명령 하나에 부족하다.
    code = struct.pack("<8H", 0x6801,               # ldr r1, [r0]
                                                    # ldr r1, [r0] 명령
                       0x3101,                      # adds r1, #1
                                                    # adds r1, #1 명령
                       0x6001,                      # str r1, [r0]
                                                    # str r1, [r0] 명령
                       0x8842,                      # ldrh r2, [r0, #2]
                                                    # ldrh r2, [r0, #2] 명령
                       0x8082,                      # strh r2, [r0, #4]
                                                    # strh r2, [r0, #4] 명령
                       0x7801,                      # ldrb r1, [r0, #0]
                                                    # ldrb r1, [r0, #0] 명령
                       0x7181,                      # strb r1, [r0, #6]
                                                    # strb r1, [r0, #6] 명령
                       0x4770)                      # bx lr
                                                    # bx lr 명령
    for place in (first, first + size - len(code)):
        machine.write_bytes(place, code)
        machine.write_bytes(0x20100040, bytes.fromhex("ff 22 33 44 55 55 55 55"))
        machine.cores[0].call(place, 0x20100040, sp=0x20001000)
        group.equal(machine.read_bytes(0x20100040, 8), bytes.fromhex("00 23 33 44 33 44 00 55"),
                    f"memory: code and data in a region of odd size and alignment, code at {place:#x}")
    for name, code, reason in (("runs off its end", 0xBF00, "instruction fetch from unmapped address 0x201001f6"),
                               ("reads across its end", 0x6800, "read of unmapped address 0x201001f4"),
                               ("writes across its end", 0x6000, "write to unmapped address 0x201001f4")):
        machine.write16(first + size - 2, code)     # NOP, LDR r0, [r0] or STR r0, [r0]
                                                    # NOP, LDR r0, [r0] 또는 STR r0, [r0] 명령
        group.raises(lambda: machine.cores[0].call(first + size - 2, first + size - 2 & ~3, sp=0x20001000),
                     "lockup:", f"memory: code that {name} (and there is no vector table for the HardFault)")
        group.equal(machine.cores[0].fault_reason, reason, f"memory: fault_reason of code that {name}")


def test_registers(group, out):
    """cpu.regs behaves like a list of 16 registers."""
    machine, _, _ = api_machine(out)
    cpu = machine.cores[0]
    cpu.regs[0], cpu.regs[1:3] = -1, (-1 << 31, 0xFFFFFFFF)
    group.equal(cpu.regs[:3], [0xFFFFFFFF, 0x80000000, 0xFFFFFFFF], "regs: negative numbers become 32-bit patterns")
    snapshot, view = list(cpu.regs), cpu.regs
    cpu.regs[5] += 7
    group.check(cpu.regs != snapshot and cpu.regs[5] == 7 and 7 in cpu.regs and cpu.regs.index(7) == 5 and cpu.regs[-1] == cpu.pc,
                "regs: comparison, search and negative indices")
    cpu.regs = snapshot
    group.check(cpu.regs == snapshot and snapshot == cpu.regs and view is cpu.regs, "regs: a snapshot can be put back")
    for what, action in (("a number of 33 bits", lambda: cpu.regs.__setitem__(3, 1 << 32)), ("-2**31 - 1", lambda: setattr(cpu, 'lr', -(1 << 31) - 1)),
                         ("15 registers", lambda: setattr(cpu, 'regs', snapshot[:15])), ("a longer slice", lambda: cpu.regs.__setitem__(slice(0, 2), [1, 2, 3]))):
        group.raises(action, "does not fit" if "2" in what or "33" in what else "there are 16 registers", f"regs: {what} is refused")
    group.equal(cpu.regs, snapshot, "regs: ... and changes nothing")
    cpu.xpsr = 0
    cpu.regs[13], cpu.regs[15] = 0x20000403, 0x100
    group.equal((cpu.sp, cpu.thumb), (0x20000400, 0), "regs: SP has no low bits; an even PC leaves the T bit alone")
    cpu.pc = 0x201
    group.equal((cpu.pc, cpu.thumb), (0x200, 1), "regs: the address of a Thumb function sets the T bit")


def test_failed_call(group, out):
    """A call() that does not return leaves the core as it was, whatever the function has done to it."""
    machine, elf, console = start(out, "failed", """
reset:
    ldr r0, =0x20001000
    msr psp, r0
    movs r0, #2
    msr control, r0
    isb
    cpsid i
idle:
    wfi
    b idle
wreck:                              @ change every register, both stacks and the mode, then end as r0 says
    mov r7, r0
    ldr r1, =0x20000800
    msr msp, r1
    movs r1, #0
    msr control, r1
    isb
    mov r8, r1
    mov lr, r1
    cpsie i
    push {r0-r7}
    cmp r7, #1
    beq 1f
    bhi 2f
    udf #0                          @ 0: HardFault, whose handler does not return
1:  wfi                             @ 1: sleep for good
    b 1b
2:  cpsid i                         @ 2: the steps are used up when the HardFault of the SVC is pending, but not taken yet
    svc #0
    b .
fine:
    adds r0, #1
    bx lr
hardfault:
    b .
""")
    cpu = machine.cores[0]
    group.equal(machine.run(100), 'idle', "failed call: the program sleeps")
    machine.trace = lambda core, pc, text: None         # counts the steps up to the SVC of case 2
                                                        # 사례 2의 SVC까지 단계 수를 센다.
    names = ('msp', 'psp', 'control', 'primask', 'xpsr', 'sleeping', 'active', 'pending', 'ipsr', 'flags')

    def state():
        return cpu.regs[:], *(getattr(cpu, name) if name != 'flags' else cpu.flags[:] for name in names)
    before = state()
    for how, steps, why in ((0, 200, "200 steps"), (1, 200, "nothing to wake it"), (2, 15, "15 steps")):
        error = group.raises(lambda: cpu.call(elf.symbol("wreck"), how, max_steps=steps), why, f"failed call: case {how}")
        group.equal(state(), before, f"failed call: case {how}: registers, stacks, mode and sleep state are as before")
        group.check(error and f"r7  = {how:08x}" in error.report, f"failed call: case {how}: the report shows the state of the failure")
        group.equal(cpu.call(elf.symbol("fine"), 41), 42, f"failed call: case {how}: the next call works")
        cpu.sleeping, cpu.regs[0] = 'wfi', before[0][0]
        cpu.xpsr = before[5]
    group.check(error and "svc #0" in error.report.splitlines()[-1], "failed call: case 2 did stop right behind the SVC")
    group.raises(lambda: cpu.call(elf.symbol("fine"), 0, 0, 0, 0, 5, sp=0x30000000), "stack arguments", "failed call: no stack")
    group.equal(state(), before, "failed call: ... is as if nothing had happened")


DEVICE = 0x40002000
PROGRAM = """
    .equ DEV, 0x40002000
reset:
    movs r0, #5
    movs r1, #3
    adds r0, r0, r1
    push {r4, lr}
    bl sub
    pop {r4, r5}
    ldr r2, =counter
loop:
    ldr r3, [r2]
    adds r3, #1
    str r3, [r2]
    cmp r3, #5
    bne loop
    ldr r4, =DEV
    ldrb r0, [r4, #1]
    ldrh r1, [r4, #2]
    ldr r2, [r4, #4]
    strb r0, [r4, #8]
    strh r1, [r4, #10]
    str r2, [r4, #12]
    ldr r5, =DEV + 0x100            @ a region without callbacks
    str r2, [r5]
    ldr r6, [r5]
    bkpt #0x42
    ldr r7, =DEV + 0x200
    str r0, [r7]                    @ this device stops the run
after_stop:
    wfi
    b .
sub:
    mrs r2, primask
    cpsid i
    cpsie i
    bx lr
    .bss
counter: .space 4
"""


def test_run(group, out):
    machine, elf, console = start(out, "api", PROGRAM)
    cpu, log, texts, breakpoints = machine.cores[0], [], [], []
    machine.map_mmio(DEVICE, 0x100, lambda addr, size, core: log.append(('r', addr, size, core)) or 0xA1B2C3D4,
                     lambda addr, size, value, core: log.append(('w', addr, size, value, core)))
    machine.map_mmio(DEVICE + 0x100, 0x100)
    machine.map_mmio(DEVICE + 0x200, 0x100, None, lambda addr, size, value, core: machine.stop('custom'))
    machine.on_bkpt = lambda core, imm: breakpoints.append((core.index, imm)) or True

    group.equal((elf.symbol("STACK_TOP"), machine.symbolize(0x20002000)), (0x20002000, None),
                "elf: an absolute symbol has a value, but does not describe an address")
    group.check(len(cpu.regs) == 16 and cpu.regs[15] == cpu.pc == elf.symbol("reset") and cpu.regs[13] == cpu.sp == cpu.msp
                and (cpu.lr, cpu.xpsr, cpu.primask, cpu.control, cpu.psp, cpu.sleeping, cpu.steps) ==
                (0xFFFFFFFF, 0x01000000, 0, 0, 0, False, 0), "cpu: register view and reset state")
    machine.step()
    group.equal((cpu.steps, cpu.pc, cpu.regs[0], machine.steps), (1, elf.symbol("reset") + 2, 5, 1), "step: one instruction")
    machine.reset()                                     # the step counters go on across a reset
                                                        # 리셋해도 단계 수를 계속 센다.
    machine.trace = lambda core, pc, text: texts.append((core, pc, text))
    group.equal((machine.run(10), cpu.steps, machine.steps), ('max_steps', 11, 11), "run: stops when the step budget is used up")
    group.equal([text for _, _, text in texts],
                ["movs r0, #5", "movs r1, #3", "adds r0, r0, r1", "push {r4, lr}", f"bl {elf.symbol('sub'):#010x}",
                 "mrs r2, primask", "cpsid i", "cpsie i", "bx lr", "pop {r4, r5}"], "trace: disassembly of each instruction")
    group.equal([(core, pc) for core, pc, _ in texts[:3]], [(0, elf.symbol("reset") + 2 * i) for i in range(3)],
                "trace: core index and address")
    machine.trace = None

    arrivals = 0
    while arrivals < 6 and machine.run(1000, until=elf.symbol("loop")) == 'until':     # 6: a broken run() must not loop here
        # 6번에서 run()에 문제가 있어도 여기서 무한 반복하면 안 된다.
        group.equal((cpu.pc, machine.read32(elf.symbol("counter"))), (elf.symbol("loop"), arrivals),
                    f"run: stops in front of the 'until' address, arrival {arrivals + 1}")
        arrivals += 1
    group.equal(arrivals, 5, "run: calling run() again continues past the address and stops at the next arrival")
    group.equal((cpu.pc, cpu.regs[0], cpu.regs[1], cpu.regs[2], cpu.regs[6]),
                (elf.symbol("after_stop"), 0xD4, 0xC3D4, 0xA1B2C3D4, 0),
                "mmio: stop() ends the run after the instruction; reads are cut to the access size")
    group.equal(log, [('r', DEVICE + 1, 1, 0), ('r', DEVICE + 2, 2, 0), ('r', DEVICE + 4, 4, 0),
                      ('w', DEVICE + 8, 1, 0xD4, 0), ('w', DEVICE + 10, 2, 0xC3D4, 0), ('w', DEVICE + 12, 4, 0xA1B2C3D4, 0)],
                "mmio: callbacks get the absolute address, the size, the value and the core index")
    group.equal(breakpoints, [(0, 0x42)], "bkpt: the hook sees the core and the immediate, and execution goes on")
    group.equal((machine.run(100), cpu.sleeping), ('idle', 'wfi'), "run: 'idle' when the core sleeps and nothing can wake it")

    machine.reset()
    before = cpu.steps
    group.equal((machine.run(1000, until=lambda m: m.cores[0].regs[0] == 8), cpu.steps - before), ('until', 3),
                "run: a callable 'until' is evaluated after every step")
    cpu.pc = elf.symbol("sub") + 1
    cpu.xpsr = 0xA1000000
    group.equal((cpu.pc, cpu.xpsr), (elf.symbol("sub"), 0xA1000000),
                "cpu: the pc setter drops bit 0; the xpsr setter sets the flags and the T bit")
    cpu.regs[15] = elf.symbol("reset") + 1
    machine.step()
    group.equal((cpu.pc, cpu.regs[0]), (elf.symbol("reset") + 2, 5), "cpu: an odd address written to regs[15] works, too")


def test_reset_and_setters(group, out):
    """reset() brings the whole state of a core back; the host-side setters behave like the registers."""
    machine, elf, console = start(out, "reset", "reset:\n    b .\n", vtor=True, mpu=True, unprivileged=True)
    cpu = machine.cores[0]
    lists = ('regs', 'flags', 'prio', 'mpu_rbar', 'mpu_rasr')
    values = ('thumb', 'ipsr', 'primask', 'control', 'msp', 'psp', 'pending', 'active', 'enabled', 'vtor', 'scr', 'st_csr',
              'st_rvr', 'st_cvr', 'mpu_ctrl', 'mpu_rnr', 'sleeping', 'halted', 'event', 'fault_reason')

    def state():
        return {name: getattr(cpu, name)[:] if name in lists else getattr(cpu, name) for name in lists + values}
    fresh = state()
    group.equal(fresh['regs'], [0] * 13 + [0x20002000, 0xFFFFFFFF, elf.symbol("reset")], "reset: registers after reset")
    group.equal([fresh[name] for name in ('flags', 'prio', 'pending', 'active', 'st_csr', 'mpu_ctrl', 'mpu_rasr')],
                [[0] * 4, [0, -3, -2, -1] + [0] * 44, 0, 0, 4, 0, [0] * 8], "reset: system registers after reset")
    cpu.control = 3
    cpu.psp, cpu.primask, cpu.halted = 0x20001000, 1, True
    for name in lists:
        fixed = fresh[name][:4] if name == 'prio' else []   # Reset, NMI and HardFault: no register for these
                                                            # Reset, NMI, HardFault에는 해당 레지스터가 없다.
        getattr(cpu, name)[:] = fixed + [0x40] * (len(fresh[name]) - len(fixed))
    for name in set(values) - {'thumb', 'primask', 'control', 'psp', 'halted'}:
        setattr(cpu, name, 0x44)
    cpu.thumb = 0
    group.equal([name for name, value in state().items() if value == fresh[name]], [], "reset: everything has been changed")
    machine.reset()
    group.equal([name for name, value in state().items() if value != fresh[name]], [], "reset: everything is as before")
    group.equal((machine.run(3), cpu.pc), ('max_steps', elf.symbol("reset")), "reset: the core runs again")

    cpu.sp, cpu.lr = 0x20000FFF, -2
    group.equal((cpu.sp, cpu.lr, cpu.msp), (0x20000FFC, 0xFFFFFFFE, 0x20000FFC), "setters: sp is word aligned, lr has 32 bits")
    machine, elf, console = start(out, "setters", "reset:\n    nop\n    b reset\nhardfault:\n    mrs r7, ipsr\n    b hardfault\n")
    cpu = machine.cores[0]
    machine.run(20)
    report = cpu.report("so far").split("oldest first:\n")[1].splitlines()
    group.equal((len(report), report[-1].split()[:2]), (16, [f"{elf.symbol('reset') + 2:08x}", "b"]),
                "report: the last 16 instructions, the latest one at the end")
    for trace in (None, lambda core, pc, text: None):
        machine.trace = trace
        reason = machine.run(50, until=elf.symbol("reset"))
        group.equal((reason, cpu.report("").splitlines()[-1].split()[1]), ('until', "b"),
                    "report: the instruction at the 'until' address has not been executed yet")
    machine.trace = None
    cpu.xpsr = 0                                        # no T bit
                                                        # T 비트가 없다.
    machine.run(2)
    group.equal(cpu.regs[7], 3, "setters: clearing the T bit makes the next instruction fault")
    cpu.set_pending(6)
    cpu.set_pending(3)
    cpu.clear_pending(6)
    group.equal(cpu.pending, 1 << 16 + 3, "setters: clear_pending() clears one interrupt")


def test_devices(group, out):
    """A device may refuse an access; the helper devices react to their own registers only."""
    machine, elf, console = start(out, "devices", """
reset:
    SYSTICK 200
    b .
systick:
    bx lr
doze:
    wfi
    bx lr
load:
    ldr r0, [r0]
    bx lr
store:
    str r1, [r0]
    bx lr
hardfault:
    ldr r0, [sp, #20]               @ go on at the stacked LR, with 0xBAD in r0
    subs r0, #1
    str r0, [sp, #24]
    ldr r0, =0xBAD
    str r0, [sp]
    bx lr
""", ncores=2)

    def refuse(addr, size, *_):
        raise Fault(f"bus error of the device at {addr:#x}")
    machine.map_mmio(DEVICE, 4, refuse, refuse)
    smp, cpu = devices.Smp(DEVICE + 0x100, 3).attach(machine), machine.cores[0]
    for name in ("load", "store"):
        group.equal((cpu.call(elf.symbol(name), DEVICE, 0), cpu.fault_reason),
                    (0xBAD, f"bus error of the device at {DEVICE:#x}"), f"devices: a Fault of the callback at a {name}")
    group.equal([machine.cores[i].call(elf.symbol("load"), smp.base + 4 * reg) for i in (0, 1) for reg in (0, 1, 2)],
                [0, 2, 0, 1, 2, 0], "devices: COREID, NCORES and IPI read from both cores")
    for reg in (0, 1, 2):
        cpu.call(elf.symbol("store"), smp.base + 4 * reg, 0b10)
        group.equal([core.pending >> 16 for core in machine.cores], [0, 8 * (reg == 2)], f"devices: Smp register {reg} written")
    cpu.call(elf.symbol("store"), console.base, 0x41)
    group.equal((console.text, console.exit_code), ("A", None), "devices: Console: a character is no exit code")

    machine.run(20)                                     # the program has started SysTick by now
                                                        # 이때는 프로그램이 이미 SysTick을 시작한 상태다.
    for trace in (None, lambda core, pc, text: None):
        machine.trace = trace
        before = cpu.cycles
        cpu.call(elf.symbol("doze"))
        group.check(cpu.cycles - before < 210, "devices: a call that sleeps until the next tick returns "
                    f"({cpu.cycles - before} clocks)")
    machine.trace = None


def test_device_clock(group, out):
    """machine.steps is current inside device callbacks, so a timer device can be built on it."""
    for name, options, traced in (("one core", {}, False), ("one core with a trace hook", {}, True),
                                  ("two cores", {'ncores': 2}, False), ("random schedule", {'schedule': 'random'}, False)):
        machine, elf, console = start(out, "timer", """
    .equ TIMER, 0x40002000
reset:
    ldr r4, =TIMER
    ldr r1, [r4]
    nop
    nop
    ldr r2, [r4]
    subs r5, r2, r1
    ldr r0, =1000
wait:                               @ busy wait for 1000 ticks of the timer
    ldr r2, [r4]
    subs r3, r2, r1
    cmp r3, r0
    blo wait
    EXIT r5
""", **options)
        machine.map_mmio(DEVICE, 4, lambda addr, size, core: machine.steps)
        if traced:
            machine.trace = lambda core, pc, text: None
        group.equal((machine.run(5000), machine.exit_code), ('exit', 3), f"device clock, {name}: two reads, three steps apart")
        group.check(1000 < machine.steps < 1020, f"device clock, {name}: the busy wait ends in time ({machine.steps} steps)")


def test_events(group, out):
    """machine.at(): actions in the order of their steps, before the cores have their turn, also while all of them sleep."""
    source = """
reset:
    ldr r0, =NVIC_ISER
    movs r1, #1
    str r1, [r0]
    movs r4, #0
sleep:
    wfi
    b sleep
irq0:
    adds r4, #1
    bx lr
busy:
    subs r0, #1
    bne busy
    bx lr
"""
    for ncores, schedule, traced in ((1, 'lockstep', False), (1, 'lockstep', True), (2, 'lockstep', False), (2, 'cycles', False), (2, 'random', False)):
        what = f"events, {ncores} cores, {schedule}{', trace hook' if traced else ''}"
        machine, elf, _ = start(out, "events", source, ncores=ncores, schedule=schedule)
        cpu, log = machine.cores[0], []
        if traced:
            machine.trace = lambda core, pc, text: None
        machine.run(1000)

        def note(name):
            return lambda: log.append((name, machine.steps - origin))
        origin = machine.steps
        machine.at(origin + 30, note("c"))
        machine.at(origin + 10, note("a"))
        machine.at(origin + 30, note("d"))
        machine.at(origin + 20, lambda: (note("b")(), machine.at(machine.steps, note("next")), machine.at(origin, note("past"))))
        group.equal((machine.run(25), machine.steps - origin), ('max_steps', 25), f"{what}: not idle while an event is scheduled")
        group.equal(log, [("a", 10), ("b", 20), ("past", 21), ("next", 21)], f"{what}: on time; what is late runs in the next step")
        group.equal(machine.run(1000), 'idle', f"{what}: idle when there is no more event")
        group.equal(log[4:], [("c", 30), ("d", 30)], f"{what}: two events in one step, in the order in which they were scheduled")

        # A periodic timer that interrupts core 0, during run() and during call().
        # run()과 call() 중에 코어 0에 인터럽트를 주는 주기 타이머다.
        def tick():
            cpu.set_pending(0)
            machine.at(machine.steps + 50, tick)
        cpu.regs[4], origin = 0, machine.steps
        machine.at(origin + 50, tick)
        group.equal((machine.run(1049), cpu.regs[4]), ('max_steps', 20), f"{what}: a timer with a period of 50 steps in 1049 steps")
        origin, clocks = machine.steps, [core.cycles for core in machine.cores]
        cpu.call(elf.symbol("busy"), 1000)
        elapsed = machine.steps - origin
        group.check(abs(cpu.regs[4] - 20 - elapsed // 50) <= 1 and elapsed >= 2000, f"{what}: the timer goes on while a function is called "
                    f"({cpu.regs[4] - 20} interrupts in {elapsed} steps)")
        group.equal([core.cycles - clock for core, clock in zip(machine.cores, clocks)], [elapsed] + [0] * (ncores - 1),
                    f"{what}: only the core that is called moves")

    machine, elf, _ = start(out, "events", source)
    machine.run(100)
    machine.at(machine.steps + 5, machine.reset)
    group.equal((machine.run(100, until=elf.symbol("reset")), machine.exit_code), ('until', None), "events: a watchdog resets the machine")
    for steps in range(3):
        machine.at(machine.steps + 2, lambda: machine.exit(steps))
        group.equal((machine.run(10), machine.exit_code), ('exit', steps), "events: an event may end the run")
        machine.step()


def test_on_fault(group, out):
    """on_fault(cpu, reason) sees every fault before its HardFault is taken."""
    machine, elf, _ = start(out, "on_fault", """
reset:
    movs r0, #1
here:
    ldr r0, [r0]
    b .
hardfault:
    ldr r0, =0x30000000
    str r0, [r0]
    b .
""")
    seen = []
    machine.on_fault = lambda cpu, reason: seen.append((reason, cpu.pc, cpu.ipsr, machine.steps))
    error = group.raises(lambda: machine.run(100), "lockup: write to unmapped address 0x30000000", "on_fault: a fault in the handler of a fault")
    group.equal([(reason, ipsr, step) for reason, _, ipsr, step in seen],
                [("unaligned word read at 0x00000001", 0, 2), ("write to unmapped address 0x30000000", 3, 4)], "on_fault: both faults")
    group.equal(seen[0][1], elf.symbol("here"), "on_fault: the PC is still at the instruction")
    group.check(error and f"fault in step 2 (Thread): unaligned word read at 0x00000001; pc = {seen[0][1]:08x} here\n" in error.report and
                f"fault in step 4 (HardFault): write to unmapped address 0x30000000; pc = {seen[1][1]:08x} hardfault+0x2\n" in error.report,
                "on_fault: the report lists the same faults")


def test_on_bkpt(group, out):
    """BKPT without a debugger is a HardFault, unless on_bkpt(cpu, imm) returns True."""
    for answer in (True, False, None):
        machine, elf, _ = start(out, "on_bkpt", """
reset:
    movs r5, #1
here:
    bkpt #5
    movs r5, #2                     @ goes on behind the BKPT
    b .
hardfault:
    ldr r6, [sp, #24]
    b .
""")
        cpu, seen = machine.cores[0], []
        machine.on_bkpt = lambda core, imm: seen.append((core.index, imm, core.pc)) or answer
        machine.run(20)
        group.equal((cpu.ipsr, cpu.regs[5], cpu.regs[6]), (0, 2, 0) if answer else (3, 1, elf.symbol("here")),
                    f"on_bkpt: returns {answer}: IPSR, progress of the thread, stacked PC")
        group.equal(seen, [(0, 5, elf.symbol("here"))], f"on_bkpt: returns {answer}: called once, at the BKPT")


def test_interleaving(group, out):
    """The random schedule goes on as if nothing had happened after a call(), with and without a trace hook."""
    traces = []
    for call, hook in ((False, None), (True, None), (True, lambda core, pc, text: None)):
        machine, elf, _ = start(out, "interleaving", "reset:\n    adds r0, #1\n    b reset\nempty:\n    bx lr\n", ncores=3, schedule='random', seed=9)
        machine.run(101)
        if call:
            machine.trace = hook
            for cpu in machine.cores:
                cpu.call(elf.symbol("empty"))
        traces.append([])
        machine.trace = lambda core, pc, text: traces[-1].append(core)
        machine.run(300)
    group.check(traces[0] == traces[1] == traces[2] and len(set(traces[0])) == 3, "random schedule: call() does not change the interleaving")


def run(out, quick):
    return harness.run_tests("loader and API", out, test_loader, test_call, test_registers, test_failed_call, test_errors, test_elf_files,
                             test_memory, test_run, test_reset_and_setters, test_devices, test_device_clock, test_events, test_on_fault,
                             test_on_bkpt, test_interleaving)
