#!/usr/bin/env python3
"""Export tables of images, the module SDK and kw_add_module() in the build system: what is refused, what is built again
after a change, the same keys on a chip and its derivative, modules built outside the tree. Works on copies of the tree,
as test_build_system.py, whose steps it uses. Needs cmake and arm-none-eabi-gcc; without them the exit status is 77."""
import json
import os
import re
import shutil
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem, run
from tooltest import SCRIPTS

FOLDER = 'tests/target/xmod'
PARTS = 'kernel work arch arch_kernel arch_common soc board boot libc libgcc crc'
HOST = 'CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1'          # an image that takes modules says so
    # 모듈을 받는 이미지는 그 사실을 표시한다.
# A firmware whose main() looks a key up, so that the linker keeps the table. private.h decides an #if around a line.
# 링커가 테이블을 남기도록 main()에서 키를 조회하는 펌웨어다. private.h에 따라 한 줄을 감싸는 #if가 결정된다.
FILES = {
    'CMakeLists.txt': f'''kw_component(xapi SOURCES fw.c INCLUDES .)
kw_add_image(xfw COMPONENTS xapi {PARTS} SOURCES main.c {HOST} EXPORTS ALL EXPORTS_FOR xone xtwo)
kw_add_module(xone FIRMWARE xfw SOURCES one.c KIND app STACK 256)
kw_add_module(xtwo FIRMWARE xfw SOURCES two_a.c two_b.c)
''',
    'xfw.h': '''#ifndef XFW_H
#define XFW_H
int fw_add(int a, int b);
int fw_sub(int a, int b);
int fw_mul(int a, int b);
#endif
''',
    'private.h': '#define WITH_MUL 1\n',
    'fw.c': '''#include "xfw.h"
#include "private.h"
#include <kw/kw_export.h>
KW_EXPORT_HEADER(app, "xfw.h");
int fw_add(int a, int b) { return a + b; }
KW_EXPORT(app, fw_add);
int fw_sub(int a, int b) { return a - b; }
KW_EXPORT(app, fw_sub);
#if WITH_MUL
static int helper(int a) { __asm__ volatile("nop\\n nop\\n nop"); return a; }
int fw_mul(int a, int b) { return helper(a) * helper(b) + helper(a ^ b); }
KW_EXPORT(app, fw_mul);
#endif
''',
    'main.c': '''#include <kw/kw.h>
#include <kw/kw_export.h>
int main(void);
uint32_t kw_export_find(uint32_t key)
{
    uint32_t i = 0;

    while (i < kw_export_count && kw_export_table[i].key != key)
        i++;
    return i < kw_export_count ? (uint32_t)(uintptr_t)kw_export_table[i].addr : 0u;
}
int main(void)
{
    kw_kernel_init();
    if (kw_export_find(1u) == 0u)
        kw_kernel_start();
    return 0;
}
''',
    'one.c': '''#include <string.h>
#include "xfw.h"
int main(int argc, char **argv) { return fw_add(argc, (int)strlen(argv[0])); }
''',
    'two_a.c': '''#include <kw/kw_module.h>
int two(int a);
static int init(void) { return two(3); }
KW_MODULE("two", 1, init, 0);
''',
    'two_b.c': '#include "xfw.h"\nint two(int a);\nint two(int a) { return fw_sub(a, 3); }\n',
}
LAYOUT = base.LAYOUT


class Exports(BuildSystem):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        for name, text in FILES.items():
            cls.write_file(os.path.join(cls.src, FOLDER, name), text)

    @staticmethod
    def write_file(path, text):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)

    def table(self, image, tree='t'):
        """Names of the exports in the generated table."""
        return set(re.findall(r'(?m)^ +\{ 0x\w+u, kw_exp_\d+ \}, +/\* (\w+)', self.read(tree, f'images/{image}/kw_exports.c')))

    def keys(self, image, tree):
        return dict(reversed(line.split()[:3:2]) for line in self.read(tree, f'images/{image}/sdk/exports.keys').splitlines()[1:])


