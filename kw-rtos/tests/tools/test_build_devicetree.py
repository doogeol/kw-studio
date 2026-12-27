#!/usr/bin/env python3
"""The devicetree step of the build system: what stops a configure run, what is built again after a change, chips and
boards outside the tree with bindings and drivers of their own. Works on copies of the tree, as test_build_system.py,
whose steps it uses. Needs cmake and arm-none-eabi-gcc; without them the exit status is 77 (skipped)."""
import os
import re
import shutil
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem, tree_hash

BUILD = 'tests/build/CMakeLists.txt'        # a set or a call for one case is appended here
                                            # 여기에 사례 하나의 설정이나 호출을 덧붙인다.
BOARD, UART = 'boards/ref_m3/board.dts', 'dts/bindings/serial/xuart.json'


class Refused(BuildSystem):
    """The configure run stops, and the line of the generator is in the message as it was written."""
    boards, builds = ('ref_m3', 'emu_m0'), False

    def test_mistakes_in_a_board(self):
        for old, new, pattern in (
                ('current-speed = <115200>;', 'curent-speed = <115200>;',
                 r"devicetree of \w+: \S*boards/ref_m3/board\.dts:\d+: error: property 'curent-speed' of /soc/serial@40001000 is not known "
                 r"to the binding of \"kw,placeholder-uart\" \(did you mean 'current-speed'\?\)"),
                ('current-speed = <115200>;', 'current-speed = <SPEED>;', r"board\.dts:\d+: error: unexpected 'SPEED' in a cell list"),
                ('#include "soc.dtsi"', '#include "sok.dtsi"', r"board\.dts:\d+:\d+: fatal error: '?sok\.dtsi"),
                ('#define KWREF_CPU_M3', '#define KWREF_CPU_M7F', r'soc\.dtsi:\d+:\d*:? *error: #error .*this chip has a Cortex-M3'),
                ('#include "soc.dtsi"', '#include "soc.dtsi"\n&cpu0 { compatible = "arm,cortex-m7"; };\n&cpu1 { compatible = "arm,cortex-m7"; };',
                 r'/cpus describes "arm,cortex-m7", the board builds for "arm,cortex-m3" \(KW_CPU=cortex-m3\)')):
            with self.subTest(new), self.edit(BOARD, swap=[(old, new)]):
                self.refuse(pattern, 'ref_m3')
        self.expect(self.configure('ref_m3'), 0)

    def test_board_without_a_devicetree(self):
        path = os.path.join(self.src, 'boards/emu_m0/board.dts')
        with open(path, encoding='utf-8') as f:
            text = f.read()
        os.remove(path)
        try:
            self.refuse(r'no board\.dts in \S*/boards/emu_m0: the memory map of an image comes from the devicetree', 'emu_m0')
        finally:
            self.put(path, text)

    def test_overlay(self):
        call = 'kw_add_objects(chk_overlay COMPONENTS kernel DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/more.dts)\n'
        more = os.path.join(self.src, 'tests/build/more.dts')
        with self.edit(BUILD, append=call):
            self.put(more, '&uart0 {\n\tcurrent-speed = <(KB(1) * 9)>;\n};\n')           # a macro of the board file
                # 보드 파일의 매크로
            self.expect(self.configure('ref_m3'), 0)
            self.assertIn('.baud = 9216u,', self.read('ref_m3/images/chk_overlay/gen/devicetree_generated.c'))
            self.assertIn('.baud = 115200u,', self.read('ref_m3/images/smp_demo/gen/devicetree_generated.c'))
            self.put(more, '\n&uart0 {\n\tcurent-speed = <9600>;\n};\n')
            self.refuse(r"devicetree of chk_overlay: \S*tests/build/more\.dts:3: error: property 'curent-speed'", 'ref_m3')
        os.remove(more)

    def test_mistake_in_a_binding(self):
        with self.edit(UART, swap=[('"default": 115200', '"defualt": 115200')]):
            self.refuse(r"devicetree of the bindings: error: dts/bindings/serial/xuart\.json: unknown key 'defualt'", 'ref_m3')

    def test_a_set_without_a_board_file_sees_nothing_of_the_set_before(self):
        names = 'KW_DT_NUM_CPUS KW_DT_CPU_COMPATIBLE KW_DT_CODE_RAM_SIZE KW_DT_DRIVERS KW_DT_DRIVER_SOURCES KW_DT_PLACEHOLDER'.split()
        show = 'message(STATUS "%s: ' + ' '.join('[${%s}]' % n for n in names) + '")\n'
        with self.edit(BUILD, append='kw_chain_file(BOARD board.dts dts)\nkw_dts_generate(dt_one BOARD_DTS ${dts} MODULES xspmi)\n'
                       + show % 'one' + 'kw_dts_generate(dt_two)\n' + show % 'two'):
            r = self.configure('ref_m3')
            self.expect(r, 0, r'one: \[2\] \[arm,cortex-m3\] \[0x00020000\] \[clk_reg;xuart;.*\] \[clock/clk_reg\.c;.*\] \[1\]')
            self.assertIn('two: [0] [] [] [] [] [0]', r.text)
        with self.edit(BUILD, append='kw_dts_generate(dt_bad ROOTS uart0)\n'):
            self.refuse(r'kw_dts_generate\(dt_bad\): unknown argument: ROOTS;uart0', 'ref_m3')


