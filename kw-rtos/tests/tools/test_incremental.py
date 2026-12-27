#!/usr/bin/env python3
"""What a second build does: counted objects and links, never seconds, because a busy computer would fail at random. The cases of
test_build_system.py (class Rebuilt) change facts and options; these change sources, comments and the files of a base board.
Works on a copy of the tree, as that test, whose steps it uses. Needs cmake and arm-none-eabi-gcc; without them the exit
status is 77 (skipped)."""
import json
import os
import shutil
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem, run


class Incremental(BuildSystem):
    BOARD = 'emu_m0_s'                      # derived from emu_m0
                                            # emu_m0에서 파생했다.

    def sources(self, *endings):
        """How many objects a build of all compiles from the sources with these endings, over all sets. no_exports.c belongs
        to the target export-report only."""
        files = [e['file'] for e in json.loads(self.read('t/compile_commands.json'))]
        return sum(name.endswith(endings) and not name.endswith('/no_exports.c') for name in files)

    def images(self, ending, beside='sources.txt'):
        """How many images hold a source with this ending. beside='exports.json': those of them that export functions; their
        table is made and compiled again after a change of any source, because the lines of the exports stand in the sources."""
        folder = self.at('t/images')
        return sum(ending in self.read(folder, name, 'sources.txt') for name in os.listdir(folder)
                   if os.path.exists(os.path.join(folder, name, 'sources.txt')) and os.path.exists(os.path.join(folder, name, beside)))

    def again(self, name, objects, links, configured=False):
        with self.subTest(name):
            r = self.build(self.at('t'))
            self.expect(r, 0)
            found = r.count('Building C object') + r.count('Building ASM object')
            self.assertEqual((found, r.count('Linking C'), 'kw-rtos: board' in r.text), (objects, links, configured))

    def change(self, name, a, b):
        text = self.read('src', name)
        self.assertIn(a, text, f'{name} no longer contains "{a}": adapt this test')
        self.put(os.path.join(self.src, name), text.replace(a, b, 1))

    def test_counts(self):
        self.expect(self.cmake(self.at('t'), f'-DKW_BOARD={self.BOARD}'), 0)
        everything = self.sources('.c', '.S')
        self.assertGreater(everything, 100)
        images = self.images('/kernel/kw_sync.c')
        self.again('first build', everything, images)
        self.again('nothing changed', 0, 0)
        self.tick()
        os.utime(os.path.join(self.src, 'kernel/kw_sync.c'))
        self.again('one source of the kernel', self.sources('/kernel/kw_sync.c') + self.images('/kernel/kw_sync.c', 'exports.json'), images)
        self.tick()
        os.utime(os.path.join(self.src, 'subsys/fw/kw_fw.c'))
        some = self.images('/subsys/fw/kw_fw.c')
        self.assertTrue(0 < some < images)
        self.assertGreater(self.sources('/subsys/fw/kw_fw.c'), some)    # also in the sets that are never linked
            # 링크하지 않는 구성에도 포함한다.
        self.again('a component that some images have', self.sources('/subsys/fw/kw_fw.c') + self.images('/subsys/fw/kw_fw.c', 'exports.json'), some)
        # The forced header of every source includes the option table: any other text of it is another configuration.
        # 각 소스에 강제로 포함하는 헤더가 옵션 테이블을 포함한다. 테이블의 텍스트가 다르면 다른 구성이다.
        self.change('include/kw/kw_config.h', '/* kw-rtos configuration:', '/* kw-rtos configuration (another comment):')
        self.again('a comment in the option table', everything, images, configured=True)
        self.change('boards/emu_m0/board.cmake', '    KW_CFG_NUM_CORES=2)', '    KW_CFG_NUM_CORES=2 KW_CFG_TIME_SLICE_TICKS=7)')
        r = self.build(self.at('t'))
        self.expect(r, 0, r'kw-rtos: board emu_m0 <- emu_m0_s')
        self.assertIn('KW_CFG_TIME_SLICE_TICKS 7 /* board emu_m0 in boards/emu_m0/board.cmake */', self.read('t/images/layout/kw_autoconf.h'))
        self.again('after the change of the base board', 0, 0)

    def test_identity(self):
        """With KW_CFG_IMAGE_INFO every build looks for the commit; the same commit compiles nothing."""
        self.expect(self.cmake(self.at('i'), f'-DKW_BOARD={self.BOARD}', '-Dlayout_KW_CFG_IMAGE_INFO=1'), 0)
        self.expect(self.build(self.at('i'), 'layout'), 0, 'Commit of the sources')
        r = self.build(self.at('i'), 'layout')
        self.expect(r, 0, 'Commit of the sources')
        self.assertEqual((r.count('Building'), r.count('Linking C'), r.count('Size of')), (0, 0, 0))

    def test_list_of_compile_commands(self):
        for board in ('sim', 'ref_m3_r2'):
            self.expect(self.cmake(self.at(board), f'-DKW_BOARD={board}'), 0)
            self.assertGreater(len(json.loads(self.read(board, 'compile_commands.json'))), 50)


for _generator in base.GENERATORS:
    _name = 'Incremental' + ('Ninja' if _generator == base.NINJA else 'Make')
    globals()[_name] = type(_name, (Incremental, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
