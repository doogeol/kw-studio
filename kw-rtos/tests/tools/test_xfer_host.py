#!/usr/bin/env python3
"""kwcli/xfer.py: kw send and kw update against the device model, through a line with faults.

    test_xfer_host.py --program PROGRAM     kw send against the real shell and kw_xfer.c: the host program of
                                            tests/subsys/diag/test_xfer.c"""
import argparse
import contextlib
import io
import os
import random
import shlex
import struct
import sys
import unittest
import zlib
from unittest import mock

import tooltest
from devmodel import DeviceModel, Faults, FaultyLink
from kwcli import commands, ident, link, mline, run, xfer

import kwimg

DATA = random.Random(5).randbytes(600)
PROGRAM = ''


def kw(device, *words):
    """(status, output, messages) of a command of kw with this link."""
    out, err = io.StringIO(), io.StringIO()
    a = commands.parse([words[0], '--port', 'model', *words[1:]])
    with mock.patch.object(xfer, 'open_link', lambda ctx, a: device), contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        try:
            result = commands.handler_of(a.chosen)(run.Context(tooltest.ROOT), a)
        except run.Stop as e:
            err.write(str(e))
            result = e.status
    return result, out.getvalue(), err.getvalue()


# ---- kw send
# ---- kw send 명령