class Rebuilt(BuildSystem):
    """smp_demo has a configured devicetree of its own: its tables are one object."""
    boards = ('ref_m3',)

    def again(self, name, configured, objects):
        with self.subTest(name):
            r = self.build(self.at('ref_m3'), 'smp_demo')
            self.expect(r, 0)
            self.assertEqual((r.count('-- Generating done') > 0, r.count('Building C object')), (configured, objects), r.text[-2000:])

    def test_counts(self):
        tree = self.at('ref_m3')
        self.expect(self.cmake(tree, '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'), 0)
        everything = self.compiled('ref_m3', 'smp_demo(?=[.])')
        self.again('first build', False, everything)
        self.again('nothing changed', False, 0)
        path = os.path.join(self.src, UART)
        self.tick()
        os.utime(path)
        self.again('a binding with the same content', True, 0)
        with open(os.path.join(self.src, BOARD), encoding='utf-8') as f:
            board = f.read()
        self.put(os.path.join(self.src, BOARD), board.replace('<115200>', '<9600>'))
        self.again('one property', True, 1)
        self.assertIn('.baud = 9600u,', self.read('ref_m3/images/smp_demo/gen/devicetree_generated.c'))
        self.put(os.path.join(self.src, 'soc/kwref_arm/soc.dtsi'), '\n' + self.read('src/soc/kwref_arm/soc.dtsi'))     # where smp_demo's devices are
            # smp_demo의 장치가 있는 곳
        self.again('a line number in a comment', True, 1)
        with open(path, encoding='utf-8') as f:
            text = f.read()
        self.put(path, text.replace('"default": 115200', '"default": 115200, "doc": "bits per second"'))
        self.again('a text in a binding', True, 0)
        # A fact is part of the options' surroundings: everything of the image looks at it.
        # 해당 정보는 옵션이 적용되는 환경의 일부라 이미지 전체가 참조한다.
        self.put(os.path.join(self.src, BOARD), board + '&data_ram {\n\treg = <0x20000000 0xc000>;\n};\n')
        self.again('the size of the memory', True, everything)

    def test_mistake_and_repair(self):
        self.expect(self.build(self.at('ref_m3'), 'smp_demo'), 0)
        for name, old, new in ((BOARD, 'current-speed', 'curent-speed'), (UART, '"header"', '"haeder"'),
                               ('soc/kwref_arm/soc.dtsi', 'interrupts = <1 2>;', 'interrupts = <1>;')):
            with self.subTest(name):
                with self.edit(name, swap=[(old, new)]):
                    self.expect(self.build(self.at('ref_m3'), 'smp_demo'), 1, r' error: ')
                self.expect(self.build(self.at('ref_m3'), 'smp_demo'), 0)


