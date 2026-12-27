"""BL1's machine code from its entry to the firmware, or back to the ROM, on the Cortex-M0 simulator.

usage: test_start.py BUILD_DIR CONFIG BOARD [--record]

S1  start: confirmed firmware from every medium of the build; everything the boot contract says about the jump
S2  trial: the tried word is in the storage before the image is loaded; after the last trial start the other slot starts
S3  a bus fault inside BL1 ends in a reset request
S4  stack: the deepest stack of all starts of this file, eMMC errors included
S5  S1 to S4 and S7 hold for the eMMC host of this build; the boards ref_m0 and ref_m0_s cover both
S7  nothing to start: a BL1 on trial asks for a reset after one round, a confirmed one for the ROM's recovery; a BL1 with a
    stream of its own waits for a sender instead
S8  a firmware by BL1's own stream (only a board with kw,recovery-uart)
S9  an information block of a later contract: the firmware starts, the block stays as it was
S10 BL1 came by the stream of the ROM: the firmware is found on every medium of the build, and the block names that medium
(S6, the waits: test_waits.py)
S12 no ROM ran before (debugger): the block and the relay word at the jump are right all the same
S11 the bus accesses of every start above are those recorded in bus_golden.txt
S1 to S3 and S8 also look at the vector base: the relay word, or VTOR on a chip that has one.
"""
import os
import struct
import sys
import unittest

from stub import (CUT, FILL, JUMP_MAGIC, K_TRIED, NOR, REQ_MAGIC, Build, Start, Storage, firmware, rnd)

RECORD = '--record' in sys.argv
BOARD = sys.argv[3]
BUILD = Build(*sys.argv[1:3])
GOLDEN = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'bus_golden.txt')
GOLDEN_HEAD = '''# The bus accesses of BL1 in every start of test_start.py: board, scenario, number of the start, SHA-256.
# Hashed is every access outside ROM and RAM, in order (read or write, address, size, value), without the reads of status
# registers, whose number depends on the speed of the code. A start that a limit of cycles ended has no hash.
# A change that must not alter what BL1 does to the hardware leaves this file as it is. After a change that is meant to
# alter it, record the board again:  python3 test_start.py BUILD_DIR CONFIG BOARD --record
'''
STACK_LIMIT = 600                       # bytes; the loader data area has 4096, less the variables
                                        # 바이트 단위다. 로더 데이터 영역 4096바이트에서 변수 크기를 뺀다.
depth = {}                              # scenario -> bytes of stack
                                        # 시나리오별 스택 바이트 수
buses = {}                              # scenario -> the hash of the bus accesses of each start
                                        # 시나리오별로 각 시작 시 버스 접근의 해시
facts = {}                              # S1.. -> the line printed at the end
                                        # S1 등 각 시나리오가 끝날 때 출력하는 줄


def read_golden():
    """{board: {scenario: [hash of each start]}}"""
    golden = {}
    if os.path.exists(GOLDEN):
        with open(GOLDEN) as f:
            for line in f:
                if not line.startswith('#'):
                    board, name, number, value = line.split()
                    hashes = golden.setdefault(board, {}).setdefault(name, [])
                    hashes.append(value)
                    if int(number) != len(hashes):
                        raise ValueError('bus_golden.txt: start %s of %s %s is out of order' % (number, board, name))
    return golden


def write_golden(board, hashes):
    """Replaces the lines of one board."""
    golden = dict(read_golden(), **{board: hashes})
    with open(GOLDEN, 'w') as f:
        f.write(GOLDEN_HEAD)
        for b in sorted(golden):
            for name in sorted(golden[b], key=lambda n: int(n[1:])):
                f.writelines('%s %s %d %s\n' % (b, name, i + 1, h) for i, h in enumerate(golden[b][name]))


def go(name, storage, **kw):
    s = Start(BUILD, storage, **kw)
    s.result = s.run()
    depth[name] = max(depth.get(name, 0), s.stack())
    buses.setdefault(name, []).append(s.bus(s.result))
    return s


