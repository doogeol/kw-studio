import json
import os
import random
import unittest

from elfbuild import build
from tooltest import ToolTest
import kwsize

FACTS = '''#define KW_DT_ROM_BASE 0x0
#define KW_DT_ROM_SIZE 0x4000
#define KW_DT_CODE_RAM_BASE 0x10000000
#define KW_DT_CODE_RAM_SIZE 0x20000
#define KW_DT_DATA_RAM_BASE 0x20000000
#define KW_DT_DATA_RAM_SIZE 0x10000
#define KW_DT_BL1_RAM_SIZE 0x4000
#define KW_DT_NUM_CPUS 2
#define KW_DT_PLACEHOLDER 1
'''
A, W, X = 2, 1, 4


def image(text=0x10000000, code=100, data=4, bss=8, extra=()):
    lma = text + code + 8
    return build([('.text', 1, A | X, text, text, bytes(code)), ('.rodata', 1, A, text + code, text + code, bytes(8)),
                  ('.kw_boot_share', 8, A | W, 0x20000000, 0x20000000, 64),
                  ('.kw_hstack', 8, A | W, 0x20000040, 0x20000040, 1024),
                  ('.data', 1, A | W, 0x20000440, lma, bytes(data)), ('.bss', 8, A | W, 0x20000440 + data, lma + data, bss),
                  ('.kw_noinit', 8, A | W, 0x20000500, lma, 16), ('.kw_shared', 8, A | W, 0x20000510, lma, 4), *extra])


