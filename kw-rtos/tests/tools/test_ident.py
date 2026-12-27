#!/usr/bin/env python3
"""scripts/kwcli/ident.py and "kw version": identities in files and from a device, and what the build writes into real images
(subsys/diag/kw_ident.c) for a Cortex-M3 and a Cortex-M0."""
import argparse
import contextlib
import io
import os
import re
import shutil
import struct
import unittest

import test_build_system as base
import tooltest
from devmodel import DeviceModel
from kwcli import ident, mline, run
from test_build_system import BuildSystem

import kwelf
import kwimg

ID = bytes(range(0x81, 0x95))
NOTE = struct.pack('<III4s', 4, 20, 3, b'GNU')      # spelled a second time on purpose: a tool of others reads it, too
                                                    # 다른 쪽 도구도 읽으므로 일부러 한 번 더 적었다.


def block(magic=0x4949574B, size=28, flags=0):
    return struct.pack('<IBBHIIIHHI', magic, size, 3, flags, 0x010203, 9, 0x1234ABCD, 0x4B70, 0x11, 1000)


def context():
    return run.Context(tooltest.ROOT, quiet=True)


def kw_version(*files):
    """(status, output, messages) of the command."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        status = ident.version(context(), argparse.Namespace(file=list(files)))
    return status, out.getvalue(), err.getvalue()


class Files(tooltest.ToolTest):
    def test_raw(self):
        good = block() + NOTE + ID
        who = ident.in_bytes(b'\xff' * 8 + good + b'rest')
        self.assertEqual(who, ident.Identity(0x010203, 9, ID, 0x1234ABCD, 0, 0x4B70, 0x11, 3, 1000))
        # Something that looks like the beginning of a block does not hide the real one.
        # 블록 시작처럼 보이는 값이 실제 블록을 가리면 안 된다.
        self.assertEqual(ident.in_bytes(block() + b'\0' * 36 + b'KWII' + good), who)
        for wrong in (b'', b'\0' + good, good[:-1], block(size=32) + NOTE + ID, block(magic=1) + NOTE + ID, block() + ID,
                      block() + b'\0\0\0\0' + NOTE + ID, block() + NOTE.replace(b'GNU', b'Go\0') + ID):
            self.assertIsNone(ident.in_bytes(wrong), wrong)

    def test_errors(self):
        head = struct.pack('<I', kwimg.MAGIC)
        for name, data, text in (('text', b'KWII and more', 'holds no identity'), ('cut.img', head + b'\0' * 100, 'cut off'),
                                 ('elf', b'\x7fELF' + b'\0' * 100, 'not a 32-bit'), ('empty', b'', 'holds no identity')):
            status, out, err = kw_version(self.write(name, data))
            self.assertEqual((status, out), (1, ''), name)
            self.assertIn(text, err)
        good = self.write('good', block() + NOTE + ID)
        status, out, err = kw_version(self.path('nothing'), good)
        self.assertEqual(status, 2)
        self.assertIn('No such file', err)
        self.assertIn(ID.hex(), out)                            # one bad file does not hide the others
                                                                # 파일 하나에 문제가 있어도 다른 파일은 보여야 한다.

    def test_image_file(self):
        """The payload of an .img is searched, and only as far as its header says."""
        header = bytearray(kwimg.PAYLOAD_AT)
        struct.pack_into('<I', header, 0, kwimg.MAGIC)
        at = kwimg.HEADER.size
        size = next(i for i in range(0, at, 4) if kwimg.Header(bytes(header[:i]) + b'\x40\0\0\0' + bytes(header[i + 4:])).payload_size == 0x40)
        payload = block() + NOTE + ID
        for length, status in ((len(payload), 0), (len(payload) - 1, 1)):
            struct.pack_into('<I', header, size, length)
            self.assertEqual(kw_version(self.write('x.img', bytes(header) + payload))[0], status, length)

    def test_text(self):
        self.assertEqual(kw_version()[1], f'kw-rtos {ident.tree_version(tooltest.ROOT)}\n')
        self.assertRegex(ident.tree_version(tooltest.ROOT), r'^\d+\.\d+\.\d+(-\w+)?$')
        rows = {flags: dict(ident.describe(tooltest.ROOT, ident.in_bytes(block(flags=flags) + NOTE + ID))) for flags in (0, 1, 2, 4)}
        self.assertEqual([rows[0][k] for k in ('kw-rtos', 'image version', 'build id', 'commit', 'CPU', 'built for', 'tick')],
                         ['1.2.3', '9', ID.hex(), '1234abcd', 'cortex-m3', 'chip 0x4B70, board 0x0011', '1000 Hz'])
        self.assertEqual((rows[1]['commit'], rows[4]['commit']), ('1234abcd with changes', 'unknown'))
        self.assertEqual([f for f in rows if 'placeholder' in rows[f]], [2])

    def test_files_of_a_release(self):
        folder = os.path.dirname(self.write('rel/a/x.elf', b''))
        self.write('rel/b.elf', b'')
        self.write('rel/b.bin', b'')
        self.assertEqual(ident.candidates(['z'], [os.path.dirname(folder)]), ['z', self.path('rel/a/x.elf'), self.path('rel/b.elf')])
        with self.assertRaisesRegex(run.Stop, 'not a directory'):
            ident.candidates([], [self.path('rel/b.elf')])
        with self.assertRaisesRegex(run.Stop, 'not an ELF file'):
            ident.find_elf(ID, [self.path('rel/b.elf')])
        self.assertIsNone(ident.find_elf(b'', [self.path('rel/b.elf')]))    # nothing to look for: nothing fits
            # 맞는 것이 없어 찾을 대상도 없다.


class Devices(unittest.TestCase):
    def test_device(self):
        device = DeviceModel(build_id=ID)
        device.write(b'half a comm')
        who = ident.of_device(device)
        self.assertEqual((who.build_id, who.chip, who.board, who.cpu, who.tick_hz), (ID[:8], 0x4B01, 2, 1, 1000))

    def test_silent_device(self):
        device = DeviceModel()
        device.commands = {}
        with self.assertRaisesRegex(run.Stop, 'no answer to the command "version"') as e:
            ident.of_device(device)
        self.assertEqual(e.exception.status, 1)

    def test_endless_talk(self):
        """A device that logs all the time and never answers ends the wait, too."""
        class Talker(DeviceModel):
            def read(self, limit):
                self.clock += limit
                return b'$KL,1,3,"again"*0000\n'
        device = Talker()
        self.assertEqual(ident.ask(device, 'version', lambda line: True), [])
        self.assertLess(device.now(), 31)

    def test_line(self):
        for wrong in (mline.Line('S', ['up']), mline.Line('V', ['1'] * 8), mline.Line('V', ['1'] * 8 + ['x'])):
            with self.assertRaises(ValueError):
                ident.from_line(wrong)


SOURCE = '''#include <kw/ident.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
int main(void);
volatile uint32_t word;
int main(void)
{
    kw_kernel_init();
    word = kw_build_word();
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
'''
PARTS = 'kernel work arch arch_kernel arch_common soc boot libc libgcc crc mline diag'
# board -> chip id, board id, CPU, flag KW_IMAGE_F_PLACEHOLDER
# 보드별 칩 ID, 보드 ID, CPU, KW_IMAGE_F_PLACEHOLDER 플래그
BOARDS = {'ref_m3': (0x4B03, 0x11, 'cortex-m3', 2), 'emu_m0': (0x4B01, 1, 'cortex-m0', 0)}


class Images(BuildSystem):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        os.makedirs(cls.at('app'))
        for name, text in (('main.c', SOURCE), ('CMakeLists.txt', 'cmake_minimum_required(VERSION 3.21)\nfind_package(KwRtos REQUIRED)\n'
                           f'project(ident C ASM)\nkw_add_image(who COMPONENTS {PARTS} SOURCES main.c CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_BOOT_VERSION=7)\n')):
            with open(cls.at('app', name), 'w', encoding='utf-8') as f:
                f.write(text)

    def make(self, board, **env):
        self.expect(base.run(['cmake', '-S', self.at('app'), '-B', self.at(board), '-G', self.generator, f'-DKW_BOARD={board}',
                          f'-DKwRtos_DIR={self.src}/cmake'], env), 0)
        self.expect(base.run(['cmake', '--build', self.at(board), '-j', base.JOBS], env), 0)
        return [self.at(board, 'images', 'who', 'who' + end) for end in ('.elf', '.bin', '.img')]

    def test_images(self):
        version = [int(n) for n in re.match(r'(\d+)\.(\d+)\.(\d+)', ident.tree_version(self.src)).groups()]
        for board, (chip, number, cpu, invented) in BOARDS.items():
            with self.subTest(board=board):
                files = self.make(board, KW_SOURCE_ID='1234abcd99', KW_SOURCE_FLAGS='1')
                who = ident.of_file(files[0])
                elf = kwelf.Elf(files[0])
                note = next(s for s in elf.sections if s.name == '.note.gnu.build-id')
                self.assertEqual(who.build_id, elf.contents(note)[16:36])
                self.assertEqual(who._replace(build_id=b'', cpu=0), ident.Identity(
                    version[0] << 16 | version[1] << 8 | version[2], 7, b'', 0x1234ABCD, 1 | invented, chip, number, 0, 1000))
                self.assertEqual(ident.cpu_name(self.src, who.cpu), cpu)
                self.assertEqual([ident.of_file(f) for f in files[1:]], [who, who])
                self.assertEqual(ident.find_elf(who.build_id[:8], [files[0]])[0], files[0])
                self.assertIsNone(ident.find_elf(bytes(8), [files[0]]))
                status, out, _ = kw_version(*files)
                self.assertEqual((status, out.count(who.build_id.hex()), out.count('1234abcd with changes')), (0, 3, 3))
        # Another commit is another image; a tree without a repository says so.
        # 커밋이 다르면 이미지도 다르다. 저장소가 없는 트리는 그 사실을 표시한다.
        other = ident.of_file(self.make('ref_m3')[0])
        first = ident.of_file(self.make('ref_m3', KW_SOURCE_ID='1234abcd99', KW_SOURCE_FLAGS='1')[0])
        self.assertEqual((other.source_id, other.flags), (0, 6))
        self.assertNotEqual(other.build_id, first.build_id)


for _generator in base.GENERATORS[:1]:                  # the contents of an image do not depend on the generator
                                                        # 이미지 내용은 생성기에 따라 달라지지 않는다.
    if shutil.which('cmake') and shutil.which('arm-none-eabi-gcc'):
        globals()['ImagesMake'] = type('ImagesMake', (Images, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    unittest.main()
