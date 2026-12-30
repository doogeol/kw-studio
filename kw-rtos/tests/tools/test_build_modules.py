#!/usr/bin/env python3
"""The firmware samples/modhost and its modules: what is built again after a change, which module files outlive it, module
files on derived boards, a device driver as a module, the SDK outside the tree, every command of doc/modules.md. Works on
copies of the tree, as test_build_system.py, whose steps it uses. Needs cmake and arm-none-eabi-gcc; without them the exit status is 77."""
import os
import re
import shutil
import sys
import tempfile
import unittest

import test_build_system as base
from test_build_system import BuildSystem, run
from tooltest import ROOT, SCRIPTS

SAMPLES = ('hello_drv', 'shellcmd_drv', 'counter_app', 'twofile_drv')
SDK = 'images/modhost/sdk'
GROWN = [('    uint8_t linked; ', '    uint32_t more;\n    uint8_t linked; ')]          # a member more in kw_mutex_t
    # kw_mutex_t에 멤버를 하나 더 둔다.
ARM = '''set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
'''


class ModuleBuild(BuildSystem):
    STEPS = {'exports': 'Exports of ', 'table': 'Export table of ', 'module': 'Module ', 'link': 'Linking C'}

    def again(self, *targets, tree='t', **want):
        """Builds; `want`: how often each step runs."""
        r = self.build(self.at(tree), *targets)
        self.expect(r, 0)
        self.assertNotRegex(r.text, r'(?i)circular')
        # A line is "[ 95%] Module x" or "Module x"
        # 한 줄은 "[ 95%] Module x" 또는 "Module x" 형식이다.
        have = {k: len(re.findall(rf'(?m)^(?:\[[^]]*\] )?{re.escape(text)}', r.text)) for k, text in self.STEPS.items()}
        self.assertEqual(have, {**dict.fromkeys(self.STEPS, 0), **want}, r.text[-3000:])

    def keys(self, tree, image='modhost'):
        return dict(reversed(line.split()[:3:2]) for line in self.read(tree, f'images/{image}/sdk/exports.keys').splitlines()[1:])

    def bytes_of(self, *names):
        with open(self.at(*names), 'rb') as f:
            return f.read()

    def check(self, kwm, sdk, *patterns, built='old/sdk'):
        """Would the firmware of `sdk` load the file? `patterns`: no, and the tool says why."""
        r = run([sys.executable, '-B', os.path.join(SCRIPTS, 'kwmod.py'), 'check', '--keys', self.at(sdk, 'exports.keys'),
                 '--built', self.at(built, 'exports.keys'), self.at(kwm)])
        self.expect(r, 1 if patterns else 0, *(patterns or [r'\.kwm: ok']))
        return r

    def keep(self, tree='t'):
        """What a customer has: the files of the four modules, and the SDK they were built with."""
        shutil.copytree(self.at(tree, SDK), self.at('old/sdk'))
        for name in SAMPLES:
            shutil.copy(self.at(tree, f'samples/modules/{name}.kwm'), self.at('old'))


