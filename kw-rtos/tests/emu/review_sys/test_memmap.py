"""Memory map: every load and store at and across the edges of regions, device accesses of every size, ROM, SCS."""
import itertools
import struct

from . import common
from .common import RAM, Group

CODE, SCS = 0x100, 0xE000E000
# name: (halfword with r0 = address, r1 = data, r2 = 0; size, words, writes, sign extended)
ACCESS = {
    'ldrb': (0x7801, 1, 1, False, False), 'ldrh': (0x8801, 2, 1, False, False), 'ldr': (0x6801, 4, 1, False, False),
    'ldrsb': (0x5681, 1, 1, False, True), 'ldrsh': (0x5E81, 2, 1, False, True), 'strb': (0x7001, 1, 1, True, False),
    'strh': (0x8001, 2, 1, True, False), 'str': (0x6001, 4, 1, True, False), 'ldrb r': (0x5C81, 1, 1, False, False),
    'ldmia': (0xC80A, 4, 2, False, False), 'stmia': (0xC00A, 4, 2, True, False),           # {r1, r3}
        # 레지스터 집합 {r1, r3}
}
HANDLER = struct.pack("<2H", 0x3701, 0xE7FE)                             # HardFault: ADDS r7, #1; B .
    # HardFault에서 ADDS r7, #1 다음 B .을 실행한다.


def machine_with(regions, code):
    """ROM with one instruction and an endless loop at CODE; the HardFault handler counts in r7."""
    machine = common.Machine()
    image = struct.pack("<2I", RAM + 0x1000, CODE + 1) + struct.pack("<I", 0x201) * 46
    image += bytes(CODE - len(image)) + struct.pack("<2H", code, 0xE7FE) + bytes(0xFC) + HANDLER
    machine.map_rom(0, image)
    machine.map_ram(RAM, 0x1000)
    for kind, base, size, arguments in regions:
        getattr(machine, "map_" + kind)(base, size, *arguments)
    machine.reset()
    return machine


def test_region_edges(out, quick):
    """A region may have any size and alignment.  An access works when it is aligned and all of its bytes are in one
    region (and not in ROM, for a store); else HardFault, with no register and no memory changed."""
    group = Group("region edges")
    for kind, (base, size) in itertools.product(('ram', 'rom'), ((0x60000000, 0x100), (0x60000000, 0x102), (0x60000004, 0xFD), (0x600000F9, 0x207), (0x60000010, 3))):
        content = bytes((i * 37 + 129) & 0xFF for i in range(size))
        for name, (code, width, words, writes, signed) in ACCESS.items():
            wrong = []
            for address in [*range(base - 9, base + 6), *range(base + size - 9, base + size + 6)]:
                machine = machine_with([(kind, base, size, (0,))], code)
                machine.write_bytes(base, content)
                cpu, data = machine.cores[0], (0x8899AABB, 0xCCDDEEFF)
                cpu.regs[0], cpu.regs[1], cpu.regs[2], cpu.regs[3] = address, data[0], 0, data[1]
                total = width * words
                good = address % width == 0 and base <= address and address + total <= base + size and not (writes and kind == 'rom')
                partial = writes and kind == 'ram' and address % width == 0 and words == 2 and not good and \
                    base <= address and address + width <= base + size       # STM stops after the first word
                        # STM은 첫 워드 뒤에 멈춘다.
                memory, regs = bytearray(content), [address, data[0], 0, data[1]]
                at = address - base
                if (good or partial) and writes:
                    stored = b''.join(value.to_bytes(4, 'little')[:width] for value in data[:words])[:total if good else width]
                    memory[at:at + len(stored)] = stored
                elif good:
                    values = [int.from_bytes(content[at + i:at + i + width], 'little', signed=signed) & 0xFFFFFFFF
                              for i in range(0, total, width)]
                    regs[1:4:2] = values if words == 2 else [values[0], regs[3]]
                if good and words == 2:
                    regs[0] += 8
                machine.run(1)
                stacked = cpu.active == 1 << 3 and machine.read32(cpu.sp + 24)
                if good != (cpu.active == 0) or (not good and stacked != CODE) or cpu.regs[:4] != regs or \
                        machine.read_bytes(base, size) != memory:
                    wrong.append((hex(address), "allowed" if good else "faulting", cpu.fault_reason, [hex(r) for r in cpu.regs[:4]]))
            group.equal(wrong, [], f"{kind} {base:#x}+{size:#x}: {name} at 30 addresses around both ends")
    machine = machine_with([('ram', 0x60000000, 0x102, ()), ('ram', 0x60000102, 0x100, ())], 0x6801)
    machine.cores[0].regs[0] = 0x60000100
    machine.run(1)
    group.equal(machine.cores[0].active, 1 << 3, "a word that lies half in one region and half in the next one faults")
    # This used to expect a fault or a second access at address 0.  The manual (A3.1) calls it UNPREDICTABLE.
    # 예전에는 결함이 발생하거나 주소 0에 두 번째 접근이 일어날 것으로 예상했다. 매뉴얼(A3.1)은 UNPREDICTABLE로 규정한다.
    machine = machine_with([('ram', 0xFFFFFF00, 0x100, ())], 0xC80A)
    machine.cores[0].regs[0] = 0xFFFFFFFC
    result = common.attempt(lambda: machine.run(1))
    group.check("UNPREDICTABLE" in str(result), f"LDMIA across the end of the address space: {result}")
    return group


