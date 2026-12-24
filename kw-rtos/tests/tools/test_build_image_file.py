#!/usr/bin/env python3
"""The image file <image>.img of the build (kw_boot_image() in cmake/kw_image.cmake): what is in it, when it is not made,
where the identity comes from. Works on copies of the tree, as test_build_system.py, whose steps it uses. Needs cmake and
arm-none-eabi-gcc; without them the exit status is 77 (skipped)."""
import os
import shutil
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem

import kwimg

SOC, BOARD = 'soc/emu_m0/soc.cmake', 'boards/emu_m0/board.cmake'
CHIP_LINE, BOARD_LINE = 'set(KW_BOARD_BOOT_CHIP_ID 0x4B01)\n', 'set(KW_BOARD_BOOT_BOARD_ID 0x0001)\n'
FACTS = {'chip': 0x4B01, 'board': 1, 'accept': {1}, 'code_ram': (0x10000000, 0x20000), 'loader_size': 0x4000}


class ImageFile(BuildSystem):
    boards = ('emu_m0',)

    def file(self, suffix):
        """Contents of a result of the image layout, or None."""
        path = self.at('emu_m0/images/layout/layout' + suffix)
        if not os.path.exists(path):
            return None
        with open(path, 'rb') as f:
            return f.read()

    def make(self, *args):
        self.expect(self.configure('emu_m0', *args), 0)
        self.expect(self.build(self.at('emu_m0'), 'layout'), 0)
        return self.file('.img')

    def test_contents(self):
        image, load = self.make(), self.file('.bin')
        h = kwimg.Header(image)
        self.assertEqual(image[4096:], load.ljust(kwimg.padded(len(load)), b'\0'))
        self.assertEqual((h.payload_size, h.load_addr, h.entry, h.version, h.cpu), (len(load), 0x10000000, 0x10000000, 1, 1))
        self.assertEqual((h.min_bl1, h.min_rom, h.rollback, h.stamp, h.sig_size), (0, 0, 0, 0, 0))
        self.assertEqual(kwimg.slot_state(image), 'NEW')
        for loader in ({'rom': 1}, {'bl1': 1, 'rom': 1}):
            verdict = kwimg.verify(image, **FACTS, **loader)
            self.assertEqual((verdict.code, verdict.extra, verdict.unchecked), (0, 0, []))

        with self.subTest('options reach the header and nothing else'), \
                self.edit(BOARD, append='set(KW_BOARD_BOOT_ALSO 0x4B02:0x0002 0x4B73:0)\n'):
            h = kwimg.Header(self.make('-Dlayout_KW_CFG_BOOT_VERSION=4294967295', '-DKW_CFG_BOOT_MIN_BL1=3', '-DKW_CFG_BOOT_MIN_ROM=2',
                                       '-DKW_CFG_BOOT_ROLLBACK_LEVEL=5'))
            self.assertEqual((h.version, h.min_bl1, h.min_rom, h.rollback), (4294967295, 3, 2, 5))
            self.assertEqual(h.ids[:4], [(0x4B01, 1), (0x4B02, 2), (0x4B73, 0), (0, 0)])
            self.assertEqual(self.file('.bin'), load)

        with self.subTest('version 0: no image file, and none of an earlier build'):
            self.assertIsNone(self.make('-DKW_CFG_BOOT_VERSION=0'))
            self.assertEqual(self.file('.bin'), load)

    def test_image_that_is_refused(self):
        self.assertIsNotNone(self.make())
        with self.edit('boards/emu_m0/budgets.conf', 'layout load=400\n'):         # by a gate
            self.expect(self.build(self.at('emu_m0'), 'layout'), 1, r'budget 400')
            self.assertIsNone(self.file('.img'))
        self.expect(self.build(self.at('emu_m0'), 'layout'), 0)
        with self.edit(SOC, swap=[('0x4B01', '0xFFFF')]):                           # by kwimg.py
            self.expect(self.build(self.at('emu_m0'), 'layout'), 1, r'0xFFFF:0x0001: a chip id is 1\.\.0xfffe')
        self.assertIsNotNone(self.make())

    def test_identity_that_is_missing(self):
        for name, line, pattern in (
                (SOC, CHIP_LINE, r'KW_CFG_BOOT_VERSION asks for an image file, but no file of SoC emu_m0 and board emu_m0 sets KW_BOARD_BOOT_CHIP_ID'),
                (BOARD, BOARD_LINE, r'sets KW_BOARD_BOOT_BOARD_ID')):
            with self.edit(name, swap=[(line, '')]):
                self.refuse(pattern, 'emu_m0')
                self.expect(self.configure('emu_m0', '-DKW_CFG_BOOT_VERSION=0'), 0)
        with self.edit(SOC, swap=[('BOOT_CHIP_ID', 'BOOT_CHIPID')]):
            self.refuse(r'soc\.cmake sets no variable KW_BOARD_BOOT_CHIPID \(did you mean KW_BOARD_BOOT_CHIP_ID\?\)', 'emu_m0')

    def test_identity_of_a_derivative(self):
        """Its own numbers win; a number that comes from the base is reported with the file of the base."""
        r = self.cmake(self.new_tree(), '-DKW_BOARD=emu_m0_s')
        self.expect(r, 0, r'chip 0x4B02 \(soc/emu_m0_s/soc\.cmake\), board 0x0002 \(boards/emu_m0_s/board\.cmake\)')
        r = self.cmake(self.new_tree(), '-DKW_BOARD=ref_m3_r2')
        self.expect(r, 0, r'chip 0x4B70 \(soc/kwref_arm/soc\.cmake\), board 0x0012 \(boards/ref_m3_r2/board\.cmake\)')


for _generator in base.GENERATORS:
    _name = 'ImageFile' + ('Ninja' if _generator == base.NINJA else 'Make')
    globals()[_name] = type(_name, (ImageFile, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