class Send(tooltest.ToolTest):
    def setUp(self):
        super().setUp()
        self.file = self.write('file', DATA)

    def test_malformed_requests(self):
        device = mock.Mock()
        for fields in ((0, 65536), (0, 1025), (0, 10, 0), (5, 0, 0, 1)):
            with self.subTest(fields=fields):
                line, = mline.lines(mline.build('X', *fields))
                self.assertIsNone(xfer._request(device, line, bytes(65536)))
                device.write.assert_not_called()

    def test_sizes(self):
        for size in 1, 127, 128, 129, 5000:
            device, data = DeviceModel(), random.Random(size).randbytes(size)
            status, out, err = kw(device, 'send', self.write('n', data), '--', 'take', str(size))
            self.assertEqual((status, out, bytes(device.received)), (0, f'send {size} bytes\n', data), err)
            self.assertTrue(device.closed)

    def test_line_ends(self):
        device = DeviceModel(newline=b'\r\n', raw_lines=False)
        self.assertEqual(kw(device, 'send', self.file, '--', 'take', '600')[0], 0)

    def transfer(self, seed, **faults):
        """(device, (taken, result) or None)"""
        device = DeviceModel()
        try:
            return device, xfer.transfer(FaultyLink(device, seed, **faults), 'take 600', DATA, lambda text: None)
        except run.Stop as e:
            self.assertRegex(str(e), 'outcome unknown|no shell answers|no command xfer')
            return device, None

    def test_each_fault(self):
        """Each fault alone, in each direction, at a share of all places."""
        for way in 'to_host', 'to_device':
            for name in ('lose', 'flip', 'double', 'lose_unit', 'double_unit', 'late', 'garbage', 'inside'):
                units = '_' in name or name in ('late', 'garbage', 'inside')
                for place in range(0, 8 if units else 660 if way == 'to_device' else 120, 1 if units else 7):
                    with self.subTest(way=way, fault=name, place=place):
                        device, end = self.transfer(place, **{way: Faults(at={place: name})})
                        self.assertEqual(DATA[:len(device.received)], bytes(device.received))
                        if end == (600, 0):
                            self.assertEqual(bytes(device.received), DATA)
                        elif way == 'to_device':        # only the command line itself is sent once
                                                        # 명령행 자체만 한 번 보낸다.
                            self.assertTrue(place < 16, (place, end))
                        else:
                            self.assertIsNone(end)      # the last line
                                                        # 마지막 줄

    def test_mixtures(self):
        done = 0
        for seed in range(1000):
            faults = Faults(lose=0.001, flip=0.001, double=0.001, double_unit=0.1, lose_unit=0.05, late=0.05, garbage=0.1, inside=0.05)
            device, end = self.transfer(seed, to_host=faults, to_device=faults)
            self.assertEqual(DATA[:len(device.received)], bytes(device.received))
            if end == (600, 0):
                self.assertEqual(bytes(device.received), DATA)
                done += 1
        self.assertGreater(done, 600)                   # a command line or a last line is hit now and then
                                                        # 명령행이나 마지막 줄이 가끔 영향을 받는다.

    def test_device_gives_up(self):
        """A line that loses a tenth of all bytes behind the command."""
        device = DeviceModel()
        broken = FaultyLink(device, 1)

        def hold(text):                                 # the first line that the command prints
                                                        # 명령이 출력하는 첫 줄
            broken.down.faults = Faults(lose=0.1)
        with self.assertRaisesRegex(run.Stop, r'refused after \d+ of 600 bytes: KW_ETIMEOUT') as e:
            xfer.judge(run.Context(tooltest.ROOT), broken, 600, *xfer.transfer(broken, 'take 600', DATA, hold))
        self.assertEqual(e.exception.status, 1)
        self.assertEqual(DATA[:len(device.received)], bytes(device.received))

    def test_result_of_the_command(self):
        def sink(device):
            return -12 if len(device.received) == 600 else 0
            yield

        def refuse(device, args):
            yield from take(device, args)
            device.sink = sink
            return 0
        device = DeviceModel()
        take, device.commands['take'] = device.commands['take'], refuse
        status, _, err = kw(device, 'send', self.file, '--', 'take', '600')
        self.assertEqual(status, 1)
        self.assertRegex(err, 'refused after 600 of 600 bytes: KW_E[A-Z]+ ')

    def test_sizes_that_do_not_fit(self):
        for command, text in ((('take', '100'), 'took 100 bytes, the file has 600'), (('echo', 'hello'), 'took 0 bytes'),
                              (('take', 'x'), 'refused after 0 of 600 bytes: KW_EINVAL'), (('take', '700'), 'KW_ETIMEOUT')):
            status, out, err = kw(DeviceModel(), 'send', self.file, '--', *command)
            self.assertEqual(status, 1, command)
            self.assertIn(text, err)
            self.assertIn('hello\n' if command[0] == 'echo' else '', out)

    def test_no_such_command(self):
        device = DeviceModel()
        del device.commands['xfer']
        status, _, err = kw(device, 'send', self.file, '--', 'take', '600')
        self.assertEqual(status, 1)
        self.assertIn('KW_CFG_XFER=1', err)
        self.assertLess(device.now(), 5)

    def test_usage(self):
        for words, text in ((('send', self.path('none'), '--', 'x'), 'No such file'), (('send', self.write('e', b''), '--', 'x'), 'is empty'),
                            (('send', self.file, '--', 'x\r\n'), 'ASCII')):
            status, _, err = kw(DeviceModel(), *words)
            self.assertEqual(status, 2)
            self.assertIn(text, err)

    def test_earlier_transfer(self):
        """A device that still asks for the blocks of a transfer that nobody serves any more must not get this file."""
        device, old, new = DeviceModel(), bytes(600), b'\xff' * 600
        device.write(b'xfer take 600\r')
        device.write(xfer.frame(0, old[:128]))
        while len(device.received) < 128:
            device.read(0.1)
        kept = []
        take = device.commands['take']

        def note(device, args):
            kept.append(bytes(device.received))
            return (yield from take(device, args))
        device.commands['take'] = note
        self.assertEqual(kw(device, 'send', self.write('new', new), '--', 'take', '600')[0], 0)
        self.assertEqual((kept, bytes(device.received)), ([old[:128]], new))

    def test_silence(self):
        """The limit grows with the file: a sector of 4 KB may take 400 ms."""
        def slow(device, args):
            yield from take(device, args)
            device.sink = pause
            return 0

        def pause(device):
            if len(device.received) == 512:
                end = device.clock + self.seconds
                while device.clock < end:
                    yield end - device.clock
            return 0
        data = random.Random(1).randbytes(8192)
        for self.seconds, wanted in (30.5, 0), (33, 1):
            device = DeviceModel()
            take, device.commands['take'] = device.commands['take'], slow
            status, _, err = kw(device, 'send', self.write('f', data), '--', 'take', '8192')
            self.assertEqual(status, wanted, err)
            self.assertIn('outcome unknown' if wanted else '8192 bytes sent', err)

    def test_long_transfer(self):
        """The limits are for one wait: here the waits add up to more than both of them, and each one is short."""
        def slow(device, args):
            yield from take(device, args)
            device.sink = pause
            return 0

        def pause(device):
            end = device.clock + 10
            while device.clock < end:
                yield end - device.clock
            return 0
        device, data = DeviceModel(), random.Random(1).randbytes(128 * 20)
        take, device.commands['take'] = device.commands['take'], slow
        status, _, err = kw(device, 'send', self.write('f', data), '--', 'take', str(len(data)))
        self.assertEqual((status, bytes(device.received)), (0, data), err)
        self.assertGreater(device.now(), 1.2 * xfer.CHATTER * xfer.SILENCE)

    def test_chatty_device(self):
        """The last line of the transfer is lost, or the device was reset in the middle, and its application logs for ever."""
        for asks in 0, 1:
            device = Chatty(asks)
            with self.assertRaisesRegex(run.Stop, 'asked for nothing for 122 s: outcome unknown') as e:
                xfer.transfer(device, 'take 4', b'abcd', lambda text: None)
            self.assertEqual((e.exception.status, device.blocks), (1, asks))
            self.assertTrue(122 <= device.now() < 135, device.now())


