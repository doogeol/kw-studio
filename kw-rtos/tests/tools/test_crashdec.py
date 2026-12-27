"""scripts/kwcli/crash.py: the records that tests/subsys/diag/test_crash.c makes (data/crash_golden.inc), dumps, damaged and
incomplete ones, a device whose link loses lines, and names from ELF files of the compiler of the boards."""
import argparse
import contextlib
import io
import json
import re
import shutil
import struct
import subprocess
import unittest
import zlib

import tooltest
from devmodel import DeviceModel, Faults, FaultyLink
from kwcli import crash, mline, run

GCC = 'arm-none-eabi-gcc'
ID = bytes(range(0x21, 0x35))
CAUSE, CODE, FLAGS, ACTION = 36, 37, 39, 40         # offsets in the head
                                                    # 헤더 안의 오프셋
SOURCE = '''void _start(void);
int counter;
__attribute__((noreturn, noinline)) void never(void) { for (;;) counter++; }
__attribute__((noinline)) void last_call(void) { counter = 1; never(); }
__attribute__((noinline)) void behind_it(void) { counter = 2; }
void _start(void) { behind_it(); last_call(); }
'''


def golden():
    """The two answers in data/crash_golden.inc: a fault with registers and stack, a panic."""
    with open(tooltest.ROOT + '/tests/tools/data/crash_golden.inc', encoding='utf-8') as f:
        text = ''.join(json.loads(s) for s in re.findall(r'^"(?:[^"\\]|\\.)*"', f.read(), re.M))
    lines = text.splitlines(keepends=True)
    second = [i for i, line in enumerate(lines) if line.split(',')[2] == '0'][1]
    return ''.join(lines[:second]).encode(), ''.join(lines[second:]).encode()


def record(text):
    got = crash.Collector()
    for line in mline.lines(text):
        got.add(line)
    return got.data()


def seal(data):
    """data with a CRC that fits."""
    return data[:-8] + struct.pack('<I', zlib.crc32(data[:-8])) + data[-4:]


def changed(data, *changes):
    """data with bytes replaced: (offset, bytes) or (offset, number of one byte)."""
    out = bytearray(data)
    for at, value in changes:
        value = bytes((value,)) if isinstance(value, int) else value
        out[at:at + len(value)] = value
    return seal(bytes(out))


def ledger(n, age):
    word = age << 16 | n << 8
    return struct.pack('<I', 0x4B << 24 | word | (0xFF - age - n) & 0xFF)


class CrashTest(tooltest.ToolTest):
    def command(self, status, *, device=None, **given):
        """kw crash in this process: (output, messages)."""
        a = argparse.Namespace(**{**dict(port=None, cmd=None, emu=None, baud=None, file=None, area=None, elf=[], release=[], clear=False,
                                         json=False), **given})
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            opened, crash.open_link = crash.open_link, lambda *_: device
            try:
                got = crash.crash(run.Context(tooltest.ROOT), a)
            except run.Stop as e:
                got = e.status
                print(e, file=err)
            finally:
                crash.open_link = opened
        self.assertEqual(got, status, out.getvalue() + err.getvalue())
        return out.getvalue(), err.getvalue()