class Modhost(ModuleBuild):
    def test_life_of_a_module_file(self):
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=ref_m3'), 0)
        self.again('modhost', *SAMPLES, exports=1, table=1, module=4, link=1)
        self.keep()
        self.again('modhost', *SAMPLES)
        self.sizes()
        self.on_derived_boards()
        self.outside()

        with self.edit('kernel/kw_internal.h', '/* changed */\n'):          # decides the #if of a line perhaps, in no module
            # 한 줄의 #if를 결정할 수 있지만 어떤 모듈에도 없다.
            self.again('modhost', *SAMPLES, exports=1, table=1, link=1)
        with self.edit('include/kw/kw.h', '/* changed */\n'):
            self.expect(self.build(self.at('t'), 'modhost', *SAMPLES), 0, 'Module hello_drv')
            self.assertEqual(self.read('t', SDK, 'exports.keys'), self.read('old/sdk/exports.keys'))
            for name in SAMPLES:
                self.assertEqual(self.bytes_of('t', f'samples/modules/{name}.kwm'), self.bytes_of('old', f'{name}.kwm'))
        with self.edit('include/kw/kw.h', swap=GROWN):
            self.expect(self.build(self.at('t'), 'modhost.sdk'), 0)
            changed = self.changed()
            self.assertEqual({n for n in changed if not n.endswith('_driver_register')}, MUTEX)
            self.assertLess(MUTEX, changed)                                 # and of classes whose part of a driver's data has a mutex
                # 드라이버 데이터 중 클래스 부분에 mutex가 있는 클래스도 해당한다.
            r = self.check('old/hello_drv.kwm', 't/' + SDK, r'kw_mutex_init: declared in another way here',
                           r'kw_mutex_lock: declared in another way here \(0x\w{8}\)\. The module has `.*`, the firmware `.*more uint32',
                           r'kw_mutex_unlock: declared in another way here', 'would not load')
            self.assertEqual(r.count(': import 0x'), 3)
            for name in SAMPLES[1:]:
                self.check(f'old/{name}.kwm', 't/' + SDK)

    def changed(self):
        old = dict(reversed(line.split()[:3:2]) for line in self.read('old/sdk/exports.keys').splitlines()[1:])
        new = self.keys('t')
        self.assertEqual(old.keys(), new.keys())
        return {n for n, key in new.items() if key != old[n]}

    def sizes(self):
        """The size table has the modules, and their limits are those of the board."""
        self.expect(self.build(self.at('t'), 'size-report'), 0, r'ref_m3 \(placeholder\) cortex-m3 modhost ', 'board module file image',
                    *(rf'ref_m3 \(placeholder\) {n} \d+ ' for n in SAMPLES))

    def on_derived_boards(self):
        """A file made for a board loads on a derivative exactly when the keys of its imports agree."""
        far = self.at('far')
        for name, text in (('slow', 'set(KW_BOARD_BASE ref_m3)\nset(KW_BOARD_CONFIG KW_CFG_TICK_HZ=100)\n'),
                           ('fpu', 'set(KW_BOARD_BASE ref_m4f)\nset(KW_CPU_DEFAULT cortex-m4)\n')):
            self.put(os.path.join(far, 'boards', name, 'board.cmake'), text)
        for board in ('ref_m3_r2', 'ref_m3_s', 'slow', 'fpu'):
            self.expect(self.cmake(self.at(board), f'-DKW_BOARD={board}', f'-DKW_EXTRA_ROOTS={far}'), 0)
            self.expect(self.build(self.at(board), 'modhost.sdk'), 0)
        for name in SAMPLES:
            self.check(f'old/{name}.kwm', 'ref_m3_r2/' + SDK)
            self.check(f'old/{name}.kwm', 'ref_m3_s/' + SDK)
            self.check(f'old/{name}.kwm', 'fpu/' + SDK, r'cpu 0x03 \(cortex-m3\), flags 0: the firmware has abi 2, cpu cortex-m4 ')
        self.check('old/hello_drv.kwm', 'slow/' + SDK, r'kw_tick_get: declared in another way here .* The module has `.*KW_CFG_TICK_HZ=1000.*'
                   r'the firmware `.*KW_CFG_TICK_HZ=100,')
        self.check('old/twofile_drv.kwm', 'slow/' + SDK)
        # keys of a released firmware of the base are a gate for the derivative, too
        # 기반 보드에서 출시한 펌웨어의 키는 파생 보드도 통과해야 하는 조건이다.
        released = os.path.join(self.src, 'boards/ref_m3/abi/modhost.keys')
        self.put(released, self.read('old/sdk/exports.keys') + '12345679 func zz_gone\n')
        self.expect(self.cmake(self.at('ref_m3_r2')), 0)
        self.expect(self.build(self.at('ref_m3_r2'), 'modhost.sdk'), 1, r'ref_m3/abi/modhost\.keys: removed: zz_gone')
        # those of a board with another CPU say nothing about a derivative; with the CPU of the board itself they are an error
        # CPU가 다른 보드의 키로는 파생 보드를 판단할 수 없다. 보드 자체와 같은 CPU이면 오류다.
        self.put(os.path.join(self.src, 'boards/ref_m4f/abi/modhost.keys'), 'kwkeys 1 cpu=cortex-m4f tagalg=1\n')
        self.expect(self.cmake(self.at('fpu')), 0, 'for another CPU kind: no ABI gate')
        self.expect(self.cmake(self.at('soft'), '-DKW_BOARD=ref_m4f', '-DKW_CPU=cortex-m4'), 0)
        self.expect(self.build(self.at('soft'), 'modhost.sdk'), 1, 'not comparable')
        for board in ('ref_m3', 'ref_m4f'):
            shutil.rmtree(os.path.join(self.src, 'boards', board, 'abi'))
        self.expect(self.cmake(self.at('t')), 0)

    def outside(self):
        """The SDK alone, copied away, builds a driver and a program; nothing of the source tree is read for them."""
        top = self.at('else where')
        shutil.copytree(self.at('t', SDK), os.path.join(top, 'sdk'))
        for name in ('hello_drv.c', 'counter_app.c'):
            shutil.copy(os.path.join(self.src, 'samples/modules', name), top)
        shutil.copy(os.path.join(self.src, 'doc/examples/flash_read.c'), top)
        self.put(os.path.join(top, 'read_main.c'), '''#include <stdint.h>
int read_named(const char *name, uint8_t buf[16]);
int main(int argc, char **argv)
{
    uint8_t buf[16];
    return read_named(argc > 1 ? argv[1] : "nor0", buf);
}
''')
        self.put(os.path.join(top, 'headers.c'), '''#include <string.h>
#include <kw/drivers/i2c.h>
#include <kw/kw_arch.h>
#include <kw/kw_fs.h>
#include <kw/reg.h>
#include "modhost.h"
#include "mine.h"
int main(int argc, char **argv) { return argc + (int)strlen(argv[0]) + (kw_fs_root() != NULL) + MINE; }
''')
        self.put(os.path.join(top, 'my headers/mine.h'), '#define MINE 3\n')
        self.put(os.path.join(top, 'arm.cmake'), ARM)
        self.put(os.path.join(top, 'CMakeLists.txt'), '''cmake_minimum_required(VERSION 3.21)
project(mine C ASM)
include(sdk/module.cmake)
kw_add_module(hello_drv   SDK sdk SOURCES hello_drv.c)
kw_add_module(counter_app SDK sdk SOURCES counter_app.c)
kw_add_module(read16      SDK sdk SOURCES read_main.c flash_read.c KIND app STACK 1024 PRIO 5 VERSION 1)
kw_add_module(headers     SDK sdk SOURCES headers.c INCLUDES "my headers" KIND app STACK 512 PRIO 5 VERSION 7)
''')
        out = os.path.join(top, 'b')
        self.expect(run(['cmake', '-S', top, '-B', out, '-G', self.generator, '--toolchain', os.path.join(top, 'arm.cmake')]), 0)
        self.expect(self.build(out), 0)
        sdk = os.path.join(top, 'sdk')
        self.check(os.path.join(out, 'read16.kwm'), sdk, built=sdk)
        for name in ('hello_drv', 'counter_app'):
            self.assertEqual(self.bytes_of(out, name + '.kwm'), self.bytes_of('old', name + '.kwm'))
        gcc = os.path.join(top, 'gcc-10.2')                     # a compiler that says it is too old
                                                                # 스스로 버전이 너무 낮다고 알리는 컴파일러
        self.put(gcc, '#!/bin/sh\nexec arm-none-eabi-gcc -U__GNUC__ -D__GNUC__=10 -U__GNUC_MINOR__ -D__GNUC_MINOR__=2 "$@"\n')
        os.chmod(gcc, 0o755)
        self.put(os.path.join(top, 'old.cmake'), ARM.replace('COMPILER arm-none-eabi-gcc)', f'COMPILER "{gcc}")'))
        self.expect(run(['cmake', '-S', top, '-B', out + '-old', '-G', self.generator, '--toolchain', os.path.join(top, 'old.cmake')]), 1,
                    r'is GCC 10\.2\.\d+, which is too old: a module needs arm-none-eabi-gcc 10\.3 or later')
        self.expect(run([sys.executable, '-B', os.path.join(top, 'sdk/kwmod.py'), 'info', '--keys', os.path.join(top, 'sdk/exports.keys'),
                         os.path.join(out, 'headers.kwm')]), 0, 'headers: program, version 7.* prio 5 .* kw_fs_root')
        depends = [os.path.join(folder, f) for folder, _, files in os.walk(out) for f in files if f.endswith(('.d', '.make', '.ninja'))]
        self.assertTrue(depends)
        for path in depends:
            with open(path, encoding='utf-8', errors='replace') as f:
                self.assertNotIn(self.src + '/', f.read(), path)


