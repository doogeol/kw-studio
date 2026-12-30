"""What people do to this project, done to a copy of it: a changed fact or option, a new file in the place of an inherited one,
a chip with controllers of its own, an option outside its range, a mistake in the devicetree, the examples of the documents.

usage: test_variants.py CMAKE GENERATOR

It builds BL1 for a target, so it runs once, with the tests of the build machine; without the Arm compiler it is skipped.
"""
import os
import re
import shutil
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path[:0] = [HERE, os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'emu')]
import bl1img                                                   # noqa: E402
import command                                                  # noqa: E402
import stub                                                     # noqa: E402

GCC = shutil.which('arm-none-eabi-gcc')

OWN_SPI = '''/* The SPI controller of a chip. */
#include <kw/driver.h>
#include <kw/drivers/spi.h>
static void ownspi_init(const struct kw_device *dev)
{
    const struct ownspi_cfg *c = dev->cfg;
    wr32(c->base + 0x40, 1);
}
static void ownspi_cs(const struct kw_device *dev, uint32_t on)
{
    const struct ownspi_cfg *c = dev->cfg;
    wr32(c->base + 0x44, on);
}
static uint32_t ownspi_xfer(const struct kw_device *dev, uint32_t tx)
{
    const struct ownspi_cfg *c = dev->cfg;
    wr32(c->base + 0x48, tx);
    return rd32(c->base + 0x48);
}
const struct kw_spi_ops ownspi_api = { .init = ownspi_init, .cs = ownspi_cs, .xfer = ownspi_xfer };
'''
OWN_WATCHDOG = '''/* The watchdog of a chip: a write to 0 serves it, a number of seconds at 4 starts it. */
#include <kw/driver.h>
static void owndog_feed(const struct kw_device *dev)
{
    const struct owndog_cfg *c = dev->cfg;
    wr32(c->base, 1);
}
static int owndog_arm(const struct kw_device *dev, uint32_t s)
{
    const struct owndog_cfg *c = dev->cfg;
    if (s)
        wr32(c->base + 4, s);
    return s != 0;
}
const struct kw_wdt_ops owndog_api = { .feed = owndog_feed, .arm = owndog_arm };
'''
WATCHDOG_NODE = '''&soc { wdt0: watchdog@40060000 { compatible = "own,dog"; reg = <0x40060000 0x1000>; status = "disabled"; }; };
'''
WATCHDOG_USED = '''/ { chosen { kw,watchdog = &wdt0; }; };
&wdt0 { status = "okay"; };
'''
OWN_BINDING = '''{"compatible": "own,%s", "driver": "own%s", "class": "%s", "source": "drivers/%s/own%s.c",
 "cfg": [{"name": "base", "type": "u32", "reg": 0}]}
'''


def run(*arguments):
    """(exit code, output)"""
    return command.run(arguments, env={k: v for k, v in os.environ.items() if k not in ('MAKEFLAGS', 'MAKELEVEL', 'MFLAGS')})


