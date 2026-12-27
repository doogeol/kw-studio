"""scripts/bl1img.py against the byte vectors of the boot contract 1.0 (section 10) and every refusal it promises."""
import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', '..', 'scripts')]
import bl1img                                                   # noqa: E402
from elfmake import make_elf                                    # noqa: E402

CODE_RAM = (0x10000000, 0x20000)
BASE = 0x1001C000
CHIP_ARGS = ['--code-ram', '0x10000000:0x20000', '--loader-size', '0x4000', '--data-ram', '0x20000000:0x10000']
E2_PAYLOAD = bytes.fromhex('00000120 09C00110 FEE7FEE7 FEE7FEE7')
FW_PAYLOAD = '00000120 09000010 FEE7FEE7 FEE7FEE7'


def vector(head, ids, crc, payload, word0='FFFFFFFF'):
    """An image file from the lines the contract prints."""
    h = bytes.fromhex(head + ids).ljust(124, b'\0') + bytes.fromhex(crc)
    f = h.ljust(0x200, b'\xff') + bytes.fromhex(word0)
    return f.ljust(0x1000, b'\xff') + bytes.fromhex(payload).ljust(512, b'\0')


E1 = vector('4B494D47 01020101 00000000 10000000 00000010 00000010 02000100 00000000 00000000 00000000 24122620 28786C14',
            '014B0100', '22DC78BE', FW_PAYLOAD, '6D9737F5')
E2 = vector('4B494D47 01010101 00000000 10000000 00C00110 00C00110 03000000 00000000 00000000 00000000 07000000 663F075A',
            '014B0000', '46920D0D', '00000120 09C00110 FEE7FEE7 FEE7FEE7')
E6 = vector('4B494D47 01020101 00000000 10000000 00000010 00000010 03000100 00000000 00000000 00000000 00000000 28786C14',
            '7F4B0000', '9A672F13', FW_PAYLOAD)
E7 = vector('4B494D47 01020101 00000000 00200000 00F00110 00F00110 03000100 00000000 00000000 00000000 00000000 78563412',
            '014B0000', 'E871B342', FW_PAYLOAD)
E8 = vector('4B494D47 01020102 00000000 10000000 00000010 00000010 00000200 00000000 02000000 01000000 00000000 28786C14',
            '7F4B0000 014B0200', '1E6F8A2E', FW_PAYLOAD)


def changed(img, off, data, seal=True):
    """img with other bytes at off; seal renews the header CRC, so that the check behind it is reached."""
    b = bytearray(img)
    b[off:off + len(data)] = data
    if seal:
        struct.pack_into('<I', b, 124, bl1img.crc32(bytes(b[:124])))
    return bytes(b)


def u32(n):
    return struct.pack('<I', n)


def stamp_for_crc(header, want):
    """The stamp that gives a header the CRC want: the CRC is linear in the 32 bits of the stamp."""
    def crc(stamp):
        return bl1img.crc32(header[:40] + u32(stamp) + header[44:124])
    zero = crc(0)
    rows = {}                                       # highest bit -> (value, stamp bits)
                                                    # 최상위 비트별 (값, 스탬프 비트)
    for i in range(32):
        v, bits = crc(1 << i) ^ zero, 1 << i
        while v and v.bit_length() in rows:
            v, bits = v ^ rows[v.bit_length()][0], bits ^ rows[v.bit_length()][1]
        rows[v.bit_length()] = (v, bits)
    left, stamp = want ^ zero, 0
    while left:
        v, bits = rows[left.bit_length()]
        left, stamp = left ^ v, stamp ^ bits
    return stamp


