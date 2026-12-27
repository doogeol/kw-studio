#!/usr/bin/env python3
"""The places in arch/common/image.ld.in that the options of the systems area switch on: identity and build id, crash record
and the second free area, counters, the texts of the log, unfinished parts of a port. Real links of small images for boards
with one and with two cores and with a region for shared data; what they place stands in the test, not in the subsystems.
Works on copies of the tree, as test_build_system.py, whose steps it uses. Needs cmake and arm-none-eabi-gcc; without them the
exit status is 77 (skipped)."""
import json
import os
import shutil
import struct
import sys
import unittest

import test_build_system as base
from test_build_system import LAYOUT, BuildSystem, run

from kwelf import SHF_ALLOC, Elf

PARTS = 'kernel work arch arch_kernel arch_common soc boot libc crc'
NOTE = bytes.fromhex('040000001400000003000000474e5500')        # name size 4, id size 20, type 3, "GNU"
                                                                # 이름 크기 4, ID 크기 20, 타입 3, 이름 "GNU"
RAM_END, LOADER, CRASH = {'emu_m3': 0x20010000, 'emu_m3_s': 0x2000C000, 'emu_m0': 0x20010000}, 4096, 256
INFO = 'KW_CFG_IMAGE_INFO=1 '
RECORD = INFO + 'KW_CFG_CRASH_RECORD=1 '
# What the headers of the area do with sections, in the small: the names of the sections are the interface.
# 해당 영역의 헤더가 섹션을 처리하는 방식을 작게 재현한다. 섹션 이름 자체가 인터페이스다.
SOURCE = r'''#include <kw/kw.h>
#include <kw/kw_arch.h>
int main(void);
static volatile uint8_t filler[FILL] KW_NOINIT;
static KW_ARCH_SHARED_DATA volatile uint32_t shared_word;
#if KW_CFG_IMAGE_INFO
extern const uint8_t __kw_build_id[20];
extern const uint32_t kw_image_info[7];
__attribute__((section(".kw_info"), used)) const uint32_t kw_image_info[7] = { 0x4949574Bu, 28u, 2u, 3u, 4u, 5u, 6u };
const uint8_t *volatile id;
#endif
#if KW_CFG_COUNTERS
extern uint32_t __kw_cnt_start[], __kw_cnt_end[];
/* neither in the order of their names nor in the reverse: a compiler may write them either way */
__attribute__((section(".bss.kw_cnt.middle"), used)) static uint32_t middle;
__attribute__((section(".bss.kw_cnt.zeta"), used)) static uint32_t zeta;
__attribute__((section(".bss.kw_cnt.alpha"), used)) static uint32_t alpha;
uint32_t *volatile counters;
#endif
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_LOG_TEXT
#define TEXT(name, text) static const char name[] __attribute__((section(".kw_logstr"))) = text
const char *volatile logged;
static void log_twice(void) { TEXT(first, "first text %u"); TEXT(second, "second text"); logged = first; logged = second; }
#endif
/* What the kernel calls: component diag, which has sections of its own, is not in this image. */
#if KW_CFG_LOG_LEVEL > 0
#include <kw/log.h>
void kw_log_kick(void) { }
void kw_log_thread_gone(const void *thread) { (void)thread; }
#endif
#if KW_CFG_CRASH_RECORD
#include <kw/crash.h>
void kw_crash_capture_fault(const kw_fault_info_t *info) { (void)info; }
void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name, uint32_t aux0, uint32_t aux1)
{ (void)cause; (void)code; (void)thread; (void)name; (void)aux0; (void)aux1; }
#endif
#ifdef TODO
static const char kw_port_todo_0[] __attribute__((section(".kw_todo"), used)) = "soc.core_release";
#endif
int main(void)
{
    kw_kernel_init();
    filler[0] = 1;
    shared_word = 2;
#if KW_CFG_IMAGE_INFO
    id = __kw_build_id;
#endif
#if KW_CFG_COUNTERS
    counters = __kw_cnt_start;
    alpha++;
    middle++;
    zeta++;
#endif
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_LOG_TEXT
    log_twice();
#endif
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
'''
# An object whose only function with a log call is not used: the linker drops its texts with it.
# 로그를 호출하는 유일한 함수가 쓰이지 않는 오브젝트다. 링커가 그 함수와 텍스트를 함께 버린다.
LOST = r'''#include <kw/kw.h>
void nobody_calls_this(void);
void nobody_calls_this(void)
{
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_LOG_TEXT
    static const char lost[] __attribute__((section(".kw_logstr"))) = "text of a function that is not used";
    extern const char *volatile logged;
    logged = lost;
#endif
}
'''


