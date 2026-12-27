#!/usr/bin/env python3
"""Drivers and classes on derived boards: a board with a flash chip and partitions of its own, a board without a clock controller and
without partitions, and a board that has lost the last device of a class. The sources of kw-rtos stay as they are. Works as
test_build_system.py, whose steps it uses. Needs cmake and arm-none-eabi-gcc; without them the exit status is 77 (skipped)."""
import os
import shutil
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem, run, tree_hash
from tooltest import SCRIPTS

FLASH = '''#include <ref_m3/board.dts>

/* A smaller chip of another maker, with the partition elsewhere. */
&nor0 {
	size = <KB(2048)>;
	spi-rx-bus-width = <1>;
	spi-tx-bus-width = <1>;

	partitions {
		/delete-node/ partition@100000;

		partition@80000 {
			label = "nor-data";
			kw,index = <9>;
			reg = <0x80000 KB(256)>;
		};
	};
};
'''
# A chip whose clocks nobody can switch, with a UART and nothing else, and its board.
# 클록을 전환할 수 없고 UART만 있는 칩과 그 보드다.
GONE = 'clkc uart1 i2c0 spi0 qspi0 emmc_dw emmc_sdhci dma0 wdt0 spmi0 timer0'.split()
PLAIN = {
    'soc/plain/soc.cmake': 'set(KW_SOC_BASE kwref_arm)\n',
    'soc/plain/soc.dtsi': '#define KWREF_CPU_M3\n#include <kwref_arm/soc.dtsi>\n\n' + ''.join(f'/delete-node/ &{n};\n' for n in GONE) +
                          '\n&uart0 {\n\tclocks = <&osc>;\n};\n',
    'boards/plain/board.cmake': 'set(KW_SOC plain)\nset(KW_CPU_DEFAULT cortex-m3)\nset(KW_BOARD_CONFIG ${KW_PROFILE_SMALL} KW_CFG_NUM_CORES=2)\n',
    'boards/plain/budgets.conf': 'image:* load=114688 ram=65472\nmodule:* file=16384 ram=16384\n',
    'boards/plain/board.dts': '/dts-v1/;\n#include "soc.dtsi"\n\n/ {\n\tmodel = "plain";\n\n\tchosen {\n\t\tstdout-path = &uart0;\n\t};\n};\n\n'
                              '&uart0 {\n\tstatus = "okay";\n};\n',
}
APP = '''kw_add_image(plain COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc storage fmt print err
             SOURCES ${KW_ROOT}/samples/two_users/main.c CONFIG KW_CFG_STORAGE=1)
'''
HOST = '''kw_add_image(xhost COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc libgcc crc module storage
             SOURCES main.c CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 KW_CFG_STORAGE=1 EXPORTS ALL)
kw_add_module(feeder FIRMWARE xhost SOURCES feeder.c)
kw_add_module(reader FIRMWARE xhost SOURCES reader.c)
'''
MAIN = '''#include <kw/kw.h>
#include <kw/kw_module.h>
static uint32_t arena[1024];
int main(void);
int main(void)
{
    kw_kernel_init();
    if (kw_mod_init(arena, sizeof(arena)) == KW_OK)
        (void)kw_mod_load(arena, 0, 0, NULL);
    kw_kernel_start();
    return 0;
}
'''
PROGRAM = '''#include <kw/app.h>
#include <kw/device.h>
#include <kw/drivers/%s.h>
static int run(int argc, char **argv)
{
    const struct kw_device *dev = kw_dev_find(argv[0]);

    (void)argc;
    return dev == NULL ? KW_ENODEV : %s;
}
KW_APP("%s", 1, run, 512, KW_PRIO_LOWEST / 2);
'''


class Derived(BuildSystem):
    builds = False

    def far(self, files):
        """Chips and boards outside the tree. Returns the argument that makes them known."""
        for name, text in files.items():
            self.put(self.at('far', name), text)
        return f'-DKW_EXTRA_ROOTS={self.at("far")}'

    def test_flash_and_partitions_of_the_board(self):
        roots = self.far({'boards/other_flash/board.cmake': 'set(KW_BOARD_BASE ref_m3)\n', 'boards/other_flash/board.dts': FLASH})
        before = tree_hash(self.src)
        self.expect(self.cmake(self.at('flash'), '-DKW_BOARD=other_flash', roots), 0, 'board ref_m3 <- other_flash')
        self.expect(self.build(self.at('flash'), 'two_users'), 0)
        made = self.read('flash/images/two_users/gen/devicetree_generated.c')
        self.assertRegex(made, r'\.start = 0x00080000u, \.count = 0x00040000u,')        # start and length of nor-data
            # nor-data의 시작 위치와 길이
        self.assertRegex(made, r'\.size = 0x00200000u')
        self.assertEqual(tree_hash(self.src), before, 'a build changed the source tree')

    def test_no_clock_controller_and_no_partitions(self):
        roots, folder = self.far(PLAIN), os.path.join(self.src, 'samples', 'plain')
        self.put(os.path.join(folder, 'CMakeLists.txt'), APP)
        self.expect(self.cmake(self.at('plain'), '-DKW_BOARD=plain', roots), 0)
        self.expect(self.build(self.at('plain'), 'plain'), 0)
        sources = self.read('plain/images/plain/sources.txt')
        self.assertIn('/drivers/serial/xuart.c', sources)
        for gone in ('/drivers/clock/', '/drivers/flash/', '/drivers/spi/'):
            self.assertNotIn(gone, sources)

    def test_last_device_of_a_class(self):
        """ref_m3_s has no watchdog: its firmware with every group links, and a program that feeds one is refused before it is loaded."""
        folder = os.path.join(self.src, 'samples', 'xhost')
        for name, text in (('CMakeLists.txt', HOST), ('main.c', MAIN), ('feeder.c', PROGRAM % ('watchdog', 'kw_wdt_feed(dev)', 'feeder')),
                           ('reader.c', PROGRAM % ('serial', 'kw_serial_write(dev, argv[0], 1)', 'reader'))):
            self.put(os.path.join(folder, name), text)
        self.expect(self.cmake(self.at('whole'), '-DKW_BOARD=ref_m3'), 0)
        self.expect(self.build(self.at('whole'), 'xhost.sdk', 'feeder', 'reader'), 0)
        self.expect(self.cmake(self.at('part'), '-DKW_BOARD=ref_m3_s'), 0)
        self.expect(self.build(self.at('part'), 'xhost'), 0)
        self.assertNotIn('/drivers/watchdog/', self.read('part/images/xhost/sources.txt'))
        keys = [self.at(t, 'images/xhost/sdk/exports.keys') for t in ('whole', 'part')]
        for module, status, says in (('reader', 0, 'reader.kwm: ok'), ('feeder', 1, 'kw_wdt_feed')):
            self.expect(run([sys.executable, '-B', os.path.join(SCRIPTS, 'kwmod.py'), 'check', '--keys', keys[1], '--built', keys[0],
                             self.at('whole/samples/xhost', module + '.kwm')]), status, says)


for _generator in base.GENERATORS:
    _name = 'Derived' + ('Ninja' if _generator == base.NINJA else 'Make')
    globals()[_name] = type(_name, (Derived, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