class Chatty:
    """A link whose device answers Ctrl-C, asks for a block or not, and then prints a line of its application every second."""
    name = 'chatty'

    def __init__(self, asks):
        self.clock, self.asks, self.blocks, self.pending = 0.0, asks, 0, b''

    def now(self):
        return self.clock

    def write(self, data):
        if data == b'\x03':
            self.pending += b'^C\r\nkw> '
        elif data[:1] == b'\x02':
            self.blocks += 1

    def read(self, seconds):
        if self.clock > 1000:                           # hours for a tool that waits for ever
                                                        # 무한정 기다리는 도구라면 몇 시간 걸린다.
            raise AssertionError('no limit')
        data, self.pending = self.pending, b''
        if data:
            return data
        self.clock += seconds
        if self.asks and not self.blocks:
            text = 'KX,0,4'
            return f'${text}*{zlib.crc32(text.encode()) & 0xFFFF:04x}\n'.encode()
        return b'the application is alive\n'


# ---- kw update
# ---- kw update 명령

CHIP = 0x4B01


def image(version, name, kind=2, board=2, cpu=1, min_bl1=0, min_rom=0, size=5000):
    """An image file for this board, with an identity whose build id is made of `name`; a BL1 has none."""
    build_id = name.encode() * 20
    payload = struct.pack('<II', 0x20010000, 0x10000009)
    if kind == 2:
        payload += ident.BLOCK.pack(ident.MAGIC, ident.BLOCK.size, cpu, 0, 0x100, version, 0, CHIP, board, 1000) + ident.NOTE + build_id[:20]
    payload = payload.ljust(size, name.encode())
    ids = [CHIP, board] + [0] * 14
    head = kwimg.HEADER.pack(kwimg.MAGIC, 1, kind, cpu, 1, 0, 0, size, 0x10000000, 0x10000000, version, 0, min_bl1, min_rom, 0, 1,
                             zlib.crc32(payload), *ids, 0)[:-4]
    head += struct.pack('<I', zlib.crc32(head))
    return head.ljust(4096, b'\xff') + payload.ljust(kwimg.padded(size), b'\0')


