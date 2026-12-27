"""scripts/kwcli/logdec.py: texts and numbers of the log of a device, found by the build id, from devices, from captured
consoles and from streams that hold more than one image."""
import argparse
import contextlib
import io
import json
import os
import struct
import tempfile
import unittest
from unittest import mock

import elfbuild
import tooltest
from devmodel import DeviceModel, Faults, FaultyLink
from kwcli import ident, logdec, mline, run
from kwcli.mline import Text

BASE = 0xFFF00000                                   # KW_CFG_LOG_DICT_BASE
                                                    # KW_CFG_LOG_DICT_BASE 설정
RESETS = {0: 'unknown', 3: 'watchdog'}


def image(build_id, texts, tick_hz=1000, rodata=b'pump\0'):
    """(bytes of an ELF file, {text: its number}). The dictionary begins with 16 zero bytes, as arch/common/image.ld.in says."""
    where, body = {}, bytes(16)
    for text in texts:
        where[text] = BASE + len(body)
        body += text.encode() + b'\0'
    info = ident.BLOCK.pack(ident.MAGIC, ident.BLOCK.size, 1, 0, 0x100, 1, 0, 0x4B01, 2, tick_hz)
    return elfbuild.build([('.rodata', 1, 2, 0x20000, 0x20000, rodata), ('.kw_info', 1, 2, 0x20100, 0x20100, info),
                           ('.note.gnu.build-id', 7, 2, 0x2011C, 0x2011C, ident.NOTE + build_id),
                           (logdec.SECTION, 1, 0, BASE, BASE, body)]), where


def value(line_type, *fields):
    return mline.build(line_type, *fields)


def kv(build_id, tick_hz=1000):
    high, low = struct.unpack('>II', build_id[:8])
    return value('V', 0x100, 1, high, low, 0, 0, 0x4B010002, 1, tick_hz)


class Files(unittest.TestCase):
    A, B = bytes(range(1, 21)), bytes(range(101, 121))

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.said = []
        self.a, self.at = self.write('a.elf', self.A, ['hello', '%u of %u', 'value %d', '%s runs', '%x|%08X|%-4d|%5u|%c|%p|%%|%i'])
        self.b, self.bt = self.write('b.elf', self.B, ['other one', 'other two'], 100)

    def write(self, name, *what):
        data, where = image(*what)
        path = os.path.join(self.dir.name, name)
        with open(path, 'wb') as f:
            f.write(data)
        return path, where

    def decode(self, stream, files=None):
        """The entries of a captured console."""
        path = os.path.join(self.dir.name, 'console')
        with open(path, 'wb') as f:
            f.write(stream)
        self.damage = []
        with logdec.FileLink(path) as device:
            return list(logdec.entries(device, logdec.Decoder([self.a, self.b] if files is None else files, RESETS, self.said.append),
                                       damage=self.damage))

    def texts(self, *lines, **kw):
        return [e['text'] for e in self.decode(kv(self.A) + b''.join(lines), **kw)]


class Lines(Files):
    def test_numbers_and_texts(self):
        at = self.at
        self.assertEqual(self.texts(
            value('L', 1, 1, at['hello']), value('L', 1, 1, 3, 4, at['%u of %u']), value('L', 1, 1, 0xFFFFFFFB, at['value %d']),
            value('L', 1, 1, 0x20000, at['%s runs']), value('L', 1, 1, 0x10000000, at['%s runs']),
            value('L', 1, 1, 0xBEEF, 0xBEEF, 7, 7, 0x41, 0x2000, 0x80000000, at['%x|%08X|%-4d|%5u|%c|%p|%%|%i']),
            value('L', 1, 1, 0xFFFFFFFF, Text('text %d in the image')), value('L', 1, 1, 9, logdec.GONE),
            value('L', 1, 1, at['value %d']), value('L', 1, 1, 5, at['hello'])),
            ['hello', '3 of 4', 'value -5', 'pump runs', '<0x10000000> runs', 'beef|0000BEEF|7   |    7|A|0x2000|%|-2147483648',
             'text -1 in the image', '<string gone> <more arguments: 0x9>', 'value %d', 'hello <more arguments: 0x5>'])
        self.assertEqual((self.said, self.damage), ([], []))

    def test_line(self):
        cut = Text('a long te')
        cut.cut = True
        found = self.decode(kv(self.A) + value('L', 61234, 0x12, self.at['hello']) + value('O', 0x20) + value('L', 5, 4, cut)
                            + b'text of somebody else\r\n' + value('L', 1, 3, 0x01020304, 3, logdec.BOOT) + value('S', 'up', 1))
        self.assertEqual([logdec.shown(e) for e in found],
                         ['[61.234] wrn c1 hello', '--- 32 records lost ---', '[0.005] dbg c0 a long te ...',
                          '--- start of image 01020304, reset: watchdog ---'])

    def test_two_builds(self):
        """Each stretch has the texts and the tick of its own image, whether a $KV or a start marker names it."""
        at, bt = self.at, self.bt
        self.assertEqual(at['hello'], bt['other one'])
        stream = (kv(self.A) + value('L', 1000, 1, at['hello']) + value('L', 1, 3, 0x65666768, 0, 2) + value('L', 100, 1, bt['other one'])
                  + kv(self.B, 100) + value('L', 200, 1, bt['other two']) + value('L', 1, 3, 0x01020304, 0, 2)
                  + value('L', 2000, 1, at['hello']))
        self.assertEqual([(e['text'], e['time']) for e in self.decode(stream) if 'text' in e],
                         [('hello', 1.0), ('other one', 1.0), ('other two', 2.0), ('hello', 2.0)])
        found = self.decode(stream, [self.b])
        self.assertEqual([e['text'] for e in found if 'text' in e],
                         [f'<text {BASE + 16:#x}>', 'other one', 'other two', f'<text {BASE + 16:#x}>'])
        self.assertEqual(len(self.said), 2)                 # once for each way to name it, not for each record
                                                            # 레코드마다가 아니라 이름을 지정하는 방식마다 한 번씩 처리한다.
        self.assertIn('no ELF file with the build id 0102030405060708', self.said[0])

    def test_nobody_says_which_image(self):
        found = self.decode(value('L', 10, 1, 7, self.at['value %d']) * 2, [self.a])
        self.assertEqual([logdec.shown(e) for e in found], [f'[tick 10] err c0 <text {self.at["value %d"]:#x}> <more arguments: 0x7>'] * 2)
        self.assertEqual(self.said, ['nothing before these records says which image has written them'])

    def test_history(self):
        """Without a start marker the time is that of the clock whose upper bits are gone; behind one it is exact, also over the
        end of the 23 bits and for records that come a little out of order."""
        h, top = self.at['hello'], 1 << 23
        found = self.decode(kv(self.A) + b''.join(value('H', *x) for x in (
            (top - 100, 1, h), (100, 1, h), (0, 3, 0x01020304, 3, 2), (1500, 1, h), (1499, 0x11, h), (top - 4096, 1, h), (904, 1, h))))
        self.assertEqual([logdec.shown(e) for e in found],
                         ['[~0.000] err c0 hello', '[~0.200] err c0 hello', '--- start of image 01020304, reset: watchdog ---',
                          '[1.500] err c0 hello', '[1.499] err c1 hello',
                          f'[{(top - 4096) / 1000:.3f}] err c0 hello', f'[{(top + 904) / 1000:.3f}] err c0 hello'])

    def test_damaged(self):
        """A line that was hit is dropped and counted, and none is misread."""
        good = value('L', 1, 1, 3, 4, self.at['%u of %u'])
        for i in range(len(good) - 1):
            bad = good[:i] + bytes((good[i] ^ 1,)) + good[i + 1:]
            found = self.decode(kv(self.A) + bad + good)
            self.assertEqual([e['text'] for e in found], ['3 of 4'], bad)
        for fields in (1, 1), (1, 0, 5), (1, 5, 5), (1, 1, 'zz'), (1, 1, 3, 2), (1,) * 11:
            self.assertEqual(self.decode(value('L', *fields)), [], fields)
            self.assertEqual(len(self.damage), 1)


