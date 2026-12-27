#!/usr/bin/env python3
"""kwimg.py against the byte vectors printed in section 10 of the boot contract, and everything that pack refuses."""
import os
import random
import select
import struct
import threading
import unittest
import zlib
from unittest import mock

from elfbuild import build
from tooltest import ToolTest

import kwimg

SPIN = 'FE E7 FE E7 FE E7 FE E7'
PAYLOAD = bytes.fromhex('00 00 01 20 09 00 00 10' + SPIN)
ROOM = 454656                               # payload + signature block of a firmware slot
                                            # 펌웨어 slot의 페이로드와 서명 블록
CONFIRM, TRIAL, TRIED = 0x4B4F4B4F, 0x4C495254, 0x44495254


def vector(lines, crc, state='', payload=PAYLOAD):
    """An image as the contract prints it: the first header bytes, the header CRC, the first bytes of the state record."""
    head = bytes.fromhex(lines).ljust(124, b'\0') + bytes.fromhex(crc)
    return (head.ljust(512, b'\xff') + bytes.fromhex(state)).ljust(4096, b'\xff') + payload.ljust(512, b'\0')


E1 = vector('4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 02 00 01 00 00 00 00 00'
            '00 00 00 00 00 00 00 00 24 12 26 20 28 78 6C 14  01 4B 01 00', '22 DC 78 BE', '6D 97 37 F5')
E2 = vector('4B 49 4D 47 01 01 01 01 00 00 00 00 10 00 00 00  00 C0 01 10 00 C0 01 10 03 00 00 00 00 00 00 00'
            '00 00 00 00 00 00 00 00 07 00 00 00 66 3F 07 5A  01 4B 00 00', '46 92 0D 0D',
            payload=bytes.fromhex('00 00 01 20 09 C0 01 10' + SPIN))
E3 = E1[:0x18] + b'\x03' + E1[0x19:]
E4 = E1[:0x100F] + b'\x67' + E1[0x1010:]
E5 = E1[:0x200] + bytes.fromhex('09 D9 42 46') + E1[0x204:]
E6 = vector('4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 03 00 01 00 00 00 00 00'
            '00 00 00 00 00 00 00 00 00 00 00 00 28 78 6C 14  7F 4B 00 00', '9A 67 2F 13')
E7 = vector('4B 49 4D 47 01 02 01 01 00 00 00 00 00 20 00 00  00 F0 01 10 00 F0 01 10 03 00 01 00 00 00 00 00'
            '00 00 00 00 00 00 00 00 00 00 00 00 78 56 34 12  01 4B 00 00', 'E8 71 B3 42')
E8 = vector('4B 49 4D 47 01 02 01 02 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 00 00 02 00 00 00 00 00'
            '02 00 00 00 01 00 00 00 00 00 00 00 28 78 6C 14  7F 4B 00 00 01 4B 02 00', '1E 6F 8A 2E')
E9 = E1[:0x200] + bytes.fromhex('FF' * 16 + '76 8E 31 F2' + 'FF' * 12 + '76 8E 31 FA' + 'FF' * 12) + E1[0x230:]

CHIP = {'chip': 0x4B01, 'accept': {1}, 'code_ram': (0x10000000, 0x20000), 'loader_size': 0x4000}      # contract 9.3
    # 규약 9.3절
MAP = ('--code-ram', '0x10000000:0x20000', '--loader-size', '0x4000', '--data-ram', '0x20000000:0x10000')


def changed(image, **fields):
    """The image with other header fields (or raw bytes: at=(offset, bytes)) and a header CRC that fits."""
    names = {'hdr_version': (4, 'B'), 'type': (5, 'B'), 'cpu': (6, 'B'), 'n_ids': (7, 'B'), 'flags_opt': (8, 'H'),
             'flags_req': (10, 'H'), 'payload_size': (12, 'I'), 'load_addr': (16, 'I'), 'entry': (20, 'I'), 'rollback': (28, 'I'),
             'min_bl1': (32, 'I'), 'min_rom': (36, 'H'), 'sig_size': (38, 'H')}
    d = bytearray(image)
    at, raw = fields.pop('at', (0, b''))
    d[at:at + len(raw)] = raw
    for name, value in fields.items():
        struct.pack_into('<' + names[name][1], d, names[name][0], value)
    struct.pack_into('<I', d, 124, zlib.crc32(d[:124]))
    return bytes(d)


def stamp_for(image, wanted):
    """The stamp with which the header of the image has the CRC `wanted`: the CRC is linear in the 32 bits of the stamp."""
    crc = lambda stamp: zlib.crc32(image[:40] + struct.pack('<I', stamp) + image[44:124])
    zero, rows = crc(0), []
    for bit in range(32):                               # rows: (effect on the CRC, bits of the stamp), one per leading bit
                                                        # 각 행은 (CRC에 미치는 영향, 스탬프의 비트)로 선두 비트마다 하나씩 둔다.
        effect, stamp = crc(1 << bit) ^ zero, 1 << bit
        for e, s in rows:
            if effect ^ e < effect:
                effect, stamp = effect ^ e, stamp ^ s
        rows.append((effect, stamp))
        rows.sort(reverse=True)
    left, stamp = wanted ^ zero, 0
    for e, s in rows:
        if left ^ e < left:
            left, stamp = left ^ e, stamp ^ s
    assert left == 0 and crc(stamp) == wanted
    return stamp


