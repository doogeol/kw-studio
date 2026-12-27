#!/usr/bin/env python3
"""Command line of kwdtgen.py: exit status, what is written and what is not, messages without a traceback."""
import glob
import json
import os
import shutil
import unittest

from tooltest import ROOT, ToolTest

BINDINGS = os.path.join(ROOT, 'dts', 'bindings')
BOARD = '''/dts-v1/;
/include/ "clock.dtsi"
/ { #address-cells = <1>; #size-cells = <1>; kw,placeholder;
  bus { compatible = "simple-bus"; #address-cells = <1>; #size-cells = <1>; ranges;
    w: watchdog@40008000 { compatible = "kw,placeholder-wdt"; reg = <0x40008000 0x1000>; clocks = <&osc>; }; }; };
'''
CLOCK = '/ { osc: clock { compatible = "fixed-clock"; #clock-cells = <0>; clock-frequency = <32768>; }; };\n'
FILES = ['devicetree_facts.h', 'devicetree_generated.c', 'devicetree_generated.cmake', 'devicetree_generated.h',
         'devicetree_generated.json', 'devicetree_report.txt']


class CommandLine(ToolTest):
    def setUp(self):
        super().setUp()
        self.write('inc/clock.dtsi', CLOCK)
        self.board = self.write('b.dts', BOARD)

    def tool(self, *args):
        return self.run_tool('kwdtgen.py', *args)

    def make(self, *args, out='out'):
        return self.tool('board', self.board, '-I', self.path('inc'), '-b', BINDINGS, '--source-dir', ROOT, '-o', self.path(out), *args)

    def test_board(self):
        self.expect(self.make(), 0)
        self.assertEqual(files_of(self.path('out')), FILES)
        stamps = {f: os.stat(self.path('out/' + f)).st_mtime_ns for f in FILES}
        self.expect(self.make(), 0)
        self.assertEqual({f: os.stat(self.path('out/' + f)).st_mtime_ns for f in FILES}, stamps, 'a file was written again')
        self.expect(self.make('--image', 'other', '--name', 'boards/x/board.dts', '--modules', 'xwdt'), 0)
        with open(self.path('out/devicetree_generated.json'), encoding='utf-8') as f:
            found = json.load(f)
        self.assertEqual((found['image'], found['source'], found['devices'][0]['loadable']), ('other', 'boards/x/board.dts', True))

    def test_no_board_file(self):
        self.expect(self.tool('board', '-b', BINDINGS, '-o', self.path('out')), 0)
        self.assertEqual(files_of(self.path('out')), FILES)

    def test_files_of_one_image(self):
        """kw/dtcfg/<driver>.h of an image, for a binding with a table: written and removed by `board` alone."""
        shutil.copytree(BINDINGS, self.path('b'), ignore=lambda d, names: [n for n in names if n.endswith('.json') and n != 'classes.json'])
        os.makedirs(self.path('b/none'), exist_ok=True)
        table = self.write('b/none/tab.json', '{"compatible": "a,tab", "driver": "tab", "fields": [{"name": "rows", "type": "children",'
                                              ' "fields": [{"name": "n", "type": "u8", "prop": "a,n"}]}]}')
        board = ('board', '-b', self.path('b'), '-o', self.path('out'))
        self.expect(self.tool('bindings', '-b', self.path('b'), '-o', self.path('out')), 0)     # into the same directory
            # 같은 디렉터리에 둔다.
        plain = open_all(self.path('out/kw/dtcfg'))
        self.assertNotIn(b'#define TAB_ROWS_MAX', plain['tab.h'])
        self.expect(self.tool(*board, '--image', 'x'), 0)
        self.assertIn(b"(image 'x')", open_all(self.path('out/kw/dtcfg'))['tab.h'])
        self.assertIn(b'#define TAB_ROWS_MAX 1u', open_all(self.path('out/kw/dtcfg'))['tab.h'])
        with open(table, 'w', encoding='utf-8') as f:
            f.write('{"compatible": "a,tab", "driver": "tab"}')
        self.expect(self.tool(*board), 0)
        self.assertEqual(os.listdir(self.path('out/kw/dtcfg')), [])         # it would hide the common file, which has changed
            # 바뀐 공통 파일을 가리게 된다.
        self.expect(self.tool('bindings', '-b', self.path('b'), '-o', self.path('out')), 0)
        self.expect(self.tool(*board), 0)
        self.assertEqual(os.listdir(self.path('out/kw/dtcfg')), ['tab.h'])  # the common file is left alone
            # 공통 파일은 그대로 둔다.

    def test_list_of_the_files_that_were_read(self):
        """--files: for the build system, which would not notice a change of a file that /include/ reads."""
        self.write('inc/deep.dtsi', '/ { };\n')
        self.write('inc/clock.dtsi', '/include/ "deep.dtsi"\n/include/ "deep.dtsi"\n' + CLOCK)
        self.expect(self.make('--files', self.path('list')), 0)
        with open(self.path('list'), encoding='utf-8') as f:
            self.assertEqual(f.read().split('\n'), [os.path.abspath(self.path(n)) for n in ('b.dts', 'inc/clock.dtsi', 'inc/deep.dtsi')] + [''])

    def test_an_error_writes_nothing(self):
        overlay = self.write('o.dts', '\n&w { timeout-secs = <1>; };\n')
        r = self.make()
        self.expect(r, 0)
        before = open_all(self.path('out'))
        for out in ('out', 'new'):
            r = self.tool('board', self.board, overlay, '-I', self.path('inc'), '-b', BINDINGS, '-o', self.path(out))
            self.expect(r, 1, r"^\S+/o\.dts:2: error: property 'timeout-secs' of .* \(did you mean 'timeout-sec'\?\)")
            self.assertEqual(r.stderr.count('\n'), 1)
        self.assertEqual(open_all(self.path('out')), before)
        self.assertFalse(os.path.exists(self.path('new')))

    def test_check(self):
        listing = sorted(os.listdir(self.dir.name))
        r = self.tool('check', self.board, '-I', self.path('inc'), '-b', BINDINGS)
        self.expect(r, 0)
        self.assertEqual(r.stdout + r.stderr, '')
        self.expect(self.tool('check', self.board, '-b', BINDINGS), 1, r'b\.dts:2: error: /include/ "clock\.dtsi": file not found')
        self.assertEqual(sorted(os.listdir(self.dir.name)), listing)

    def test_bindings(self):
        self.expect(self.tool('bindings', '-b', BINDINGS, '--source-dir', ROOT, '-o', self.path('include')), 0)
        with open(self.path('include/kw/class.h'), encoding='utf-8') as f:
            self.assertRegex(f.read(), r'#define KW_CLASS_WATCHDOG +11u\n')
        with open(self.path('include/kw/dtcfg/xwdt.h'), encoding='utf-8') as f:
            self.assertIn('extern const struct kw_driver kw_drv_xwdt;', f.read())
        self.assertFalse(os.path.exists(self.path('include/kw/dtcfg/kw_ipi.h')))         # hardware without a driver
            # 드라이버가 없는 하드웨어

    def test_lint(self):
        self.expect(self.tool('lint', '-b', BINDINGS, '--source-dir', ROOT), 0)
        bad = self.write('bad.c', 'static volatile int x;\n')
        self.expect(self.tool('lint', '-b', BINDINGS, '--source-dir', ROOT, bad), 1, r'bad\.c:1: reg-only: volatile')

    def test_wrong_commands(self):
        for args in ((), ('bord',), ('board', '-o', self.path('x')), ('board', '-b', BINDINGS), ('check', '-b', BINDINGS),
                     ('board', '-b', BINDINGS, '-o', self.path('x'), '--model', 'none'), ('bindings', '-b', BINDINGS)):
            self.expect(self.tool(*args), 2, 'usage')
        self.assertFalse(os.path.exists(self.path('x')))
        self.expect(self.tool('board', '-b', self.path('none'), '-o', self.path('x')), 1, r'binding directory \S+/none does not exist')


def files_of(folder):
    """The files in it without kw/dtcfg/: one for each driver that has a table, may have a DMA controller or is that of one."""
    names = sorted(open_all(folder))
    own = [n for n in names if n.startswith('kw/dtcfg/')]
    want = set()
    for path in glob.glob(os.path.join(BINDINGS, '*', '*.json')):
        with open(path, encoding='utf-8') as f:
            b = json.load(f)
            if b.get('class') == 'dma' or any(m['type'] == 'children' or m['type'] == 'dev' and m.get('phandles') == 'dmas' and m.get('optional')
                                              for m in b.get('fields', [])):
                want.add('kw/dtcfg/%s.h' % os.path.basename(path)[:-5])
    if set(own) != want:
        raise AssertionError('files of the image %s, bindings with a table or an optional DMA controller, or of class dma %s' % (own, sorted(want)))
    return [n for n in names if n not in own]


def open_all(folder):
    out = {}
    for top, _, names in os.walk(folder):
        for name in names:
            with open(os.path.join(top, name), 'rb') as f:
                out[os.path.relpath(os.path.join(top, name), folder)] = f.read()
    return out


if __name__ == '__main__':
    unittest.main()