class Refused(Exports):
    boards, builds = ('emu_m0',), False

    def test_declarations(self):
        image = f'kw_add_image(b COMPONENTS {PARTS} SOURCES main.c {HOST} {{}})\n'
        module = image.format('EXPORTS ALL') + 'kw_add_module(m {})\n'
        for pattern, text in (
                ('expected EXPORTS ALL or EXPORTS <group>', image.format('EXPORTS')),
                ('EXPORTS_FOR needs EXPORTS', image.format('EXPORTS_FOR m')),
                ('expected EXPORTS ALL or EXPORTS <group>', image.format('EXPORTS ALL EXPORTS_FOR')),
                ('no_such_module', image.format('EXPORTS ALL EXPORTS_FOR no_such_module')),
                (r'layout is not an image with EXPORTS', f'kw_add_image(layout COMPONENTS {PARTS} SOURCES main.c)\n'
                                                         'kw_add_module(m FIRMWARE layout SOURCES main.c)\n'),
                ('expected FIRMWARE <image> or SDK <directory>, and SOURCES', module.format('FIRMWARE b')),
                ('expected FIRMWARE <image> or SDK <directory>, and SOURCES', module.format('SOURCES main.c')),
                ('KIND app needs STACK', module.format('FIRMWARE b SOURCES main.c KIND app')),
                ('STACK, PRIO and VERSION belong to KIND app', module.format('FIRMWARE b SOURCES main.c STACK 256')),
                ('is not a module SDK', module.format('SDK nowhere SOURCES main.c'))):
            with self.subTest(text), self.edit(LAYOUT, text):
                self.refuse(pattern, 'emu_m0')

    def test_helpers_of_64_bit_division(self):
        """Their sources are in the set when the image names the group, also beside ALL."""
        for words, want in (('ALL', []), ('ALL libgcc64', ['kw_libgcc64.c']), ('libgcc64s libgcc64', ['kw_libgcc64.c', 'kw_libgcc64s.c'])):
            with self.edit(LAYOUT, f'kw_add_image(b COMPONENTS {PARTS} SOURCES main.c {HOST} EXPORTS {words})\n'):
                self.expect(self.configure('emu_m0'), 0)
            have = sorted(os.path.basename(s) for s in self.read('emu_m0/images/b/sources.txt').splitlines() if 'libgcc' in s)
            self.assertEqual(have, ['kw_libgcc.c', *want])