class Machinecode(unittest.TestCase):
    maxDiff = None

    def check_jump(self, s, image, slot, how):
        """Contract 5.2, 6 and 7 at the first instruction of the firmware."""
        b, m = BUILD, s.m
        self.assertEqual(s.result, 'until', m.report('the firmware was not started'))
        d, low = b.data_base, b.code_base
        self.assertEqual((m.regs[0], m.regs[1], m.regs[13], m.regs[15]), (d, JUMP_MAGIC, d + 0x4000, low + 0x80))
        self.assertEqual((m.primask, m.control, m.ipsr, m.faults), (1, 0, 0, []))
        self.assertEqual(m.word(d), 0, 'relay word')
        self.assertEqual(m.vtor, s.rom_vtor, 'the vector base has to be the ROM\'s again')
        want = dict(s.info, fw_slot=slot, fw_how=how)
        if slot:
            want.update({'medium': s.storage.medium, 'reject%d' % slot: 1})
        if b.pll_hz:
            want.update(clk_hz=b.pll_hz, flags=s.info['flags'] | 0x20)
            self.assertEqual(s.clock.control, 3, 'the CPU does not run from the PLL')
        got = s.after()
        self.assertTrue(got.pop('crc_ok'))
        for name in ('reject3', 'reject4'):
            if name != 'reject%d' % slot:
                want[name] = got[name]                  # depends on the scenario
                                                        # 시나리오에 따라 달라진다.
        self.assertEqual(got, want)
        # RAM: the image is there, nothing else changed outside BL1's own areas.
        # RAM에 이미지가 있고 BL1 자체 영역 밖에서는 그 외에 바뀐 것이 없다.
        size = rnd(int.from_bytes(image[12:16], 'little'))
        data, code = m.peek(d, b.data_size), m.peek(low, b.code_size)
        self.assertEqual(code[:size], image[0x1000:0x1000 + size])
        self.assertEqual(set(code[size:b.bl1_base - low]), {FILL}, 'code RAM behind the image')
        self.assertEqual(data[48:-4096], s.before[0][48:-4096], 'gates and the rest of data RAM')
        # The firmware really runs: its first two instructions.
        # 펌웨어의 첫 두 명령어로 실제 실행을 확인한다.
        m.run(4)
        self.assertEqual(m.regs[2], 0x5A)
        if s.storage.medium != NOR:
            self.assertEqual(s.storage.card.state, 'idle', 'the last command to the eMMC has to be CMD0')

    def test_1_start(self):
        slots, cycles = [], 0
        for medium in BUILD.media:
            for versions, slot in (((5, 4), 3), ((5, 6), 4)):
                storage = Storage(medium)
                images = {3: firmware(BUILD, versions[0], 'confirmed'), 4: firmware(BUILD, versions[1], 'confirmed')}
                for where, image in images.items():
                    storage.put(where, image)
                cmd = 0xABCD0A00                        # 10 seconds for a trial; the upper half is the firmware's
                                                        # 시험 시간은 10초이며 상위 절반은 펌웨어용이다.
                s = go('S1', storage, request=(REQ_MAGIC, cmd, ~cmd & 0xFFFFFFFF))
                self.check_jump(s, images[slot], slot, 1)
                self.assertEqual(s.after()['reject%d' % (7 - slot)], 2, 'usable, not loaded')
                self.assertEqual(s.request(), (REQ_MAGIC, 0xABCD0000, 0x5432FFFF))
                self.assertNotIn('write', [h[0] for h in storage.history()])
                slots.append('medium %d slot %d' % (medium, slot))
                cycles = max(cycles, s.m.cycles)
        facts['S1'] = 'started from %s; registers, relay word, block and RAM as the contract says; at most %.1f ms' % (
            ', '.join(slots), cycles * 1000 / BUILD.clock_hz)

    def test_2_trial(self):
        for medium in BUILD.media:
            storage = Storage(medium)
            old, new = firmware(BUILD, 5, 'confirmed'), firmware(BUILD, 6, 'trial')
            storage.put(3, old)
            storage.put(4, new)
            tried = struct.unpack_from('<I', new, 124)[0] ^ K_TRIED
            for n in range(BUILD.trials):
                s = go('S2', storage)
                self.check_jump(s, new, 4, 2)
                record = storage.block(4, 1)
                expected = bytearray(new[512:1024])
                for i in range(n + 1):
                    struct.pack_into('<I', expected, 32 + 16 * i, tried)
                self.assertEqual(record, bytes(expected), 'one more tried word, nothing else')
                history = storage.history()
                at = history.index(('write', 4, 1))
                self.assertEqual([h[0] for h in history].count('write'), 1)
                self.assertEqual(history[at + 1], ('read', 4, 1), 'read back')
                self.assertTrue(all(h[2] < 8 for h in history[:at]), 'the payload was read before the start was recorded')
            s = go('S2', storage)
            self.check_jump(s, old, 3, 1)
            self.assertNotIn('write', [h[0] for h in storage.history()])
        facts['S2'] = '%d trial start(s) recorded before the load, then slot 3 again; media %s' % (BUILD.trials, BUILD.media)

    def test_3_bus_fault(self):
        points = []
        for medium in BUILD.media:
            storage = Storage(medium)
            storage.put(3, firmware(BUILD, 5, 'confirmed'))
            total = Start(BUILD, storage)
            self.assertEqual(total.run(), 'until')
            # The first read, one in the middle, the last one before the jump.  The middle is counted without the polls, so
            # that a faster or slower BL1 is stopped at the same place.
            # 첫 번째 읽기, 중간의 한 번, 점프 전 마지막 읽기다. 중간 위치를 셀 때는 폴링을 제외해 BL1 속도가 달라도 같은 곳에서
            # 멈추게 한다.
            for at in (1, total.data_reads[len(total.data_reads) // 2], total.reads):
                s = go('S3', storage, fault_at=at)
                self.assertEqual(s.result, 'reset')
                self.assertEqual([f[0] for f in s.m.faults], ['injected'])
                table = s.m.word(BUILD.data_base) if BUILD.vector_relay else s.m.vtor
                self.assertEqual(table, BUILD.bl1_base, 'the exception did not come through the table of BL1')
                self.assertEqual(s.request(), (0, 0, 0))
                self.assertEqual(s.m.run(1000), 'max_cycles')   # stays in bl1_fault() until the reset comes
                                                                # 리셋이 올 때까지 bl1_fault()에 머문다.
                points.append(at)
        facts['S3'] = 'a bus error at device read %s ended in a reset request' % ', '.join(map(str, points))

    def test_4_bl1_by_stream(self):
        """Contract 11, story C8.  The other devices of the board do not answer, or answer with an erased content."""
        for medium in BUILD.media:
            storage = Storage(medium)
            image = firmware(BUILD, 5, 'confirmed', min_bl1=BUILD.version)
            storage.put(3, image)
            s = go('S10', storage, how=4, slot=0, medium=4)
            self.check_jump(s, image, 3, 1)
        facts['S10'] = 'BL1 by the stream of the ROM: firmware found on medium %s' % ', '.join(map(str, BUILD.media))

    def test_5_later_contract(self):
        """Contract 8, rule 5.  BL1 works on a block of its own then, which is only as good as the clearing of .bss."""
        storage = Storage(BUILD.board_medium)
        image = firmware(BUILD, 5, 'confirmed')
        storage.put(3, image)
        for version in (2, 0xFFFFFFFF):
            s = go('S9', storage, version=version, request=(REQ_MAGIC, 0x00050A00, 0xFFFAF5FF))
            self.assertEqual(s.result, 'until', s.m.report('the firmware was not started'))
            data = s.m.peek(BUILD.data_base, BUILD.data_size)
            self.assertEqual(data[:-4096], s.before[0][:-4096], 'the block or other data RAM was changed')
            self.assertEqual(s.m.peek(BUILD.code_base, rnd(3000)), image[0x1000:0x1000 + rnd(3000)])
            self.assertEqual((s.m.regs[0], s.m.regs[1], s.m.vtor), (BUILD.data_base, JUMP_MAGIC, s.rom_vtor))
        facts['S9'] = 'versions 2 and 0xFFFFFFFF: firmware started from medium %d, block and request unchanged' % storage.medium

    def test_5_without_a_rom(self):
        """Contract 8, rule 5, and 7: "relay word 0 on every CPU", whatever RAM held before."""
        storage = Storage(BUILD.board_medium)
        storage.put(3, firmware(BUILD, 5, 'confirmed'))
        s = go('S12', storage, magic=0, word0=0xDEADBEEF)
        self.assertEqual(s.result, 'until', s.m.report('the firmware was not started'))
        self.assertEqual((s.m.word(BUILD.data_base), s.m.vtor, s.m.primask), (0, s.rom_vtor, 1))
        got = s.after()
        self.assertEqual([got[n] for n in ('crc_ok', 'version', 'rom', 'cores', 'medium', 'fw_slot', 'fw_how')],
                         [True, 1, 0, 1, storage.medium, 3, 1])
        facts['S12'] = 'without a ROM: relay word 0 and a block of version 1 at the jump'

    @unittest.skipUnless(BUILD.stream, 'no stream in this build')
    def test_6_stream(self):
        storage = Storage(BUILD.media[0])
        good, wrong = firmware(BUILD, 9, size=600), firmware(BUILD, 9, size=600, board=0x7777)
        asked = b'?' * (len(good) // 512)
        for files, sent in (([good], asked + b'K'), ([wrong, good], b'?E\x17' + asked + b'K')):
            s = go('S8', storage, how=4, slot=0, medium=4, files=files)     # BL1 itself came by the stream of the ROM
                # BL1 자체는 ROM의 스트림으로 왔다.
            self.check_jump(s, good, 0, 4)
            self.assertEqual(bytes(s.uart.sent), sent)
            self.assertNotIn('write', [h[0] for h in storage.history()])
        facts['S8'] = 'an image of %d blocks by stream, also after a refused one; %.0f ms at %d cycles per byte' % (
            len(asked), s.m.cycles * 1000 / BUILD.clock_hz, s.uart.byte)

    def test_7_nothing_to_start(self):
        ways = 0
        for medium in BUILD.media:
            wrong = Storage(medium)
            wrong.put(3, firmware(BUILD, 5, 'confirmed', board=0x7777))
            wrong.put(4, firmware(BUILD, 6, 'confirmed', min_bl1=BUILD.version + 1))
            for name, storage in (('empty', Storage(medium)), ('absent', Storage(medium, present=False)), ('refused', wrong)):
                keep = (REQ_MAGIC, 0x00050000, 0xFFFAFFFF)
                s = go('S7', storage, how=2, request=keep)
                self.assertEqual((s.result, s.request(), s.m.faults), ('reset', keep, []), name)
                storage.history()
                self.assertEqual(self.rounds(storage), 1 if name != 'absent' else 0, name)
                ways += 1
            self.assertEqual([s.m.peek(BUILD.data_base + 22, 1)[0], s.m.peek(BUILD.data_base + 23, 1)[0]], [0x17, 0x1A])
            if BUILD.stream:                                    # two rounds without a sender, and it goes on
                                                                # 송신자 없이 두 번 돈 뒤에도 계속 진행한다.
                s = go('S7', wrong, how=1)
                self.assertEqual((s.result, s.request()), ('max_cycles', (0, 0, 0)))
                self.assertEqual(bytes(s.uart.sent[:6]), b'?E\x10?E\x10')
                self.assertGreaterEqual(s.uart.times[1] - s.uart.times[0], 2 * BUILD.clock_hz, 'less than 2 s for the sender')
            else:
                s = go('S7', wrong, how=1)
                self.assertEqual((s.result, s.request()), ('reset', (REQ_MAGIC, 0x10, 0xFFFFFFEF)))
                wrong.history()
                self.assertEqual(self.rounds(wrong), BUILD.rounds)
                s = go('S7', wrong, how=1, request=keep)        # the bits of the firmware stay (contract 5.3)
                                                                # 펌웨어 비트는 유지한다(규약 5.3).
                self.assertEqual((s.result, s.request()), ('reset', (REQ_MAGIC, 0x00050010, 0xFFFAFFEF)))
        facts['S7'] = 'on trial: reset request after one round in %d cases; confirmed: %s' % (
            ways, 'offers its stream again and again' if BUILD.stream else 'recovery asked for after %d rounds' % BUILD.rounds)

    @staticmethod
    def rounds(storage):
        """How often the device was started, since the history() before."""
        return storage.resets if storage.medium == NOR else sum(c[0] == 2 for c in storage.commands)

    def test_8_stack(self):
        """Last: it looks at every start before it, and adds the ways through the error recovery of the eMMC."""
        if BUILD.emmc:
            storage = Storage(BUILD.emmc)
            storage.put(3, firmware(BUILD, 5, 'confirmed'))
            storage.put(4, firmware(BUILD, 6, 'trial'))
            Start(BUILD, storage).run()
            storage.history()
            commands = storage.commands
            for n in range(storage.card.count):         # one command without answer, at every position of a trial start
                                                        # 시험 시작 과정의 각 위치에서 명령 하나에 응답이 없다.
                storage.put(4, firmware(BUILD, 6, 'trial'))
                storage.card.count, storage.card.silent = 0, {n}
                s = go('S4', storage)
                self.assertEqual(s.result, 'until', 'command %d without answer' % n)
                events = storage.history()
                if commands[n][0] == 23:              # no proof the device rejected reliable writes
                                                      # 장치가 신뢰성 쓰기를 거부했다는 증거가 없다.
                    self.assertFalse(any(event[0] == 'write' for event in events))
                    self.assertEqual((s.after()['fw_slot'], s.after()['fw_how']), (3, 1))
        self.assertLessEqual(max(depth.values()), STACK_LIMIT)
        facts['S4'] = 'at most %d bytes of stack (%s), limit %d' % (
            max(depth.values()), ', '.join('%s %d' % i for i in sorted(depth.items())), STACK_LIMIT)
        facts['S5'] = 'the lines above and below ran with the eMMC host "%s"' % BUILD.host if BUILD.emmc else \
            'this board has no eMMC'

    def test_9_bus(self):
        """After all others: what BL1 did to the hardware in each of their starts."""
        if RECORD:
            write_golden(BOARD, buses)
        golden = read_golden().get(BOARD)
        if golden is None:
            facts['S11'] = 'no record of %s in bus_golden.txt' % BOARD
            self.skipTest(facts['S11'])
        self.assertEqual(buses, golden)
        starts = sum(map(len, buses.values()))
        cut = sum(h == CUT for hashes in buses.values() for h in hashes)
        facts['S11'] = 'bus accesses of %d starts as recorded, %d cut by the clock' % (starts - cut, cut)


if __name__ == '__main__':
    del sys.argv[1:]
    program = unittest.main(exit=False)
    for key in sorted(facts):
        print('%s  %s' % (key, facts[key]))
    sys.exit(not program.result.wasSuccessful())
