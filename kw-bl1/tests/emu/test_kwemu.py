"""Self-test of the simulator: one or more cases for every kind of instruction (result, flags, cycles), the bus, HardFault,
the reset request, and the refusal of what is not modelled.

A case is the instruction as text, its halfwords, the registers and flags before and after, and its Cortex-M0 cycles.
The text has to be what the decoder prints, so a wrong halfword in the table does not go unnoticed.  Whatever 'after'
does not name has to be unchanged.  The expected values follow the pseudo-code of the ARMv6-M manual (DDI 0419).
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))
from kwemu import Fault, Machine, SimError                      # noqa: E402

ROM, RAM, DEV = 0, 0x20000000, 0x40000000
CODE = RAM + 0x100
NAMES = {'r%d' % i: i for i in range(13)}
NAMES.update(sp=13, lr=14, pc=15)

# text, halfwords, before, after, cycles.  Values are hexadecimal; NZCV as letters, upper case = set.
# 텍스트, 하프워드, 실행 전, 실행 후, 사이클 수 순이다. 값은 16진수이고 NZCV는 문자로 표시하며 대문자면 설정된 상태다.
CASES = '''
movs r0, #0             | 2000      | C            | r0=0 ZC             | 1
movs r7, #255           | 27ff      | NZ           | r7=ff               | 1
movs r1, r2             | 0011      | r2=80000000  | r1=80000000 N       | 1
lsls r0, r1, #4         | 0108      | r1=18000001  | r0=80000010 NC      | 1
lsrs r0, r1, #1         | 0848      | r1=3         | r0=1 C              | 1
lsrs r0, r1, #32        | 0808      | r1=80000000  | r0=0 ZC             | 1
asrs r0, r1, #4         | 1108      | r1=80000008  | r0=f8000000 NC      | 1
asrs r0, r1, #32        | 1008      | r1=80000000  | r0=ffffffff NC      | 1
adds r0, r1, r2         | 1888      | r1=7fffffff r2=1 | r0=80000000 NV  | 1
adds r0, r1, r2         | 1888      | r1=ffffffff r2=1 | r0=0 ZC         | 1
adds r0, r1, #7         | 1dc8      | r1=1 C       | r0=8                | 1
adds r3, #255           | 33ff      | r3=ffffff01  | r3=0 ZC             | 1
subs r0, r1, r2         | 1a88      | r1=5 r2=5    | r0=0 ZC             | 1
subs r0, r1, r2         | 1a88      | r1=0 r2=1    | r0=ffffffff N       | 1
subs r0, r1, #1         | 1e48      | r1=80000000  | r0=7fffffff CV      | 1
subs r2, #2             | 3a02      | r2=1         | r2=ffffffff N       | 1
cmp r0, #1              | 2801      | r0=0         | N                   | 1
cmp r0, r1              | 4288      | r0=7fffffff r1=80000000 | NV       | 1
cmp r8, r1              | 4588      | r8=9 r1=8    | C                   | 1
cmn r0, r1              | 42c8      | r0=1 r1=ffffffff | ZC              | 1
ands r0, r1             | 4008      | r0=f0f r1=ff CV | r0=f CV          | 1
eors r0, r1             | 4048      | r0=ff r1=ff  | r0=0 Z              | 1
orrs r0, r1             | 4308      | r0=80000000 r1=1 | r0=80000001 N   | 1
bics r0, r1             | 4388      | r0=ff r1=f   | r0=f0               | 1
mvns r0, r1             | 43c8      | r1=0         | r0=ffffffff N       | 1
tst r0, r1              | 4208      | r0=1 r1=2 C  | ZC                  | 1
muls r0, r1             | 4348      | r0=10001 r1=10001 V | r0=20001 V   | 1
adcs r0, r1             | 4148      | r0=ffffffff r1=0 C | r0=0 ZC       | 1
sbcs r0, r1             | 4188      | r0=5 r1=3    | r0=1 C              | 1
rsbs r0, r1             | 4248      | r1=1         | r0=ffffffff N       | 1
rsbs r0, r1             | 4248      | r1=80000000  | r0=80000000 NV      | 1
lsls r0, r1             | 4088      | r0=3 r1=1f   | r0=80000000 NC      | 1
lsls r0, r1             | 4088      | r0=1 r1=100 C | r0=1 C             | 1
lsrs r0, r1             | 40c8      | r0=80000000 r1=20 | r0=0 ZC        | 1
asrs r0, r1             | 4108      | r0=80000000 r1=40 | r0=ffffffff NC | 1
rors r0, r1             | 41c8      | r0=1 r1=1    | r0=80000000 NC      | 1
mov r8, r1              | 4688      | r1=1234      | r8=1234             | 1
add r8, r1              | 4488      | r8=ffffffff r1=2 | r8=1            | 1
sxth r0, r1             | b208      | r1=8000      | r0=ffff8000         | 1
sxtb r0, r1             | b248      | r1=17f       | r0=7f               | 1
uxth r0, r1             | b288      | r1=12345678  | r0=5678             | 1
uxtb r0, r1             | b2c8      | r1=12345678  | r0=78               | 1
rev r0, r1              | ba08      | r1=12345678  | r0=78563412         | 1
rev16 r0, r1            | ba48      | r1=12345678  | r0=34127856         | 1
revsh r0, r1            | bac8      | r1=80        | r0=ffff8000         | 1
adr r0, 0x20000108      | a001      |              | r0=20000108         | 1
add r0, sp, #8          | a802      |              | r0=20000808         | 1
sub sp, #8              | b082      |              | sp=200007f8         | 1
add sp, #8              | b002      |              | sp=20000808         | 1
ldr r0, [pc, #0] ; 0x20000104 | 4800 |             | r0=deadbeef         | 2
ldr r0, [r1, #4]        | 6848      | r1=20000000  | r0=83828180         | 2
ldrh r0, [r1, #2]       | 8848      | r1=20000004  | r0=8382             | 2
ldrb r0, [r1, #1]       | 7848      | r1=20000004  | r0=81               | 2
ldr r0, [r1, r2]        | 5888      | r1=20000000 r2=4 | r0=83828180     | 2
ldrh r0, [r1, r2]       | 5a88      | r1=20000000 r2=6 | r0=8382         | 2
ldrb r0, [r1, r2]       | 5c88      | r1=20000000 r2=7 | r0=83           | 2
ldrsb r0, [r1, r2]      | 5688      | r1=20000000 r2=4 | r0=ffffff80     | 2
ldrsh r0, [r1, r2]      | 5e88      | r1=20000000 r2=4 | r0=ffff8180     | 2
ldr r0, [sp, #0]        | 9800      | sp=20000004  | r0=83828180         | 2
str r0, [r1, #4]        | 6048      | r0=11223344 r1=20000200 | [204]=11223344 | 2
strh r0, [r1, #2]       | 8048      | r0=11223344 r1=20000200 | [200]=33440000 | 2
strb r0, [r1, #1]       | 7048      | r0=11223344 r1=20000200 | [200]=4400     | 2
str r0, [r1, r2]        | 5088      | r0=5 r1=20000200 r2=4 | [204]=5    | 2
strh r0, [r1, r2]       | 5288      | r0=5 r1=20000200 r2=4 | [204]=5    | 2
strb r0, [r1, r2]       | 5488      | r0=5 r1=20000200 r2=4 | [204]=5    | 2
str r0, [sp, #4]        | 9001      | r0=5 sp=20000200 | [204]=5         | 2
push {r0, lr}           | b501      | r0=5 lr=7 sp=20000208 | sp=20000200 [200]=5 [204]=7 | 3
pop {r1, r2}            | bc06      | sp=20000000  | r1=11 r2=83828180 sp=20000008 | 3
pop {r1, pc}            | bd02      | sp=20000008  | r1=22 pc=20000300 sp=20000010 | 6
stmia r1!, {r0, r2}     | c105      | r0=1 r2=2 r1=20000200 | r1=20000208 [200]=1 [204]=2 | 3
ldmia r1!, {r0, r2}     | c905      | r1=20000000  | r0=11 r2=83828180 r1=20000008 | 3
ldmia r1, {r0, r1}      | c903      | r1=20000000  | r0=11 r1=83828180   | 3
b 0x20000100            | e7fe      |              | pc=20000100         | 3
beq 0x20000108          | d002      | Z            | Z pc=20000108       | 3
beq 0x20000108          | d002      |              |                     | 1
bhi 0x200000fc          | d8fc      | C            | C pc=200000fc       | 3
bge 0x20000108          | da02      | NV           | NV pc=20000108      | 3
bgt 0x20000108          | dc02      | Z            | Z                   | 1
bl 0x20000200           | f000 f87e |              | lr=20000105 pc=20000200 | 4
bl 0x20000000           | f7ff ff7e |              | lr=20000105 pc=20000000 | 4
bx r1                   | 4708      | r1=20000201  | pc=20000200         | 3
blx r1                  | 4788      | r1=20000201  | lr=20000103 pc=20000200 | 3
msr msp, r1             | f381 8808 | r1=20000403  | sp=20000400         | 4
mrs r0, msp             | f3ef 8008 |              | r0=20000800         | 4
mrs r0, primask         | f3ef 8010 |              | r0=1                | 4
mrs r0, control         | f3ef 8014 |              | r0=0                | 4
mrs r0, ipsr            | f3ef 8005 |              | r0=0                | 4
mrs r0, apsr            | f3ef 8000 | NC           | r0=a0000000 NC      | 4
dsb                     | f3bf 8f4f |              |                     | 4
isb                     | f3bf 8f6f |              |                     | 4
cpsid i                 | b672      |              |                     | 1
nop                     | bf00      |              |                     | 1
'''


def machine(read=None, write=None):
    m = Machine()
    m.map_rom(ROM, b'\0' * 12 + (CODE + 0x100 | 1).to_bytes(4, 'little') + b'\0' * 240)
    m.map_ram(RAM, 0x1000)
    m.map_mmio(DEV, 0x100, read or (lambda a, s: 0), write or (lambda a, s, v: None))
    m.poke(RAM, bytes.fromhex('1100000080818283' '2200000001030020'))
    m.poke(CODE + 4, bytes.fromhex('efbeadde'))
    return m


def code(m, *halfwords, at=CODE):
    m.poke(at, b''.join(h.to_bytes(2, 'little') for h in halfwords))


def parse(text):
    regs, flags, words = {}, [0, 0, 0, 0], {}
    for item in text.split():
        if '=' in item:
            name, value = item.split('=')
            if name[0] == '[':
                words[RAM + int(name[1:-1], 16)] = int(value, 16)
            else:
                regs[NAMES[name]] = int(value, 16)
        else:
            flags = [int(f in item) for f in 'NZCV']
    return regs, flags, words


class Instructions(unittest.TestCase):
    def test_table(self):
        for line in CASES.strip().splitlines():
            text, words, before, after, cycles = (f.strip() for f in line.split('|'))
            with self.subTest(line):
                m = machine()
                words = [int(w, 16) for w in words.split()]
                code(m, *words)
                m.start(RAM + 0x800, CODE | 1)
                regs, flags, _ = parse(before)
                for i, value in regs.items():
                    m.regs[i] = value
                m.flags[:] = flags
                expected = m.regs[:]
                expected[15] = CODE + 2 * len(words)
                regs, flags, memory = parse(after)
                for i, value in regs.items():
                    expected[i] = value
                m.run(1)
                self.assertEqual(m._code[CODE].text, text)
                self.assertEqual([f'{r:x}' for r in m.regs], [f'{r:x}' for r in expected])
                self.assertEqual([int(f) for f in m.flags], flags)
                self.assertEqual({a: m.word(a) for a in memory}, memory)
                self.assertEqual((m.cycles, m.faults, m.primask), (int(cycles), [], 1))

    def test_every_condition(self):
        """All 14 conditions on all 16 combinations of flags."""
        for flags in range(16):
            n, z, c, v = (flags >> i & 1 for i in (3, 2, 1, 0))
            taken = (z, not z, c, not c, n, not n, v, not v, c and not z, not c or z, n == v, n != v,
                     not z and n == v, z or n != v)
            for cond in range(14):
                m = machine()
                code(m, 0xD002 | cond << 8)
                m.start(RAM + 0x800, CODE | 1)
                m.flags[:] = n, z, c, v
                m.run(1)
                self.assertEqual(m.regs[15], CODE + (8 if taken[cond] else 2), (cond, flags))

    def test_undefined_and_unpredictable(self):
        for words in ((0xDE00,), (0xBF08,), (0xB100,), (0xF3BF, 0x8F2F), (0xBE00,), (0xDF00,)):
            m = machine()                       # UDF, IT, CBZ, CLREX, BKPT, SVC: a HardFault each
                                                # UDF, IT, CBZ, CLREX, BKPT, SVC가 각각 HardFault를 일으킨다.
            code(m, *words)
            m.start(RAM + 0x800, CODE | 1)
            m.run(1)
            self.assertEqual((m.ipsr, m.regs[15], len(m.faults)), (3, CODE + 0x100, 1), words)
        for words in ((0x4501,), (0xB400,), (0xC000,), (0xF3EF, 0x8D08), (0xB673,)):
            m = machine()                       # CMP of two low registers, empty lists, MRS to SP, CPS f
                                                # 하위 레지스터 두 개의 CMP, 빈 목록, SP로 쓰는 MRS, CPS f
            code(m, *words)
            m.start(RAM + 0x800, CODE | 1)
            self.assertRaisesRegex(SimError, 'UNPREDICTABLE', m.run, 1)


class Exceptions(unittest.TestCase):
    def run_one(self, *words, read=None, sp=RAM + 0x804, r1=DEV, pc=CODE | 1):
        m = machine(read)
        code(m, *words)
        m.start(sp, pc, r0=0x11, r1=r1)
        m.run(1)
        return m

    def test_hardfault_frame(self):
        def bad(addr, size):
            raise Fault('injected')
        m = self.run_one(0x6808, read=bad)      # ldr r0, [r1]
                                                # ldr r0, [r1] 명령
        self.assertEqual((m.ipsr, m.regs[13], m.regs[14], m.regs[15]), (3, RAM + 0x7E0, 0xFFFFFFF9, CODE + 0x100))
        frame = [m.word(RAM + 0x7E0 + 4 * i) for i in range(8)]
        self.assertEqual(frame, [0x11, DEV, 0xBAD00002, 0xBAD00003, 0xBAD0000C, 0xBAD0000E, CODE, 0x01000200])
        self.assertEqual((m.faults, m.sp_min, m.cycles), ([('injected', CODE)], RAM + 0x7E0, 16))

    def test_causes(self):
        for reason, args in (('unaligned word read', dict(r1=RAM + 2)), ('read of unmapped', dict(r1=0x30000000)),
                             ('no memory', dict(pc=0x30000001)), ('never executable', dict(pc=DEV | 1)),
                             ('T bit', dict(pc=CODE))):
            self.assertIn(reason, self.run_one(0x6808, **args).faults[0][0])
        self.assertIn('write to ROM', self.run_one(0x6008, r1=ROM).faults[0][0])

    def test_lockup(self):
        m = self.run_one(0xDE00)
        code(m, 0xDE00, at=CODE + 0x100)
        self.assertRaisesRegex(SimError, 'lockup', m.run, 100)
        self.assertRaisesRegex(SimError, 'lockup', self.run_one, 0xDE00, sp=RAM + 8)

    def test_not_modelled(self):
        for words in ((0xBF30,), (0xBF20,), (0xBF40,), (0xF380, 0x8809), (0xF380, 0x8814), (0xF3EF, 0x8009)):
            self.assertRaisesRegex(SimError, 'does not model', self.run_one, *words)
        self.assertRaisesRegex(SimError, 'does not model', self.run_one, 0x6808, r1=0xE000E010)
        self.assertRaisesRegex(SimError, 'does not model', self.run_one, 0x6008, r1=0xE000E100)
        m = self.run_one(0xDE00)
        code(m, 0x4770, at=CODE + 0x100)        # bx lr in the handler
                                                # 핸들러 안의 bx lr
        self.assertRaisesRegex(SimError, 'return from an exception', m.run, 1)


    def test_vector_base(self):
        """A CPU with VTOR: read, write, exceptions through the table it names.  Without one the address is refused."""
        for words in ((0x6808,), (0x6008,)):
            self.assertRaisesRegex(SimError, 'does not model', self.run_one, *words, r1=0xE000ED08)
        m = Machine(vtor=RAM)
        m.map_ram(RAM, 0x1000)
        m.poke(RAM + 0x400 + 12, (CODE + 0x101).to_bytes(4, 'little'))          # HardFault in the second table only
            # 두 번째 표에만 HardFault가 있다.
        code(m, 0x6808, 0x600A, 0x680B, 0xDE00)         # ldr r0, [r1]; str r2, [r1]; ldr r3, [r1]; undefined
                                                        # ldr r0, [r1] 다음에 str r2, [r1], ldr r3, [r1], 미정의 명령이 이어진다.
        m.start(RAM + 0x800, CODE | 1, r1=0xE000ED08)
        m.regs[2] = RAM + 0x400
        self.assertEqual(m.run(100, until=CODE + 0x100), 'until')
        self.assertEqual((m.regs[0], m.regs[3], m.vtor, m.ipsr), (RAM, RAM + 0x400, RAM + 0x400, 3))
        m.start(RAM + 0x800, CODE + 3, r1=0xE000ED08)
        m.regs[2] = RAM + 0x440
        self.assertRaisesRegex(SimError, 'not a multiple of 256', m.run, 10)


class Running(unittest.TestCase):
    def test_reset_request_needs_the_key(self):
        for value, reason in ((0x05FA0004, 'reset'), (0x00000004, 'max_cycles'), (0x05FA0000, 'max_cycles')):
            m = machine()
            code(m, 0x6008, 0xE7FE)             # str r0, [r1]; b .
                                                # str r0, [r1] 뒤에 b . 실행
            m.start(RAM + 0x800, CODE | 1, r0=value, r1=0xE000ED0C)
            self.assertEqual(m.run(50), reason)

    def test_until_and_call(self):
        m = machine()
        code(m, 0x3801, 0xD1FD, 0x4770)         # 1: subs r0, #1; bne 1b; bx lr
                                                # 1: subs r0, #1 뒤에 bne 1b, bx lr 실행
        m.start(RAM + 0x800, CODE | 1, r0=3)
        self.assertEqual((m.run(100, until=CODE + 4), m.cycles, m.regs[0]), ('until', 10, 0))
        m.start(RAM + 0x800, CODE | 1, r0=3)
        self.assertEqual([(m.run(100, until=CODE), m.regs[0]) for _ in range(2)], [('until', 2), ('until', 1)])
        self.assertEqual(m.call(CODE, 5, sp=RAM + 0x800, max_cycles=100), 0)
        self.assertRaisesRegex(SimError, 'did not return', m.call, CODE, 50, sp=RAM + 0x800, max_cycles=100)

    def test_device(self):
        log = []
        m = machine(lambda a, s: log.append((a, s, m.cycles)) or 0x1FF, lambda a, s, v: log.append((a, s, v)))
        code(m, 0x7808, 0x8048, 0x6048)         # ldrb r0, [r1]; strh r0, [r1, #2]; str r0, [r1, #4]
                                                # ldrb r0, [r1] 뒤에 strh r0, [r1, #2], str r0, [r1, #4] 실행
        m.start(RAM + 0x800, CODE | 1, r1=DEV)
        m.run(6)
        self.assertEqual(log, [(DEV, 1, 0), (DEV + 2, 2, 0xFF), (DEV + 4, 4, 0xFF)])
        m = machine(write=lambda a, s, v: m.stop('device'))
        code(m, 0x6008, 0xE7FE)
        m.start(RAM + 0x800, CODE | 1, r1=DEV)
        self.assertEqual((m.run(100), m.regs[15]), ('device', CODE + 2))

    def test_replaced_code_is_decoded_again(self):
        m = machine()
        code(m, 0x2001, 0x8008, 0xE7FC)         # 1: movs r0, #1; strh r0, [r1]; b 1b, then movs r0, #1 becomes lsls r1, r0, #0
                                                # 1: movs r0, #1 뒤에 strh r0, [r1], b 1b를 실행하고 이후 movs r0, #1이 lsls r1,
                                                # r0, #0으로 바뀐다.
        m.start(RAM + 0x800, CODE | 1, r1=CODE)
        m.run(7)
        self.assertEqual(m._code[CODE].text, 'movs r1, r0')
        m.poke(CODE, b'\x05\x20')
        m.regs[15] = CODE
        m.run(1)
        self.assertEqual(m.regs[0], 5)


if __name__ == '__main__':
    unittest.main()