class Built(Exports):
    KEYS = {'exports': 'Exports of xfw', 'table': 'Export table of xfw', 'module': 'Module x', 'link': 'Linking C'}

    def again(self, name, *patterns, held=None, status=0, **want):
        """Builds the image; `want`: how often each step runs; `held`: exports in its table."""
        with self.subTest(name):
            r = self.build(self.at('t'), 'xfw')
            self.expect(r, status, *patterns)
            self.assertNotRegex(r.text, r'(?i)circular')
            if not status:
                self.assertEqual({k: r.count(text) for k, text in self.KEYS.items()}, {**dict.fromkeys(self.KEYS, 0), **want})
            if held:
                self.assertEqual(self.table('xfw'), held)

    def change(self, name, a, b):
        path = os.path.join(self.src, FOLDER, name)
        with open(path, encoding='utf-8') as f:
            text = f.read()
        self.assertIn(a, text)
        self.put(path, text.replace(a, b))

    def test_what_is_built_again(self):
        """The table is never older than a source, a header that decides an #if around a line, or a module."""
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=emu_m0'), 0)
        two = {'fw_add', 'strlen', 'fw_sub'}
        everything = dict(exports=1, table=1, module=2, link=1)
        self.again('first build: the modules come before the table of their firmware', held=two, **everything)
        self.assertEqual({'fw_mul', 'memcpy', '__aeabi_lmul'} - self.keys('xfw', 't').keys(), set())     # the SDK has every key
            # SDK에는 모든 키가 있다.
        self.again('nothing changed')
        self.change('main.c', 'uint32_t i = 0;', 'uint32_t i = 0;     /* changed */')
        self.again('a source', held=two, exports=1, table=1, link=1)
        self.change('one.c', 'return ', 'return fw_mul(argc, 3) + ')
        self.again('a module that imports more', held={*two, 'fw_mul'}, table=1, module=1, link=1)
        self.report()
        self.change('private.h', '1', '0')
        self.again('a private header that switches a line off', "undefined reference to `fw_mul'", status=1)
        self.change('one.c', 'fw_mul(argc, 3) + ', '')
        self.expect(self.build(self.at('t'), 'xtwo'), 0)                # the build that failed may have been here already
            # 실패한 빌드도 여기까지는 진행했을 수 있다.
        self.again('and the module without it', held=two, table=1, module=1, link=1)
        self.change('fw.c', '#endif', '#endif\nKW_EXPORT(app, fw_add);')
        self.again('a line twice', r'fw\.c:\d+: fw_add is exported already \(\S*fw\.c:6\)', status=1)
        self.assertFalse(os.path.exists(self.at('t/images/xfw/exports.json')))
        self.again('still twice', 'fw_add is exported already', status=1)
        self.change('fw.c', '#endif\nKW_EXPORT(app, fw_add);', '#endif')
        self.again('repaired', held=two, exports=1, table=1, link=1)
        old = self.keys('xfw', 't')
        released = os.path.join(self.src, 'boards/emu_m0/abi/xfw.keys')     # the keys of a firmware in the field
            # 현장에서 사용 중인 펌웨어의 키
        self.put(released, self.read('t/images/xfw/sdk/exports.keys'))
        for name in ('xfw.h', 'fw.c'):
            self.change(name, 'fw_sub(int a, int b)', 'fw_sub(int a, short b)')
        self.again('a prototype that breaks released modules', r'abi/xfw\.keys: changed: fw_sub .* 1 exports break modules in the field', status=1)
        self.tick()
        shutil.rmtree(os.path.dirname(released))
        self.expect(self.build(self.at('t'), 'xtwo', 'xone'), 0)            # the failing step may have changed the keys only
            # 실패한 단계가 키만 바꿨을 수 있다.
        self.again('without the gate', held=two, table=1, link=1)
        self.assertEqual([n for n, key in self.keys('xfw', 't').items() if key != old[n]], ['fw_sub'])
        self.again('nothing changed since')
        self.outside()

    def report(self):
        """export-report: names and bytes per group, and what the image without modules would not contain."""
        r = self.build(self.at('t'), 'export-report')
        self.expect(r, 0, r'Exports of xfw \(cortex-m0\): 4 of the \d+ that the image has', r'\bapp the application of the firmware 3 24 ',
                    r'What only these functions call: \d+ bytes more', r'app: fw_add \d+, fw_mul \d+, fw_sub \d+')
        own = r.text[r.text.index('Exports of xfw '):]          # the tree has images of its own with exports
                                                                # 트리에는 내보내기 항목이 있는 자체 이미지도 있다.
        numbers = re.search(r'(?m)^all +(\d+) +(\d+) +(\d+) +(\d+)$', own).groups()
        self.assertEqual((numbers[0], numbers[1], numbers[2]), ('4', '32', numbers[3]))         # nothing else calls one of them
            # 그중 하나를 호출하는 다른 곳은 없다.
        larger = int(re.search(r'The load image is (\d+) bytes larger', own)[1])
        self.assertGreaterEqual(larger, 24 + int(numbers[3]))

    def outside(self):
        """The SDK alone, copied away, builds the same module file."""
        sdk = self.at('elsewhere/sdk')
        shutil.copytree(self.at('t/images/xfw/sdk'), sdk)
        for name in ('two_a.c', 'two_b.c'):
            shutil.copy(os.path.join(self.src, FOLDER, name), self.at('elsewhere'))
        with open(self.at('elsewhere/CMakeLists.txt'), 'w', encoding='utf-8') as f:
            f.write('cmake_minimum_required(VERSION 3.21)\nproject(m C ASM)\ninclude(sdk/module.cmake)\n'
                    'kw_add_module(xtwo SDK sdk SOURCES two_a.c two_b.c)\n')
        with open(self.at('elsewhere/arm.cmake'), 'w', encoding='utf-8') as f:
            f.write('set(CMAKE_SYSTEM_NAME Generic)\nset(CMAKE_C_COMPILER arm-none-eabi-gcc)\nset(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)\n')
        out = self.at('elsewhere/b')
        self.expect(run(['cmake', '-S', self.at('elsewhere'), '-B', out, '-G', self.generator, '--toolchain', self.at('elsewhere/arm.cmake')]), 0)
        self.expect(self.build(out), 0)
        with open(os.path.join(out, 'xtwo.kwm'), 'rb') as a, open(self.at('t', FOLDER, 'xtwo.kwm'), 'rb') as b:
            self.assertEqual(a.read(), b.read())
        # An SDK that is renewed in place: its flags are read while CMake configures, so the build configures again.
        # SDK를 같은 위치에서 갱신한다. CMake 구성 단계에서 플래그를 읽으므로 빌드가 구성을 다시 진행한다.
        with open(os.path.join(sdk, 'cflags.txt'), encoding='utf-8') as f:
            flags = f.read()
        # The time stamp is that of now: with one in the future Ninja configures again and again, and gives up.
        # 시각은 지금 시각을 쓴다: 미래 시각이면 Ninja가 configure를 되풀이하다가 포기한다.
        self.put(os.path.join(sdk, 'cflags.txt'), flags.replace('-Os\n', '-O1\n'))
        self.expect(self.build(out), 0, 'Configuring done')
        with open(os.path.join(out, 'build.ninja' if self.generator == base.NINJA else 'CMakeFiles/xtwo.obj.dir/flags.make'),
                  encoding='utf-8') as f:
            self.assertIn(' -O1', f.read())
        r = self.build(out)
        self.expect(r, 0)
        self.assertNotIn('Configuring done', r.text)            # once is enough
                                                                # 한 번이면 충분하다
        # A priority that the firmware does not have is refused by the build, not by the board.
        # 펌웨어에 없는 우선순위는 보드에 올리기 전 빌드 단계에서 거부한다.
        self.write_file(self.at('elsewhere/plain.c'), 'int main(void) { return 0; }\n')
        with open(self.at('elsewhere/CMakeLists.txt'), 'a', encoding='utf-8') as f:
            f.write('kw_add_module(low SDK sdk SOURCES plain.c KIND app STACK 256 PRIO 200)\n')
        self.expect(self.build(out), 1, 'priority 200: the firmware has 0 to')

    def test_groups(self):
        """The words of EXPORTS: a word that is no group stops the build, a group that the image lacks does not."""
        image, file = f'kw_add_image(g COMPONENTS xapi {PARTS} SOURCES main.c {HOST} EXPORTS {{}})\n', f'{FOLDER}/CMakeLists.txt'
        with self.edit(file, image.format('app watchdog')):
            self.expect(self.cmake(self.at('g'), '-DKW_BOARD=emu_m0'), 0)
            self.expect(self.build(self.at('g'), 'g'), 0, 'note: this image has nothing of group watchdog')
            self.assertLess({'fw_add', 'fw_sub'}, self.table('g', 'g') | {'fw_mul'})
            self.assertNotIn('strlen', self.table('g', 'g'))
        with self.edit(file, image.format('app watchdogs')):
            self.expect(self.build(self.at('g'), 'g'), 1, "'watchdogs' is no group: ALL kernel ipc")