class Size(ToolTest):
    def check(self, elf, budgets='kind:firmware load=1000 ram=2000\nkind:bl0 load=16384 ram=4096\n', kind='firmware', facts=FACTS, more=()):
        self.write('f.h', facts)
        self.write('b.conf', budgets)
        self.write('x.elf', elf)
        return self.run_tool('kwsize.py', 'check', self.path('x.elf'), '--image', 'app', '--kind', kind, '--board', 'b', '--cpu', 'cortex-m3',
                             '--facts', self.path('f.h'), '--budgets', self.path('b.conf'), '-o', self.path('size.json'), *more)

    def test_categories(self):
        self.expect(self.check(image()), 0, 'PLACEHOLDER hardware.*load 112 of 114688, ram 1056 of 65472')
        with open(self.path('size.json')) as f:
            r = json.load(f)
        self.assertEqual(r['sizes'], {'code': 100, 'rodata': 8, 'data': 4, 'bss': 8, 'stacks': 1024, 'noinit': 16, 'shared': 4,
                                      'boot_share': 64, 'load': 112, 'ram': 1056})

    def test_place_of_every_kind(self):
        """Every kind of image has one region: an image of another kind linked there is refused."""
        budgets = 'kind:firmware load=1000\nkind:bl0 load=1000\nkind:bl1 load=1000\n'
        places = {'bl0': 0, 'bl1': 0x1001C000, 'firmware': 0x10000000}
        for kind in places:
            for other, text in places.items():
                with self.subTest(kind=kind, linked_as=other):
                    self.expect(self.check(image(text=text), budgets, kind), 0 if kind == other else 1)

    def test_budget_edges_and_no_stale_report(self):
        self.expect(self.check(image(), 'kind:firmware load=112 ram=1056\n'), 0)
        self.expect(self.check(image(), 'kind:firmware load=111\n'), 1, r'load is 112 bytes, budget 111 \(.*b.conf:1\): 1 bytes over')
        self.assertFalse(os.path.exists(self.path('size.json')))
        self.expect(self.check(image(), 'kind:firmware load=1 stacks=1024\napp load=112\n'), 0)      # the name line wins per key
        self.expect(self.check(image(), 'kind:firmware load=1 stacks=1023\napp load=112\n'), 1, 'stacks is 1024')

    def test_budgets_of_a_derived_board(self):
        base = self.write('base.conf', 'kind:firmware load=100 ram=200 code=300\napp load=110\n')
        for own, load in (('', 110), ('kind:firmware load=50\n', 50), ('kind:firmware load=50\napp load=60\n', 60), ('other load=1\n', 110)):
            r = self.run_tool('kwsize.py', 'limits', 'app', 'kind:firmware', base, self.write('own.conf', own))
            self.expect(r, 0, rf'^code=300 .*base.conf:1 load={load} .* ram=200 .*base.conf:1$')
        self.expect(self.run_tool('kwsize.py', 'limits', 'app', 'kind:bl0', self.write('own.conf', ''), self.path('own.conf')), 2, 'no line for app or kind:bl0')
        self.expect(self.run_tool('kwsize.py', 'limits', 'app', 'kind:bl0'), 2, 'no budgets.conf: no line')

    def test_lines_that_name_nothing(self):
        """smp_demos load=100 would never be applied, and the kind line would hide it."""
        base = self.write('base.conf', 'kind:firmware load=9\nmodule:* file=9\napp load=1 # an image\nmodule:hello file=1\nskipped ram=1\n')
        names = '--names=app,skipped,module:hello'
        self.expect(self.run_tool('kwsize.py', 'unused', names, base), 0)
        self.expect(self.run_tool('kwsize.py', 'unused', '--names=', self.write('b.conf', 'kind:bl0 load=1\n')), 0)
        self.expect(self.run_tool('kwsize.py', 'unused', '--names='), 0)
        r = self.run_tool('kwsize.py', 'unused', names, base, self.write('b.conf', '\napps load=1\nmodule:helo ram=1\nhello ram=1\n'))
        self.expect(r, 1)
        lines = r.stderr.strip().split('\n')
        self.assertEqual(len(lines), 3)
        for line, number, name in zip(lines, (2, 3, 4), ('apps', 'module:helo', 'hello')):
            self.assertIn(f"{self.path('b.conf')}:{number}: no image or module '{name}'", line)
        self.assertIn('did you mean app?', lines[0])
        self.expect(self.run_tool('kwsize.py', 'unused', '--names=app', base), 1, "base.conf:4: .*'module:hello'.*/base.conf:5: .*'skipped'")
        self.expect(self.run_tool('kwsize.py', 'unused', names, self.write('b.conf', 'app load\n')), 2, 'b.conf:1: "load": expected')

    def test_budget_file_errors(self):
        for text, message in (('kind:bl0 load=1\n', 'no line for app or kind:firmware'), ('app load\n', 'expected KEY=BYTES'),
                              ('app speed=3\n', 'expected KEY=BYTES'), ('app load=1\napp load=2\n', 'set twice'), ('kind:x load=1\n', 'expected NAME'),
                              ('module:* load=1\n', 'KEY one of file, ram'), ('\napp load=010\n', r'b.conf:2: "load=010": expected'),
                              (b'kind:firmware load=1\n\xff', 'b.conf: byte 21 is not UTF-8')):
            self.expect(self.check(image(), text), 2, message)

    def test_regions(self):
        self.expect(self.check(image(text=0x1001BFF0)), 1, 'not inside code RAM below the BL1 area')
        self.expect(self.check(image(text=0x0), kind='bl0'), 0)
        self.expect(self.check(image(), kind='bl0'), 1, 'not inside the ROM')
        self.expect(self.check(image(bss=70000), 'kind:firmware load=1000\n'), 1, 'section .bss .* is not inside data RAM')
        self.expect(self.check(image(extra=[('.x', 8, A | W, 0x30000000, 0x30000000, 4)])), 1, 'section .x')
        self.expect(self.check(image(extra=[('.x', 8, A | W, 0x20000010, 0x20000010, 4)])), 1, 'behind the boot share block')
        shared = FACTS + '#define KW_DT_SHARED_RAM_BASE 0x30000000\n#define KW_DT_SHARED_RAM_SIZE 0x100\n'
        self.expect(self.check(image(extra=[('.x', 8, A | W, 0x30000000, 0x30000000, 4)]), facts=shared), 0)
        self.expect(self.check(image(), facts=FACTS.replace('CPUS 2', 'CPUS 4')), 1, 'not at 0x20000000 with 88')

    def test_bad_input(self):
        for elf in (b'', b'\x7fELF' + bytes(40), build([], elfclass=2), build([], data=2), image()[:200]):
            self.expect(self.check(elf), 2, 'kwsize: error')
        self.expect(self.check(image(), facts='#define KW_DT_NUM_CPUS 2\n'), 2, 'f.h: missing fact KW_DT_ROM_BASE')
        self.expect(self.check(image(), facts=FACTS + '#define KW_DT_SHARED_RAM_BASE 0x30000000\n'), 2, 'missing fact KW_DT_SHARED_RAM_SIZE')
        self.expect(self.check(image(), facts=FACTS.replace('CPUS 2', 'CPUS 08')), 2, 'f.h:8: KW_DT_NUM_CPUS: "08"')
        self.expect(self.run_tool('kwsize.py', 'suggest', self.write('no.json', '{')), 2, 'no.json: not a JSON file')
        for command in ('suggest', 'report'):
            for text in ('[]', '{}', '{"format": 1, "image": "app"}', '{"format": 1, "module": 3, "sizes": []}'):
                self.expect(self.run_tool('kwsize.py', command, self.write('no.json', text)), 2, 'no.json: not a size.json')
        self.expect(self.run_tool('kwsize.py', 'report', self.write('no.json', '{"boards": [{}]}')), 2, 'no.json: not a summary.json')

    def test_damaged_files(self):
        """One wrong byte or a cut anywhere: status 0, 1 or 2, never an exception."""
        self.expect(self.check(image()), 0)
        rng, good = random.Random(1), image()
        for _ in range(300):
            bad = bytearray(good)
            bad[rng.choice((rng.randrange(52), rng.randrange(len(bad))))] = rng.choice((0, 1, 255, rng.randrange(256)))
            self.write('x.elf', bytes(bad[:rng.choice((len(bad), len(bad), rng.randrange(len(bad))))]))
            self.assertIn(self.run_in_process(
                kwsize, 'check', self.path('x.elf'), '--image', 'app', '--kind', 'firmware', '--board', 'b', '--cpu', 'x', '--facts',
                self.path('f.h'), '--budgets', self.path('b.conf'), '-o', self.path('size.json')), (0, 1, 2))

    def test_object_table(self):
        rows = [(' .text', 0x10000000, 60, 'dir a/kernel.c.obj'), (' .text.a_function_with_a_long_name', 0x1000003C, 36, 'dir a/kernel.c.obj'),
                (' *fill*', 0x10000060, 4, ''), (' .rodata', 0x10000064, 8, 'main.c.obj'), (' .data', 0x20000440, 4, 'main.c.obj'),
                (' .bss', 0x20000444, 8, 'main.c.obj'), (' .kw_hstack', 0x20000040, 1024, 'start.c.obj'),
                (' .kw_noinit', 0x20000500, 16, 'main.c.obj'), (' .kw_shared', 0x20000510, 4, 'main.c.obj')]
        text, out = 'Discarded input sections\n\nLinker script and memory map\n\n', None
        for name, at, size, where in rows:
            if '.' + name.split('.')[-1] != out and not name.startswith((' .text.', ' *')):
                out = name.strip()
                text += f'{out:<15} {at:#x} {0x64 if out == ".text" else size:#x}\n'
            text += (f'{name:<15}' if len(name) < 16 else name + '\n' + ' ' * 15) + f' {at:#018x} {size:#10x} {where}\n'
        for change, objects in (
                (('', ''), {'kernel.c.obj': {'code': 96}, 'start.c.obj': {'stacks': 1024},
                            'main.c.obj': {'rodata': 8, 'data': 4, 'bss': 8, 'noinit': 16, 'shared': 4}}),
                (('\n.rodata ', '\n.lost '), 'the map does not account for .rodata: 0 of 8 bytes'),
                (('dir a/kernel.c.obj', 'x.ltrans0.ltrans.o'), 'link-time optimisation: the map has no object files')):
            self.expect(self.check(image(), more=('--map', self.write('x.map', text.replace(*change)))), 0)
            with open(self.path('size.json')) as f:
                found = json.load(f)['objects']
            if not isinstance(found, str):
                found = {row.pop('object'): {k: v for k, v in row.items() if v} for row in found}
            self.assertEqual(found, objects)
        self.expect(self.check(image(), more=('--map', self.write('x.map', 'no map'))), 2, 'x.map: not a GNU ld map file')

    def test_module_suggest_report(self):
        kwm = bytearray(60)
        kwm[0:4] = b'KW\x02\x03'
        kwm[4:6], kwm[8:10], kwm[16:18] = b'\x04\x00', b'\x02\x00', b'\x40\x00'       # 16 image, 8 bss, 256 stack
        self.write('m.kwm', bytes(kwm))
        self.write('b.conf', 'module:* file=60 ram=280\nmodule:big ram=100\n')
        args = ('kwsize.py', 'module', self.path('m.kwm'), '--board', 'b', '--budgets', self.path('b.conf'), '-o', self.path('m.json'))
        self.expect(self.run_tool(*args, '--name', 'm'), 0, r'file 60 ram 280 \(image 16, bss 8, stack 256\)')
        self.expect(self.run_tool('kwsize.py', 'suggest', self.path('m.json')), 0, 'module:m file=64 ram=320')
        self.expect(self.run_tool(*args, '--name', 'big'), 1, 'ram is 280 bytes, budget 100')
        self.expect(self.run_tool('kwsize.py', 'report', self.path('m.json')), 2, 'm.json')         # deleted by the failed check
        for data in (bytes(kwm[:43]), b'KWM1' + bytes(56)):
            self.write('m.kwm', data)
            self.expect(self.run_tool(*args, '--name', 'm'), 2, 'm.kwm: not a module file of format 2')
        self.expect(self.check(image()), 0)
        self.expect(self.run_tool('kwsize.py', 'suggest', self.path('size.json')), 0, 'app load=128 ram=1088')
        self.expect(self.run_tool('kwsize.py', 'report', '--md', self.path('size.json')), 0, r'\| b \(placeholder\) \| cortex-m3 \| app ')
        self.expect(self.check(image(data=0, bss=12), 'kind:firmware load=1000 data=0\n'), 0)          # a limit of 0 bytes
        self.expect(self.run_tool('kwsize.py', 'report', self.path('size.json')), 0, r'108 / 114688 1056 / 65472 load 11 %')


if __name__ == '__main__':
    unittest.main()