class Records(CrashTest):
    def test_golden(self):
        """What the firmware sends is what the host understands."""
        fault, panic = golden()
        r = crash.Record(record(fault))
        self.assertEqual((r.cause, r.code, r.core, r.action, r.kw_version, r.arch), (1, 3, 0, 3, 0x010203, 127))
        self.assertEqual(list(r.regs), crash.ARM)
        self.assertEqual((r.regs['pc'], r.regs['lr'], r.regs['sp'], r.regs['exc_return']), (0x20001000, 0x20001101, 0x20000100, 0xFFFFFFFD))
        self.assertEqual(list(r.stack), [~(0x20000100 + 4 * i) & 0xFFFFFFFF for i in range(len(r.stack))])
        self.assertGreaterEqual(len(r.stack), 32)
        out, _ = self.command(1, file=self.write('fault.txt', b'kw> crash\r\n' + fault + b'kw> '))
        for text in (r'cause +fault: ', r'\n +HardFault\n', r'action +reset\n', r'when +1264\.197 s', r'kw-rtos +1\.2\.3', 'pc 20001000',
                     r'\n  20000100  DFFFFEFF '):
            self.assertRegex(out, text)
        out, _ = self.command(1, file=self.write('panic.txt', panic))
        for text in (r'cause +panic: ', r'"no sensor", value 21930 \(0x55AA\)', r'action +not recorded'):
            self.assertRegex(out, text)
        self.assertNotIn('registers', out.replace('registers      host', ''))

    def test_words(self):
        """Every cause, action and flag has words."""
        data = record(golden()[0])
        for changes, text in (((CAUSE, 2), 'fault module:'), ((CAUSE, 4), r'kw_fatal_hook\(3\)'), ((CAUSE, 5), 'client 3 "" did not check in'),
                              ((CAUSE, 99), 'cause 99'), ((ACTION, 0), 'action +halt'), ((ACTION, 1), 'action +kill'), ((ACTION, 2), 'action +unload'),
                              ((ACTION, 9), 'action +9'), ((FLAGS, 0x3F), 'ran out of stack.*could be ended.*on trial.*not the first crash'),
                              ((FLAGS, 0), 'could not be saved')):
            out, _ = self.command(1, area=self.write('area', changed(data, changes) + ledger(0, 0)))
            self.assertRegex(out, text)
        for arch, text in ((2, 'mcause'), (1, 'exc_return'), (9, 'architecture 9')):
            out, _ = self.command(1, area=self.write('area', changed(data, (len(data) - 9, arch))))
            self.assertRegex(out, text)

    def test_dump(self):
        """The area alone or in the middle of more RAM, saved or not, with and without the ledger."""
        data = record(golden()[0])
        for before, after, age in ((b'', b'', None), (b'', ledger(4, 0), 0), (b'\xFF' * 1000, ledger(4, 2) + bytes(4096), 2), (data, b'', None),
                                   (bytes(64), bytes(4), None)):
            r = crash.from_dump(before + data + after)
            self.assertEqual((r.data, r.age, r.saved), (data, age, False))
        other = record(golden()[1])                             # a dump may hold two whole records: the area is at the end of RAM
                                                                # 기록 영역이 RAM 끝에 있어 덤프에 온전한 기록 두 개가 들어갈 수
                                                                # 있다.
        for one, two in (data, other), (other, data):
            r = crash.from_dump(one + ledger(1, 5) + bytes(64) + two + ledger(4, 1))
            self.assertEqual((r.data, r.age), (two, 1))
        counted = data + struct.pack('<I', 0x4B8005 << 8 | 0x7A)        # written by the run that crashed: bit 23, no start since
            # 크래시가 난 실행이 기록했다. 비트 23이 설정돼 있고 이후 기동한 적이 없다.
        self.assertEqual((crash.ledger_age(0x4B80057A), crash.from_dump(counted).age), (0, 0))
        saved = data[:-4] + struct.pack('<I', 0xADBCA8B4)       # the magic is not in the CRC
                                                                # 매직 값은 CRC에 포함하지 않는다.
        self.assertTrue(crash.from_dump(saved).saved)
        self.assertIn('2 starts ago', self.command(1, area=self.write('dump', data + ledger(4, 2)))[0])
        for dump in (b'', bytes(4096), b'\xFF' * 300, data[:-4], data[4:], b'\x4B'):
            with self.assertRaises(ValueError):
                crash.from_dump(dump)
            self.command(1, area=self.write('dump', dump))
        self.command(2, area=self.path('missing'))

    def test_every_flipped_bit(self):
        data = record(golden()[0])
        for bit in range(8 * len(data)):
            spoiled = bytearray(data)
            spoiled[bit // 8] ^= 1 << bit % 8
            with self.assertRaises(ValueError, msg=bit):
                crash.Record(bytes(spoiled))
        for spoiled in (seal(changed(data, (41, 200))), seal(changed(data, (len(data) - 10, 2))), data + bytes(4), data[:60], b''):
            with self.assertRaises(ValueError):
                crash.Record(spoiled)

    def test_console_file(self):
        """Lines of one answer, of several, with a log in between, one damaged or missing."""
        fault, panic = golden()
        lines = fault.splitlines(keepends=True)
        text = lambda *parts: self.write('console', b''.join(parts))                # noqa: E731
        up = mline.build('S', 'up', 100, 1, 0, 3, 1, 1, 2)
        self.assertIn('the run before', self.command(1, file=text(b'boot\r\n', up, *lines[:2], b'a line of the log\r\n', *lines[2:]))[0])
        self.assertIn('panic', self.command(1, file=text(fault, panic))[0])         # the last one
            # 마지막 항목
        self.assertIn('fault', self.command(1, file=text(fault, *panic.splitlines(keepends=True)[:1]))[0])       # the last whole one
            # 마지막 온전한 기록
        self.assertIn('fault', self.command(1, file=text(*lines[1:], *lines[:-1]))[0])                          # two pieces
            # 조각 두 개
        self.assertIn('fault', self.command(1, file=text(*reversed(lines)))[0])
        broken = lines[1][:12] + (b'0' if lines[1][12:13] != b'0' else b'1') + lines[1][13:]
        for parts, why in ((lines[:1] + lines[2:], 'damaged: some of its lines are missing'), ([lines[0], broken] + lines[2:], 'missing'),
                           ([b'kw> crash\r\nno record\r\n'], 'no \\$KC line'), ([], 'no \\$KC line')):
            out, err = self.command(1, file=text(*parts))
            self.assertRegex(out + err, why)
            self.assertNotIn('registers', out)
        self.command(2, file=text(fault), clear=True)


class Devices(CrashTest):
    def device(self, data, **more):
        device = DeviceModel(**more)
        device.record = data
        return device

    def test_device(self):
        data = record(golden()[0])
        device = self.device(data)
        out, _ = self.command(1, device=device, json=True)
        got = json.loads(out)
        self.assertEqual((bytes.fromhex(got['record']), got['age'], got['cause'], got['registers']['pc']), (data, 1, 1, 0x20001000))
        self.assertEqual(device.record, data)
        self.assertIn('no crash record', self.command(1, device=self.device(None))[1])
        silent = self.device(data)
        silent.commands = {}
        self.assertIn('no answer', self.command(1, device=silent)[1])

    def test_clear(self):
        """The record leaves the device after it has arrived whole, and only then."""
        data = record(golden()[0])
        device = self.device(data)
        out, err = self.command(1, device=device, clear=True)
        self.assertIsNone(device.record)
        self.assertIn('fault', out)
        self.assertIn('removed', err)
        damaged = data[:60] + b'\x00\x01' + data[62:]
        device = self.device(damaged)
        self.assertIn('damaged', self.command(1, device=device, clear=True)[1])
        self.assertEqual(device.record, damaged)
        deaf = self.device(data)
        clear = deaf.commands['crash']
        deaf.commands['crash'] = lambda d, args: iter(()) if args else clear(d, args)
        self.assertIn('has not removed', self.command(1, device=deaf, clear=True)[1])

    def test_bad_link(self):
        """Three answers together give the record, or there is none: never a wrong one."""
        data, good = record(golden()[0]), 0
        for seed in range(80):
            inner = self.device(data)
            try:
                got, _ = crash.from_device(FaultyLink(inner, seed=seed, to_host=Faults(lose=0.001, flip=0.001)))
            except run.Stop:
                continue
            if got is not None:
                self.assertEqual(got, data, seed)
                good += 1
        self.assertGreater(good, 40)


@unittest.skipUnless(shutil.which(GCC) and shutil.which('arm-none-eabi-addr2line'), 'no arm-none-eabi-gcc')
class Names(CrashTest):
    def build(self, name, build_id=ID):
        source = self.write('names.c', SOURCE)
        path = self.write(name, b'')                                # makes its directory, too
            # 디렉터리도 만든다.
        subprocess.run([GCC, '-mcpu=cortex-m3', '-mthumb', '-O2', '-g', '-ffreestanding', '-fno-inline', '-fno-reorder-functions', '-fno-toplevel-reorder',
                        '-nostdlib', '-Ttext=0x10000000', f'-Wl,--build-id=0x{build_id.hex()}', source, '-o', path], check=True, timeout=60)
        return path

    def symbols(self, path):
        text = subprocess.run(['arm-none-eabi-nm', path], capture_output=True, text=True, check=True, timeout=60).stdout
        return {f[2]: int(f[0], 16) for f in map(str.split, text.splitlines()) if len(f) == 3}

    def made(self, at, stack=(), lr=0, **more):
        """A record of the Cortex-M image: pc = at, these words first on the stack."""
        data = record(golden()[0])
        words = [(0, ID[:8]), (len(data) - 9, 1), (52 + 24, struct.pack('<I', at)), (52 + 20, struct.pack('<I', lr))]
        words += [(108 + 4 * i, struct.pack('<I', w)) for i, w in enumerate(stack)]
        return self.write('area', changed(data, *words, *more.get('changes', ())))

    def test_places(self):
        elf = self.build('fw.elf')
        at = self.symbols(elf)
        behind = at['behind_it']                                    # the return address of the call that ends last_call()
            # last_call()의 마지막 호출이 쓰는 반환 주소
        area = self.made(at['never'], [behind | 1, behind, 0x20000001, at['_start'] | 1], lr=behind | 1)
        out, _ = self.command(0, area=area, elf=[elf])
        where, callers = out.split('possible callers')
        self.assertRegex(where, r'pc +0x%08X  never at names\.c:3' % at['never'])
        self.assertRegex(callers, r'lr +0x%08X  last_call at names\.c:4' % (behind - 2))
        self.assertRegex(callers, r'sp\+0 +0x%08X  last_call at names\.c:4' % (behind - 2))
        self.assertNotIn('sp+4 ', callers)                          # even: no Thumb code
            # 짝수이므로 Thumb 코드가 아니다.
        self.assertNotIn('sp+8 ', callers)                          # no code
            # 코드가 없다.
        self.assertRegex(callers, r'sp\+12 .* behind_it ')          # it ends where _start begins
            # _start가 시작하는 위치에서 끝난다.
        got = json.loads(self.command(0, area=area, elf=[elf], json=True)[0])
        self.assertEqual([w['what'] for w in got['callers']], ['lr', 'sp+0', 'sp+12'])
        aux = [(CAUSE, 4), (FLAGS, 0), (44, struct.pack('<I', behind | 1))]
        self.assertRegex(self.command(0, area=self.made(0, changes=aux), elf=[elf])[0], r'called from +\S+  last_call ')

    def test_build_id(self):
        right, wrong = self.build('rel/right.elf'), self.build('wrong.elf', ID[::-1])
        area = self.made(self.symbols(right)['never'])
        for given in dict(elf=[wrong]), {}:
            out, err = self.command(1, area=area, **given)
            self.assertIn('pc 10000000', out)                       # the registers are there all the same
                # 그래도 레지스터는 남아 있다.
            self.assertNotIn('never', out)
            self.assertIn(f'no ELF file with the build id {ID[:8].hex()}', err)
        self.assertIn('never at', self.command(0, area=area, elf=[wrong, right])[0])
        self.assertIn('never at', self.command(0, area=area, release=[self.path('rel')])[0])
        self.assertIn('not an ELF file', self.command(2, area=area, elf=[area])[1])


if __name__ == '__main__':
    unittest.main()