class Keys(Exports):
    def test_chip_and_its_derivative(self):
        """Two cores with a software lock, one core with inline locks: a module file of one board loads on the other."""
        text = f'''kw_add_image(k COMPONENTS {PARTS} fs littlefs shell fmt err SOURCES main.c {HOST} KW_CFG_FS=1 KW_CFG_SHELL=1 EXPORTS ALL)
kw_add_module(prog FIRMWARE k SOURCES prog.c KIND app STACK 512)
'''
        self.put(os.path.join(self.src, 'tests/target/layout/prog.c'), '''#include <kw/kw.h>
#include <kw/kw_atomic.h>
int main(void)
{
    static kw_sem_t sem;
    static kw_atomic_t count;
    uint32_t key = kw_irq_lock();

    kw_irq_unlock(key);
    kw_sem_init(&sem, 0, 1);
    (void)kw_atomic_inc(&count);
    return kw_sem_take(&sem, KW_MS(5)) + (int)(uintptr_t)kw_thread_self();
}
''')
        with self.edit(LAYOUT, text):
            for board in ('emu_m0', 'emu_m0_s'):
                self.expect(self.cmake(self.at(board), f'-DKW_BOARD={board}'), 0)
                self.expect(self.build(self.at(board), 'prog'), 0)
                self.assertNotIn('abi-', self.build(self.at(board), 'k.sdk').text)
        two, one = (self.keys('k', board) for board in ('emu_m0', 'emu_m0_s'))
        self.assertIn('#define KW_CFG_NUM_CORES 2', self.read('emu_m0/images/k/kw_autoconf.h'))
        self.assertIn('#define KW_CFG_NUM_CORES 1', self.read('emu_m0_s/images/k/kw_autoconf.h'))
        common = two.keys() & one.keys()
        self.assertGreater(len(common), 80)
        self.assertEqual({n: two[n] for n in common}, {n: one[n] for n in common})
        kwmod = os.path.join(SCRIPTS, 'kwmod.py')
        for made, used in (('emu_m0', 'emu_m0_s'), ('emu_m0_s', 'emu_m0')):
            self.expect(run([sys.executable, '-B', kwmod, 'check', '--keys', self.at(used, 'images/k/sdk/exports.keys'),
                             self.at(made, 'tests/target/layout/prog.kwm')]), 0, 'prog.kwm: ok')

    def test_example_of_the_document(self):
        """The two code blocks of doc/BUILD.md, "모듈에 함수를 내보내기", as they are printed, with the component list filled in."""
        with open(os.path.join(self.src, 'doc', 'BUILD.md'), encoding='utf-8') as f:
            chapter = f.read().partition('\n## 모듈에 함수를 내보내기\n')[2].partition('\n## ')[0]
        source, build = (re.search(rf'```{kind}\n(.*?)```', chapter, re.S).group(1) for kind in ('c', 'cmake'))
        self.assertEqual((source.count('    ...\n'), build.count('COMPONENTS ...')), (1, 2))
        folder = os.path.join(self.src, 'samples', 'host')
        self.addCleanup(shutil.rmtree, folder)
        for name, text in {
                'sensor.c': source.replace('    ...\n', '    return channel + 1;\n'),
                'sensor.h': '#ifndef SENSOR_H\n#define SENSOR_H\nint sensor_read(int channel);\n#endif\n',
                'main.c': '#include <kw/kw.h>\n#include <kw/kw_module.h>\nint main(void);\nstatic uint32_t arena[1024];\nint main(void)\n{\n'
                          '    kw_kernel_init();\n    if (kw_mod_init(arena, sizeof(arena)) == KW_OK)\n'
                          '        (void)kw_mod_load(arena, 0, 0, NULL);\n    kw_kernel_start();\n    return 0;\n}\n',
                'sensor_drv.c': '#include <kw/kw_module.h>\n#include "sensor.h"\nstatic int init(void) { return sensor_read(-1); }\n'
                                'KW_MODULE("sensor_drv", 1, init, 0);\n',
                'logger.c': '#include "sensor.h"\nint main(int argc, char **argv) { (void)argv; return sensor_read(argc); }\n',
                'CMakeLists.txt': build.replace('COMPONENTS ...', f'COMPONENTS {PARTS} module')}.items():
            self.write_file(os.path.join(folder, name), text)
        tree = self.new_tree()
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m3'), 0)
        self.expect(self.build(tree, 'host', 'product', 'sensor_drv', 'logger'), 0)
        name = os.path.basename(tree)
        self.assertIn('sensor_read', self.table('host', name))
        self.assertGreater(len(self.table('host', name)), 20)
        self.assertEqual(self.table('product', name), {'sensor_read'})

    def test_image_with_the_loader(self):
        """The loader, its shell commands and the whole table link for a target; a program that ends with kw_app_exit() fits it."""
        folder = 'tests/target/layout'
        self.put(os.path.join(self.src, folder, 'loader.c'), '''#include <kw/kw.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
int main(void);
static uint32_t arena[1024];
static kw_shell_t shell;
static void put(void *ctx, char c) { (void)ctx; (void)c; }
int main(void)
{
    static const kw_shell_io_t io = { 0, put, 0 };

    kw_kernel_init();
    (void)kw_mod_init(arena, sizeof(arena));
    kw_shell_init(&shell, &io);
    (void)kw_mod_shell_init(NULL);
    kw_kernel_start();
    return 0;
}
''')
        self.put(os.path.join(self.src, folder, 'ends.c'), '''#include <kw/app.h>
int last(const struct kw_device *dev);
int last(const struct kw_device *dev) { return kw_dev_get(dev); }
int main(int argc, char **argv)
{
    (void)argv;
    if (last(kw_dev_find("console")) == KW_OK)
        kw_app_exit(argc);
    return 0;
}
''')
        self.put(os.path.join(self.src, folder, 'heap.c'), '''#define KW_HEAP_BYTES 64
#include <kw/heap_impl.h>
#include <ctype.h>
int main(int argc, char **argv) { return malloc((size_t)argc) ? toupper(argv[0][0]) : 1; }
''')
        text = f'''kw_add_image(l COMPONENTS {PARTS} fs littlefs shell fmt err module SOURCES loader.c {HOST} KW_CFG_FS=1 KW_CFG_SHELL=1 EXPORTS ALL)
kw_add_module(ends FIRMWARE l SOURCES ends.c KIND app STACK 512)
kw_add_module(heap FIRMWARE l SOURCES heap.c KIND app STACK 512)
'''
        with self.edit(LAYOUT, text):
            self.expect(self.cmake(self.at('l'), '-DKW_BOARD=emu_m0'), 0)
            r = self.build(self.at('l'), 'l', 'ends', 'heap')
            self.expect(r, 0)
        self.assertNotIn('abi-', r.text)                                    # the lines of the loader answer every note
            # 로더의 출력 줄이 모든 알림에 응답한다.
        self.assertLess({'kw_app_exit', 'kw_mod_ref', 'kw_mod_list', 'kw_shell_register', 'kw_fs_open', 'kw_dev_get_from',
                         'kw_dev_is_ready'}, self.table('l', 'l'))
        # no thread of a module may be inside the loader, and kw_dev_get() of a module is another function
        # 어떤 모듈 스레드도 로더 안에 있어서는 안 된다. 모듈의 kw_dev_get()은 다른 함수다.
        self.assertFalse({'kw_dev_get', *(f'kw_mod_{n}' for n in ('init', 'load', 'load_begin', 'load_write', 'load_end', 'unload', 'wait',
                                                                  'reap', 'base', 'exit', 'shell_init'))} & self.table('l', 'l'))
        self.assertNotIn('exit', self.table('l', 'l'))                      # a program ends with kw_app_exit()
            # 프로그램은 kw_app_exit()로 끝난다.
        # kw_dev_get() of a module passes the start of the module, so it may be the last thing that a function does
        # 모듈의 kw_dev_get()은 모듈 시작 주소를 전달하므로 함수의 마지막 동작이 될 수 있다.
        r = run(['arm-none-eabi-nm', self.at('l', folder, 'ends.elf')])
        self.assertRegex(r.text, r'(?m)^00000000 \w __kwm_self$')
        kwmod = os.path.join(SCRIPTS, 'kwmod.py')
        r = run([sys.executable, '-B', kwmod, 'info', self.at('l', folder, 'ends.kwm'), '--keys', self.at('l', 'images/l/sdk/exports.keys')])
        self.expect(r, 0, r'\bkw_app_exit\b', 'kw_dev_get_from')

    def test_same_bytes_in_two_directories(self):
        """Nothing of the build machine is in a file that is compared, loaded or committed."""
        other = self.at('another place')
        shutil.copytree(self.src, os.path.join(other, 'src'))
        results = []
        for source, tree in ((self.src, self.at('first')), (os.path.join(other, 'src'), os.path.join(other, 'tree'))):
            self.expect(run(['cmake', '-S', source, '-B', tree, '-G', self.generator, '-DKW_BOARD=emu_m0']), 0)
            self.expect(self.build(tree, 'xfw'), 0)
            names = [f'images/xfw/{n}' for n in ('exports.json', 'sdk/exports.keys', 'sdk/exports.abi', 'kw_exports.c', 'xfw.bin')] + \
                [f'{FOLDER}/{m}.kwm' for m in ('xone', 'xtwo')]
            have = {}
            for name in names:
                with open(os.path.join(tree, name), 'rb') as f:
                    have[name] = f.read()
            results.append(have)
        self.assertEqual(results[0], results[1])
        files = {e['file'] for e in json.loads(results[0]['images/xfw/exports.json'])['exports']}
        self.assertLess({'lib/libc/string.c', 'lib/libgcc/kw_libgcc.c', f'{FOLDER}/fw.c'}, files)


for _generator in base.GENERATORS:
    for _part in (Refused, Built, Keys):
        _name = _part.__name__ + ('Ninja' if _generator == base.NINJA else 'Make')
        globals()[_name] = type(_name, (_part, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
