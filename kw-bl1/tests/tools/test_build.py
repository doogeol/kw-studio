"""What one build of BL1 for a target produced: the packed image against the linked file, the numbers of chip and
board, the names that drivers offer, and a driver that a silicon revision shares with its base.

usage: test_build.py BUILD_DIR BASE_OBJECT REVISION_OBJECT
"""
import os
from pathlib import Path
import re
import struct
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'scripts'))
import bl1img                                                   # noqa: E402

BUILD, BASE_OBJECT, REVISION_OBJECT = sys.argv[1:4]


def read(name):
    with open(os.path.join(BUILD, name), 'rb') as f:
        return f.read()


class Image(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.elf = bl1img.Elf(read('bl1.elf'))
        cls.img = read('bl1.img')
        cls.head = bl1img.parse(cls.img)
        cls.args = {}
        for line in read('imgargs.txt').decode().splitlines():
            if line.startswith('--'):
                name, value = line[2:].split(None, 1)
                numbers = [int(n, 0) for n in value.split(':')]
                cls.args[name] = numbers if len(numbers) > 1 else numbers[0]

    def test_header_holds_the_numbers_of_chip_and_board(self):
        self.assertEqual(sorted(self.args), ['code-ram', 'cpu', 'data-ram', 'id', 'loader-size', 'version'])
        h = self.head
        self.assertEqual((h['version'], h['cpu'], h['type']), (self.args['version'], self.args['cpu'], 1))
        self.assertEqual(h['ids'][0], tuple(self.args['id']))
        base, size = self.args['code-ram']
        self.assertEqual(h['load_addr'], base + size - self.args['loader-size'])
        self.assertEqual(h['entry'], h['load_addr'])

    def test_payload_is_the_loader_area_only(self):
        payload = self.img[0x1000:0x1000 + self.head['payload_size']]
        self.assertEqual(payload, read('bl1.bin'))
        self.assertEqual(len(payload), self.elf.symbol('__bl1_end') - self.elf.symbol('__bl1_start'))
        empty = [(addr, size) for addr, body, size in self.elf.segments if not body and size]
        self.assertEqual(len(empty), 1, 'one segment without file content: .bss in the loader data area')
        base, size = self.args['data-ram']
        self.assertEqual(empty[0][0], base + size - 4096)
        self.assertEqual(self.elf.symbol('__stack_top'), base + size)

    def test_a_rom_accepts_it(self):
        chip, board = self.args['id']
        rom = max(1, self.head['min_rom'])      # KW_BL1_PACK_ARGS may ask for a later one
                                                # KW_BL1_PACK_ARGS가 더 나중 버전을 요청할 수 있다.
        self.assertEqual(bl1img.verify(self.img, chip, board, rom, self.args['code-ram'], [self.args['cpu']])[0], 0)

    def test_vector_table(self):
        if self.args['cpu'] not in bl1img.RISCV_KINDS:
            words = struct.unpack_from('<16I', self.img, 0x1000)
            fault = self.elf.symbol('bl1_fault') | 1
            self.assertEqual(words, (self.elf.symbol('__stack_top'), self.elf.symbol('bl1_reset') | 1) + (fault,) * 14)

    def test_barrier_before_the_reset_request(self):
        """The request to the ROM has to be in RAM when the reset comes: in every function of the C code that writes AIRCR
        there is a DSB, and between it and the endless loop behind the reset only the write to AIRCR."""
        if self.args['cpu'] in bl1img.RISCV_KINDS:
            return
        found = 0
        for name, body in re.findall(r'^[0-9a-f]+ <(\w+)>:\n((?:.+\n)+)', read('bl1.lst').decode(), re.M):
            if not re.search(r'05fa0004', body):
                continue
            code = [(m.group(1), m.group(2)) for m in re.finditer(r'^\s*([0-9a-f]+):\t[0-9a-f ]+\t(.*)$', body, re.M)]
            for i, (addr, text) in enumerate(code):
                if not re.match(r'b(\.n|\.w)?\s+%s\b' % addr, text):
                    continue
                before = [t.split()[0] for _, t in code[:i]]
                self.assertIn('dsb', before, name)
                after = before[len(before) - before[::-1].index('dsb'):]
                self.assertEqual(sum(op.startswith(('st', 'push')) for op in after), 1, (name, after))
                found += 1
        self.assertGreater(found, 0, 'no reset request found in bl1.lst')


class Drivers(unittest.TestCase):
    def test_a_driver_offers_its_table_only(self):
        """Hardware drivers export only their typed operations table."""
        config = read('gen/devicetree_generated.cmake').decode()
        sources, = re.findall(r'^set\(KW_DT_DRIVER_SOURCES ([^)]*)\)$', config, re.M)
        tables = re.findall(r'^extern const .* (\w+_api);$', read('gen/devicetree_generated.h').decode(), re.M)
        self.assertTrue(tables)
        # The eMMC-only board has just one driver. Check every selected object, even after a reconfiguration
        # that left old object files in the build directory.
        self.assertCountEqual([Path(source).stem + '_api' for source in sources.split()], tables)
        for source in sources.split():
            obj = Path(BUILD, 'CMakeFiles', 'bl1.dir', source)
            files = [p for p in obj.parent.glob(obj.name + '.o*') if p.suffix in ('.o', '.obj')]
            self.assertEqual(len(files), 1, source)
            elf = bl1img.Elf(files[0].read_bytes())
            self.assertEqual(elf.offered, [obj.stem + '_api'], source)

    def test_subsystem_symbols(self):
        """Moving a protocol out of drivers/ must not expose its private functions."""
        facts = dict(re.findall(r'^#define KW_DT_BOOT_(\w+) (\d+)$', read('gen/devicetree_facts.h').decode(), re.M))
        expected = {'storage/bl1_medium': 'medium_cur medium_open medium_read medium_mark medium_repeats medium_read_partner medium_close'}
        if int(facts['EMMC']):
            expected['emmc/mmc_core'] = 'kw_mmc_init kw_mmc_read kw_mmc_write kw_mmc_known kw_mmc_done'
        if int(facts['STREAM']):
            expected['stream/stream'] = 'stream_open stream_read stream_reply'
        top = Path(BUILD, 'CMakeFiles', 'bl1.dir', 'subsys')
        for part, names in expected.items():
            paths = list(top.glob(part + '.c.o*'))
            objects = [p for p in paths if p.suffix in ('.o', '.obj')]
            self.assertEqual(len(objects), 1, part)
            self.assertCountEqual(bl1img.Elf(objects[0].read_bytes()).offered, names.split(), part)


class Inheritance(unittest.TestCase):
    def test_an_inherited_source_sees_the_numbers_of_the_revision(self):
        code = []
        for path in (BASE_OBJECT, REVISION_OBJECT):
            elf = bl1img.Elf(read(path))
            code.append([(name, body) for name, _, flags, _, body in elf.sections if flags & 4 and body])
            self.assertTrue(code[-1], 'no code in ' + path)
        self.assertEqual([n for n, _ in code[0]], [n for n, _ in code[1]])
        self.assertNotEqual(code[0], code[1], 'the erratum flag of the revision did not reach the driver')


if __name__ == '__main__':
    del sys.argv[1:4]
    unittest.main()