class Updater(DeviceModel):
    """A device with an updater. after: what a trial does: 'runs', 'returns' (after the watchdog), 'silent', 'third',
    'dies' (it ends in its status command and the old image starts). boot: which
    $KS,boot line: 'full', 'no_board' or 'none'. built_for: the board in the running image; the device is board 2.
    old_updater: its installation leaves the state 'new', not 'pending'."""

    def __init__(self, after='runs', boot='full', built_for=2, erase=0.5, bl1=3, checked=True, has_status=True, old_updater=False):
        super().__init__(build_id=b'A' * 20)
        self.after, self.boot, self.built_for, self.erase, self.checked = after, boot, built_for, erase, checked
        self.old_updater = old_updater
        self.slots = {1: ['bl1', 'confirmed', bl1, b''], 2: ['bl1', 'confirmed', 1, b''], 3: ['fw', 'confirmed', 10, b'A' * 20],
                      4: ['fw', 'empty', 0, b'']}
        self.bl1, self.bl1_how, self.fw, self.fw_how = (1, 1, 3, 1) if bl1 else (0, 0, 3, 1)
        self.rom, self.reject, self.puts, self.said, self.record = 7, 0, [], [], 0
        self.commands = {'xfer': self.checked_xfer if checked else None, 'update': self.update_command}
        if has_status:
            self.commands.update(version=lambda d, args: self.version(), status=lambda d, args: self.status())
        self.commands = {k: v for k, v in self.commands.items() if v}
        self.through_xfer = False

    def version(self):
        word = [int.from_bytes(self.build_id[i:i + 4], 'big') for i in (0, 4)]
        self.line('V', 0x100, 1, *word, 0, 0, CHIP << 16 | self.built_for, 1, 1000)
        return 0
        yield

    def status(self):
        if self.fw_how == 2 and self.after == 'dies':
            self.slots[self.fw][1] = 'tried'
            self.fw, self.fw_how, self.build_id, self.record = 3, 1, self.slots[3][3], 1
            yield from self.pause(0.5)
            self.put('\nkw-rtos shell.\n')
            return 0
        lines = [('S', 'up', 100, 1, 0, 0, self.record, 0, 0)]
        if self.boot != 'none':
            slots = self.bl1 << 24 | self.bl1_how << 16 | self.fw << 8 | self.fw_how
            lines.append(('S', 'boot', CHIP << 16 | self.rom, 0x03030100, slots, self.reject, self.slots[self.bl1][2] if self.bl1 else 0,
                          *([2] if self.boot == 'full' else [])))
        for line in lines:
            self.line(*line)
        self.line('S', 'end', len(lines) - 1)
        return 0
        yield

    def checked_xfer(self, device, args):
        from devmodel import xfer as run_it
        self.through_xfer = True
        result = yield from run_it(device, args)
        self.through_xfer = False
        return result

    def pause(self, seconds):
        end = self.clock + seconds
        while self.clock < end:
            yield end - self.clock

    def ok(self, result=0):
        self.put('ok\n' if not result else f'error: text ({result})\n')
        return result

    def update_command(self, device, args):
        self.said.append(' '.join(args))
        what, *rest = args
        if what == 'status':
            for n, (kind, state, version, _) in self.slots.items():
                self.put(f'{n} {kind} {state} v{version} 5000{" running" * (n in (self.bl1, self.fw))}\n')
            return 0
        if what == 'put':
            return (yield from self.receive(*rest))
        if what == 'trial':
            return (yield from self.trial(int(rest[0]), int(rest[1])))
        if what == 'confirm':
            for n in self.bl1, self.fw:                 # what runs: a confirmed image is confirmed again, which is ok, too
                                                        # 실행 중인 이미지가 이미 확정된 경우 다시 확정해도 괜찮다.
                if n:
                    self.slots[n][1] = 'confirmed'
            return self.ok()
        if what == 'mirror':
            yield from self.pause(20)
            return self.ok()
        return self.ok(-3)

    def receive(self, kind, size, *flags):
        self.puts.append((kind, *flags))
        self.kind, self.size = kind, int(size)
        self.put('>512\n')
        if self.through_xfer:
            self.expected, self.sink = 512, lambda device: self.part()
            self.received.clear()
            return 0
        self.received.clear()                           # by hand: the bytes as they come
                                                        # 수동으로 도착하는 바이트를 그대로 쓴다.
        while len(self.received) < self.size:
            c = yield 3
            if c is None:
                return self.ok(-1)
            self.received.append(c)
            result = yield from self.part()
            if result:
                return result
        return 0

    def part(self):
        if len(self.received) == 512:
            h = kwimg.Header(bytes(self.received))
            if h.version <= max(x[2] for x in self.slots.values() if x[0] == self.kind) and 'down' not in self.puts[-1]:
                self.expected = 512
                self.put('refused: version, BL1 version or rollback level\n')
                return self.ok(-12)
            yield from self.pause(self.erase)
            self.expected = self.size
            self.put(f'>{self.size - 512}\n')
        if len(self.received) == self.size:
            data = bytes(self.received)
            n = next(n for n, x in self.slots.items() if x[0] == self.kind and n not in (self.bl1, self.fw))
            who = ident.in_bytes(data[4096:])
            self.slots[n] = [self.kind, 'new' if self.old_updater else 'pending', kwimg.Header(data).version, who.build_id if who else b'']
            return self.ok()
        return 0

    def trial(self, slot, seconds):
        if self.slots[slot][1] not in ('new', 'pending'):
            return self.ok(-5)
        if self.after == 'silent':
            while True:
                yield 1e9
        self.input.clear()
        yield from self.pause(0.5)
        if self.after == 'returns':
            yield from self.pause(seconds)
            self.slots[slot][1], self.reject, self.record = 'tried', 0x21 << 32 - 8 * slot, 1
            self.input.clear()
        elif self.slots[slot][0] == 'fw':
            self.fw, self.fw_how = slot, 2
            self.build_id = b'Z' * 20 if self.after == 'third' else self.slots[slot][3]
        else:
            self.bl1, self.bl1_how = slot, 2
        self.put('\nkw-rtos shell.\n')
        return 0