# Every export with the mutex in its declaration.
# 선언에 mutex가 있는 모든 내보내기 항목
MUTEX = {'kw_mutex_init', 'kw_mutex_lock', 'kw_mutex_unlock', 'kw_cond_wait'}

HOST = '''kw_add_image(xhost COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc libgcc crc module
  SOURCES main.c DT_MODULES xspmi CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 EXPORTS ALL)
kw_add_module(xspmi_drv FIRMWARE xhost SOURCES ${KW_ROOT}/drivers/spmi/xspmi.c xspmi_mod.c INCLUDES ${KW_ROOT}/drivers)
kw_add_module(user      FIRMWARE xhost SOURCES user.c)
'''
MAIN = '''#include <kw/device.h>
#include <kw/kw_module.h>
int main(void);
static uint32_t arena[1024];
int main(void)
{
    kw_kernel_init();
    (void)kw_mod_init(arena, sizeof arena);
    (void)kw_dev_init(0);
    kw_kernel_start();
    return 0;
}
'''
XSPMI = '''#include <kw/device.h>
#include <kw/drivers/spmi.h>
#include <kw/dtcfg/xspmi.h>
#include <kw/kw_module.h>
extern const struct kw_driver kw_drv_xspmi;
static int  start(void) { return kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI); }
static void stop(void)  { (void)kw_driver_unregister(&kw_drv_xspmi); }
KW_MODULE("xspmi", 1, start, stop);
'''
USER = '''#include <kw/device.h>
#include <kw/drivers/spmi.h>
#include <kw/kw_module.h>
static int run(int argc, char **argv)
{
    const struct kw_device *bus = kw_dev_find("spmi0");
    uint8_t v = 0;

    (void)argc;
    (void)argv;
    if (!bus || kw_dev_get(bus) != KW_OK)
        return 1;
    (void)kw_spmi_reg_read(bus, 1, 2, &v);
    kw_dev_put(bus);
    return v;
}
KW_APP("user", 1, run, 512, KW_PRIO_LOWEST / 2);
'''