def chatter(texts):
    """A command `log` of the device model that shows two records."""
    def command(device, args):
        device.line('H', 0, 3, 0x01020304, 3, logdec.BOOT)
        device.line('H', 1500, 1, texts['hello'])
        return 0
        yield
    return command


class Talks(DeviceModel):
    """Has something to say before it is asked, and ends some time after the last command."""
    def __init__(self, texts, **kw):
        super().__init__(build_id=Files.A, **kw)
        self.commands['log'] = chatter(texts)
        self.line('L', 5, 1, texts['hello'])

    def read(self, limit):
        return None if self.clock > 60 else super().read(limit)


class Command(Files):
    def run_log(self, device=None, **given):
        a = argparse.Namespace(**{**dict(port=None, cmd=None, emu=None, baud=None, file=None, elf=[self.a], release=[], history=False,
                                         json=False), **given})
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            with mock.patch.object(logdec, 'open_link', return_value=device) if device else contextlib.nullcontext():
                status = logdec.log(run.Context(tooltest.ROOT, quiet=True), a)
        return status, out.getvalue(), err.getvalue()

    def test_device(self):
        """The record that came before the answer of the device waits for it."""
        for newline in b'\n', b'\r\n':
            for raw in True, False:
                status, out, err = self.run_log(Talks(self.at, newline=newline, raw_lines=raw))
                self.assertEqual((status, out, err), (0, '[0.005] err c0 hello\n', ''))
        status, out, _ = self.run_log(Talks(self.at), history=True, json=True)
        entries = [json.loads(line) for line in out.splitlines()]
        self.assertEqual([(e.get('text'), e.get('start'), e['history']) for e in entries],
                         [('hello', None, False), (None, '01020304', True), ('hello', None, True)])
        self.assertEqual((status, entries[2]['time'], entries[2]['sure']), (0, 1.5, True))

    def test_device_without_the_command(self):
        """It still gives its records, after the time for an answer."""
        device = Talks(self.at)
        del device.commands['version']
        status, out, err = self.run_log(device)
        self.assertEqual((status, out), (0, f'[tick 5] err c0 <text {self.at["hello"]:#x}>\n'))
        self.assertIn('nothing before these records', err)

    def test_bad_line(self):
        """Bytes that flip never make a wrong text."""
        shown = 0
        for seed in range(30):
            status, out, _ = self.run_log(FaultyLink(Talks(self.at), seed=seed, to_host=Faults(flip=0.01)), history=True)
            self.assertEqual(status, 0)
            for line in out.splitlines():
                self.assertRegex(line, r'^\[~?(\d+\.\d{3}|tick \d+)\] err c0 (hello|<text 0xfff00010>)$|^--- start of image 01020304')
                shown += 1
        self.assertGreater(shown, 20)

    def test_file(self):
        path = os.path.join(self.dir.name, 'console')
        with open(path, 'wb') as f:
            f.write(kv(self.A) + value('L', 7, 2, self.at['hello']) + b'$KL,1,1*0000\n')
        status, out, err = self.run_log(file=path, elf=[], release=[self.dir.name])
        self.assertEqual((status, out), (0, '[0.007] wrn c0 hello\n'))
        self.assertIn('1 damaged lines', err)
        with self.assertRaisesRegex(run.Stop, 'history'):
            self.run_log(file=path, history=True)


if __name__ == '__main__':
    unittest.main()