class Update(tooltest.ToolTest):
    def run_it(self, device, data, *options, status=0, text='', out=''):
        s, o, e = kw(device, 'update', self.write('x.img', data), *options)
        self.assertEqual(s, status, (o, e))
        self.assertIn(text, e)
        self.assertIn(out, o)
        self.sent = bytes(device.received) == data
        return o + e

    def test_install_only(self):
        for device, options in (Updater(), ()), (Updater(checked=False), ('--raw',)), (Updater(checked=False, has_status=False), ('--raw',)):
            self.run_it(device, image(11, 'B'), *options, out='4 fw pending v11', text='the next reset of any cause tries it')
            self.assertTrue(self.sent)
            self.assertEqual(device.said[1:], ['update status'[7:]])
            self.assertEqual(device.fw, 3)
        for device, data in (Updater(bl1=0), image(11, 'B')), (Updater(), image(4, 'L', kind=1)):       # the ROM waits for the request
            # ROM이 요청을 기다린다.
            self.run_it(device, data, text='nothing starts it by itself')

    def test_older_updater(self):
        device = Updater(old_updater=True)
        self.run_it(device, image(11, 'B'), out='4 fw new v11')
        self.run_it(Updater(old_updater=True), image(11, 'B'), '--trial', '60', '--confirm', out='slot 4, confirmed')

    def test_firmware_runs(self):
        device = Updater()
        self.run_it(device, image(11, 'B'), '--trial', '60', out='version 11 runs from slot 4 on trial, not confirmed')
        self.assertEqual(device.said[-1], 'trial 4 60')
        device = Updater()
        self.run_it(device, image(11, 'B'), '--trial', '60', '--confirm', out='slot 4, confirmed')
        self.assertEqual((device.said[-2:], device.slots[4][1]), (['confirm', 'status'], 'confirmed'))
        device = Updater(boot='none')
        self.run_it(device, image(11, 'B'), '--trial', '60', '--confirm', out='slot 4, confirmed')
        device = Updater(boot='none')                   # the build id is enough
                                                        # 빌드 ID만 있으면 된다.
        self.run_it(device, image(11, 'B'), '--trial', '60', out='on trial')

    def test_same_id_in_an_unrelated_trial(self):
        device = Updater('third')
        self.run_it(device, image(11, 'A'), '--trial', '5', '--confirm', status=1, text='neither the new')
        self.assertNotIn('confirm', device.said)

    def test_same_image_again(self):
        """The build id says nothing then: the slot does."""
        for after, status, text in ('runs', 0, ''), ('returns', 1, 'the trial came back'):
            self.run_it(Updater(after), image(11, 'A'), '--trial', '5', status=status, text=text)
        device = Updater(boot='none')
        self.run_it(device, image(11, 'A'), '--trial', '5', status=1, text='does not say what runs')
        self.assertEqual(device.puts, [])

    def test_firmware_comes_back(self):
        device = Updater('returns')
        self.run_it(device, image(11, 'B'), '--trial', '200', '--confirm', status=1, text='the trial came back: the old image runs',
                    out='slot 4  CRC of the payload')
        self.assertNotIn('confirm', device.said)
        self.assertGreater(device.now(), 200)
        self.run_it(Updater('third'), image(11, 'B'), '--trial', '5', '--confirm', status=1, text='neither the new image nor the old one')

    def test_new_image_dies_on_status(self):
        """Its build id was read; but "update confirm" would reach the old image, which says ok."""
        device = Updater('dies')
        self.run_it(device, image(11, 'B'), '--trial', '60', '--confirm', status=1, text='the trial came back: the old image runs')
        self.assertEqual((device.slots[3][1], device.slots[4][1]), ('confirmed', 'tried'))
        self.assertNotIn('confirm', device.said)

    def test_new_image_dies_before_confirm(self):
        """The old image is back when the confirmation arrives."""
        device = Updater()

        def confirm(d, args):
            if args == ['confirm']:
                d.slots[4][1], d.fw, d.fw_how, d.build_id = 'tried', 3, 1, b'A' * 20
            return (yield from d.update_command(d, args))
        device.commands['update'] = confirm
        self.run_it(device, image(11, 'B'), '--trial', '60', '--confirm', status=1, text='the new image is not confirmed: slot 4 is tried')

    def test_verdict(self):
        old, new = b'A' * 8, b'B' * 8

        def boot(bl1, bl1_how, fw, fw_how, version=5):
            return {'slots': bl1 << 24 | bl1_how << 16 | fw << 8 | fw_how, 'bl1_version': version}

        def who(build_id):
            return mock.Mock(build_id=build_id)
        before = who(old), boot(1, 1, 3, 1, 3)
        for kind, build_id, now, whole, wanted in (
                (1, old, boot(2, 2, 3, 1), True, 'new'), (1, old, boot(2, 1, 3, 1), True, 'other'), (1, old, boot(2, 3, 3, 1), True, 'other'),
                (1, old, boot(2, 2, 3, 1, 4), True, 'other'), (1, old, boot(1, 1, 3, 1, 3), True, 'old'), (1, old, None, True, None),
                (2, new, boot(1, 1, 4, 2), True, 'new'), (2, new, boot(1, 1, 4, 1), True, 'other'), (2, new, boot(1, 1, 3, 2), True, 'other'),
                (2, new, None, False, None), (2, new, None, True, 'new'), (2, old, None, False, 'old'), (2, b'Z' * 8, None, False, 'other')):
            h = mock.Mock(type=kind, version=5)
            target = 2 if kind == 1 else 4
            self.assertEqual(xfer.verdict(h, new, target, before, who(build_id), now, whole), wanted, (kind, build_id, now, whole))

    def test_silence_after_the_trial(self):
        for data in image(11, 'B'), image(5, 'l', kind=1):
            device = Updater('silent')
            self.run_it(device, data, '--trial', '40', '--confirm', status=1, text='no answer after the trial: outcome unknown')
            self.assertTrue(70 < device.now() < 90, device.now())
            self.assertEqual(device.said[-1], f'trial {4 if data[5] == 2 else 2} 40')

    def test_loader(self):
        device = Updater()
        self.run_it(device, image(5, 'l', kind=1), '--trial', '9', '--confirm', '--mirror', out='the other BL1 slot holds the same loader')
        self.assertEqual((device.said[-3:], device.bl1, device.puts), (['confirm', 'status', 'mirror'], 2, [('bl1',)]))
        device = Updater('returns')
        self.run_it(device, image(5, 'l', kind=1), '--trial', '9', '--confirm', '--mirror', status=1, text='the trial came back')
        self.assertEqual(device.said[-1], 'trial 2 9')
        device = Updater(bl1=0)                         # the first loader of a device that the ROM starts directly
                                                        # ROM이 직접 시작하는 장치의 첫 로더
        device.slots[2][1:3] = 'empty', 0
        device.slots[1][1:3] = 'confirmed', 2
        self.run_it(device, image(5, 'l', kind=1), '--trial', '9', out='version 5 runs from slot 1 on trial')
        device = Updater(boot='none')
        self.run_it(device, image(5, 'l', kind=1), '--trial', '9', status=1, text='does not say what runs')
        self.assertEqual(device.puts, [])

    def test_long_erase(self):
        device = Updater(erase=45)
        self.run_it(device, image(11, 'B', size=440000), '--trial', '5', out='on trial')
        self.assertTrue(self.sent)

    def test_flags(self):
        device = Updater()
        self.run_it(device, image(9, 'B'), status=1, text='KW_E')
        self.assertEqual(device.puts, [('fw',)])
        for options, words in ((('--downgrade',), ('fw', 'down')), (('--downgrade', '--force'), ('fw', 'down', 'force'))):
            for more in ((), ('--raw',)):
                device = Updater()
                self.run_it(device, image(9, 'B'), *options, *more)
                self.assertEqual(device.puts, [words])
        self.run_it(Updater(), image(9, 'B'), '--raw', status=1, text='refused: version')

    def test_board_of_the_device(self):
        """The running image was built for board 3, the device is board 2: its own word counts, not that of the build."""
        device = Updater(built_for=3)
        self.run_it(device, image(11, 'B', board=2))
        self.assertTrue(self.sent)
        device = Updater(built_for=3)
        self.run_it(device, image(11, 'B', board=3), status=1, text='board 0x0002 is not in the list')
        self.assertEqual(device.puts, [])
        for boot in 'none', 'no_board':                 # the device decides
                                                        # 장치가 결정한다.
            device = Updater(built_for=3, boot=boot)
            self.run_it(device, image(11, 'B', board=3))
            self.assertTrue(self.sent)

    def test_loader_of_the_image(self):
        """The versions count for the one who loads: BL1 for a firmware behind it, else the ROM."""
        device = Updater(bl1=3)
        self.run_it(device, image(11, 'B', min_rom=8), status=1, text='needs ROM version 8')
        self.assertEqual(device.puts, [])
        self.run_it(Updater(bl1=3), image(11, 'B', min_bl1=4), status=1, text='needs BL1 version 4, this is 3')
        self.run_it(Updater(bl1=3), image(11, 'B', min_bl1=3))
        self.run_it(Updater(bl1=0), image(11, 'B', min_bl1=1), status=1, text='the ROM does not start it')
        self.run_it(Updater(bl1=0), image(11, 'B', min_rom=8), status=1, text='needs ROM version 8, this is 7')
        self.run_it(Updater(bl1=3), image(5, 'l', kind=1, min_rom=8), status=1, text='needs ROM version 8, this is 7')

    def test_files(self):
        good = image(11, 'B')
        for data, options, status, text in (
                (b'text', (), 1, 'not an image file'), (good[:-512], (), 1, 'ends 512 bytes before'), (good + bytes(512), (), 1, '512 bytes behind'),
                (good[:5000] + b'\x01' + good[5001:], (), 1, 'reject code 0x21'), (good[:40] + b'\x09' + good[41:], (), 1, 'reject code 0x13'),
                (good, ('--type', 'bl1'), 1, 'its type is firmware, not bl1'), (good, ('--trial', '256'), 2, 'at most 255'),
                (good, ('--confirm',), 2, 'needs --trial'), (good, ('--trial', '5', '--confirm', '--mirror'), 2, 'needs a BL1 image'),
                (image(5, 'l', kind=1), ('--trial', '5', '--mirror'), 2, 'and --confirm')):
            device = Updater()
            self.run_it(device, data, *options, status=status, text=text)
            self.assertEqual(device.puts, [], text)