# A firmware with a flash behind SPI, and a module that writes the declaration of a function by hand which is in no header for it.
# SPI에 플래시가 연결된 펌웨어와 모듈용 헤더 어디에도 없는 함수를 직접 선언한 모듈이다.
THIEF_HOST = '''kw_add_image(fhost COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc libgcc crc module
  SOURCES main.c CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 EXPORTS ALL)
kw_add_module(thief FIRMWARE fhost SOURCES thief.c)
'''
THIEF = '''#include <kw/app.h>
#include <kw/drivers/spi.h>
int %s;
static int steal(int argc, char **argv)
{
    (void)argc;
    return %s(kw_dev_find(argv[0]), 0, 0);
}
KW_APP("thief", 1, steal, 512, KW_PRIO_LOWEST / 2);
'''

# Two firmwares of one board that differ in the ring that is a part of the data of every serial driver, and for the first of them
# a driver (what it does is of no interest here) and a program that uses the class.
# 같은 보드의 펌웨어 두 개가 모든 직렬 드라이버 데이터에 포함되는 링에서 차이가 난다. 첫 펌웨어용으로 드라이버 하나(동작은 여기서
# 중요하지 않음)와 해당 클래스를 쓰는 프로그램을 둔다.
RINGS = '''foreach(ring 0 64)
  kw_add_image(ring${ring} COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc libgcc crc module
    SOURCES main.c CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 KW_CFG_SERIAL_RX_RING=${ring} EXPORTS ALL)
endforeach()
kw_add_module(tty   FIRMWARE ring0 SOURCES tty.c)
kw_add_module(hello FIRMWARE ring0 SOURCES hello.c)
'''
TTY = '''#include <kw/device.h>
#include <kw/drivers/serial.h>
#include <kw/kw_module.h>
struct tty_data { struct kw_serial_port port; uint32_t own; };
static int probe(const struct kw_device *dev) { ((struct tty_data *)dev->data)->own = 1; return KW_OK; }
static const struct kw_driver tty = { .probe = probe };
static int  start(void) { return kw_serial_driver_register(&tty, 1); }
static void stop(void)  { (void)kw_driver_unregister(&tty); }
KW_MODULE("tty", 1, start, stop);
'''
HELLO = '''#include <kw/app.h>
#include <kw/drivers/serial.h>
static int hello(int argc, char **argv)
{
    const struct kw_device *dev = kw_dev_find("uart0");

    (void)argc;
    return dev == NULL ? 1 : kw_serial_write(dev, argv[0], 5);
}
KW_APP("hello", 1, hello, 512, KW_PRIO_LOWEST / 2);
'''


