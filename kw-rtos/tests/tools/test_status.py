"""scripts/kwcli/status.py against the device model: complete and damaged samples, loads, names, text and JSON."""
import argparse
import contextlib
import io
import json
import unittest
from types import SimpleNamespace
from unittest import mock

import tooltest
from devmodel import DeviceModel, Faults, FaultyLink
from kwcli import ident, mline, run, status

LINE = mline.Line


def context():
    return run.Context(tooltest.ROOT, quiet=True)


def arguments(**given):
    return argparse.Namespace(**{**dict(port=None, cmd=None, emu=None, baud=None, watch=None, elf=[], json=False), **given})


class LosesLines(DeviceModel):
    """Leaves out the lines of status that `lost` names, one set for every call."""
    lost = ()

    def line(self, kind, *fields):
        if kind == 'S' and fields[0] == 'up':
            self.now_lost, self.lost = (self.lost[0], self.lost[1:]) if self.lost else ((), ())
        if kind != 'V' and (fields[0] if kind == 'S' else kind) in getattr(self, 'now_lost', ()):
            return
        super().line(kind, *fields)


class Sample(unittest.TestCase):
    def test_complete(self):
        s = status.sample(DeviceModel())
        self.assertEqual((s['V'].chip, s['up']['tick'], s['up']['abnormal_starts']), (0x4B01, 100, 3))
        self.assertEqual([t['name'] for t in s['thr']], ['shell', ''])
        self.assertEqual(s['boot']['board'], 2)
        self.assertEqual(s['N'], {0: 0, 1: 7, 16: 1})

    def test_lost_lines(self):
        for word in 'boot', 'core', 'thr', 'dev', 'sup', 'mem', 'N', 'end', 'up':
            device = LosesLines()
            device.lost = ({word}, {word})
            self.assertEqual(status.sample(device)['up']['tick'], 300, word)        # the third answer is whole
                # 세 번째 응답은 온전하다.
            device.lost = ({word},) * 3
            with self.assertRaisesRegex(run.Stop, 'no complete answer') as e:
                status.sample(device)
            self.assertEqual(e.exception.status, 1)
            self.assertLessEqual(device.samples, 6)

    def test_bad_link(self):
        """Whatever a link does to the lines, a sample is right or there is none."""
        good = 0
        for seed in range(60):
            device = FaultyLink(DeviceModel(), seed=seed, to_host=Faults(lose=0.0008, flip=0.0008))
            try:
                s = status.sample(device)
            except run.Stop:
                continue
            good += 1
            self.assertEqual((s['up']['tick'] % 100, len(s['thr']), len(s['dev']), s['N']), (0, 2, 2, {0: 0, 1: 7, 16: 1}))
        self.assertGreater(good, 20)

    def test_lines(self):
        up, end = LINE('S', ['up', *'1234567']), lambda n: LINE('S', ['end', n])
        self.assertEqual(status.parse([up, end('0')])['up']['tick'], 1)
        # what a newer device adds: a type and a word that nobody knows here, further fields
        # 새 장치가 추가한 항목이다. 여기서 모르는 타입과 워드, 추가 필드가 있다.
        new = [up, LINE('S', ['core', *'0123456']), LINE('S', ['news', 'a']), LINE('Q', ['1']), LINE('L', ['1']), end('2')]
        self.assertEqual(status.parse(new)['core'][0]['idle_ticks'], 4)
        # an answer that was cut off, and then a whole one
        # 도중에 끊긴 응답 뒤에 온전한 응답이 온다.
        self.assertEqual(status.parse([up, LINE('S', ['core', *'01234']), up, end('0')])['core'], [])
        for wrong in ([], [up], [end('0')], [up, end('1')], [up, LINE('S', ['core', '1']), end('1')], [up, end('x')], [up, LINE('S', ['end'])],
                      [up, LINE('S', ['thr', *'123456']), end('1')], [up, LINE('N', []), end('1')], [LINE('S', ['up', mline.Text('1')]), end('0')]):
            with self.assertRaises(status.Incomplete, msg=wrong):
                status.parse(wrong)


