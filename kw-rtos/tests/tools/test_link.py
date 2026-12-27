"""kwcli/link.py, and the device model of the tests (devmodel.py) with its faulty link."""
import argparse
import os
import pty
import sys
import time
import tty
import unittest
from unittest import mock

import devmodel
import tooltest
from devmodel import DeviceModel, Faults, FaultyLink
from kwcli import link, mline, run, tables


def arguments(**given):
    return argparse.Namespace(**{**dict(port=None, cmd=None, emu=None, baud=None), **given})


class Links(tooltest.ToolTest):
    def collect(self, device, limit=30):
        """Everything until the stream ends."""
        out, end = b'', time.monotonic() + limit
        while (data := device.read(0.2)) is not None:
            out += data
            self.assertLess(time.monotonic(), end, out)
        return out

    def python(self, text):
        return link.CommandLink([sys.executable, '-c', text])

    def test_file(self):
        path = self.write('console', b'one\r\n\x00\xff')
        with link.open_link(None, arguments(file=path)) as device:
            self.assertEqual(self.collect(device), b'one\r\n\x00\xff')
            with self.assertRaisesRegex(run.Stop, 'takes no commands'):
                device.write(b'x')
        with self.assertRaisesRegex(run.Stop, 'No such file'):
            link.open_link(None, arguments(file=path + '2'))

    def test_command(self):
        with link.open_link(None, arguments(cmd=f"'{sys.executable}' -c 'import sys; print(sys.stdin.readline() * 2)'")) as device:
            self.assertEqual(device.read(0), b'')
            device.write(b'abc\n')
            self.assertEqual(self.collect(device), b'abc\nabc\n\n')
        for wrong, message in (("'", 'No closing'), ('', 'names no program|name the device'), ('/no/such/program', 'cannot run')):
            with self.assertRaisesRegex(run.Stop, message):
                link.open_link(None, arguments(cmd=wrong))

    def test_much_data(self):
        """More than a pipe holds, in both directions, every byte value."""
        data = bytes(range(256)) * 2000
        with self.python('import sys; d = sys.stdin.buffer.read(512000); sys.stdout.buffer.write(d[::-1])') as device:
            device.write(data)
            self.assertEqual(self.collect(device), data[::-1])

    def test_child_ends_with_the_link(self):
        """Its children, too: the program leads a group of its own."""
        text = ('import os, subprocess, sys, time\n'
                'c = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(100)"])\n'
                'print(c.pid, flush=True)\ntime.sleep(100)')
        with self.python(text) as device:
            got = b''
            while not got.endswith(b'\n'):
                got += device.read(30) or self.fail('no output')
            child = int(got)
            os.kill(child, 0)
        for _ in range(100):
            try:
                os.kill(child, 0)
            except ProcessLookupError:
                return
            time.sleep(0.05)
        self.fail('the child of the program still runs')

    def test_program_that_takes_nothing(self):
        with self.python('import os, time; os.close(0); time.sleep(1)') as device:
            time.sleep(0.5)
            with self.assertRaises(run.Stop):
                for _ in range(100):
                    device.write(b'x' * 4096)

    def test_port(self):
        """A pseudo terminal in place of a serial port: the port changes no byte, and closing it restores its settings."""
        master, slave = pty.openpty()
        self.addCleanup(os.close, master)
        self.addCleanup(os.close, slave)
        tty.setraw(master)
        device = link.open_link(None, arguments(port=os.ttyname(slave), baud=57600))
        data = bytes(range(256))
        os.write(master, data)
        got = b''
        while len(got) < 256:
            got += device.read(10) or self.fail(got)
        self.assertEqual(got, data)
        self.assertEqual(device.read(0.01), b'')
        device.write(data)
        back = b''
        while len(back) < 256:
            back += os.read(master, 256)
        self.assertEqual(back, data)
        device.close()
        for port, baud, message in ((os.ttyname(slave), 57601, 'not a speed'), (self.write('f', b''), None, 'not a serial port'),
                                    ('/dev/no-such-port', None, 'No such file')):
            with self.assertRaisesRegex(run.Stop, message):
                link.open_link(None, arguments(port=port, baud=baud))

    def test_emu(self):
        """--emu BOARD: the runner with the image of that board; which one, if there are several."""
        ctx = run.Context(tooltest.ROOT, app=self.dir.name)
        with mock.patch.object(run.Context, 'tree', lambda *_: self.path('build/emu_m0')), \
                mock.patch.object(link, 'CommandLink', side_effect=lambda words: words):
            self.write('build/emu_m0/images/a/a.elf', b'')
            words = link.open_link(ctx, arguments(emu='emu_m0'))
            self.assertTrue(words[2].endswith('scripts/kwemu'), words)
            self.assertEqual(words[3:], [self.path('build/emu_m0/images/a/a.elf'), '--dt',
                                         self.path('build/emu_m0/images/a/gen/devicetree_generated.json')])
            self.write('build/emu_m0/images/b/b.elf', b'')
            with self.assertRaisesRegex(run.Stop, 'There are: a b'):
                link.open_link(ctx, arguments(emu='emu_m0'))
            self.assertIn(self.path('build/emu_m0/images/b/b.elf'), link.open_link(ctx, arguments(emu='emu_m0:b')))
            with self.assertRaisesRegex(run.Stop, 'does not run on the simulator'):
                link.open_link(ctx, arguments(emu='ref_m3'))