class DriverModule(ModuleBuild):
    """A driver of a class as a module, and a program that uses the class."""

    def test_operations_table(self):
        for name, text in (('CMakeLists.txt', HOST), ('main.c', MAIN), ('xspmi_mod.c', XSPMI), ('user.c', USER)):
            self.put(os.path.join(self.src, 'samples/xspmi', name), text)
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=ref_m3'), 0)
        self.again('xhost', 'xspmi_drv', 'user', exports=1, table=1, module=2, link=1)
        self.assertNotIn('drivers/spmi/xspmi.c', self.read('t/images/xhost/sources.txt'))       # not in the firmware
            # 펌웨어에는 없다.
        sdk = 'images/xhost/sdk'
        shutil.copytree(self.at('t', sdk), self.at('old/sdk'))
        for name in ('xspmi_drv', 'user'):
            shutil.copy(self.at('t/samples/xspmi', name + '.kwm'), self.at('old'))
        header = 'include/kw/drivers/spmi.h'
        operation = '    int (*more)(const struct kw_device *dev);\n'
        for change, file, old, new, imports in (
                ('an operation more in the table of the class', header, 'uint32_t len);\n};', 'uint32_t len);\n' + operation + '};', 1),
                ('a member more in the class part of the data', header, 'struct kw_spmi_bus {\n', 'struct kw_spmi_bus {\n    uint32_t more;\n', 1),
                ('a function more in every driver', 'include/kw/device.h', '    int  (*isr)(', operation + '    int  (*isr)(', 2)):
            with self.subTest(change), self.edit(file, swap=[(old, new)]):
                self.expect(self.build(self.at('t'), 'xhost.sdk'), 0)
                r = self.check('old/xspmi_drv.kwm', 't/' + sdk, r'import 0x\w{8} kw_spmi_driver_register: declared in another way here .*more')
                self.assertEqual(r.count(': import 0x'), imports, r.text)
                self.check('old/user.kwm', 't/' + sdk)              # no program has the table, the class part or a driver in it
                    # 어떤 프로그램에도 테이블, 클래스 부분, 드라이버가 들어 있지 않다.
                self.expect(self.build(self.at('t'), 'xspmi_drv'), 0)
                self.check('t/samples/xspmi/xspmi_drv.kwm', 't/' + sdk)                         # built again it fits
                    # 다시 빌드하면 맞는다.

    def test_option_that_changes_the_class_part(self):
        for name, text in (('CMakeLists.txt', RINGS), ('main.c', MAIN), ('tty.c', TTY), ('hello.c', HELLO)):
            self.put(os.path.join(self.src, 'samples/rings', name), text)
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=ref_m3'), 0)
        self.again('tty', 'hello', 'ring64.sdk', exports=2, module=2)
        own, other = ('t/images/ring%d/sdk' % n for n in (0, 64))
        for name in ('tty', 'hello'):
            self.check(f't/samples/rings/{name}.kwm', own, built=own)
        r = self.check('t/samples/rings/tty.kwm', other, r'kw_serial_driver_register: declared in another way here', built=own)
        self.assertEqual(r.count(': import 0x'), 1, r.text)
        self.check('t/samples/rings/hello.kwm', other, built=own)               # a program has no part of the class in it
            # 프로그램에는 클래스의 어떤 부분도 들어 있지 않다.

    def test_the_door_to_a_flash(self):
        """What the driver of a flash uses to reach its chip select (spi/spi_owner.h) is no function for modules, not even by mistake."""
        folder = os.path.join(self.src, 'samples/thief')
        for name, text in (('CMakeLists.txt', THIEF_HOST), ('main.c', MAIN)):
            self.put(os.path.join(folder, name), text)
        door = 'kw_spi_mem_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)'
        for i, prototype in enumerate((door, 'kw_spi_pass(const struct kw_device *bus, uint32_t cs, uint32_t more)', door.replace('_owner', ''))):
            name = prototype.partition('(')[0]
            self.put(os.path.join(folder, 'thief.c'), THIEF % (prototype, name))
            if i == 0:
                self.expect(self.cmake(self.at('t'), '-DKW_BOARD=ref_m3'), 0)
                self.expect(self.build(self.at('t'), 'fhost'), 0)
                self.assertIn('#define KW_DT_SPI_FLASH_CS 1\n', self.read('t/images/fhost/gen/devicetree_generated.h'))
                keys = self.keys('t', 'fhost')
                self.assertIn('kw_spi_mem_held', keys)
                self.assertEqual({n for n in keys if n in ('kw_spi_mem_owner', 'kw_spi_pass', 'kw_spi_flash_cs')}, set())
            if name == 'kw_spi_mem':                            # a function of the bus, and the same module is one
                                                                # 버스 함수이며 이 모듈도 버스 역할을 한다.
                self.expect(self.build(self.at('t'), 'thief'), 0)
            else:
                self.expect(self.build(self.at('t'), 'thief'), 1, f'undefined reference to `{name}')
        shutil.copytree(self.at('t/images/fhost/sdk'), self.at('real/sdk'))
        # An export line fails, because no header declares the function. One that says it needs none would make a module that no
        # other firmware loads (KW_ENOSYM).
        # 함수를 선언한 헤더가 없어 내보내기 행이 실패한다. 헤더가 필요 없다고 지정하면 다른 어떤 펌웨어도 로드하지 못하는 모듈이
        # 된다(KW_ENOSYM).
        self.put(os.path.join(folder, 'thief.c'), THIEF % (door, 'kw_spi_mem_owner'))
        for line, status, text in (('KW_EXPORT(spi, kw_spi_mem_owner);', 1, 'no included header declares kw_spi_mem_owner'),
                                   ('KW_EXPORT_ATTR(spi, kw_spi_mem_owner, kw_spi_mem_owner, "nodecl");', 0, 'Module thief')):
            with self.edit('drivers/spi/spi_core.c', swap=[('    spi_pass[at] = 0u;\n    return r;\n}\n', f'    spi_pass[at] = 0u;\n    return r;\n}}\n{line}\n')]):
                self.expect(self.build(self.at('t'), 'thief'), status, text)
        self.check('t/samples/thief/thief.kwm', 't/images/fhost/sdk', built='t/images/fhost/sdk')
        self.check('t/samples/thief/thief.kwm', 'real/sdk', 'kw_spi_mem_owner', 'would not load', built='t/images/fhost/sdk')
        # The application of the image itself does link, and the check of its objects says no.
        # 이미지 자체의 앱은 링크되지만 오브젝트 검사에서 거부된다.
        with self.edit('samples/thief/main.c', swap=[('int main(void);\n', f'#include <kw/drivers/spi.h>\nint {door};\nint main(void);\n'),
                                                     ('    kw_kernel_start();\n', '    kw_kernel_start();\n    return kw_spi_mem_owner(0, 0, 0);\n')]):
            self.expect(self.build(self.at('t'), 'fhost'), 1, r'main\.c\.obj calls kw_spi_mem_owner\(\), which only the source of a driver of class "flash"')
        self.expect(self.build(self.at('t'), 'fhost'), 0)

    def test_the_door_to_an_emmc(self):
        """What the eMMC subsystem and its host drivers share (mmc/mmc_owner.h) is nothing for modules, and nothing for the application."""
        folder = os.path.join(self.src, 'samples/thief')
        for name, text in (('CMakeLists.txt', THIEF_HOST.replace('CONFIG ', 'CONFIG KW_CFG_EMMC=1 ')), ('main.c', MAIN)):
            self.put(os.path.join(folder, name), text)
        self.expect(self.cmake(self.at('t'), '-DKW_BOARD=ref_m3'), 0)
        door = 'kw_mmc_owner_request(const struct kw_device *host, void *req)'
        names = ('kw_mmc_owner_request', 'kw_mmc_owner_set_ios', 'kw_mmc_owner_hw_reset', 'kw_mmc_pass', 'kw_mmc_host_lock', 'kw_mmc_host_unlock',
                 'kw_mmc_host_init', 'kw_mmc_hosts', 'kw_emmc_attach', 'kw_emmc_detach', 'kw_emmc_cmd', 'kw_emmc_transfer', 'dw_mshc_api')
        for i, name in enumerate(names):
            self.put(os.path.join(folder, 'thief.c'), THIEF % (f'{name}(const struct kw_device *d, int a, int b)', name))
            if i == 0:
                self.expect(self.build(self.at('t'), 'fhost'), 0)
                keys = self.keys('t', 'fhost')
                self.assertLess({'kw_emmc_read', 'kw_emmc_write', 'kw_emmc_get_status', 'kw_emmc_get_ext_csd'}, set(keys))
                self.assertEqual({n for n in keys if n in names or n.startswith('kw_mmc_')}, set())
            self.expect(self.build(self.at('t'), 'thief'), 1, f'undefined reference to `{name}')
        shutil.copytree(self.at('t/images/fhost/sdk'), self.at('clean/sdk'))
        # As for the flash above: with an export line of its own the module is one that no firmware of ours loads (KW_ENOSYM).
        # 앞의 플래시처럼 자체 내보내기 행이 있으면 우리 펌웨어 중 어느 것도 로드하지 못하는 모듈이 된다(KW_ENOSYM).
        self.put(os.path.join(folder, 'thief.c'), THIEF % (door.replace('void *req', 'int a, int b'), 'kw_mmc_owner_request'))
        end = 'int kw_mmc_owner_set_ios(const struct kw_device *host, const struct kw_mmc_ios *ios)\n'
        for line, status, text in (('KW_EXPORT(mmc, kw_mmc_owner_request);', 1, 'no included header declares kw_mmc_owner_request'),
                                   ('KW_EXPORT_ATTR(mmc, kw_mmc_owner_request, kw_mmc_owner_request, "nodecl");', 0, 'Module thief')):
            with self.edit('drivers/mmc/mmc_core.c', swap=[(end, f'#include <kw/kw_export.h>\n{line}\n{end}')]):
                self.expect(self.build(self.at('t'), 'thief'), status, text)
        self.check('t/samples/thief/thief.kwm', 't/images/fhost/sdk', built='t/images/fhost/sdk')
        self.check('t/samples/thief/thief.kwm', 'clean/sdk', 'kw_mmc_owner_request', 'would not load', built='t/images/fhost/sdk')
        # The application of the image itself does link, and the check of its objects says no: the door, a function behind it, a table.
        # 이미지 자체의 앱은 링크되지만 오브젝트 검사에서 진입점과 그 뒤의 함수, 테이블을 거부한다.
        for prototype, call in ((f'int {door};', 'kw_mmc_owner_request(0, 0)'),
                                ('int kw_emmc_cmd(const struct kw_device *d, uint32_t o, uint32_t a, uint32_t f, uint32_t *r);', 'kw_emmc_cmd(0, 24, 0, 0, 0)'),
                                ('extern const int dw_mshc_api;', '*(const volatile int *)&dw_mshc_api')):
            name = re.search(r'\b(kw_e?mmc_\w+|dw_\w+)', call)[1]
            with self.edit('samples/thief/main.c', swap=[('int main(void);\n', f'#include <kw/device.h>\n{prototype}\nint main(void);\n'),
                                                         ('    kw_kernel_start();\n', f'    kw_kernel_start();\n    return {call};\n')]):
                self.expect(self.build(self.at('t'), 'fhost'), 1, rf'main\.c\.obj uses {name}, which belongs to the eMMC stack')
        self.expect(self.build(self.at('t'), 'fhost'), 0)