class Words(unittest.TestCase):
    def report(self, device, names=None, before=None):
        return status.Report(context(), status.sample(device), names or status.Names(), before)

    def test_text(self):
        text = self.report(DeviceModel()).text()
        for words in ('for chip 0x4B01, board 0x0002', '100 ticks (0.1 s), 1 core, faults: 0', 'record: new, of the run before',
                      'in a row: 3; recovery level: safe', 'ROM version 7, 1 core\n', 'reset: watchdog; medium: nor; loader: none; firmware: confirmed, slot 3',
                      'slot 4  no image: wrong magic'):
            self.assertIn(words, text)
        self.assertRegex(text, r'(?m)^shell +running +3 +0 +- +424 +1024 +5 +25$')
        self.assertRegex(text, r'(?m)^0x20000200 +blocked +9 +- +- +504 +512 +0 +0$')
        self.assertRegex(text, r'(?m)^device 1 +failed +KW_\w+$')
        self.assertRegex(text, r'(?m)^pump +1 +10 +9$')
        self.assertRegex(text, r'(?m)^counter 16 +1$')
        self.assertNotIn('counter 0', text)

    def test_loads(self):
        device = DeviceModel()
        first = status.sample(device)
        r = self.report(device, before=first).result()
        self.assertEqual((r['cores'][0]['load'], [t['load'] for t in r['threads']]), (0.25, [0.25, 0.0]))
        self.assertRegex(self.report(device, before=first).text(), r'(?m)^0 +25\.0% ')
        # the numbers have 32 bits and start again at 0
        # 숫자는 32비트이며 0부터 다시 시작한다.
        a, b = status.sample(device), status.sample(device)
        for s, back in ((a, 0xFFFFFFE0), (b, 0xFFFFFFE0 + 100)):
            s['up']['tick'] = back & 0xFFFFFFFF
        self.assertEqual(status.loads(b, a)[0], {0: 0.25})
        # after a restart of the device, and at the same tick, there is nothing to compare
        # 장치가 재시작한 뒤나 같은 틱 안에서는 비교할 것이 없다.
        self.assertEqual(status.loads(first, status.sample(device)), ({}, {}))
        self.assertEqual(status.loads(a, a), ({}, {}))
        # another thread in the same storage is another thread
        # 같은 저장 공간을 쓰더라도 다른 스레드로 본다.
        b['thr'][0]['name'] = 'other'
        self.assertNotIn(0x20000100, status.loads(b, a)[1])

    def test_names(self):
        def symbol(name, value, kind=1, shndx=5):
            return SimpleNamespace(name=name, value=value, type=kind, shndx=shndx)
        elf = SimpleNamespace(symbols=[symbol('uart.c', 0, 4, 0xFFF1), symbol('overrun', 0x20001000), symbol('i2c.c', 0, 4, 0xFFF1),
                                       symbol('nack', 0x20001004), symbol('next', 0x20001044), symbol('kw_dev_uart0', 0x10001000),
                                       symbol('kw_sys_heap', 0x20000300), symbol('main', 0x10001014, 2)],
                              symbol={'__kw_cnt_start': 0x20001000, '__kw_cnt_end': 0x20001044}.get)
        r = self.report(DeviceModel(), status.Names(elf)).result()
        self.assertEqual(r['counters'], {'nack (i2c.c)': 7, 'counter 16': 1})
        self.assertEqual([(d['name'], d['state']) for d in r['devices']], [('uart0', 'ready'), ('device 1', 'failed')])
        self.assertEqual((r['memory'][0]['name'], r['memory'][0]['kind']), ('kw_sys_heap', 'heap'))


class CommandLine(tooltest.ToolTest):
    def go(self, device, **given):
        out, err = io.StringIO(), io.StringIO()
        with mock.patch.object(status, 'open_link', return_value=device), contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            result = status.status(context(), arguments(**given))
        return result, out.getvalue(), err.getvalue()

    def test_json(self):
        device = DeviceModel()
        result, out, _ = self.go(device, json=True)
        r = json.loads(out)
        self.assertEqual((result, r['format'], r['up']['crash_record'], r['up']['recovery_level']), (0, 1, 'new', 'safe'))
        self.assertEqual(r['image']['build_id'], '0102030405060708')
        self.assertEqual(r['boot']['firmware'], {'slot': 3, 'how': 'confirmed'})
        self.assertTrue(device.closed)

    def test_watch(self):
        class Ends(DeviceModel):
            def read(self, limit):
                return None if self.samples == 3 and not self.out else super().read(limit)
        result, out, _ = self.go(Ends(), json=True, watch=2.0)
        rows = [json.loads(line) for line in out.splitlines()]
        self.assertEqual((result, [r['up']['tick'] for r in rows]), (0, [200, 300]))
        self.assertEqual([r['cores'][0]['load'] for r in rows], [0.25, 0.25])

    def test_elf_of_another_build(self):
        with mock.patch.object(ident, 'find_elf', return_value=None):
            result, out, err = self.go(DeviceModel(), elf=['x.elf'])
        self.assertEqual(result, 0)
        self.assertIn('no file of --elf has the build id 0102030405060708', err)
        self.assertIn('device 0', out)


if __name__ == '__main__':
    unittest.main()
