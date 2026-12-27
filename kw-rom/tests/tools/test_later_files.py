#!/usr/bin/env python3
"""kw-rom: a file that a derived SoC or board gets after its first build takes effect in the next build.

usage: test_later_files.py

Until then the file of the base was used, and only the order of the include path says that the new one wins: neither make nor
the compiler can see that. This test adds and removes such files between two builds of one directory, in a copy of the
project, and compares the last ROM with that of a new directory. Ends with 77 (skipped) when the cross compiler is missing."""
import hashlib
import os
import shutil
import sys
import tempfile
import time
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import runner           # noqa: E402

FILES = {
    'soc/later/soc.cmake': 'set(KW_SOC_BASE kwref_arm)\n',
    'soc/later/soc.dtsi': '#include <kwref_arm/soc.dtsi>\n/ { kw,rom-version = <9>; };\n',
    'boards/later/board.cmake': 'set(KW_BOARD_BASE ref_m0)\nset(KW_SOC later)\n'}
# each changes the ROM: the order of the media, a hook, the start code, a hook of the board
# 매체 순서, 훅, 시동 코드, 보드의 훅은 각각 ROM을 바꾼다
LATER = (
    ('boards/later/board.dts', '#include <ref_m0/board.dts>\n/ { chosen { kw,boot-media = <3 1>; }; };\n'),
    ('soc/later/kw_soc.h', '#ifndef KW_SOC_LATER_H\n#define KW_SOC_LATER_H\n#include <kwref_arm/kw_soc.h>\n'
                           '#define soc_reset_reason() 5u\n#endif\n'),
    ('soc/later/kw_soc_asm.inc', '#include <kwref_arm/kw_soc_asm.inc>\n    .purgem soc_ram_guard_asm\n'
                                 '    .macro soc_ram_guard_asm\n    nop\n    .endm\n'),
    ('boards/later/kw_board.h', '#ifndef KW_BOARD_LATER_H\n#define KW_BOARD_LATER_H\n#include <ref_m0/kw_board.h>\n'
                                '#define board_id() 7u\n#endif\n'))


class LaterFiles(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix='later-')
        self.addCleanup(folder.cleanup)
        self.root = os.path.join(os.path.realpath(folder.name), 'kw-rom')
        runner.copy_project(ROOT, self.root)
        for path, text in FILES.items():
            self.write(path, text)

    def write(self, path, text):
        path = os.path.join(self.root, path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)

    def configure(self, name):
        runner.run(['cmake', '-S', '.', '-B', 'build/' + name, '-G', 'Unix Makefiles', '-DKW_BOARD=later',
                    '-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake'], self.root)

    def rom(self, name):
        """SHA-256 of the ROM after a build of that directory"""
        runner.run(['cmake', '--build', 'build/' + name, '--target', 'rom_bin', '-j', '1'], self.root)
        with open(os.path.join(self.root, 'build', name, 'rom.bin'), 'rb') as f:
            return hashlib.sha256(f.read()).hexdigest()

    def test_added_and_removed(self):
        self.configure('first')
        roms = [self.rom('first')]
        for path, text in LATER:
            time.sleep(1.1)                             # make compares whole seconds on some systems
                                                        # 일부 시스템에서 make는 초 단위 정수만 비교한다
            self.write(path, text)
            roms.append(self.rom('first'))
            self.assertNotIn(roms[-1], roms[:-1], 'the build did not see ' + path)
        self.configure('second')
        self.assertEqual(self.rom('second'), roms[-1])
        for path, _ in LATER[::-1]:                     # and back again, step by step
                                                        # 다시 한 단계씩 되돌린다
            time.sleep(1.1)
            os.remove(os.path.join(self.root, path))
            roms.pop()
            self.assertEqual(self.rom('first'), roms[-1], 'the build did not see that %s is gone' % path)


if __name__ == '__main__':
    if not shutil.which('arm-none-eabi-gcc'):
        print('skipped: no arm-none-eabi-gcc')
        sys.exit(77)
    runner.stop_on_sigterm()
    unittest.main(verbosity=0)
