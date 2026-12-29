import json
import os
import random
import re
import struct
import unittest

from elfbuild import build
from tooltest import ToolTest
import kwsize

FACTS = '''#define KW_DT_CODE_RAM_BASE 0x10000000
#define KW_DT_CODE_RAM_SIZE 0x20000
#define KW_DT_DATA_RAM_BASE 0x20000000
#define KW_DT_DATA_RAM_SIZE 0x10000
#define KW_DT_LOADER_RAM_SIZE 0x4000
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
    def check(self, elf, budgets='image:* load=1000 ram=2000\n', facts=FACTS, more=()):
        self.write('f.h', facts)
        self.write('b.conf', budgets)
        self.write('x.elf', elf)
        return self.run_tool('kwsize.py', 'check', self.path('x.elf'), '--image', 'app', '--board', 'b', '--cpu', 'cortex-m3',
                             '--facts', self.path('f.h'), '--budgets', self.path('b.conf'), '-o', self.path('size.json'), *more)

    def test_categories(self):
        self.expect(self.check(image()), 0, 'PLACEHOLDER hardware.*load 112 of 114688, ram 1056 of 65472')
        with open(self.path('size.json')) as f:
            r = json.load(f)
        self.assertEqual(r['sizes'], {'code': 100, 'rodata': 8, 'data': 4, 'bss': 8, 'stacks': 1024, 'noinit': 16, 'shared': 4,
                                      'boot_share': 64, 'load': 112, 'ram': 1056})

    def test_place_of_the_load_image(self):
        """Code RAM below the area of the loader, to the last byte; the load image has 112 bytes."""
        for text, status in ((0x10000000, 0), (0x1001C000 - 112, 0), (0x1001C000 - 108, 1), (0x1001C000, 1), (0x0FFFFFFC, 1), (0, 1), (0x20000000, 1)):
            with self.subTest(hex(text)):
                self.expect(self.check(image(text=text)), status, *(['not inside code RAM below the area of the loader'] if status else []))

    def test_headroom_uses_board_limits_and_baseline(self):
        self.expect(self.check(image()), 0, 'load budget 1000.*888 B left')
        report = self.path('size.json')
        table = self.path('old.md')
        self.expect(self.run_tool('kwsize.py', 'report', '--md', '-o', table, report), 0)
        with open(table) as f:
            text = f.read()
        self.write('old.md', text.replace('112 /', '92 /'))
        self.expect(self.run_tool('kwsize.py', 'headroom', table, report), 0,
                    r'b app load 112 \+20 1000 888 .*b app ram 1056 \+0 2000 944')
        self.expect(self.check(image(), 'image:* load=112 ram=1056\n'), 0, r'load budget 112.*0 B left')
        self.expect(self.check(image(), 'image:* load=111 ram=1056\n'), 1, r'1 bytes over')

    def test_budget_edges_and_no_stale_report(self):
        self.expect(self.check(image(), 'image:* load=112 ram=1056\n'), 0)
        self.expect(self.check(image(), 'image:* load=111\n'), 1, r'load is 112 bytes, budget 111 \(.*b.conf:1\): 1 bytes over')
        self.assertFalse(os.path.exists(self.path('size.json')))
        self.expect(self.check(image(), 'image:* load=1 stacks=1024\napp load=112\n'), 0)      # the name line wins per key
            # 키별로 이름을 지정한 줄이 우선한다.
        self.expect(self.check(image(), 'image:* load=1 stacks=1023\napp load=112\n'), 1, 'stacks is 1024')

    def test_budgets_of_a_derived_board(self):
        base = self.write('base.conf', 'image:* load=100 ram=200 code=300\napp load=110\n')
        for own, load in (('', 110), ('image:* load=50\n', 50), ('image:* load=50\napp load=60\n', 60), ('other load=1\n', 110)):
            r = self.run_tool('kwsize.py', 'limits', 'app', base, self.write('own.conf', own))
            self.expect(r, 0, rf'^code=300 .*base.conf:1 load={load} .* ram=200 .*base.conf:1$')
        self.expect(self.run_tool('kwsize.py', 'limits', 'app', self.write('own.conf', ''), self.path('own.conf')), 2, r'no line for app or image:\*')
        self.expect(self.run_tool('kwsize.py', 'limits', 'app'), 2, 'no budgets.conf: no line')

    def test_lines_that_name_nothing(self):
        """smp_demos load=100 would never be applied, and the line for all would hide it."""
        base = self.write('base.conf', 'image:* load=9\nmodule:* file=9\napp load=1 # an image\nmodule:hello file=1\nskipped ram=1\n')
        names = '--names=app,skipped,module:hello'
        self.expect(self.run_tool('kwsize.py', 'unused', names, base), 0)
        self.expect(self.run_tool('kwsize.py', 'unused', '--names=', self.write('b.conf', 'image:* load=1\n')), 0)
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
        for text, message in (('other load=1\n', r'no line for app or image:\*'), ('app load\n', 'expected KEY=BYTES'),
                              ('app speed=3\n', 'expected KEY=BYTES'), ('app load=1\napp load=2\n', 'set twice'), ('image:x load=1\n', 'expected NAME'), ('kind:x load=1\n', 'expected NAME'),
                              ('module:* load=1\n', 'KEY one of file, ram'), ('\napp load=010\n', r'b.conf:2: "load=010": expected'),
                              (b'image:* load=1\n\xff', 'b.conf: byte 15 is not UTF-8')):
            self.expect(self.check(image(), text), 2, message)

    def test_names_of_directories(self):
        """size.json is the same wherever the build ran; a message names the file as it is."""
        names = ('--path-names', self.path('') + 'x=extra1', self.dir.name + '=app', '/nowhere=no', self.dir.name + '=.')
        for more, where in (((), self.path('b.conf')), (names[:4], 'app/b.conf'), (names, 'b.conf')):
            self.expect(self.check(image(), more=more), 0)
            with open(self.path('size.json')) as f:
                self.assertEqual({x['where'] for x in json.load(f)['limits']}, {where + ':1'})
        self.expect(self.check(image(), 'image:* load=1\n', more=names), 1, r'budget 1 \(' + self.path('b.conf') + ':1')

    def test_crash_record(self):
        """Counted as data that no start clears; the map has no object file for it."""
        extra = [('.kw_crash', 8, A | W, 0x2000EF00, 0x2000EF00, 256), ('.note.gnu.build-id', 7, A, 0x10000070, 0x10000070, bytes(36))]
        self.expect(self.check(image(extra=extra), more=('--map', self.write('x.map', self.map()))), 0)
        with open(self.path('size.json')) as f:
            r = json.load(f)
        self.assertEqual((r['sizes']['noinit'], r['sizes']['rodata'], r['sizes']['load']), (272, 44, 148))
        self.assertIsInstance(r['objects'], list)
        self.expect(self.check(image(extra=[('.kw_crash', 8, A | W, 0x2000FF80, 0x2000FF80, 256)])), 1, 'section .kw_crash .* is not inside data RAM')

    def test_regions(self):
        self.expect(self.check(image(bss=70000), 'image:* load=1000\n'), 1, 'section .bss .* is not inside data RAM')
        self.expect(self.check(image(extra=[('.x', 8, A | W, 0x30000000, 0x30000000, 4)])), 1, 'section .x')
        self.expect(self.check(image(extra=[('.x', 8, A | W, 0x20000010, 0x20000010, 4)])), 1, 'behind the boot share block')
        shared = FACTS + '#define KW_DT_SHARED_RAM_BASE 0x30000000\n#define KW_DT_SHARED_RAM_SIZE 0x100\n'
        self.expect(self.check(image(extra=[('.x', 8, A | W, 0x30000000, 0x30000000, 4)]), facts=shared), 0)
        self.expect(self.check(image(), facts=FACTS.replace('CPUS 2', 'CPUS 4')), 1, 'not at 0x20000000 with 88')

    def test_bad_input(self):
        for elf in (b'', b'\x7fELF' + bytes(40), build([], elfclass=2), build([], data=2), image()[:200]):
            self.expect(self.check(elf), 2, 'kwsize: error')
        self.expect(self.check(image(), facts='#define KW_DT_NUM_CPUS 2\n'), 2, 'f.h: missing fact KW_DT_CODE_RAM_BASE')
        self.expect(self.check(image(), facts=FACTS + '#define KW_DT_SHARED_RAM_BASE 0x30000000\n'), 2, 'missing fact KW_DT_SHARED_RAM_SIZE')
        self.expect(self.check(image(), facts=FACTS.replace('CPUS 2', 'CPUS 08')), 2, 'f.h:6: KW_DT_NUM_CPUS: "08"')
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
                kwsize, 'check', self.path('x.elf'), '--image', 'app', '--board', 'b', '--cpu', 'x', '--facts',
                self.path('f.h'), '--budgets', self.path('b.conf'), '-o', self.path('size.json')), (0, 1, 2))

    def map(self):
        """A linker map of image() with two object files."""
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
        return text

    def test_object_table(self):
        text = self.map()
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

    def test_drivers(self):
        """Bytes per source of a driver: a column for each set of images, the largest image counts."""
        self.expect(self.check(image(), more=('--map', self.write('x.map', self.map()))), 0)
        with open(self.path('size.json')) as f:
            size = json.load(f)
        row = dict.fromkeys(kwsize.CATEGORIES, 0)
        for name, objects in (('one', {'uart.c.obj': (100, 20), 'main.c.obj': (900, 0)}), ('two', {'uart.c.obj': (130, 0), 'kw_emmc.c.obj': (7, 1)}),
                              ('three', {'uart.c.obj': (50, 0)})):
            size['objects'] = [{**row, 'object': o, 'code': code, 'rodata': rodata} for o, (code, rodata) in objects.items()]
            self.write(name + '.json', json.dumps(size))
        for path in ('drivers/serial/uart.c', 'drivers/serial/unused.c', 'subsys/emmc/kw_emmc.c', 'kernel/main.c'):
            self.write('tree/' + path, '')
        args = ('kwsize.py', 'drivers', '--root', self.path('tree'), '--column', 'a b', self.path('one.json'), self.path('two.json'),
                '--column', 'c', self.path('three.json'))
        r = self.run_tool(*args)
        self.expect(r, 0)
        self.assertEqual([line.split() for line in r.stdout.splitlines()],
                         [['class', 'source', 'a', 'b', 'c'], ['serial', 'uart.c', '130', '50'], ['subsys/emmc', 'kw_emmc.c', '8', '-']])
        self.expect(self.run_tool(*args, '--md', '-o', self.path('d.md')), 0)
        with open(self.path('d.md')) as f:
            self.assertIn('\n| serial | uart.c | 130 | 50 |\n', f.read())
        self.expect(self.run_tool(*args[:4], '--column', 'nothing'), 2, 'expected a size.json')
        self.write('tree/drivers/spi/uart.c', '')
        self.expect(self.run_tool(*args), 2, 'uart.c: .*has the same name')
        self.expect(self.run_tool('kwsize.py', 'drivers', '--root', self.path('nowhere'), '--column', 'a', self.path('one.json')), 2, 'no sources')
        size['objects'] = 'link-time optimisation'
        self.write('one.json', json.dumps({k: v for k, v in size.items() if k != 'objects'}))
        self.expect(self.run_tool('kwsize.py', 'drivers', '--root', self.path('tree'), '--column', 'a', self.path('one.json')), 2)

    def test_module_suggest_report(self):
        kwm = bytearray(60)
        kwm[0:4] = b'KW\x02\x03'
        kwm[4:6], kwm[8:10], kwm[16:18] = b'\x04\x00', b'\x02\x00', b'\x40\x00'       # 16 image, 8 bss, 256 stack
            # 이미지 16, bss 8, 스택 256
        self.write('m.kwm', bytes(kwm))
        self.write('b.conf', 'module:* file=60 ram=280\nmodule:big ram=100\n')
        args = ('kwsize.py', 'module', self.path('m.kwm'), '--board', 'b', '--budgets', self.path('b.conf'), '-o', self.path('m.json'))
        self.expect(self.run_tool(*args, '--name', 'm'), 0, r'file 60 ram 280 \(image 16, bss 8, stack 256\)')
        self.expect(self.run_tool('kwsize.py', 'suggest', self.path('m.json')), 0, 'module:m file=64 ram=320')
        self.expect(self.run_tool('kwsize.py', 'report', self.path('m.json')), 0, r'board module file image bss stack ram tightest limit b m 60 16 8 256 280 ram 100 %')
        self.write('t/images/x/modules/m.size.json', open(self.path('m.json')).read())                # where a build tree has it
            # 빌드 트리에 있는 위치
        self.write('sum.json', json.dumps({'boards': [{'board': 'b', 'state': 'PASS', 'detail': '', 'tree': self.path('t')}]}))
        self.expect(self.run_tool('kwsize.py', 'report', '--md', self.path('sum.json')), 0, r'## Loadable modules .* \| b \| m \| 60 \| 16 \| 8 \| 256 \| 280 \|')
        self.expect(self.run_tool(*args, '--name', 'big'), 1, 'ram is 280 bytes, budget 100')
        self.expect(self.run_tool('kwsize.py', 'report', self.path('m.json')), 2, 'm.json')         # deleted by the failed check
            # 검사 실패로 삭제됐다.
        for data in (bytes(kwm[:43]), b'KWM1' + bytes(56)):
            self.write('m.kwm', data)
            self.expect(self.run_tool(*args, '--name', 'm'), 2, 'm.kwm: not a module file of format 2')
        self.expect(self.check(image()), 0)
        self.expect(self.run_tool('kwsize.py', 'suggest', self.path('size.json')), 0, 'app load=128 ram=1088')
        self.expect(self.run_tool('kwsize.py', 'report', '--md', self.path('size.json')), 0, r'\| b \(placeholder\) \| cortex-m3 \| app ')
        r = self.run_tool('kwsize.py', 'report', '--skip', 'ap', self.path('size.json'))
        self.expect(r, 0, '1 images ap. are not listed')
        self.assertNotIn('cortex-m3', r.stdout)
        self.expect(self.run_tool('kwsize.py', 'report', '--skip', 'kern_', self.path('size.json')), 0, r'b \(placeholder\) +cortex-m3 +app ')
        self.expect(self.check(image(data=0, bss=12), 'image:* load=1000 data=0\n'), 0)          # a limit of 0 bytes
            # 0바이트 한도
        self.expect(self.run_tool('kwsize.py', 'report', self.path('size.json')), 0, r'108 / 114688 1056 / 65472 load 11 %')


    def test_document_against_the_builds(self):
        """compare: what check-all does with doc/SIZES.md."""
        def compare(status, text='', table='t.md'):
            self.expect(self.run_tool('kwsize.py', 'compare', self.path(table), self.path('m.json'), self.path('size.json')), status, text)
        kwm = bytearray(60)
        kwm[0:4], kwm[4:6], kwm[16:18] = b'KW\x02\x03', b'\x04\x00', b'\x40\x00'
        self.write('m.kwm', bytes(kwm))
        self.write('m.conf', 'module:* file=1000 ram=1000\n')
        self.expect(self.run_tool('kwsize.py', 'module', self.path('m.kwm'), '--board', 'b', '--budgets', self.path('m.conf'),
                                  '--name', 'm', '-o', self.path('m.json')), 0)
        self.expect(self.check(image()), 0)
        both = (self.path('m.json'), self.path('size.json'))
        self.expect(self.run_tool('kwsize.py', 'report', '--md', '-o', self.path('t.md'), *both), 0)
        compare(0)
        with open(self.path('t.md'), encoding='utf-8') as f:
            good = f.read()
        load, ram = re.search(r'\| (\d+) / 114688 \| (\d+) / 65472', good).groups()
        for old, new, status, text in (
                (f'| {load} / 114688', f'| {int(load) + 5} / 114688', 0, ''),                      # another compiler
                    # 다른 컴파일러
                (f'| {load} / 114688', '| 1 / 114688', 1, rf'b app: load is {load}, the table says 1 kwsize'),
                (f'| {ram} / 65472', f'| {2 * int(ram)} / 65472', 1, f'b app: ram is {ram}, the table says {2 * int(ram)}'),
                ('| b (placeholder) | m | 60 |', '| b (placeholder) | m | 200 |', 1, 'b m: file is 60, the table says 200'),
                ('| app | ', '| app | 9', 1, 'b app: code is'),
                ('| b (placeholder) | m |', '| b (placeholder) | n |', 1, 'b m: is not in the table .* b n: is in the table and was not built .* build the target doc-sizes'),
                ('| b (placeholder) | m |', '| other | m |', 1, 'b m: is not in the table'),
                ('| b (placeholder) | m | 60 |', '| b (placeholder) | m | sixty |', 2, 'not a table of kwsize.py report --md')):
            with self.subTest(new):
                self.assertIn(old, good)
                self.write('u.md', good.replace(old, new))
                compare(status, text, 'u.md')
        self.expect(self.run_tool('kwsize.py', 'report', '--md', '--skip', 'ap', '-o', self.path('s.md'), *both), 0)
        compare(0, table='s.md')                                                                    # images left out on purpose
            # 의도적으로 제외한 이미지
        self.write('u.md', good + '| c | x | many | bytes |\n')
        self.expect(self.run_tool('kwsize.py', 'compare', self.path('u.md'), *both), 2, 'not a table')


class Exports(ToolTest):
    """An image with a table of three exports: two functions, one of them under a second name, and one that others use, too."""
    CODE = 0x10000000

    def setUp(self):
        super().setUp()
        self.exports = [dict(name=n, target=t, group=g, owner=o, key=f'0x{k:08x}', v=v, kind='func', nodecl=False, file='a.c', line=1)
                        for n, t, g, o, k, v in (('f', 'f', 'kernel', 'core', 5, 0), ('alias', 'f', 'fs', 'px', 9, 2), ('g', 'g', 'kernel', 'core', 7, 0),
                                                 ('h', 'h', 'fs', 'px', 11, 0))]
        self.write('x.json', json.dumps({'format': 1, 'cpu': 'cortex-m0', 'exports': self.exports,
                                         'groups': {g: {'all': True, 'headers': []} for g in ('kernel', 'fs')}}))

    def elf(self, name, keys, functions, code=200, table=True):
        entries = b''.join(struct.pack('<2I', key, self.CODE + 1) for key in keys) or bytes(8)
        body = bytes(code) + entries + struct.pack('<I', len(keys))
        symbols = [(n, self.CODE + at + 1, size, 0x12, '.text') for n, at, size in functions]
        if table:
            symbols += [('kw_export_table', self.CODE + code, len(entries), 0x11, '.text'),
                        ('kw_export_count', self.CODE + code + len(entries), 4, 0x11, '.text')]
        return self.write(name, build([('.text', 1, A | X, self.CODE, self.CODE, body)], symbols))

    def report(self, *args):
        return self.run_tool('kwsize.py', 'exports', self.path('x.elf'), '--exports', self.path('x.json'), *args)

    def test_report(self):
        self.elf('x.elf', [5, 7, 9], [('f', 0, 40), ('g', 40, 30), ('helper', 80, 24), ('main', 120, 10)])
        self.elf('bare.elf', [], [('g', 40, 30), ('main', 120, 10)], code=136)
        r = self.report('--without', self.path('bare.elf'))
        self.expect(r, 0, r'^Exports of x \(cortex-m0\): 3 of the 4 that the image has group owner names table functions only for modules '
                          r'kernel core 2 16 70 40 fs px 1 8 0 0 all 3 24 70 40 What only these functions call: 24 bytes more\. '
                          r'The load image is 80 bytes larger than with an empty table\. kernel: f 40, g 30 fs: alias 40 \(= f\) v=2 $'.rstrip(' $') + '$')
        self.expect(self.report('--md', '-o', self.path('e.md'), '--without', self.path('bare.elf')), 0)
        with open(self.path('e.md')) as f:
            text = f.read()
        self.assertIn('| kernel | core | 2 | 16 | 70 | 40 |', text)
        self.assertIn('- **fs**: `alias` 40 (= f) v=2', text)
        self.expect(self.report(), 0, r'kernel core 2 16 70 - fs px 1 8 0 - ')

        # --compare: what check-all does with doc/generated/exports.md. Sizes may be a little off, names and groups not.
        # --compare는 check-all이 doc/generated/exports.md에 대해 실행하는 검사다. 크기는 조금 달라도 되지만 이름과 그룹은 같아야
        # 한다.
        def compare(old, new):
            self.assertIn(old, text)
            return self.report('--md', '--without', self.path('bare.elf'), '--compare', self.write('old.md', text.replace(old, new)))
        self.expect(compare('| 70 |', '| 70 |'), 0)
        self.expect(compare('`f` 40', '`f` 90'), 0)
        self.expect(compare('`f` 40', '`f` 400'), 1, r"old\.md is out of date: it says '.*`f` 400,.*', this image '.*`f` 40,.*': build the target doc-sizes")
        self.expect(compare('`g` 30', '`gg` 30'), 1, 'is out of date')
        self.expect(compare('(= f) v=2', '(= f) v=3'), 1, 'is out of date')
        self.expect(compare(', `g` 30', ''), 1, 'is out of date')

    def test_what_is_no_image_with_exports(self):
        self.elf('x.elf', [5], [('f', 0, 40)], table=False)
        self.expect(self.report(), 2, r'x\.elf: no export table: link an image with EXPORTS whose module loader refers to it')
        self.elf('x.elf', [5, 6], [('f', 0, 40)])
        self.expect(self.report(), 2, r'key 0x00000006 of the table is not in .*x\.json')
        for text in ('{}', '[]', '3', '{"exports": [1], "groups": {}, "cpu": "x"}', '{', '{"exports": [], "groups": 3, "cpu": 1}'):
            self.write('x.json', text)
            self.expect(self.report(), 2, r'x\.json: not a')
        self.elf('x.elf', [], [('main', 0, 4)])
        self.write('x.json', '{"exports": [], "groups": {}, "cpu": "cortex-m0"}')
        self.expect(self.report(), 0, 'Exports of x .cortex-m0.: 0 of the 0')


if __name__ == '__main__':
    unittest.main()