class Map(BuildSystem):
    """The images belong to an application (cmake/KwRtosConfig.cmake): its trees hold one image and configure fast."""
    APP = 'src/apps/map'

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        os.makedirs(cls.at(cls.APP))
        shutil.copy(cls.at('src/tests/target/kernel/shared.overlay.dts'), cls.at(cls.APP, 'shared.dts'))
        for name, text in (('map.c', SOURCE), ('lost.c', LOST)):
            with open(cls.at(cls.APP, name), 'w', encoding='utf-8') as f:
                f.write(text)

    def image(self, name, config='', board='emu_m3', fill=64, more='', status=0, pattern=''):
        """Builds one image of SOURCE. Returns its Elf."""
        self.put(self.at(self.APP, 'CMakeLists.txt'), 'cmake_minimum_required(VERSION 3.21)\nfind_package(KwRtos REQUIRED)\n'
                 f'project(map C ASM)\nkw_add_image({name} COMPONENTS {PARTS} SOURCES map.c lost.c {"CONFIG " + config if config else ""} {more})\n'
                 f'target_compile_definitions({name}.normal PRIVATE FILL={fill}u)\n')
        self.expect(run(['cmake', '-S', self.at(self.APP), '-B', self.at(board), '-G', self.generator, f'-DKW_BOARD={board}',
                         f'-DKwRtos_DIR={self.src}/cmake']), 0)
        self.expect(self.build(self.at(board), name), status, *([pattern] if pattern else []))
        self.folder = os.path.join(board, 'images', name)
        path = self.at(self.folder, name + '.elf')
        self.assertEqual(os.path.exists(self.at(self.folder, name + '.bin')), status == 0)
        return Elf(path) if status == 0 else None

    def section(self, elf, name):
        return next((s for s in elf.sections if s.name == name), None)

    def raw(self, name):
        with open(self.at(self.folder, name + '.bin'), 'rb') as f:
            return f.read()

    def sizes(self):
        r = json.loads(self.read(self.folder, 'size.json'))
        self.assertIsInstance(r['objects'], list, 'no table of the object files')
        self.assertIn('map.c.obj', {x['object'] for x in r['objects']})
        return r

    def test_crash_record(self):
        """At the same place whatever else the image holds, and nothing moves that lies below it."""
        for board, more in (('emu_m3_s', ''), ('emu_m3', ''), ('emu_m3', 'DT_OVERLAYS shared.dts'), ('emu_m0', '')):
            with self.subTest(board=board, more=more):
                end, seen = RAM_END[board], {}
                for config in (INFO, RECORD, RECORD + 'KW_CFG_CRASH_SIZE=1024'):
                    elf = self.image('m', config, board, more=more)
                    at = {n: elf.symbol('__kw_' + n) for n in ('data_free_start', 'data_free_end', 'data_top_start', 'data_top_end', 'shared_start')}
                    size = 1024 if '1024' in config else CRASH if config == RECORD else 0
                    self.assertEqual(at['data_top_end'], end)
                    self.assertEqual(at['data_top_start'], end - (LOADER if size else 0))
                    self.assertEqual(at['data_free_end'], at['data_top_start'] - size)
                    self.assertLessEqual(at['data_free_start'], at['data_free_end'])
                    self.assertGreater(at['data_free_start'], end - 0x10000)
                    self.assertEqual(at['shared_start'] == 0x30000000, bool(more))
                    seen.setdefault('shared', at['shared_start'])
                    self.assertEqual(at['shared_start'], seen['shared'])
                    if size:
                        crash = self.section(elf, '.kw_crash')
                        self.assertEqual((crash.addr, crash.size, crash.stored), (at['data_free_end'], size, False))
                        self.assertEqual(len(self.raw('m')), elf.load_range()[1] - elf.load_range()[0])
                    else:
                        self.assertIsNone(self.section(elf, '.kw_crash'))
                    r = self.sizes()
                    self.assertGreaterEqual(r['sizes']['noinit'], 64 + size)
                    self.assertEqual(r['limits'][0]['where'].rsplit(':', 1)[0], f'boards/{board}/budgets.conf')

    def test_full_data_ram(self):
        """The last byte below the crash record belongs to the program, the next one stops the link."""
        for config, end in (('', 0x20010000), (RECORD, 0x20010000 - LOADER - CRASH)):
            with self.subTest(config=config):
                free = end - self.image('full', config).symbol('__kw_data_free_start')
                self.assertEqual(self.image('full', config, fill=64 + free).symbol('__kw_data_free_start'), end)
                self.image('full', config, fill=64 + free + 8, status=1,
                           pattern=r'data RAM is full: the sections reach the crash record' if config else r'data RAM is full|DATA. overflowed')

    def test_identity(self):
        elf = self.image('m', INFO)
        raw, (start, end) = self.raw('m'), elf.load_range()
        info = self.section(elf, '.kw_info')
        self.assertEqual(info.size, 28)
        at = info.addr - start
        self.assertEqual(at % 4, 0)
        self.assertEqual(struct.unpack_from('<II', raw, at), (0x4949574B, 28))
        self.assertEqual(raw[at + 28:at + 44], NOTE, 'the build id does not follow the identity block')
        self.assertEqual((raw.count(NOTE), len(raw)), (1, end - start))
        self.assertEqual(elf.symbol('__kw_build_id'), info.addr + 44)
        note = self.section(elf, '.note.gnu.build-id')
        self.assertEqual(elf.contents(note)[16:], raw[at + 44:at + 64])
        r = self.sizes()
        self.assertEqual(sum(s['size'] for s in r['sections'] if s['name'] in ('.kw_info', '.note.gnu.build-id')), 64)
        first = raw[at + 44:at + 64]
        self.image('m', INFO)
        self.assertEqual(self.raw('m')[at + 44:at + 64], first, 'the same sources have another build id')
        self.image('m', INFO, fill=72)
        self.assertNotIn(first, self.raw('m'), 'another image has the same build id')
        self.assertIsNone(self.section(self.image('m'), '.note.gnu.build-id'))

    def test_commit_of_the_sources(self):
        """kw_build_info.h: made in every build, rewritten only when the commit or the state of the files changes."""
        header, git = self.at('emu_m3/gen/source/kw_build_info.h'), ['git', '-C', self.src, '-c', 'user.name=t', '-c', 'user.email=t']
        self.image('m')
        self.assertFalse(os.path.exists(header), 'a build without the option looks for a commit')

        def ids(env=None):
            self.expect(run(['cmake', '--build', self.at('emu_m3'), '--target', 'kw_source_id'], env), 0)
            with open(header, encoding='utf-8') as f:
                words = f.read().split()
            return words[words.index('KW_SOURCE_ID') + 1], words[words.index('KW_SOURCE_FLAGS') + 1]

        try:
            self.image('m', INFO)
            self.assertEqual(ids(), ('0x00000000u', '4u'))                      # no repository
                # 저장소가 없다.
            for words in (['init', '-q'], ['commit', '-q', '--allow-empty', '-m', 'empty']):
                self.expect(run(['git', '-C', self.top, *git[3:], *words]), 0)
            self.assertEqual(ids(), ('0x00000000u', '4u'))                      # a repository that does not hold this directory
                # 이 디렉터리를 관리하지 않는 저장소
            for words in (['init', '-q'], ['add', '-A'], ['commit', '-q', '-m', 'x']):
                self.expect(run([*git, *words]), 0)
            commit = run([*git, 'rev-parse', 'HEAD']).text[:8]
            self.assertEqual(ids(), (f'0x{commit}u', '0u'))
            before = os.stat(header).st_mtime_ns
            self.tick()
            ids()
            self.assertEqual(os.stat(header).st_mtime_ns, before, 'rewritten without a change')
            self.put(os.path.join(self.src, 'new.c'), 'int x;\n')
            self.assertEqual(ids(), (f'0x{commit}u', '1u'))
            self.assertEqual(ids({'KW_SOURCE_ID': 'ABCDEF0123', 'KW_SOURCE_FLAGS': '2'}), ('0xabcdef01u', '2u'))
            os.remove(os.path.join(self.src, 'new.c'))
            r = run(['cmake', '--build', self.at('emu_m3'), '--target', 'kw_source_id'], {'KW_SOURCE_ID': 'main'})
            self.expect(r, 1, "KW_SOURCE_ID 'main' is not a commit id")
        finally:
            for folder in (self.src, self.top):
                shutil.rmtree(os.path.join(folder, '.git'), ignore_errors=True)

    def test_texts_of_the_log(self):
        elf = self.image('m', INFO + 'KW_CFG_LOG_LEVEL=2')          # map.ok exists: the text of the unused function may go
            # map.ok가 있다. 사용하지 않는 함수의 텍스트는 빠져도 된다.
        texts = self.section(elf, '.kw_logstr')
        self.assertEqual((texts.addr, texts.flags & SHF_ALLOC), (0xFFF00000, 0))
        have = elf.contents(texts)                                  # in the order of the compiler
            # 컴파일러가 정한 순서
        self.assertEqual((have[:16], sorted(have[16:].split(b'\0'))), (bytes(16), [b'', b'first text %u', b'second text']))
        self.assertNotIn(b' text', self.raw('m'))
        self.assertIn(struct.pack('<I', 0xFFF00010), self.raw('m'))
        self.assertRegex(self.read(self.folder, 'm.map'), r'\.kw_logstr +0x0+ +0x24 \S*lost\.c\.obj')        # dropped
            # 제외됐다.
        self.assertLess(len(self.raw('m')), 0x20000)
        elf = self.image('m', INFO + 'KW_CFG_LOG_LEVEL=2 KW_CFG_LOG_DICT_BASE=0x7ff00000')
        self.assertEqual(self.section(elf, '.kw_logstr').addr, 0x7FF00000)

    def test_counters(self):
        elf = self.image('m', 'KW_CFG_COUNTERS=1')
        start, end = elf.symbol('__kw_cnt_start'), elf.symbol('__kw_cnt_end')
        self.assertEqual((elf.symbol('alpha'), elf.symbol('middle'), elf.symbol('zeta'), end), (start, start + 4, start + 8, start + 12))
        self.assertIsNone(self.image('m').symbol('__kw_cnt_start'))

    def test_unfinished_parts(self):
        plain = self.image('m')
        self.assertIsNone(self.section(plain, '.kw_todo'))
        before = self.raw('m')
        with self.edit('apps/map/map.c', swap=[('#ifdef TODO', '#ifndef TODO')]):
            elf = self.image('m')
        self.assertEqual(elf.contents(self.section(elf, '.kw_todo')), b'soc.core_release\0')
        self.assertEqual(self.raw('m'), before)

    def test_system_heap(self):
        """The heap takes what lies below the crash record; its report accounts for the record and for what is behind it."""
        self.image('m', RECORD + 'KW_CFG_SYS_HEAP=1')
        node = next(n for n in json.loads(self.read(self.folder, 'heap.json'))['nodes'] if n['use'] == 'data_ram')
        end = RAM_END['emu_m3']
        self.assertEqual([(p['kind'], p['start'], p['end']) for p in node['parts'][-3:]],
                         [('heap', node['parts'][-3]['start'], end - LOADER - CRASH), ('image', end - LOADER - CRASH, end - LOADER), ('out', end - LOADER, end)])

    def test_start_with_a_crash_record(self):
        """The program that checks the memory map from inside, run on the simulator."""
        with self.edit(LAYOUT, swap=[('SOURCES main.c)', f'mline diag SOURCES main.c CONFIG {RECORD})'),
                                     ('SOURCES main.c LTO ON)', f'mline diag SOURCES main.c LTO ON CONFIG {RECORD})')]):
            for board in RAM_END:
                tree = self.at(board + '_tree')
                self.expect(self.cmake(tree, f'-DKW_BOARD={board}'), 0)
                self.expect(self.build(tree, 'layout', 'layout_lto'), 0)
                self.assertIn('.kw_crash', self.read(tree, 'images/layout/layout.map'))
                r = run(['ctest', '--test-dir', tree, '-R', '^emu[.]layout', '--no-tests=error', '--output-on-failure'])
                self.expect(r, 0, '0 tests failed out of 2')


for _generator in base.GENERATORS:
    _name = 'Map' + ('Ninja' if _generator == base.NINJA else 'Make')
    globals()[_name] = type(_name, (Map, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