class Derived(BuildSystem):
    """Chips, boards, bindings and drivers in a directory outside the tree (KW_EXTRA_ROOTS)."""

    def far(self, files, name='far'):
        root = self.at(name)
        for name, text in files.items():
            self.put(os.path.join(root, name), text)
        return root

    def test_chip_with_a_driver_of_its_own(self):
        uart = self.read('src/tests/devicetree/acme_uart.c')
        far = self.far({
            'soc/acme1/soc.cmake': 'set(KW_SOC_BASE kwref_arm)\n',
            'soc/acme1/soc.dtsi': '#include <kwref_arm/soc.dtsi>\n\n/delete-node/ &uart0;\n&{/soc} {\n\tuart0: serial@40020000 {\n\t\tcompatible = "acme,uart";\n'
                                  '\t\treg = <0x40020000 0x100>;\n\t\tinterrupts = <1 2>;\n\t\tclocks = <&clkc 1>;\n\t\tstatus = "disabled";\n\t};\n};\n',
            'boards/gadget/board.cmake': 'set(KW_BOARD_BASE ref_m3)\nset(KW_SOC acme1)\n',
            'dts/bindings/serial/acme_uart.json': '{"compatible": "acme,uart", "driver": "acme_uart", "class": "serial",\n "sources": ["serial/acme_uart.c"],'
                                                  ' "header": "serial/acme_uart.h",\n "data": "struct acme_uart_data", "isr": true,\n "fields": ['
                                                  '{"name": "res", "type": "res"},\n  {"name": "baud", "type": "u32", "prop": "current-speed"}]}\n',
            'drivers/serial/acme_uart.h': '#include <kw/drivers/serial.h>\nstruct acme_uart_data { struct kw_serial_port port; };\n',
            'drivers/serial/acme_uart.c': uart})
        before, tree = tree_hash(self.src), self.at('gadget')
        self.expect(self.cmake(tree, '-DKW_BOARD=gadget', f'-DKW_EXTRA_ROOTS={far}'), 0, 'board ref_m3 <- gadget, SoC kwref_arm <- acme1')
        self.expect(self.build(tree, 'smp_demo'), 0, r'acme_uart\.c\.obj')
        sources = self.read('gadget/images/smp_demo/sources.txt').split('\n')
        self.assertIn(os.path.join(far, 'drivers/serial/acme_uart.c'), sources)
        self.assertFalse([s for s in sources if s.endswith('/xuart.c')])
        generated = 'gadget/images/smp_demo/gen/devicetree_generated.c'
        # The board file of the base finds the soc.dtsi of the derived chip.
        # 기반 보드 파일이 파생 칩의 soc.dtsi를 찾는다.
        self.assertRegex(self.read(generated), r'serial@40020000 +\(\S*soc/acme1/soc\.dtsi:\d+\) +"acme,uart"')
        self.assertEqual(tree_hash(self.src), before, 'a build changed the source tree')

        # Files that the derivative gets later, without a configure run by hand.
        # 수동으로 다시 구성하지 않아도 파생 대상에 나중에 추가되는 파일이다.
        self.put(os.path.join(far, 'boards/gadget/board.dts'), '#include <ref_m3/board.dts>\n&uart0 {\n\tcurrent-speed = <300>;\n};\n')
        r = self.build(tree, 'smp_demo')
        self.expect(r, 0, 'Building C object')
        self.assertIn('.baud = 300u,', self.read(generated))
        self.put(os.path.join(far, 'dts/bindings/serial/second.json'), '{"compatible": "acme,uart", "driver": "second", "class": "serial"}\n')
        self.expect(self.build(tree, 'smp_demo'), 1, r'compatible "acme,uart" has two bindings')

    def test_files_that_the_base_or_the_generator_reads(self):
        """A header of its own in the place of one that the soc.dtsi of the base reads, and a file read with /include/."""
        clocks = self.read('src/soc/kwref_arm/kwref_clocks.h')
        speed = '&uart0 {\n\tcurrent-speed = <%d>;\n};\n'
        far = self.far({'soc/clk42/soc.cmake': 'set(KW_SOC_BASE kwref_arm)\n',
                        'boards/inc/board.cmake': 'set(KW_BOARD_BASE ref_m3)\nset(KW_SOC clk42)\n',
                        'boards/inc/board.dts': '#include <ref_m3/board.dts>\n/include/ "more/speed.txt"\n', 'boards/inc/more/speed.txt': speed % 9600}, 'far_files')
        tree, generated = self.at('inc'), 'inc/images/smp_demo/gen/devicetree_generated.c'
        self.expect(self.cmake(tree, '-DKW_BOARD=inc', f'-DKW_EXTRA_ROOTS={far}'), 0)
        self.assertIn('.baud = 9600u,', self.read(generated))
        self.assertNotIn('.clk = { &kw_dev_clkc, 42u }', self.read(generated))
        self.expect(self.check_configured(tree), 0)
        self.tick()
        self.put(os.path.join(far, 'boards/inc/more/speed.txt'), speed % 19200)
        r = self.check_configured(tree)
        self.expect(r, 0)
        self.assertIn('.baud = 19200u,', self.read(generated), r.text[-1000:])
        self.put(os.path.join(far, 'soc/clk42/soc.dtsi'), '#include <kwref_arm/soc.dtsi>\n/delete-node/ &{/soc/clock-controller@40000000/clock@1};\n'
                 '&clkc {\n\tclock@2a {\n\t\treg = <KWREF_CLK_UART0>;\n\t\tkw,parent = <KWREF_CLK_BUS>;\n\t};\n};\n')
        self.put(os.path.join(far, 'soc/clk42/kwref_clocks.h'), re.sub(r'(#define KWREF_CLK_UART0 +)\d+', r'\g<1>42', clocks))
        self.expect(self.check_configured(tree), 0)
        self.assertIn('.clk = { &kw_dev_clkc, 42u }', self.read(generated))

    def test_firmware_without_the_driver_model(self):
        tree = self.at('plain')
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m3', '-Dsmp_demo_KW_CFG_DRIVER_MODEL=0'), 0)
        self.expect(self.build(tree, 'smp_demo'), 0)
        drivers = [s for s in self.read('plain/images/smp_demo/sources.txt').split('\n') if '/drivers/' in s]
        self.assertEqual([s for s in drivers if not s.endswith('/block/ramdisk.c')], [])
        self.assertTrue([s for s in self.read('plain/images/smp_demo_lto/sources.txt').split('\n') if s.endswith('/drivers/clock/clk_reg.c')])

    def test_tick_that_nothing_makes(self):
        """The tick is to come from a timer device, but neither the chip nor the board knows one: no image that stands still."""
        tree = self.at('tick')
        self.expect(self.cmake(tree, '-DKW_BOARD=ref_m3', '-Dsmp_demo_KW_CFG_TICK_FROM_SYSTIMER=1', '-Dsmp_demo_KW_CFG_NUM_CORES=1',
                               '-Dsmp_demo_KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP'), 0)
        self.expect(self.build(tree, 'smp_demo'), 1, r'must define kw_soc_clock_start\(\).*must name the device of the tick, /chosen/kw,system-timer')


for _generator in base.GENERATORS:
    for _part in (Refused, Rebuilt, Derived):
        _name = _part.__name__ + ('Ninja' if _generator == base.NINJA else 'Make')
        globals()[_name] = type(_name, (_part, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (base.GENERATORS and shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        print('skipped: needs cmake, make or ninja, and arm-none-eabi-gcc')
        sys.exit(77)
    unittest.main()