class Host:
    """The least of a host for `xfer`: serves the blocks that valid lines ask for. The tool itself is not under test here."""

    def __init__(self, device, data):
        self.device, self.data, self.reader, self.lines = device, data, mline.Reader(), []

    def run(self, command, limit=300.0):
        self.device.write(command.encode() + b'\r')
        end = self.device.now() + limit
        while self.device.now() < end:
            for item in self.reader.feed(self.device.read(1.0)):
                if not isinstance(item, mline.Line):
                    continue
                self.lines.append(item)
                if item.type == 'X' and item.number(1):
                    offset, size = item.number(0), item.number(1)
                    if offset + size <= len(self.data):
                        self.device.write(devmodel.frame(offset, self.data[offset:offset + size]))
                elif item.type == 'X':
                    return item.numbers()
        return None


class Model(unittest.TestCase):
    DATA = bytes((i * 7 + i // 256) & 0xFF for i in range(600))

    def transfer(self, seed=0, **faults):
        device = DeviceModel()
        host = Host(FaultyLink(device, seed, **faults), self.DATA)
        end = host.run(f'xfer take {len(self.DATA)}')
        return device, host, end

    def test_numbers_of_the_firmware(self):
        value = {name: number for number, (name, _) in tables.read(tooltest.ROOT, 'result').items()}
        for name in 'ENOENT', 'EINVAL', 'ETIMEOUT', 'ENOTSUP':
            self.assertEqual(getattr(devmodel, name), value[name], name)

    def test_shell(self):
        for newline in b'\n', b'\r\n':
            for raw in False, True:
                device = DeviceModel(newline=newline, raw_lines=raw)
                device.write(b'version\recho a b\rnosuch\r')
                items = mline.Reader().feed(b''.join(iter(lambda: device.read(1), b'')))
                line, = [x for x in items if isinstance(x, mline.Line)]
                self.assertEqual((line.type, line.number(2), line.number(8)), ('V', 0x01020304, 1000))
                self.assertIn(b'a b' + newline, items)
                self.assertTrue(any(b'command not found' in x for x in items if isinstance(x, bytes)))
        before = device.now()
        self.assertEqual((device.read(5.0), device.now()), (b'', before + 5.0))         # its own time, which passes at once
            # 자체 시간이 즉시 흐른다.

    def test_clean_transfer(self):
        device, host, end = self.transfer()
        self.assertEqual((device.received, end, device.requests), (self.DATA, [600, 0, 0], 5))
        self.assertEqual([x.numbers()[:2] for x in host.lines[:2]], [[0, 128], [128, 128]])

    def test_each_fault(self):
        """Every fault alone in every direction, at a share of all places: the transfer completes with the right bytes, and
        the link has done what it was told."""
        for way in 'to_host', 'to_device':
            for name in devmodel.BYTE_FAULTS + devmodel.UNIT_FAULTS:
                units = name in devmodel.UNIT_FAULTS
                for place in range(0, 6 if units else 669 if way == 'to_device' else 90, 1 if units else 13):
                    with self.subTest(way=way, fault=name, place=place):
                        device, host, end = self.transfer(place, **{way: Faults(at={place: name})})
                        direction = host.device.up if way == 'to_host' else host.device.down
                        self.assertEqual(direction.count[name], 1)
                        if end is None:                 # the command itself or the last line was hit: nobody repeats those
                                                        # 명령 자체나 마지막 줄이 영향을 받았다. 이 둘은 다시 보내지 않는다.
                            self.assertTrue(way == 'to_host' or place < 14, (way, place))
                        elif device.received:
                            self.assertEqual((device.received, end), (self.DATA, [600, 0, 0]))

    def test_mixed_faults(self):
        done = 0
        for seed in range(60):
            faults = Faults(lose=0.001, flip=0.001, double_unit=0.1, lose_unit=0.1, late=0.1, garbage=0.1, inside=0.1)
            device, _, end = self.transfer(seed, to_host=faults, to_device=faults)
            self.assertEqual(self.DATA[:len(device.received)], device.received)
            done += end == [600, 0, 0]
            if end == [600, 0, 0]:
                self.assertEqual(device.received, self.DATA)
        self.assertGreater(done, 25)                      # the command or the last line is lost now and then
                                                          # 가끔 명령이나 마지막 줄이 유실된다.

    def test_same_seed_same_run(self):
        faults = Faults(lose=0.01, garbage=0.3)
        runs = [self.transfer(5, to_host=faults, to_device=faults) for _ in range(2)]
        self.assertEqual(*[(d.received, d.requests, d.clock, end) for d, _, end in runs])

    def test_silent_host(self):
        device = DeviceModel()
        device.write(b'xfer take 100\r')
        text = b''
        while device.now() < 60:
            text += device.read(1.0)
        end = mline.lines(text)[-1]
        self.assertEqual((end.type, end.number(0), end.number(2)), ('X', 0, devmodel.ETIMEOUT & 0xFFFFFFFF))
        self.assertEqual(device.requests, 8 * 4)                                # blocks of 100, 64, 32 and 16 bytes
            # 100, 64, 32, 16바이트 블록


if __name__ == '__main__':
    unittest.main()