def test_devices(out, quick):
    """Device callbacks: absolute address, size, value cut to the size, core; sign extension; the end of the region."""
    group = Group("device accesses")
    base, size, log = 0x40000100, 10, []

    def read(address, width, core):
        log.append(('r', address, width, core))
        return 0xF1E2D3C4B5A69788

    def write(address, width, value, core):
        log.append(('w', address, width, value, core))
    for name, (code, width, words, writes, signed) in ACCESS.items():
        wrong = []
        for address in range(base - 4, base + size + 4):
            log.clear()
            machine = machine_with([('mmio', base, size, (read, write))], code)
            cpu = machine.cores[0]
            cpu.regs[0], cpu.regs[1], cpu.regs[2], cpu.regs[3] = address, 0x8899AABB, 0, 0xCCDDEEFF
            machine.run(1)
            fits = [address % width == 0 and base <= address + i * width and address + (i + 1) * width <= base + size for i in range(words)]
            calls = list(itertools.takewhile(bool, fits))
            want = [('w', address + i * width, width, (0x8899AABB, 0xCCDDEEFF)[i] % 256 ** width, 0) if writes else
                    ('r', address + i * width, width, 0) for i in range(len(calls))]
            value = 0xF1E2D3C4B5A69788 % 256 ** width
            value = (value - 256 ** width) % 2 ** 32 if signed and value >> 8 * width - 1 else value
            loaded = value if all(fits) and not writes else 0x8899AABB
            if log != want or all(fits) != (cpu.active == 0) or cpu.regs[1] != loaded:
                wrong.append((hex(address), log[:], want, hex(cpu.regs[1]), hex(loaded), cpu.fault_reason))
        group.equal(wrong, [], f"{name} at every address of a 10-byte device and around it")

    # A callback may raise Fault: the core that made the access takes the HardFault, the others do not notice.
    # 콜백이 Fault를 일으킬 수 있다. 접근한 코어가 HardFault를 처리하고 다른 코어에는 영향이 없다.
    from kwemu.errors import Fault

    def refuse(address, width, core):
        if core == 1:
            raise Fault("not for core 1")
        return core
    machine = common.Machine(3)
    image = struct.pack("<2I", RAM + 0x1000, CODE + 1) + struct.pack("<I", 0x201) * 46
    machine.map_rom(0, image + bytes(CODE - len(image)) + struct.pack("<2H", 0x6801, 0xE7FE) + bytes(0xFC) + HANDLER)
    machine.map_ram(RAM, 0x1000)
    machine.map_mmio(base, 4, refuse)
    machine.reset()
    for cpu in machine.cores:
        cpu.regs[0], cpu.sp = base, RAM + 0x1000 - 0x100 * cpu.index
    machine.run(2)
    group.equal([(cpu.active, cpu.regs[1]) for cpu in machine.cores], [(0, 0), (8, 0), (0, 2)], "a device that refuses one core")
    return group