@unittest.skipUnless(GCC, 'no arm-none-eabi-gcc on this machine')
class Variants(unittest.TestCase):
    def setUp(self):
        top = tempfile.mkdtemp(prefix='bl1-variant-')
        self.addCleanup(shutil.rmtree, top, True)
        self.root = os.path.join(top, 'copy')
        self.build = os.path.join(top, 'build')
        shutil.copytree(ROOT, self.root, ignore=lambda _, names: {'build', '.git', '__pycache__'} & set(names))

    def write(self, path, text):
        full = os.path.join(self.root, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, 'w') as f:
            f.write(text)

    def replace(self, path, old, new):
        full = os.path.join(self.root, path)
        with open(full) as f:
            text = f.read()
        self.assertEqual(text.count(old), 1, (path, old))
        self.write(path, text.replace(old, new))
        later = time.time() + 2                         # a file system may count whole seconds
                                                        # 파일 시스템이 초 단위로만 셀 수 있다.
        os.utime(full, (later, later))

    def configure(self, board='ref_m0', status=0):
        found, output = run(CMAKE, '-S', self.root, '-B', self.build, '-G', GENERATOR, '-DKW_BOARD=' + board,
                            '-DCMAKE_TOOLCHAIN_FILE=' + os.path.join(self.root, 'cmake', 'toolchain', 'arm-none-eabi.cmake'))
        self.assertEqual(found != 0, status != 0, output)
        return ' '.join(output.split())                 # CMake breaks the lines of a message
                                                        # CMake는 메시지를 여러 줄로 나눈다

    def make(self):
        return run(CMAKE, '--build', self.build)

    def product(self, name, mode='r'):
        with open(os.path.join(self.build, *name.split('/')), mode) as f:
            return f.read()

    def numbers(self):
        """What a build holds of the version and the size of data RAM: image header, linked file, numbers for the tests."""
        elf = bl1img.Elf(self.product('bl1.elf', 'rb'))
        config = dict(re.findall(r'^@(\w+) (.*)$', self.product('tests/emu/config.txt'), re.M))
        return (bl1img.parse(self.product('bl1.img', 'rb'))['version'], elf.symbol('__stack_top'),
                int(config['version'], 0), int(config['data_size'], 0))

    def test_every_product_follows_a_changed_header(self):
        """The facts and options that the headers hold come from soc.dtsi and board.cmake: a build is enough after a change."""
        self.configure()
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.assertEqual(self.numbers(), (1, 0x20010000, 1, 0x10000))
        self.replace('boards/ref_m0/board.cmake', 'KW_CFG_BL1_VERSION=1)', 'KW_CFG_BL1_VERSION=5)')
        self.replace('soc/kwref_arm/soc.dtsi', 'reg = <0x20000000 0x10000>;', 'reg = <0x20000000 0xE000>;')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.assertEqual(self.numbers(), (5, 0x2000E000, 5, 0xE000))

    def test_a_chip_with_an_spi_controller_of_its_own(self):
        """A driver, its binding, a chip and a board are new files; nothing that exists changes (GUIDE, "A new chip")."""
        self.write('drivers/spi/ownspi.c', OWN_SPI)
        self.write('dts/bindings/spi/ownspi.json', OWN_BINDING % ('spi', 'spi', 'spi', 'spi', 'spi'))
        self.write('soc/chip_x/soc.cmake', 'set(KW_SOC_BASE kwref_arm)\n')
        self.write('soc/chip_x/soc.dtsi', '#include <kwref_arm/soc.dtsi>\n&spi0 { compatible = "own,spi"; /delete-property/ kw,divider; };\n')
        self.write('boards/board_x/board.cmake', 'set(KW_BOARD_BASE ref_m0)\nset(KW_SOC chip_x)\n')
        self.configure('board_x')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        used = set(re.findall(r'^ \.text\.\w*spi_xfer\n? +0x[0-9a-f]+ +0x[0-9a-f]+ \S*?\.dir/(\S+\.c)', self.product('bl1.map'), re.M))
        self.assertEqual(used, {'drivers/spi/ownspi.c'})

    def test_a_chip_with_a_watchdog(self):
        """No board has a watchdog yet, so here is one: BL1 serves it, and starts it for a firmware on trial."""
        self.write('drivers/watchdog/owndog.c', OWN_WATCHDOG)
        self.write('dts/bindings/watchdog/owndog.json', OWN_BINDING % ('dog', 'dog', 'watchdog', 'watchdog', 'dog'))
        self.write('soc/chip_x/soc.cmake', 'set(KW_SOC_BASE kwref_arm)\n')
        self.write('soc/chip_x/soc.dtsi', '#include <kwref_arm/soc.dtsi>\n' + WATCHDOG_NODE)
        self.write('boards/board_x/board.cmake', 'set(KW_BOARD_BASE ref_m0)\nset(KW_SOC chip_x)\n')
        self.write('boards/board_x/board.dts', '#include <ref_m0/board.dts>\n' + WATCHDOG_USED)
        # and another one with the drivers that board_x does not have: the other eMMC host, UART, clock controller
        # 다른 하나는 board_x에 없는 드라이버를 갖춘다. 다른 eMMC 호스트, UART, 클록 컨트롤러다.
        self.write('soc/chip_y/soc.cmake', 'set(KW_SOC_BASE kwref_arm_s)\n')
        self.write('soc/chip_y/soc.dtsi', '#include <kwref_arm_s/soc.dtsi>\n' + WATCHDOG_NODE)
        self.write('boards/board_y/board.cmake', 'set(KW_BOARD_BASE ref_m0_rec)\nset(KW_SOC chip_y)\n')
        self.write('boards/board_y/board.dts', '#include <ref_m0_rec/board.dts>\n' + WATCHDOG_USED +
                   '/ { chosen { kw,clock = &clkc; }; };\n&clkc { kw,pll-hz = <8000000>; status = "okay"; };\n')
        with open(os.path.join(self.root, 'scripts', 'budget.txt'), 'a') as f:
            f.write('watchdog 64 drivers/watchdog/owndog.c\n')
        self.configure('board_x')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        build = stub.Build(self.build, os.path.join(self.build, 'tests', 'emu', 'config.txt'))
        for state, seconds in (('trial', [10]), ('confirmed', [])):
            storage = stub.Storage(build.media[0])
            storage.put(3, stub.firmware(build, 5, state))
            start = stub.Start(build, storage, request=(stub.REQ_MAGIC, 0x0A00, 0xFFFFF5FF))
            writes = []
            start.m.map_mmio(0x40060000, 8, lambda a, n: 0, lambda a, n, v: writes.append((a & 0xFF, v)))
            self.assertEqual(start.run(), 'until', start.m.report('the firmware was not started'))
            self.assertGreater(writes.count((0, 1)), 100)
            self.assertEqual([v for a, v in writes if a == 4], seconds)
            self.assertEqual(start.after()['flags'] & 4, 4 if seconds else 0, 'the block says whether a watchdog runs')
        self.every_wait_serves_the_watchdog('board_x', {'xspi_xfer', 'dw_mshc_read512'})
        shutil.rmtree(self.build)
        self.configure('board_y')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.every_wait_serves_the_watchdog('board_y', {'dwcmshc_read512', 'xuart_putc', 'xuart_getc', 'clkc_init'})

    def every_wait_serves_the_watchdog(self, board, functions):
        elf = bl1img.Elf(self.product('bl1.elf', 'rb'))
        self.assertLessEqual(functions | {'owndog_feed'}, {name for name, *_ in elf.symbols})
        status, output = run(sys.executable, '-B', os.path.join(self.root, 'tests', 'emu', 'test_waits.py'), self.build,
                             os.path.join(self.build, 'tests', 'emu', 'config.txt'), board)
        self.assertEqual(status, 0, output)

    def test_a_new_file_takes_the_place_of_an_inherited_one(self):
        """A derived chip or board gets a file it had from its base before: a build is enough here, too."""
        self.configure('ref_m0_r2')
        old = None
        for path, text in (
                (None, None),
                ('boards/ref_m0_r2/board.dts', '#include <ref_m0/board.dts>\n/ { kw,board-id = <7>; };\n'),
                ('boards/ref_m0_r2/kw_board.h', '#ifndef KW_BOARD_REF_M0_R2_H\n#define KW_BOARD_REF_M0_R2_H\n'
                 '#include <ref_m0/kw_board.h>\n#define board_id() 9u\n#endif\n'),
                ('soc/kwref_arm_r1/kw_soc.h', '#ifndef KW_SOC_KWREF_ARM_R1_H\n#define KW_SOC_KWREF_ARM_R1_H\n'
                 '#include <kwref_arm/kw_soc.h>\n#define soc_emmc_clock_on() wr32(0x40070000u, 1)\n#endif\n')):
            if path:
                self.write(path, text)
            status, output = self.make()
            self.assertEqual(status, 0, output)
            new = self.product('bl1.img', 'rb')
            self.assertNotEqual(new, old, '%s did not reach the image' % path)
            old = new
        self.assertEqual(bl1img.parse(old)['ids'][0], (0x4B01, 7))
        used = self.product('tests/emu/config.txt'), self.product('gen/devicetree_facts.h')
        self.build += '-new'
        self.configure('ref_m0_r2')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.assertEqual(self.product('bl1.img', 'rb'), old, 'a new build directory gives another image')
        self.assertEqual((self.product('tests/emu/config.txt'), self.product('gen/devicetree_facts.h')), used)
        self.build = self.build[:-4]
        os.remove(os.path.join(self.root, 'boards', 'ref_m0_r2', 'board.dts'))
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.assertEqual(bl1img.parse(self.product('bl1.img', 'rb'))['ids'][0], (0x4B01, 1))

    def test_the_examples_of_the_documents(self):
        """The files that GUIDE.md and drivers.md show, a line with the path before each: they build as they are printed."""
        boards = []
        for name in ('GUIDE.md', 'drivers.md'):
            with open(os.path.join(ROOT, 'doc', name)) as f:
                text = f.read()
            for path, body in re.findall(r'^`([\w./-]+\.\w+)`\n\n```\w+\n(.*?)^```$', text, re.M | re.S):
                self.assertFalse(os.path.exists(os.path.join(self.root, path)), path)
                self.write(path, body)
                m = re.fullmatch(r'boards/(\w+)/board\.cmake', path)
                boards += [m.group(1)] if m else []
        self.assertEqual(boards, ['myboard', 'myboard_b', 'newboard', 'userboard', 'spiboard'])
        top = self.build
        for board in boards:
            self.build = os.path.join(top, board)
            self.configure(board)
            status, output = self.make()
            self.assertEqual(status, 0, output)
            self.assertTrue(self.product('bl1.img', 'rb'))
            status, output = run('ctest', '--test-dir', self.build, '--no-tests=error', '--output-on-failure',
                                 '-R', '^tools[.]build$')
            self.assertEqual(status, 0, output)

    def test_options_outside_their_range(self):
        """An option is checked by the compiler, a medium by the generator of the devicetree."""
        self.configure()

        def compile_with(options):
            folders = [os.path.join(self.build, 'gen')]
            folders += [os.path.join(self.root, *p.split('/')) for p in ('soc/kwref_arm', 'boards/ref_m0', 'arch/arm/include', 'include')]
            return run(GCC, '-std=c11', '-mcpu=cortex-m0', '-mthumb', '-fsyntax-only', '-Wall', '-Wextra', '-Werror',
                       *['-I' + f for f in folders], *['-D%s=%s' % o for o in options.items()],
                       os.path.join(self.root, 'subsys', 'boot', 'bl1_main.c'))
        for options in ({}, {'KW_CFG_BL1_TRIALS': 4, 'KW_CFG_BL1_ROUNDS': 1, 'KW_CFG_BL1_TRIAL_WDT_S': 255}):
            self.assertEqual(compile_with(options), (0, ''))
        for name, value in (('KW_CFG_BL1_TRIALS', 0), ('KW_CFG_BL1_TRIALS', 5), ('KW_CFG_BL1_ROUNDS', 0), ('KW_CFG_BL1_TRIAL_WDT_S', 256)):
            status, output = compile_with({name: value})
            self.assertNotEqual(status, 0, (name, value))
            self.assertIn('static assertion failed: "' + name, output)
        self.write('boards/bad/board.cmake', 'set(KW_BOARD_BASE ref_m0)\n')
        board = '#include <ref_m0/board.dts>\n/ { chosen { kw,boot-media = <%d 3>; }; };\n'
        self.write('boards/bad/board.dts', board % 2)
        self.configure('bad')
        self.write('boards/bad/board.dts', board % 4)
        self.assertIn('boards/bad/board.dts:2: error: E14: ', self.configure('bad', status=1))
        self.write('boards/bad/board.dts', '#include <ref_m0/board.dts>\n')
        self.write('boards/bad/board.cmake', 'set(KW_BOARD_BASE ref_m0)\nset(KW_BOARD_CONFIG KW_CFG_BL1_TRAILS=3)\n')
        self.assertIn('kw_config.h has no such option', self.configure('bad', status=1))

    def test_a_clock_controller_without_a_target(self):
        """Its driver would switch the CPU to the PLL and report the clock of the reset."""
        self.write('boards/bad/board.cmake', 'set(KW_BOARD_BASE ref_m0)\n')
        self.write('boards/bad/board.dts', '#include <ref_m0/board.dts>\n&clkc { status = "okay"; };\n'
                   '/ { chosen { kw,clock = &clkc; }; };\n')
        self.configure('bad')
        status, output = self.make()
        self.assertNotEqual(status, 0)
        self.assertIn('needs its target: kw,pll-hz', output)

    def test_the_toolchain_has_to_fit_the_board(self):
        self.assertIn('use cmake/toolchain/riscv.cmake', self.configure('ref_rv32', status=1))
        self.assertIn('unknown board "nope"', self.configure('nope', status=1))


if __name__ == '__main__':
    CMAKE, GENERATOR = sys.argv[1:3]
    del sys.argv[1:3]
    unittest.main()