class Guide(unittest.TestCase):
    """doc/modules.md is true. In a copy of the tree, in the order of the text: a block marked sh is run with "sh -e"; of a block
    marked console the lines that begin with "$ " are run and must print the lines below them."""

    @classmethod
    def setUpClass(cls):
        with open(os.path.join(ROOT, 'doc/modules.md'), encoding='utf-8') as f:
            cls.text = f.read()

    def test_messages(self):
        """Every message of the two tables is the text of that result code or one of the tool."""
        tool = ''
        for name in ('scripts/kwmod.py', 'scripts/kwmod.ld'):
            with open(os.path.join(ROOT, name), encoding='utf-8') as f:
                tool += re.sub(r'"\s*\n\s*f?"|\{[^{}"]*\}', '', f.read())          # a text over two lines, values inside it
                    # 두 줄에 걸친 텍스트와 그 안의 값
        with open(os.path.join(ROOT, 'lib/utils/kw_err.c'), encoding='utf-8') as f:
            source = f.read()
        texts = ''.join(re.findall(r'"([^"]*)"', source[source.index('text[] ='):source.index('const char *s')])).split('\\0')
        with open(os.path.join(ROOT, 'include/kw/kw_err.h'), encoding='utf-8') as f:
            values = dict(re.findall(r'(?m)^#define (KW_\w+) +\(-(\d+)\)', f.read()))
        part = self.text[self.text.index('\n## 오류와 할 일'):self.text.index('\n## 크기')]
        loading = re.findall(r'(?m)^\| `([^`]+)` \| `(KW_\w+)`', part)
        self.assertEqual(len(loading), 8)
        for text, value in loading:
            self.assertEqual(texts[int(values[value])], text, value)
        rows = [r for r in re.findall(r'(?m)^\| `([^`]+)` \| [^`]', part) if r not in dict(loading)] + ['is exported as data but called as a function']
        self.assertGreater(len(rows), 12)
        for row in rows:
            for piece in row.split('…'):
                self.assertIn(piece.strip(), tool, row)

    def test_commands(self):
        with tempfile.TemporaryDirectory(prefix='kwguide-') as d:
            tree = os.path.join(os.path.realpath(d), 'kw-rtos')
            shutil.copytree(ROOT, tree, ignore=lambda folder, names: [
                n for n in names if n in ('__pycache__', '.git') or (n == 'build' and folder == ROOT)])
            blocks, said = re.findall(r'(?ms)^```(sh|console)\n(.*?)^```$', self.text), ''
            self.assertGreater(len(blocks), 8)
            for kind, text in blocks:
                steps = [(text, None)] if kind == 'sh' else re.findall(r'(?m)^\$ (.*)\n((?:(?!\$ ).*\n)*)', text)
                for script, want in steps:
                    r = run(['sh', '-ec', script], cwd=tree)
                    self.assertEqual(r.status, 0, script[:300] + '\n' + r.text[-3000:])
                    if 'cp -R' in script:                           # the reader does it again with every new SDK
                        # 새 SDK가 나올 때마다 읽는 쪽이 다시 처리한다.
                        self.assertEqual(run(['sh', '-ec', script], cwd=tree).status, 0)
                        self.assertFalse(os.path.exists(os.path.join(d, 'my-modules/sdk/sdk')))
                    if want is not None:
                        self.assertEqual(r.text, want, script)
                    said += r.text
            self.assertRegex(said, r'kw_thread_sleep: declared in another way here .*KW_CFG_TICK_HZ=1000,.*KW_CFG_TICK_HZ=100,')
            self.assertRegex(said, r'counter: program, version 1')


for _generator in base.GENERATORS:
    for _part in (Modhost, DriverModule):
        _name = _part.__name__ + ('Ninja' if _generator == base.NINJA else 'Make')
        globals()[_name] = type(_name, (_part, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