def test_system_space(out, quick):
    """The system control space: words only.  Misaligned: HardFault.  Byte, halfword: EmuError, as the README says."""
    group = Group("system control space accesses")
    for name, (code, width, words, writes, signed) in ACCESS.items():
        for address in (SCS + 0x010, SCS + 0xD02, SCS + 0xD03, SCS + 0xD08, SCS + 0xFFC, SCS + 0x1000, SCS - 4):
            machine = machine_with([], code)
            cpu = machine.cores[0]
            cpu.regs[0], cpu.regs[1] = address, 0
            result = common.attempt(lambda: machine.run(1))
            inside = SCS <= address < SCS + 0x1000
            if address % width or not inside or address + width * words > SCS + 0x1000:
                want = 'fault'
            else:
                want = 'ok' if width == 4 else 'error'
            got = 'error' if 'UNPREDICTABLE' in str(result) else 'fault' if cpu.active else 'ok'
            group.equal(got, want, f"{name} at {address:#x}: {result}, {cpu.fault_reason}")
    machine = common.Machine()
    for action, what in ((lambda: machine.map_mmio(SCS, 4), "a device over the system control space"),
                         (lambda: machine.map_ram(SCS - 0x100, 0x101), "RAM that reaches into it")):
        group.check("overlaps" in str(common.attempt(action)), f"{what} is refused")
    group.check(common.attempt(lambda: machine.map_mmio(SCS + 0x1000, 0x1000)) is None, "the private bus outside of it can be mapped")
    return group


def test_rom(out, quick):
    """ROM: a store faults and changes nothing, in every way it can be made; the host can still program it."""
    group = Group("ROM")
    for name, setup, code in (("STR", {}, 0x6001), ("STRB", {}, 0x7001), ("STRH", {}, 0x8001), ("STMIA", {}, 0xC00A),
                              ("PUSH", {'sp': 0x180}, 0xB40A), ("STR [sp]", {'sp': 0x180}, 0x9100)):
        machine = machine_with([], code)
        cpu, before = machine.cores[0], machine.read_bytes(0, 0x200)
        cpu.regs[0], cpu.regs[1] = 0x180, 0x12345678
        for register, value in setup.items():
            setattr(cpu, register, value)
        result = common.attempt(lambda: machine.run(1))
        group.check(machine.read_bytes(0, 0x200) == before and ("ROM" in str(result) or cpu.active == 8 and "ROM" in cpu.fault_reason),
                    f"{name} to ROM: {result}, {cpu.fault_reason}")
    machine.write32(0x180, 0xCAFEF00D)
    group.equal(machine.read32(0x180), 0xCAFEF00D, "the host programs ROM")
    # An interrupt cannot push its frame into ROM: a derived HardFault takes its place, without a frame of its own.
    # 인터럽트 프레임을 ROM에 쌓을 수 없어 파생된 HardFault가 대신 실행된다. 자체 프레임은 없다.
    machine = machine_with([], 0xBF00)
    cpu, before = machine.cores[0], machine.read_bytes(0, 0x200)
    cpu.sp = 0x180
    cpu.enabled |= 1 << 16
    cpu.set_pending(0)
    machine.run(5)
    group.check(cpu.active == 8 and "stacking" in cpu.fault_reason and machine.read_bytes(0, 0x200) == before,
                f"stacking into ROM: {cpu.active:#x}, {cpu.fault_reason}")
    return group


def run(out, quick):
    return [test_region_edges(out, quick), test_devices(out, quick), test_system_space(out, quick), test_rom(out, quick)]