def attributes(arch):
    part = b'aeabi\0' + b'\1' + struct.pack('<I', 7) + bytes((6, arch))
    return b'A' + struct.pack('<I', 4 + len(part)) + part


CODE = struct.pack('<II', 0x20010000, 0x10000041) + bytes(range(56)) + b'\xfe\xe7' * 4        # 72 bytes
    # 72바이트
DATA = b'initial values!!'


def firmware(code=CODE, arch=12, gap=0, symbols=(('kw_vectors', 0x10000000),), more=(), **kw):
    """A firmware as the linker writes it: .text in code RAM; in data RAM the handler stacks, .data (loaded behind .text,
    larger in memory than in the file) and .bss, both without contents."""
    end = 0x10000000 + len(code) + gap
    elf = bytearray(build([('.text', 1, 6, 0x10000000, 0x10000000, code), ('.kw_hstack', 8, 3, 0x20000040, 0x20000040, 1024),
                           ('.data', 1, 3, 0x20000440, end, DATA), ('.bss', 8, 3, 0x20000450, 0x20000450, 64),
                           ('.ARM.attributes', 0x70000003, 0, 0, 0, attributes(arch)), *more],
                          [(name, value, 0, 0x11, '.text') for name, value in symbols], **kw))
    data = 52 + 32
    struct.pack_into('<I', elf, data + 20, len(DATA) + 64)          # p_memsz of the second segment: .bss belongs to it
        # 두 번째 세그먼트의 p_memsz다. .bss도 여기에 속한다.
    empty = struct.pack('<8I', 1, 0, 0x20000040, 0x20000040, 0, 1024, 6, 8)         # a segment without contents
        # 내용이 없는 세그먼트
    table = bytes(elf[52:52 + 32 * struct.unpack_from('<H', elf, 44)[0]]) + empty
    struct.pack_into('<I', elf, 28, len(elf))                       # the table moves to the end of the file
        # 테이블이 파일 끝으로 이동한다.
    struct.pack_into('<H', elf, 44, len(table) // 32)
    return bytes(elf) + table


class Vectors(ToolTest):
    def raw(self, *args, payload=PAYLOAD, load='0x10000000'):
        r = self.run_tool('kwimg.py', 'pack', '--raw', self.write('payload.bin', payload), '--load', load, '-o', self.path('x.img'),
                          '--cpu', 'cortex-m0', *MAP, *args)
        self.expect(r, 0)
        return self.read('x.img')

    def read(self, name):
        with open(self.path(name), 'rb') as f:
            return f.read()

    def test_pack(self):
        e1 = ('--version', '0x00010002', '--id', '0x4B01:1', '--stamp', '0x20261224')
        self.assertEqual(self.raw(*e1, '--state', 'confirmed'), E1)
        self.assertEqual(self.raw(*e1), E1[:0x200] + b'\xff' * 4 + E1[0x204:])
        self.assertEqual(self.raw(*e1, '--state', 'trial'), E9[:0x220] + b'\xff' * 4 + E9[0x224:])
        self.assertEqual(self.raw('--version', '0x10003', '--id', '0x4B7F:0'), E6)
        self.assertEqual(self.raw('--version', '0x20000', '--id', '0x4B7F:0', '--id', '0x4B01:2', '--min-bl1', '2', '--min-rom', '1'), E8)

    def test_verify(self):
        """The verdicts of the contract, and the numbers that it prints with them."""
        bl1, rom = {'bl1': 3, 'rom': 1}, {'rom': 1}
        for image, facts, code, reason in (
                (E1, bl1, 0, ''), (E1, rom, 0, ''), (E2, bl1, 0x14, 'BL1'),
                (E3, bl1, 0x13, 'computed CBE71ABF, stored BE78DC22'), (E4, bl1, 0x21, 'computed F9D4FB08, stored 146C7828'),
                (E5, bl1, 0, ''), (E6, bl1, 0x17, '0x4b7f:any'), (E7, bl1, 0x18, '0x1001f000..0x10021000'),
                (E7, rom, 0x18, ''), (E8, rom, 0x1A, ''), (E9, bl1, 0, ''),
                (E8, {'bl1': 1, 'board': 2}, 0x1A, 'version 2, this is 1'), (E8, {'bl1': 1}, 0x1A, ''),
                (E8, {'bl1': 2, 'board': 2}, 0, ''), (E8, {'bl1': 2}, 0, ''), (E8, {'bl1': 1, 'board': 1}, 0x17, ''),
                (E8, {'bl1': 2, 'chip': 0x4B7F, 'board': 9}, 0, '')):
            with self.subTest(code=hex(code), facts=facts):
                v = kwimg.verify(image, **{**CHIP, **facts})
                self.assertEqual(v.code, code, v.reason)
                self.assertIn(reason, v.reason)
                self.assertEqual(v.crc_fits, {E4: False, E7: None}.get(image, True))
        self.assertEqual(kwimg.Header(bytes(128)).computed_crc, 0x15D70E0C)
        self.assertEqual(zlib.crc32(b'KIMG'), 0xBF755314)

    def test_every_check_and_their_order(self):
        """Each reject code alone; and with every later check failing too, the first one is reported."""
        with_all = {'code': [], 'fields': {}}
        for code, facts, fields in reversed((
                (0x12, {}, {'hdr_version': 2}), (0x14, {}, {'type': 1}), (0x15, {}, {'flags_req': 0x8000}), (0x16, {}, {'cpu': 3}),
                (0x17, {}, {'n_ids': 0}), (0x18, {}, {'load_addr': 0x10000002}), (0x19, {'rom': 1}, {'min_rom': 2}),
                (0x1A, {'bl1': 3}, {'min_bl1': 4}), (0x1B, {'floor': 7}, {'rollback': 6}))):
            with_all['fields'].update(fields)
            with self.subTest(hex(code)):
                self.assertEqual(kwimg.verify(changed(E1, **fields), **{**CHIP, 'floor': None, **facts}).code, code)
                all_facts = {**CHIP, 'rom': 1, 'bl1': 3, 'floor': 7}
                self.assertEqual(kwimg.verify(changed(E1, **with_all['fields']), **all_facts).code, code)
        self.assertEqual(kwimg.verify(b'X' + E3[1:], **CHIP).code, 0x11)
        self.assertEqual(kwimg.verify(changed(E1, flags_opt=0xFFFF, at=(80, b'\xa5' * 44)), **CHIP).code, 0)      # ignored fields
            # 무시하는 필드
        self.assertEqual(kwimg.verify(changed(E1, n_ids=9), **CHIP).code, 0)
        self.assertEqual(kwimg.verify(changed(E1, n_ids=9, at=(48, bytes(4))), **CHIP).code, 0x17)
        self.assertEqual(kwimg.verify(changed(E1, at=(48, b'\1\x4b\1\0\1\x4b\2\0')), board=2, **CHIP).code, 0x17)     # behind n_ids
            # n_ids 뒤쪽

    def test_range(self):
        """Check 0x18: sizes before sums, whole blocks, the window of a BL1 and that of the ROM."""
        for code, facts, fields in (
                (0x18, {}, {'payload_size': 7}), (0x18, {}, {'payload_size': 0xFFFFFFFF}), (0x18, {}, {'payload_size': ROOM + 1}),
                (0x18, {}, {'sig_size': 4097}), (0x18, {}, {'entry': 0x1000000C}), (0x18, {}, {'entry': 0x0FFFFFFC}),
                (0x18, {}, {'entry': 0x10000002}), (0, {}, {'entry': 0x10000008}), (0x18, {}, {'load_addr': 0x0FFFFFFC}),
                (0, {'bl1': 1}, {'load_addr': 0x1001BE00, 'entry': 0x1001BE00}),
                (0x18, {'bl1': 1}, {'load_addr': 0x1001BE04, 'entry': 0x1001BE04}),
                (0, {'rom': 1}, {'load_addr': 0x1001FE00, 'entry': 0x1001FE00}),
                (0x18, {'rom': 1}, {'load_addr': 0x1001FE04, 'entry': 0x1001FE04}),
                (0x18, {}, {'load_addr': 0xFFFFFFF8, 'entry': 0xFFFFFFF8}),
                (0x18, {'bl1': 1}, {'load_addr': 0x1001BE00, 'entry': 0x1001BE00, 'sig_size': 4})):
            with self.subTest(facts=facts, **fields):
                self.assertEqual(kwimg.verify(changed(E1, **fields), **{**CHIP, **facts}).code, code)
        big = {'code_ram': (0x10000000, 0x100000), 'loader_size': 0}
        self.assertEqual(kwimg.verify(changed(E1, payload_size=ROOM), **{**CHIP, **big}).code, 0x20)      # fits; the file is short
            # 크기는 맞지만 파일이 짧다.
        self.assertEqual(kwimg.verify(changed(E1, payload_size=ROOM, sig_size=4), **{**CHIP, **big}).code, 0x18)

    def test_length_of_the_file(self):
        for size, code in ((0, 0x10), (4095, 0x10), (4096, 0x20), (4096 + 511, 0x20)):
            self.assertEqual(kwimg.verify(E1[:size], **CHIP)[0], code)
        self.assertEqual(kwimg.verify(E1 + b'\0', **CHIP).extra, 1)

    def test_what_was_not_checked(self):
        v = kwimg.verify(changed(E1, min_rom=2, min_bl1=3, rollback=4), 0x4B01)
        self.assertEqual(v.code, 0)
        self.assertEqual([line.split('needs ')[1] for line in v.unchecked], ['--accept', '--code-ram', '--rom', '--bl1 or --rom', '--floor'])
        self.assertEqual(kwimg.verify(E1, **CHIP).unchecked, [])

    def test_verify_and_info(self):
        for image, args, status, pattern in (
                (E1, ('--chip', '0x4B01'), 0, r'usable \(0x00\); payload CRC fits .*not checked: CPU kind .*not checked: place'),
                (E1, ('--chip', '0x4B01', '--rom', '1', '--accept', 'cortex-m0', *MAP[:4]), 0, r'usable \(0x00\); payload CRC fits$'),
                (E3, ('--chip', '0x4B01'), 1, r'reject code 0x13 \(header CRC\): .*; payload CRC fits'),
                (E4, ('--chip', '0x4B01'), 1, r'reject code 0x21 \(payload CRC\): .*; payload CRC does not fit'),
                (E7, ('--chip', '0x4B01', *MAP[:4]), 1, r'reject code 0x18 \(range\): .*; payload is not complete'),
                (E8, ('--chip', '0x4B01', '--board', '2', '--bl1', '1'), 1, r'0x1a \(BL1 version\)'),
                (E1 + b'\0', ('--chip', '0x4B01'), 1, '1 bytes behind the image'),
                (b'', ('--chip', '0x4B01'), 1, r'0x10 \(read\)')):
            with self.subTest(pattern):
                self.expect(self.run_tool('kwimg.py', 'verify', self.write('x.img', image), *args), status, pattern)
        self.expect(self.run_tool('kwimg.py', 'info', self.write('x.img', E9)), 0,
                    r'2 \(firmware\).*65538 \(0x00010002\).*cortex-m0.*0x4b01:0x0001 .*146C7828 fits.*0x20261224.*BE78DC22 fits.*'
                    r'TRIED \(words set: trial tried\[0\]\).*4608 bytes, the image has 4608')
        self.expect(self.run_tool('kwimg.py', 'info', self.write('x.img', E2)), 0, r'1 \(BL1\)')
        self.expect(self.run_tool('kwimg.py', 'info', self.write('x.img', E3)), 0, r'BE78DC22 WRONG, computed CBE71ABF.*INVALID')
        self.expect(self.run_tool('kwimg.py', 'info', self.write('x.img', E4)), 0, r'146C7828 WRONG, computed F9D4FB08')
        self.expect(self.run_tool('kwimg.py', 'info', self.write('x.img', PAYLOAD)), 1, 'not an image file')
        self.expect(self.run_tool('kwimg.py', 'info', self.path('none')), 2, 'none')

    def test_state_of_a_slot(self):
        """Every combination of the six state words, each alone in its unit of 16 bytes."""
        crc = 0xBE78DC22
        for bits in range(64):
            record = bytearray(b'\xff' * 512)
            for i, mark in enumerate((CONFIRM, TRIAL, TRIED, TRIED, TRIED, TRIED)):
                if bits >> i & 1:
                    struct.pack_into('<I', record, 16 * i, crc ^ mark)
            want = 'CONFIRMED' if bits & 1 else 'NEW' if not bits & 2 else 'TRIED' if bits >> 2 else 'PENDING'
            self.assertEqual(kwimg.slot_state(E1[:512] + record + E1[1024:]), want, bin(bits))
        for image, want in ((E1, 'CONFIRMED'), (E3, 'INVALID'), (E4, 'CONFIRMED'), (E5, 'NEW'), (E9, 'TRIED'), (E2, 'INVALID'),
                            (bytes(8192), 'EMPTY'), (b'\xff' * 8192, 'EMPTY'), (E1[:1000], 'INVALID'),
                            (changed(E1, payload_size=7), 'INVALID'), (changed(E1, flags_req=1), 'INVALID')):
            self.assertEqual(kwimg.slot_state(image), want)

    def test_header_crc_that_an_erased_medium_would_answer(self):
        args = ('--version', '0x00010002', '--id', '0x4B01:1')
        for mark in (CONFIRM, TRIAL, TRIED):
            for erased in (0, 0xFFFFFFFF):
                stamp = stamp_for(E1, mark ^ erased)
                image = self.raw(*args, '--stamp', stamp)
                self.assertEqual(kwimg.Header(image).stamp, (stamp + 1) & 0xFFFFFFFF)
                self.assertEqual(kwimg.verify(image, **CHIP).code, 0)
                self.assertEqual(kwimg.slot_state(image), 'NEW')
                self.assertEqual(kwimg.slot_state(image[:512] + bytes(512) + image[1024:]), 'NEW')
        self.expect(self.run_tool('kwimg.py', 'pack', '--raw', self.path('payload.bin'), '--load', '0x10000000', '-o', self.path('x.img'),
                                  '--cpu', 'cortex-m0', *MAP, *args, '--stamp', stamp), 0, 'note: .*: stamp 0x')

    def test_kinds(self):
        """Section 9.1 of the contract."""
        names = {1: 'cortex-m0', 2: 'cortex-m0plus', 3: 'cortex-m3', 4: 'cortex-m4', 5: 'cortex-m4f', 6: 'cortex-m7', 7: 'cortex-m7f',
                 8: 'cortex-m7fd', 0x10: 'rv32imc'}
        self.assertEqual({row[0]: name for name, row in kwimg.KINDS.items() if row[1]}, names)

    def test_medium(self):
        """The slots 3 and 4 at the places of section 3 of the contract."""
        a, b = self.write('a.img', E1), self.write('b.img', E6)
        for layout, files in ((1, {'.boot1': (0x10000, {0: E1}), '.boot2': (0x10000, {0: E6})}),
                              (2, {'': (0x120000, {0: E1, 0x70000: E6})}), (3, {'': (0x20000, {0: E1, 0x70000: E6})})):
            r = self.run_tool('kwimg.py', 'medium', '--layout', layout, '-o', self.path('m'), '--slot', f'4={b}', '--slot', f'3={a}')
            self.expect(r, 0)
            for suffix, (address, slots) in files.items():
                self.assertRegex(r.stdout, rf'm{suffix}: {0x70000 * len(slots)} bytes for .*, byte {address:#x}\n')
                body = self.read('m' + suffix)
                self.assertEqual(len(body), 0x70000 * len(slots))
                for at, image in slots.items():
                    self.assertEqual(body[at:at + 0x70000], image.ljust(0x70000, b'\xff'))
        self.expect(self.run_tool('kwimg.py', 'medium', '--layout', 3, '-o', self.path('m'), '--slot', f'4={b}'), 0, 'SPI NOR, byte 0x90000')
        self.assertEqual(self.read('m'), E6.ljust(0x70000, b'\xff'))
        for image in (E2, E3, E4, E1[:-1], E1 + b'\0', b''):
            self.expect(self.run_tool('kwimg.py', 'medium', '--layout', 3, '-o', self.path('m'), '--slot', f'3={self.write("c", image)}'),
                        1, 'not a sound firmware image')
        for slot in (f'1={a}', '3', '3='):
            self.expect(self.run_tool('kwimg.py', 'medium', '--layout', 3, '-o', self.path('m'), '--slot', slot), 2, 'the slots of a firmware')
        self.expect(self.run_tool('kwimg.py', 'medium', '--layout', 3, '-o', self.path('m'), '--slot', f'3={a}', '--slot', f'3={b}'), 1, 'twice')


class Pack(ToolTest):
    ARGS = ('--version', '7', '--cpu', 'cortex-m0', '--id', '0x4B01:1')

    def pack(self, elf, *args):
        self.write('x.img', b'of an earlier run')
        return self.run_tool('kwimg.py', 'pack', self.write('x.elf', elf), '-o', self.path('x.img'), *self.ARGS, *MAP, *args)

    def pack_raw(self, payload, *args):
        self.write('x.img', b'of an earlier run')
        return self.run_tool('kwimg.py', 'pack', '--raw', self.write('p', payload), '-o', self.path('x.img'), *self.ARGS, *args)

    def image(self):
        with open(self.path('x.img'), 'rb') as f:
            return f.read()

    def refused(self, r, pattern, status=1):
        self.expect(r, status, pattern)
        if status == 1:
            with self.assertRaises(FileNotFoundError):
                self.image()

    def test_elf(self):
        """Contents only: neither the stacks nor .bss, and of .data what the file holds; the gap between them is 0."""
        for gap in (0, 24):
            self.expect(self.pack(firmware(gap=gap)), 0)
            image, payload = self.image(), CODE + bytes(gap) + DATA
            h = kwimg.Header(image)
            self.assertEqual(image[4096:], payload.ljust(512, b'\0'))
            self.assertEqual((h.payload_size, h.load_addr, h.entry, h.version, h.cpu, h.ids[:2]),
                             (len(payload), 0x10000000, 0x10000000, 7, 1, [(0x4B01, 1), (0, 0)]))
            self.assertEqual(kwimg.verify(image, **CHIP).code, 0)
        self.assertEqual(self.pack(firmware(gap=gap)).stdout, '')
        self.assertEqual(self.image(), image)                       # the same bytes again
            # 같은 바이트를 한 번 더 쓴다.
        code = bytes(64) + CODE.replace(b'\x41\0\0\x10', b'\x49\0\0\x10')           # the table need not be the first thing
            # 테이블이 맨 앞에 있을 필요는 없다.
        self.expect(self.pack(firmware(code, symbols=[('kw_vectors', 0x10000040)])), 0)
        self.assertEqual(kwimg.Header(self.image()).entry, 0x10000040)

    def test_elf_of_the_other_kinds(self):
        for kind, arch, number in (('cortex-m0plus', 12, 2), ('cortex-m3', 10, 3), ('cortex-m4', 13, 4), ('cortex-m4f', 13, 5),
                                   ('cortex-m7', 13, 6), ('cortex-m7f', 13, 7), ('cortex-m7fd', 13, 8)):
            self.expect(self.pack(firmware(arch=arch), '--cpu', kind), 0)
            self.assertEqual(kwimg.Header(self.image()).cpu, number)
        riscv = firmware(b'\x13\0\0\0' * 4, machine=243, symbols=[('kw_reset', 0x10000004)])         # the entry is an instruction
            # 진입점이 명령이다.
        self.expect(self.pack(riscv, '--cpu', 'rv32imc'), 0)
        h = kwimg.Header(self.image())
        self.assertEqual((h.cpu, h.entry), (0x10, 0x10000004))
        self.refused(self.pack(firmware(b'\x13\0\0\0' * 4, machine=243), '--cpu', 'rv32imc'), 'no symbol kw_reset')
        self.refused(self.pack(firmware(b'\1\0' * 8, machine=243, symbols=[('kw_reset', 0x10000002)]), '--cpu', 'rv32imc'), 'multiples of 4')

    def test_elf_that_is_refused(self):
        vectors = lambda stack, start: struct.pack('<II', stack, start) + CODE[8:]
        text = lambda lma, body: ('.more', 1, 2, lma, lma, body)
        for elf, args, pattern in (
                (firmware(arch=10), (), 'built for another CPU than cortex-m0: Tag_CPU_arch is 10'),
                (firmware(arch=12), ('--cpu', 'cortex-m3'), 'built for another CPU than cortex-m3'),
                (firmware(arch=10), ('--cpu', 'cortex-m4'), 'built for another CPU than cortex-m4'),
                (firmware(), ('--cpu', 'rv32imc'), 'not a linked firmware for rv32imc'),
                (firmware(etype=1), (), 'not a linked firmware'),
                (build([('.text', 1, 6, 0x10000000, 0x10000000, CODE)], [('kw_vectors', 0x10000000, 0, 0x11, '.text')]), (),
                 'Tag_CPU_arch is None'),
                (firmware(symbols=()), (), 'no symbol kw_vectors'),
                (firmware(symbols=[('kw_vectors', 0x10000002)]), (), 'must be multiples of 4'),
                (firmware(symbols=[('kw_vectors', 0x20000000)]), (), 'outside the payload'),
                (firmware(vectors(0x20010000, 0x10000040)), (), 'not a Thumb function of the payload'),
                (firmware(vectors(0x20010000, 0x10001001)), (), 'not a Thumb function of the payload'),
                (firmware(vectors(0x20010000, 0x0FFFFFFF)), (), 'not a Thumb function of the payload'),
                (firmware(vectors(0x20010008, 0x10000041)), (), 'outside data RAM'),
                (firmware(vectors(0x20000000, 0x10000041)), (), 'outside data RAM'),
                (firmware(more=[text(0x20000000, b'x')]), (), r'are \d+ bytes, a slot has room for 454656'),
                (firmware(more=[text(0x10000004, b'xxxx')]), (), 'two segments are loaded to 0x10000004'),
                (firmware(more=[text(0x0FFFFF00, b'xxxx')]), (), 'is not inside the part of the code RAM below the loader'),
                (build([('.bss', 8, 3, 0x20000000, 0x20000000, 64), ('.ARM.attributes', 0x70000003, 0, 0, 0, attributes(12))]), (),
                 'stores nothing')):
            with self.subTest(pattern):
                self.refused(self.pack(elf, *args), pattern)
        for elf in (firmware()[:200], b'', firmware()[:-1]):
            self.refused(self.pack(elf), 'x.elf', 2)

    def test_window(self):
        """Whole blocks, signature included, below the area of the loader; with --direct to the end of code RAM."""
        room, head = 0x1C000, struct.pack('<II', 0x20010000, 0x10000009) + bytes(8)
        ram = ('--load', '0x10000000', *MAP)
        blob = lambda size: head.ljust(size, b'\1')
        self.expect(self.pack_raw(blob(room), *ram), 0)
        self.refused(self.pack_raw(blob(room + 1), *ram), 'below the loader')
        self.expect(self.pack_raw(blob(room - 512), *ram, '--sig-size', 512), 0)
        self.refused(self.pack_raw(blob(room - 512), *ram, '--sig-size', 513), 'signature included')
        self.refused(self.pack_raw(blob(room - 511), *ram, '--sig-size', 64), 'signature included')    # the sum of the bytes would fit
            # 바이트 수를 합하면 들어간다.
        self.expect(self.pack_raw(blob(0x20000), *ram, '--direct'), 0)
        self.refused(self.pack_raw(blob(0x20001), *ram, '--direct'), 'is not inside the code RAM')
        self.refused(self.pack_raw(blob(64), *ram, '--direct', '--min-bl1', 1), '--direct with --min-bl1 1')
        big = ('--load', '0x10000000', '--code-ram', '0x10000000:0x100000', '--loader-size', 0)
        self.expect(self.pack_raw(blob(ROOM), *big), 0)
        self.assertEqual(len(self.image()), 0x70000)
        self.refused(self.pack_raw(blob(ROOM + 1), *big), 'must be 8..454656')
        self.refused(self.pack_raw(blob(ROOM), *big, '--sig-size', 4), 'a slot has room for 454656')
        self.refused(self.pack_raw(bytes(7), *big), 'must be 8..454656')
        self.refused(self.pack_raw(blob(64), '--load', '0x10000000', *MAP[:2], '--loader-size', '0x20004'), 'larger than the code RAM')

    def test_raw_entry(self):
        payload = bytes(64) + struct.pack('<II', 0x20010000, 0x10000045)
        self.expect(self.pack_raw(payload, '--load', '0x10000000', '--entry', '0x10000040', *MAP), 0)
        self.assertEqual(kwimg.Header(self.image()).entry, 0x10000040)
        self.refused(self.pack_raw(payload, '--load', '0x10000000', '--entry', '0x10000044', *MAP), 'outside the payload')
        self.refused(self.pack_raw(payload, '--load', '0x10000002', *MAP), 'multiples of 4')

    def test_signature(self):
        """Two calls with the same arguments: the bytes to be signed, then the finished image."""
        ram = ('--load', '0x10000000', *MAP, '--min-rom', 2)
        block = struct.pack('<HH', 0x8001, 700) + bytes(range(256))[:175] * 4
        sizes = ('--sig-size', len(block), '--to-sign', self.path('signed'))
        self.expect(self.pack_raw(PAYLOAD, *ram, *sizes), 0, 'note: .*signature block is empty')
        empty = self.image()
        with open(self.path('signed'), 'rb') as f:
            signed = f.read()
        self.assertEqual(signed, empty[:124] + PAYLOAD)
        self.assertEqual(kwimg.Header(empty).sig_size, len(block))
        self.assertEqual(empty[4608:], bytes(1024))
        r = self.pack_raw(PAYLOAD, *ram, *sizes, '--sig', self.write('sig', block))
        self.expect(r, 0)
        self.assertEqual(r.stdout, '')
        image = self.image()
        self.assertEqual(image, empty[:4608] + block.ljust(1024, b'\0'))
        self.assertEqual(self.readback('signed'), signed)
        self.assertEqual(kwimg.verify(image, **CHIP).code, 0)
        self.assertEqual(kwimg.verify(image[:-1], **CHIP).code, 0x20)
        self.expect(self.run_tool('kwimg.py', 'info', self.path('x.img')), 0, '704 bytes, scheme 0x8001')
        self.refused(self.pack_raw(PAYLOAD, *ram, '--sig', self.path('sig'), '--sig-size', 703), 'has 704 bytes, --sig-size says 703')
        for bad in (b'', b'\1\0', bytes(64), struct.pack('<HH', 1, 1), struct.pack('<HH', 1, 4093) + bytes(4093), b'\1' * 70000):
            self.refused(self.pack_raw(PAYLOAD, *ram, '--sig', self.write('sig', bad)), 'signature block of')

    def readback(self, name):
        with open(self.path(name), 'rb') as f:
            return f.read()

    def test_usage(self):
        base = ('--load', '0x10000000', *MAP)
        for args, pattern in (
                (MAP, '--raw needs --load'), ((*base, '--id', '0:1'), 'a chip id is 1..0xfffe'), ((*base, '--id', '0xFFFF:1'), 'a chip id is'),
                ((*base, '--id', '1:0x10000'), 'a board id 0..0xffff'), ((*base, '--id', '1'), 'invalid identity value'),
                ((*base, '--id', '0x4B01:0x0001'), 'each of them once'), ((*base, *(x for i in range(8) for x in ('--id', f'9:{i}'))), 'at most 8'),
                ((*base, '--version', '0x100000000'), 'must be 0..0xffffffff'), ((*base, '--version', '-1'), 'must be 0..'),
                ((*base, '--min-rom', '65536'), 'must be 0..0xffff'), ((*base, '--sig-size', '3'), 'or 4..4096'),
                ((*base, '--sig-size', '4097'), 'or 4..4096'), ((*base, '--code-ram', '1:2'), 'not a range of 32-bit addresses'),
                ((*base, '--code-ram', '0xFFFF0000:0x10001'), 'not a range'), ((*base, '--cpu', 'host'), 'invalid choice'),
                ((*base, 'x.elf'), 'either FIRMWARE.elf or --raw')):
            with self.subTest(pattern):
                self.refused(self.pack_raw(PAYLOAD, *args), pattern, 2)
        self.refused(self.pack(firmware(), '--entry', '4'), 'are for --raw only', 2)
        self.expect(self.run_tool('kwimg.py', 'verify', self.write('x', E1), '--chip', 1, '--loader-size', 4), 2, 'needs --code-ram')

    def test_eight_identities(self):
        more = [x for i in range(7) for x in ('--id', f'0x4B71:{i}')]
        self.expect(self.pack_raw(PAYLOAD, '--load', '0x10000000', *MAP, *more), 0)
        v = lambda chip, board: kwimg.verify(self.image(), chip, board).code
        self.assertEqual([v(0x4B01, 1), v(0x4B01, 2), v(0x4B71, 6), v(0x4B71, 99), v(0x4B72, 0)], [0, 0x17, 0, 0, 0x17])

    def test_damaged_files(self):
        """Any damage ends in a verdict or a message, never in an exception; a changed bit of header or payload is found."""
        rng = random.Random(1)
        for _ in range(3000):
            d = bytearray(E9)
            at = rng.choice((rng.randrange(128), 4096 + rng.randrange(16)))
            d[at] ^= 1 << rng.randrange(8)
            self.assertIn(kwimg.verify(bytes(d), **CHIP).code, (0x11, 0x12, 0x13, 0x21))
        for _ in range(3000):                                   # any header with a CRC that fits
                                                                # CRC가 맞는 임의의 헤더
            head = bytes(rng.choice((0, 1, 2, 0xFF, rng.randrange(256))) for _ in range(120))
            d = changed(E9, at=(4 + rng.randrange(60), head[:rng.randrange(60)]))
            kwimg.verify(d, **CHIP, rom=1)
            kwimg.slot_state(d)
        good = firmware()
        for _ in range(300):
            d = bytearray(good)
            for _ in range(rng.randrange(1, 4)):
                d[rng.randrange(52) if rng.random() < .5 else rng.randrange(len(d))] = rng.randrange(256)
            args = ('pack', self.write('d.elf', bytes(d[:rng.choice((len(d), rng.randrange(len(d))))])), '-o', self.path('d.img'))
            self.assertIn(self.run_in_process(kwimg, *args, *self.ARGS, *MAP), (0, 1, 2))


class Board(threading.Thread):
    """The other end of the line: a terminal device with a shell that knows "update put" (subsys/boot/kw_update_shell.c), or
    does one thing wrong. commands, got: the command lines, the bytes of the image."""

    def __init__(self, fault=''):
        super().__init__(daemon=True)
        self.fault, self.commands, self.got, self.early = fault, [], b'', b''
        self.fd, self.far = os.openpty()
        self.port, self.end = os.ttyname(self.far), threading.Event()

    def take(self, n, seconds):
        data = b''
        while len(data) < n and not self.end.is_set() and select.select([self.fd], [], [], seconds)[0]:
            data += os.read(self.fd, n - len(data))
        return data

    def say(self, text):
        os.write(self.fd, text.replace('\n', '\r\n').encode())

    def run(self):
        line = b''
        while not self.end.is_set():
            c = self.take(1, .1)
            if c == b'\x03':
                line = b''
                self.say('^C\nkw> ')
            elif c == b'\r':
                self.commands.append(line.decode())
                self.say(f'{line.decode()}\n[   1.000] log > ok\n')          # another thread prints, too
                    # 다른 스레드도 출력한다.
                self.say((self.put(int(line.split()[3])) if self.fault != 'no shell' else 'update: command not found') + '\nkw> ')
                line = b''
            else:
                line += c

    def put(self, size):
        if self.fault == 'refuses':
            return 'error: caller does not own the object (-5)'
        self.say('>512\n' if self.fault != 'other size' else '>500\n')
        self.got = self.take(512, 1)
        if self.fault == 'identity':
            return 'refused: identity (0x17)\nerror: not a valid module (-9)'
        self.early = self.take(1, .2)                           # the flash is being erased
                                                                # 플래시를 지우는 중이다.
        if self.fault == 'silent':
            self.end.wait(5)
        self.say(f'>{size - 512}\n')
        self.got += self.take(size - 512, 1)
        return 'ok' if len(self.got) == size and self.fault != 'CRC' else 'error: device error or corrupted file system (-13)'


@unittest.skipUnless(hasattr(os, 'openpty'), 'needs a terminal device')
class Send(ToolTest):
    def send(self, *args, fault='', image=E9, type_='fw'):
        self.board = Board(fault)
        self.board.start()
        try:
            return self.run_tool('kwimg.py', 'send', self.board.port, self.write('x.img', image), type_, *args, timeout=60)
        finally:
            self.board.end.set()
            self.board.join()
            os.close(self.board.fd)
            os.close(self.board.far)

    def test_send(self):
        big = changed(E9[:4096], payload_size=20000) + random.Random(2).randbytes(20480)
        for image in (E9, big):
            self.expect(self.send(image=image), 0, 'is installed')
            self.assertEqual(self.board.commands, [f'update put fw {len(image)}'])
            self.assertEqual((self.board.got == image, self.board.early), (True, b''))
        self.expect(self.send('--downgrade', '--force', '--baud', '9600'), 0)
        self.assertEqual(self.board.commands, [f'update put fw {len(E9)} down force'])

    def test_the_device_says_no(self):
        for fault, text, status in (('refuses', r'\(-5\)', 1), ('identity', r'identity \(0x17\); error: .*\(-9\)', 1),
                                    ('CRC', r'\(-13\)', 1), ('no shell', 'command not found', 1),
                                    ('other size', 'asks for 500 bytes, 512 are next', 1)):
            r = self.send(fault=fault)
            self.expect(r, status, text)
            self.assertNotIn('installed', r.stdout)

    def test_a_silent_device(self):
        with mock.patch.object(kwimg, 'ANSWER', .3), mock.patch.object(kwimg, 'ERASE', .5):
            for fault, asked in (('silent', b''), ('', None)):
                board = Board(fault)
                if asked is not None:
                    board.start()
                port = kwimg.SerialPort(board.port, 115200)
                try:
                    with self.assertRaisesRegex(kwimg.ImageError, 'no answer for'):
                        kwimg.upload(port, E9, 'fw')
                finally:
                    port.close()
                    board.end.set()
                    if asked is not None:
                        board.join()
                    os.close(board.fd)
                    os.close(board.far)

    def test_checked_before_anything_is_sent(self):
        for image, type_, text in ((E9[:-1], 'fw', 'not a complete'), (E9 + bytes(512), 'fw', 'not a complete'), (E9, 'bl1', 'not bl1'),
                                   (b'x' * 5000, 'fw', 'not a complete'), (b'', 'fw', 'not a complete')):
            self.expect(self.send(image=image, type_=type_), 1, text)
            self.assertEqual(self.board.commands, [])
        r = self.run_tool('kwimg.py', 'send', self.write('file', 'x'), self.write('x.img', E9), 'fw')
        self.expect(r, 1, 'not a serial port')
        self.expect(self.run_tool('kwimg.py', 'send', self.path('none'), self.path('x.img'), 'fw'), 2, 'none')
        self.expect(self.send('--baud', '12345'), 1, 'does not know that rate')


if __name__ == '__main__':
    unittest.main()