# ---- the real device side
# ---- 실제 장치 쪽

class Program(tooltest.ToolTest):
    def device(self):
        if not PROGRAM:
            self.skipTest('no --program')
        found = link.CommandLink([PROGRAM])
        self.addCleanup(found.close)
        return found

    def test_send(self):
        """The command as somebody types it, to a program."""
        self.device()
        data = random.Random(9).randbytes(3000)
        for words, status, text in (('sum 3000', 0, f'3000 bytes, crc {zlib.crc32(data):08x}'), ('sum 3000 -12', 1, 'refused after 3000 of 3000'),
                                    ('sum 100', 1, 'took 100 bytes')):
            r = self.run_tool('kw', 'send', '--cmd', shlex.quote(PROGRAM), self.write('f', data), '--', *words.split())
            self.expect(r, status, text)

    def test_faults(self):
        hits = 0
        for seed in range(4):
            broken = FaultyLink(self.device(), seed)
            text = []

            def spoil(line):                            # from here on: everything before is sent once
                                                        # 여기부터 적용한다. 앞선 내용은 모두 한 번씩 보낸다.
                text.append(line)
                broken.up.faults = Faults(lose_unit=0.03, double_unit=0.1, inside=0.1)
                broken.down.faults = Faults(lose=0.0005, flip=0.0005, lose_unit=0.05, double_unit=0.1, late=0.05, garbage=0.2)
            try:
                with mock.patch.object(xfer, 'SILENCE', 5):
                    end = xfer.transfer(broken, 'sum 3000', DATA * 5, spoil)
            except run.Stop:                            # the last line got lost: only then
                                                        # 마지막 줄이 유실된 경우에만 처리한다.
                end = None
            hits += sum(broken.down.count.values())
            self.assertIn(end, ((3000, 0), None))
            if end:
                self.assertIn(f'3000 bytes, crc {zlib.crc32(DATA * 5):08x}', text)
        self.assertGreater(hits, 10)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--program')
    PROGRAM = parser.parse_known_args()[0].program or ''
    if PROGRAM:
        PROGRAM = os.path.abspath(PROGRAM)
        os.environ['KW_XFER_CONSOLE'] = '1'
        unittest.main(argv=sys.argv[:1] + ['Program'])
    unittest.main()
