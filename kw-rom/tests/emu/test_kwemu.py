#!/usr/bin/env python3
"""kwemu: test of the simulator itself.

usage: test_kwemu.py selftest.elf        (kwemu_selftest.S, linked with the vector table at 0)

The program checks instructions, flags and exceptions; this file checks what only the host can see: cycle counts,
schedules, devices, events, faults and the interface that the tests of the ROM use."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))
from kwemu import EmuError, Fault, Machine      # noqa: E402

ELF = None
RAM = 0x20000000


class Simulator(unittest.TestCase):
    def machine(self, ncores=1, schedule='cycles', **devices):
        m = Machine(ncores=ncores, schedule=schedule)
        m.map_rom(0, 0x4000)
        m.map_ram(RAM, 0x1000, fill=0xA5)
        m.map_mmio(0x40000000, 0x100, **devices)
        self.elf = m.load_elf(ELF)
        m.on_bkpt = lambda cpu, imm: self.fail('check %d of kwemu_selftest.S failed' % imm)
        m.reset()
        return m

    def test_program(self):
        for schedule in ('lockstep', 'cycles'):
            m = self.machine(schedule=schedule)
            self.assertEqual(m.run(5000, until=self.elf.symbol('done')), 'until')

    def test_program_finds_errors(self):
        """The checks of the program can fail: one constant of it is changed."""
        m = self.machine()
        code = m.read_bytes(0, 0x1000)
        at = code.index((0x1BD1F980).to_bytes(4, 'little'))
        m.write32(at, 0x1BD1F981)
        with self.assertRaisesRegex(AssertionError, 'check 23 '):
            m.run(5000, until=self.elf.symbol('done'))

    def test_cycles(self):
        m = self.machine()
        cpu = m.cores[0]
        begin = cpu.cycles, cpu.steps
        cpu.call(self.elf.symbol('timed'), sp=RAM + 0x800)
        self.assertEqual((cpu.cycles - begin[0], cpu.steps - begin[1]), (3 + 1 + 3 * 4 + 3 + 3 + 1 + 4 + 6, 16))

    def test_general_loop_agrees(self):
        """With a trace hook the machine takes its general path, clock by clock: same clocks, same result. Runs of odd
        lengths also end inside an instruction and inside an exception entry."""
        for schedule in ('lockstep', 'cycles'):
            fast, slow = self.machine(schedule=schedule), self.machine(schedule=schedule)
            slow.trace = lambda core, pc, text: None
            for n in list(range(1, 40)) * 2:
                fast.run(n)
                slow.run(n)
                a, b = fast.cores[0], slow.cores[0]
                self.assertEqual((a.regs[:], a.xpsr, a.cycles, a.steps), (b.regs[:], b.xpsr, b.cycles, b.steps))

    def test_two_cores(self):
        """Both cores run at the same speed, and one sees what the other writes."""
        for schedule in ('lockstep', 'cycles'):
            m = self.machine(ncores=2, schedule=schedule)
            for cpu in m.cores:
                m.write32(RAM + 4 * cpu.index, 0)
                cpu.regs[0], cpu.pc = RAM + 4 * cpu.index, self.elf.symbol('count_up')
            m.run(7000)
            self.assertEqual(m.read32(RAM), m.read32(RAM + 4))
            self.assertEqual(m.read32(RAM), 875 if schedule == 'cycles' else 1750)     # 2 + 1 + 2 + 3 = 8 clocks
                # 2 + 1 + 2 + 3 = 8클럭
            m.cores[0].regs[0], m.cores[0].pc, m.cores[0].lr = RAM + 4, self.elf.symbol('spin'), self.elf.symbol('done')
            m.run(20)
            self.assertGreaterEqual(m.cores[0].regs[0], 875)

    def test_device(self):
        seen = []

        def read(addr, size, core):
            seen.append((addr, size, core, m.steps))
            return 1 if m.steps > 1000 else 0
        m = self.machine(read=read)
        self.assertEqual(m.cores[0].call(self.elf.symbol('spin'), 0x40000004, sp=RAM + 0x800), 1)
        self.assertEqual({s[:3] for s in seen}, {(0x40000004, 4, 0)})
        self.assertEqual({b[3] - a[3] for a, b in zip(seen, seen[1:])}, {6})            # 2 + 1 + 3 clocks per turn
            # 한 번 반복할 때마다 2 + 1 + 3클럭

    def test_events_and_sleep(self):
        """Time in which everybody sleeps is skipped, and an event comes at its step."""
        m = self.machine()
        times = []
        m.cores[0].pc = self.elf.symbol('sleeper')
        m.at(5_000_000, lambda: times.append(m.steps))
        m.at(6_000_000, lambda: m.stop('alarm'))
        self.assertEqual(m.run(1 << 40), 'alarm')
        self.assertEqual((times, m.steps), ([5_000_000], 6_000_000))
        self.assertEqual(m.run(1 << 40), 'idle')

    def test_reset_request(self):
        m = self.machine()
        count = []
        m.on_sysreset = lambda machine: (count.append(machine.steps), machine.reset())
        cpu = m.cores[0]
        cpu.regs[0], cpu.regs[1], cpu.pc = 0xE000ED0C, 0x05FA0004, self.elf.symbol('poke')      # AIRCR
            # AIRCR 레지스터
        self.assertEqual(m.run(100, until=self.elf.symbol('start')), 'until')
        self.assertEqual(count, [1])

    def test_faults(self):
        """Accesses the bus cannot serve are HardFaults; one inside a HardFault is a lockup."""
        def refuse(addr, size, core):
            raise Fault('bus error')
        for address, text in ((0x30000000, 'unmapped'), (0x20000002, 'unaligned'), (0x40000000, 'bus error')):
            m = self.machine(read=refuse)
            reasons = []
            m.on_fault = lambda cpu, reason: (reasons.append(reason), m.stop('fault'))
            with self.assertRaises(EmuError):
                m.cores[0].call(self.elf.symbol('spin'), address, sp=RAM + 0x800)
            self.assertIn(text, reasons[0])
        m = self.machine()
        with self.assertRaisesRegex(EmuError, 'lockup'):                # no stack: the frame cannot be pushed
            # 스택이 없어 프레임을 넣을 수 없다
            m.cores[0].call(self.elf.symbol('timed'), sp=0x30000000)

    def test_replaced_code(self):
        """Code in RAM may be replaced: the simulator must not run the old instructions."""
        m = self.machine()
        for value in (0x11, 0x22):
            m.write_bytes(RAM + 0x100, bytes([value, 0x20, 0x70, 0x47]))            # movs r0, #value; bx lr
                # movs r0, #value 뒤에 bx lr 실행
            self.assertEqual(m.cores[0].call(RAM + 0x101, sp=RAM + 0x800), value)


if __name__ == '__main__':
    ELF = sys.argv.pop(1)
    unittest.main(verbosity=0)