class Tool(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir = d.name

    def file(self, name, data=None):
        path = os.path.join(self.dir, name)
        if data is not None:
            with open(path, 'wb' if isinstance(data, bytes) else 'w') as f:
                f.write(data)
        return path

    def run_tool(self, *args):
        """(exit status, standard output, standard error)"""
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                status = bl1img.main(list(args))
            except SystemExit as e:
                status = e.code
        return status, out.getvalue(), err.getvalue()

    def pack(self, source, *more, identity='0x4B01:0', cpu='1', version='3'):
        """Packs an ELF file or, for bytes that are none, a raw payload at BASE: (status, image or None, all text)."""
        out = self.file('out.img')
        if os.path.exists(out):
            os.remove(out)
        inp = self.file('in', source)
        source_args = [inp] if source[:4] == b'\x7fELF' else ['--raw', inp] + ([] if '--load' in more else ['--load', hex(BASE)])
        status, text, err = self.run_tool('pack', *source_args, '-o', out, '--version', version, '--cpu', cpu,
                                          '--id', identity, *CHIP_ARGS, *more)
        img = None
        if os.path.exists(out):
            with open(out, 'rb') as f:
                img = f.read()
        self.assertEqual(status == 0, img is not None, 'an image is written if and only if it is accepted')
        return status, img, text + err

    def refused(self, why, source, *more, **kw):
        status, _, text = self.pack(source, *more, **kw)
        self.assertNotEqual(status, 0, why)
        self.assertIn(why, text)


class Pack(Tool):
    def test_contract_example_e2(self):
        self.assertEqual(self.pack(E2_PAYLOAD, '--stamp', '7')[1], E2)

    def test_confirmed(self):
        img = self.pack(E2_PAYLOAD, '--stamp', '7', '--state', 'confirmed')[1]
        self.assertEqual(img, changed(E2, 0x200, bytes.fromhex('09D94246'), seal=False))

    def test_elf_leaves_memory_without_content_out(self):
        elf = make_elf([('.text', BASE, E2_PAYLOAD, 7), ('.bss', 0x2000F000, 580, 3)], [('bl1_vectors', BASE, 0)])
        self.assertEqual(self.pack(elf, '--stamp', '7')[1], E2)

    def test_elf_gap_is_filled_with_zero(self):
        elf = make_elf([('.data', BASE + 24, b'\x11' * 5, 3), ('.text', BASE, E2_PAYLOAD, 7)], [('bl1_vectors', BASE, 1)])
        img = self.pack(elf)[1]
        self.assertEqual(img[0x1000:0x1020], E2_PAYLOAD + bytes(8) + b'\x11' * 5 + bytes(3))
        self.assertEqual(bl1img.parse(img)['payload_size'], 29)

    def test_riscv(self):
        elf = make_elf([('.text', BASE, bytes(16), 7)], [('bl1_reset', BASE + 4, 0)], machine=243)
        h = bl1img.parse(self.pack(elf, cpu='0x10')[1])
        self.assertEqual((h['cpu'], h['entry']), (0x10, BASE + 4))

    def test_elf_memory_without_content_lies_anywhere(self):
        """GNU ld up to 2.38 gives .bss, which has no bytes, an offset behind the end of the file."""
        elf = bytearray(make_elf([('.text', BASE, E2_PAYLOAD, 7), ('.bss', 0x20000000, 64, 3)],
                                 [('bl1_vectors', BASE, 0), ('bl1_reset', BASE, 0)]))
        elf[52 + 32 + 4:52 + 32 + 8] = (len(elf) + 0x1000).to_bytes(4, 'little')       # p_offset of the second segment
            # 두 번째 세그먼트의 p_offset
        self.assertEqual(bl1img.elf_payload(bl1img.Elf(bytes(elf)))[1], E2_PAYLOAD)

    def test_every_field(self):
        sig = bytes.fromhex('0180 0400 DEADBEEF')
        img = self.pack(E2_PAYLOAD, '--id', '0x4B02:0x0002', '--min-rom', '2', '--rollback', '5', '--stamp', '9',
                        '--sig', self.file('sig', sig), identity='0x4B01:0x0001')[1]
        h = bl1img.parse(img)
        self.assertEqual([h[k] for k in ('min_rom', 'rollback', 'stamp', 'sig_size', 'n_ids', 'min_bl1')], [2, 5, 9, 8, 2, 0])
        self.assertEqual(h['ids'][:3], [(0x4B01, 1), (0x4B02, 2), (0, 0)])
        self.assertEqual(img[0x1200:], sig.ljust(512, b'\0'))
        self.assertEqual(bl1img.verify(img, 0x4B02, 2, 2, CODE_RAM, [1])[0], 0)

    def test_forbidden_header_crc_moves_the_stamp(self):
        for key in bl1img.STATE_KEYS:
            for value in (0, 0xFFFFFFFF):
                stamp = stamp_for_crc(E2, key ^ value)
                status, img, text = self.pack(E2_PAYLOAD, '--stamp', str(stamp))
                self.assertEqual(bl1img.crc32(E2[:40] + u32(stamp) + E2[44:124]), key ^ value)
                self.assertEqual(bl1img.parse(img)['stamp'], (stamp + 1) & 0xFFFFFFFF)
                self.assertIn('stamp %d taken' % ((stamp + 1) & 0xFFFFFFFF), text)

    def test_argument_file(self):
        args = self.file('args', '# 1 "x"\nuint32_t some_board_id(void);\n\n--version 3\n--cpu 0x01\n'
                                 '--id 0x4B01 : 0x0000\n--code-ram 0x10000000:0x00020000\n--loader-size 16384\n'
                                 '--data-ram 0x20000000: 0x00010000\n')
        out = self.file('a.img')
        status, _, err = self.run_tool('pack', '--raw', self.file('raw', E2_PAYLOAD), '--load', hex(BASE), '-o', out,
                                       '@' + args, '--stamp', '7')
        self.assertEqual((status, err), (0, ''))
        with open(out, 'rb') as f:
            self.assertEqual(f.read(), E2)


class Refusals(Tool):
    def elf(self, sections, entry=BASE, machine=40):
        return make_elf(sections, [('bl1_vectors', entry, 0), ('bl1_reset', entry, 0)], machine)

    def test_machine(self):
        self.refused('does not fit CPU kind', self.elf([('.text', BASE, E2_PAYLOAD, 7)], machine=243))
        self.refused('does not fit CPU kind', self.elf([('.text', BASE, E2_PAYLOAD, 7)]), cpu='0x10')

    def test_damaged_elf(self):
        good = self.elf([('.text', BASE, E2_PAYLOAD, 7)])
        self.refused('damaged ELF', good[:60])
        self.refused('not a 32-bit', good[:4] + b'\x02' + good[5:])
        self.refused('no loadable content', self.elf([('.bss', BASE, 64, 3)]))
        self.refused('no symbol bl1_vectors', make_elf([('.text', BASE, E2_PAYLOAD, 7)]))

    def test_outside_the_loader_area(self):
        self.refused('outside the loader area', E2_PAYLOAD, '--load', hex(BASE - 4))
        self.refused('outside the loader area', E2_PAYLOAD, '--load', hex(BASE + 0x4000 - 8))
        self.refused('outside the loader area', E2_PAYLOAD, '--load', '0x20000000')

    def test_content_in_data_ram(self):
        self.refused('more than the 61440', self.elf([('.text', BASE, E2_PAYLOAD, 7), ('.data', 0x20000000, b'1234', 3)]))

    def test_size(self):
        self.refused('payload of 4 bytes', E2_PAYLOAD[:4])
        big = ('--loader-size', '0x20000', '--load', '0x10000000')
        payload = bytes.fromhex('00000120 09000010')
        self.assertEqual(self.pack(payload.ljust(61440, b'\0'), *big)[0], 0)
        self.refused('payload of 61441 bytes', payload.ljust(61441, b'\0'), *big)

    def test_whole_blocks_end_inside_code_ram(self):
        last = E2_PAYLOAD.ljust(0x4000, b'\0')
        self.assertEqual(self.pack(last)[0], 0)
        near = struct.pack('<2I', 0x20010000, BASE + 0x3F01) + bytes(8)
        self.refused('pass the end of code RAM', near, '--load', hex(BASE + 0x3F00))
        sig = self.file('sig', b'\x01\0\x04\0abcd')
        self.assertEqual(self.pack(E2_PAYLOAD.ljust(0x3E00, b'\0'), '--sig', sig)[0], 0)
        self.refused('pass the end of code RAM', E2_PAYLOAD.ljust(0x3E01, b'\0'), '--sig', sig)

    def test_signature_block(self):
        self.refused('signature block of 4097', E2_PAYLOAD, '--sig', self.file('sig', b'\1' * 4097))
        self.refused('scheme', E2_PAYLOAD, '--sig', self.file('sig', bytes(8)))
        self.refused('more than the 61440 of a slot', bytes.fromhex('00000120 09000010').ljust(61440, b'\0'), '--sig',
                     self.file('sig', b'\x01\0\0\0'), '--loader-size', '0x20000', '--load', '0x10000000')

    def test_entry(self):
        text = [('.text', BASE, E2_PAYLOAD + bytes(8), 7)]
        for entry in (BASE + 2, BASE - 4, BASE + 20, BASE + 0x100):
            self.refused('not a multiple of 4 inside', self.elf(text, entry))
        self.refused('not a multiple of 4 inside', self.elf(text, BASE + 2, 243), cpu='0x10')

    def test_vector_table(self):
        def table(sp, pc):
            return struct.pack('<2I', sp, pc) + bytes(8)
        self.refused('no Thumb address', table(0x20010000, BASE + 8))
        self.refused('no Thumb address', table(0x20010000, BASE + 17))
        self.refused('no Thumb address', table(0x20010000, BASE - 1))
        self.refused('no stack pointer', table(0x20010004, BASE + 9))
        self.refused('no stack pointer', table(0x20000000, BASE + 9))

    def test_load_address(self):
        self.refused('not a multiple of 4', E2_PAYLOAD, '--load', hex(BASE + 2))

    def test_identities(self):
        self.refused('never used', E2_PAYLOAD, identity='0:0')
        self.refused('never used', E2_PAYLOAD, identity='0xFFFF:0')
        self.refused('9 identities', E2_PAYLOAD, *['--id', '0x4B01:1'] * 8)

    def test_numbers(self):
        for option, value in (('--version', '0x100000000'), ('--cpu', '9'), ('--id', '0x4B01'), ('--id', '0x14B01:0'),
                              ('--min-rom', '65536'), ('--stamp', 'KW_STAMP'), ('--state', 'tried')):
            self.assertEqual(self.pack(E2_PAYLOAD, option, value)[0], 2, option)

    def test_input(self):
        out = self.file('x.img')
        common = ['-o', out, '--version', '1', '--cpu', '1', '--id', '1:0'] + CHIP_ARGS
        raw = self.file('raw', E2_PAYLOAD)
        self.assertEqual(self.run_tool('pack', *common)[0], 1)
        self.assertEqual(self.run_tool('pack', raw, '--raw', raw, *common)[0], 1)
        self.assertEqual(self.run_tool('pack', '--raw', raw, *common)[0], 1)
        self.assertEqual(self.run_tool('pack', self.file('missing'), *common)[0], 1)
        self.assertFalse(os.path.exists(out))


class Verify(Tool):
    def code(self, img, chip=0x4B01, board=1, **kw):
        kw = dict(dict(code_ram=CODE_RAM, accept=[1], rom=1, types=(1, 2)), **kw)
        return bl1img.verify(img, chip, board, **kw)

    def test_contract_examples(self):
        self.assertEqual(self.code(E1), (0, 'version 65538, confirmed'))
        self.assertEqual(self.code(E2), (0, 'version 3, not confirmed'))
        self.assertEqual(self.code(changed(E1, 0x18, b'\x03', seal=False)), (0x13, 'computed CBE71ABF, stored BE78DC22'))
        self.assertEqual(self.code(changed(E1, 0x100F, b'\x67', seal=False)), (0x21, 'computed F9D4FB08, stored 146C7828'))
        self.assertEqual(self.code(changed(E1, 0x200, bytes.fromhex('09D94246'), seal=False)), (0, 'version 65538, not confirmed'))
        self.assertEqual(self.code(E6)[0], 0x17)
        self.assertEqual(self.code(E7)[0], 0x18)
        self.assertEqual(self.code(E8, board=0)[0], 0x1A)
        self.assertEqual(self.code(E8, board=1)[0], 0x17)

    def test_state_record_example(self):
        record = 'FF' * 16 + '768E31F2' + 'FF' * 12 + '768E31FA'
        img = changed(E1, 0x200, bytes.fromhex(record), seal=False)
        self.assertEqual(bl1img.state(img, bl1img.parse(img)['hdr_crc']), (False, True, 1))

    def test_crc_vectors(self):
        self.assertEqual([bl1img.crc32(d) for d in (b'123456789', b'KIMG', bytes(124))], [0xCBF43926, 0xBF755314, 0x15D70E0C])

    def test_defects_of_a_bl1(self):
        cases = ((0x10, E2[:0x3FF]), (0x11, changed(E2, 0, b'\0')), (0x12, changed(E2, 4, b'\2')),
                 (0x13, changed(E2, 0x18, b'\2', seal=False)), (0x14, changed(E2, 5, b'\2')), (0x15, changed(E2, 10, b'\1')),
                 (0x16, changed(E2, 6, b'\3')), (0x17, changed(E2, 48, b'\2')), (0x17, changed(E2, 50, b'\2')),
                 (0x17, changed(E2, 7, b'\0')), (0x18, changed(E2, 12, u32(7))), (0x18, changed(E2, 12, u32(61441))),
                 (0x18, changed(E2, 12, u32(0xFFFFFFFF))), (0x18, changed(E2, 16, u32(BASE + 1))),
                 (0x18, changed(E2, 16, u32(0x1001FF00))), (0x18, changed(E2, 16, u32(0x0FFFFFFC))),
                 (0x18, changed(E2, 16, u32(0xFFFFFFFC))),
                 (0x18, changed(E2, 20, u32(BASE + 2))), (0x18, changed(E2, 20, u32(BASE + 12))),
                 (0x18, changed(E2, 20, u32(BASE - 4))), (0x18, changed(E2, 38, struct.pack('<H', 4097))),
                 (0x19, changed(E2, 36, b'\2')), (0x20, E2[:-1]), (0x21, changed(E2, 0x1008, b'\0', seal=False)))
        for code, img in cases:
            self.assertEqual(self.code(img, types=(1,))[0], code)

    def test_command(self):
        path = self.file('e2.img', E2)
        self.assertEqual(self.run_tool('verify', path, '--chip', '0x4B01')[:2], (0, '0x00 usable: version 3, not confirmed\n'))
        self.assertEqual(self.run_tool('verify', path, '--chip', '0x4B02')[0], 1)
        status, text, _ = self.run_tool('verify', self.file('e1.img', E1), '--chip', '0x4B01')
        self.assertEqual((status, text[:4]), (1, '0x14'))

    def test_info(self):
        text = self.run_tool('info', self.file('e2.img', E2))[1]
        for name in bl1img.FIELDS + ('ids[0]', 'hdr_crc', 'state'):
            self.assertIn('\n' + name + ' ', '\n' + text)
        self.assertIn('5A073F66  right', text)
        self.assertIn('confirm not set, trial not set, tried 0 of 4', text)
        text = self.run_tool('info', self.file('bad.img', changed(E2, 0x18, b'\2', seal=False)))[1]
        self.assertIn('0D0D9246  WRONG', text)


if __name__ == '__main__':
    unittest.main()
