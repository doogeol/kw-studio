"""What people do to this project, done to a copy of it: a changed header, a chip with controllers of its own, an option
outside its range.

usage: test_variants.py CMAKE GENERATOR

It builds BL1 for a target, so it runs once, with the tests of the build machine; without the Arm compiler it is skipped.
"""
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import bl1img                                                   # noqa: E402

GCC = shutil.which('arm-none-eabi-gcc')

OWN_SPI = '''/* The SPI controller of this chip: the three functions of bl1.h. */
#include <bl1.h>
void spi_init(void) { wr32(KW_CHIP_SPI_BASE + 0x40, 1); }
void spi_cs(uint32_t on) { wr32(KW_CHIP_SPI_BASE + 0x44, on); }
uint32_t spi_xfer(uint32_t tx) { wr32(KW_CHIP_SPI_BASE + 0x48, tx); return rd32(KW_CHIP_SPI_BASE + 0x48); }
'''


def run(*command):
    """(exit code, output); what takes too long is ended with everything it has started."""
    env = {k: v for k, v in os.environ.items() if k not in ('MAKEFLAGS', 'MAKELEVEL', 'MFLAGS')}
    p = subprocess.Popen(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace',
                         start_new_session=True)
    try:
        output = p.communicate(timeout=300)[0]
    except BaseException:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        raise
    return p.returncode, output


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
        os.utime(full, (later, later))

    def configure(self, chip='kwc1', board='kwb1'):
        status, output = run(CMAKE, '-S', self.root, '-B', self.build, '-G', GENERATOR, '-DKW_CHIP=' + chip, '-DKW_BOARD=' + board,
                             '-DCMAKE_TOOLCHAIN_FILE=' + os.path.join(self.root, 'cmake', 'arm-none-eabi.cmake'))
        self.assertEqual(status, 0, output)

    def make(self):
        return run(CMAKE, '--build', self.build)

    def product(self, name, mode='r'):
        with open(os.path.join(self.build, *name.split('/')), mode) as f:
            return f.read()

    def numbers(self):
        """What a build holds of the version and the size of data RAM: image header, linked file, numbers for the tests."""
        elf = bl1img.Elf(self.product('bl1.elf', 'rb'))
        config = dict(re.findall(r'^@(\w+) (.*)$', self.product('tests/sim/config.txt'), re.M))
        return (bl1img.parse(self.product('bl1.img', 'rb'))['version'], elf.symbol('__stack_top'),
                int(config['version'], 0), int(config['data_size'], 0))

    def test_every_product_follows_a_changed_header(self):
        self.configure()
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.assertEqual(self.numbers(), (1, 0x20010000, 1, 0x10000))
        self.replace('boards/kwb1/board.h', '#define KW_BL1_VERSION     1 ', '#define KW_BL1_VERSION     5 ')
        self.replace('chips/kwc1/chip.h', '#define KW_CHIP_DATA_SIZE     0x00010000', '#define KW_CHIP_DATA_SIZE     0x0000E000')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        self.assertEqual(self.numbers(), (5, 0x2000E000, 5, 0xE000))

    def test_a_chip_with_an_spi_controller_of_its_own(self):
        """Nothing outside the directory of the chip changes (GUIDE, "A new chip")."""
        self.write('chips/ownspi/chip.cmake', 'set(KW_CHIP_BASE kwc1)\nset(KW_SPI chip)\nset(KW_CHIP_SOURCES spi.c)\n')
        self.write('chips/ownspi/chip.h', '#ifndef KW_CHIP_OWNSPI_H\n#define KW_CHIP_OWNSPI_H\n#include "../kwc1/chip.h"\n#endif\n')
        self.write('chips/ownspi/spi.c', OWN_SPI)
        self.configure(chip='ownspi')
        status, output = self.make()
        self.assertEqual(status, 0, output)
        used = set(re.findall(r'^ \.text\.spi_xfer\n? +0x[0-9a-f]+ +0x[0-9a-f]+ \S*?(\w+/\w+/?\w*\.c)', self.product('bl1.map'), re.M))
        self.assertEqual(used, {'chips/ownspi/spi.c'})

    def test_options_outside_their_range(self):
        def compile_with(options):
            lines = ''.join('#undef %s\n#define %s %s\n' % (name, name, value) for name, value in options.items())
            self.write('boards/bad/board.h', '#include "../kwb1/board.h"\n' + lines)
            folders = [os.path.join(self.root, *p) for p in (('boards', 'bad'), ('chips', 'kwc1'), ('src',))]
            return run(GCC, '-std=c11', '-mcpu=cortex-m0', '-mthumb', '-fsyntax-only', '-Wall', '-Wextra', '-Werror',
                       *['-I' + f for f in folders], os.path.join(self.root, 'src', 'bl1_dev.c'))
        for options in ({}, {'KW_BL1_TRIALS': 4, 'KW_BL1_ROUNDS': 1, 'KW_BL1_TRIAL_WDT_S': 255, 'KW_BL1_EMMC': 2}):
            self.assertEqual(compile_with(options), (0, ''))
        for name, value in (('KW_BL1_TRIALS', 0), ('KW_BL1_TRIALS', 5), ('KW_BL1_ROUNDS', 0), ('KW_BL1_TRIAL_WDT_S', 256),
                            ('KW_BL1_EMMC', 3)):
            status, output = compile_with({name: value})
            self.assertNotEqual(status, 0, (name, value))
            self.assertIn('static assertion failed: "' + name, output)


if __name__ == '__main__':
    CMAKE, GENERATOR = sys.argv[1:3]
    del sys.argv[1:3]
    unittest.main()
