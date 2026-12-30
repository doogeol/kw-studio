"""Compile checks of drivers/core/kw_device.c and kw_irq.c with the devicetree of a board: every Arm CPU kind, numbers of
cores, with and without loadable drivers, a board without devices; configurations that must not compile; code sizes."""
import os
import re
import subprocess
import sys
import unittest

import test_driver_headers as headers
from tooltest import ROOT

sys.path.insert(0, os.path.join(ROOT, 'tests', 'devicetree'))
import dt_run                                                                                           # noqa: E402

SOURCES = ('drivers/core/kw_device.c', 'drivers/core/kw_irq.c')
MODULES = ('-DKW_CFG_MODULES=1', '-DKW_CFG_DRIVER_MODULES=1')
PROGRAMS = ('-DKW_CFG_MODULES=1', '-DKW_CFG_DRIVER_MODULES=0')          # programs, but no loadable driver
    # 프로그램은 있지만 로드 가능한 드라이버는 없다.
NO_MODULES = ('-DKW_CFG_MODULES=0', '-DKW_CFG_DRIVER_MODULES=0')
cores = headers.cores


class Core(headers.Compile):
    def tree(self, name, *args, inputs=()):
        """-I options for the generated files of ref_m3 (args for kwdtgen.py; inputs: overlays), or of a board without
        devices (None)."""
        out, include = self.path(name), self.path('include')
        if not os.path.isdir(include):
            dt_run.headers(include)
        if args == (None,):
            bindings = os.path.join(ROOT, 'dts', 'bindings')
            dt_run.must([*dt_run.TOOL, 'board', '--image', name, '--source-dir', ROOT, '-b' + bindings, '-o', out])
        else:
            dt_run.generate(out, [os.path.join(ROOT, 'boards', 'ref_m3', 'board.dts'), *inputs], dt_run.search_path(['kwref_arm'], ['ref_m3']),
                            '--image', name, *args)
        return [f'-I{out}', f'-I{include}', f'-I{os.path.join(ROOT, "drivers")}']

    def both(self, kind, *flags):
        for source in SOURCES:
            self.accepted(kind, source, *flags)

    def test_configurations(self):
        builtin, loadable = self.tree('builtin'), self.tree('loadable', '--modules', 'xspmi')
        for kind in (*headers.ARM, 'host'):
            with self.subTest(kind=kind):
                for n in (1, 2, 4):
                    self.both(kind, *builtin, *cores(n), *NO_MODULES)
                    self.both(kind, *builtin, *cores(n), *PROGRAMS)
                    self.both(kind, *builtin, *cores(n), *MODULES)
                    self.both(kind, *loadable, *cores(n), *MODULES)
                self.both(kind, *loadable, *MODULES, '-DKW_CFG_DRIVER_DEBUG=1')
                self.both(kind, *builtin, '-DKW_CFG_DRIVER_MODEL=0', '-DKW_CFG_DRIVER_MODULES=0')

    def test_board_without_devices(self):
        """Also with -O2, where GCC follows a result through more of the file and warns more."""
        empty = self.tree('empty', None)
        for kind in (*headers.ARM, 'host'):
            for level in ('-Os', '-O2'):
                self.both(kind, *empty, level, *NO_MODULES)
                for modules in (PROGRAMS, MODULES):
                    self.both(kind, *empty, level, *modules)

    def test_refused_configurations(self):
        """What would end as devices that never work is an error of the compiler."""
        builtin, loadable = self.tree('builtin'), self.tree('loadable', '--modules', 'xspmi')
        empty = self.tree('empty', None)
        other_core = [*cores(2), '-DKW_CFG_IRQ_CORE=1']
        self.rejected('cortex-m3', SOURCES[0], 'KW_CFG_IRQ_CORE != 0: early devices are probed on the boot core',
                      *builtin, *other_core)
        self.both('cortex-m3', *empty, *other_core)                             # no early device
            # 조기 초기화 장치가 없다.
        self.both('cortex-m3', *builtin, *other_core, '-DKW_CFG_DRIVER_MODEL=0', '-DKW_CFG_DRIVER_MODULES=0')
        self.rejected('cortex-m3', SOURCES[0], 'has devices for loadable drivers', *loadable, *PROGRAMS)

    def test_layouts_without_a_key(self):
        """A structure in the configuration of a driver that no key covers: another order of its members, which leaves the size,
        reminds of SIG_VERSION."""
        loadable = self.tree('loadable', '--modules', 'xspmi')
        with open(os.path.join(ROOT, 'include/kw/device.h'), encoding='utf-8') as f:
            text = f.read()
        for members in (r'    uintptr_t base;.*\n', r'    const struct kw_device \*dev;    /\* clock.*\n(?: {8}.*\n)*'):
            new, n = re.subn(rf'({members})((?:    [^}}].*\n)+)', r'\2\1', text, count=1)
            self.assertEqual(n, 1)
            self.write('swapped/kw/device.h', new)
            self.rejected('cortex-m3', SOURCES[0], 'driver module ABI changed: bump SIG_VERSION', '-I' + self.path('swapped'), *loadable, *MODULES)
        self.accepted('cortex-m3', SOURCES[0], *loadable, *MODULES)

    def test_handler_stack(self):
        """One priority level of device lines on 512 bytes, 640 with a device as system timer; 216 for each further one, 288
        with the FPU. Arm only: the handlers of RISC-V do not nest, and the host has other stacks."""
        second = self.write('second.overlay.dts', '&emmc_dw { interrupts = <5 1>; };\n')
        timer = self.write('timer.overlay.dts', '/ { chosen { kw,system-timer = &timer0; }; };\n&timer0 { kw,always-on; };\n')
        one, two = self.tree('one'), self.tree('two', inputs=[second])
        ticks = self.tree('ticks', inputs=[timer])
        for kind, flags, least in (
                ('cortex-m3', one, 512), ('cortex-m0', one, 512), ('cortex-m4f', one, 512), ('cortex-m3', ticks, 640),
                ('cortex-m3', two, 728), ('cortex-m0', two, 728), ('cortex-m4', two, 728), ('cortex-m4f', two, 800)):
            with self.subTest(kind=kind, least=least):
                self.accepted(kind, SOURCES[1], *flags, *NO_MODULES, f'-DKW_CFG_HANDLER_STACK_SIZE={least}')
                self.rejected(kind, SOURCES[1], 'handler stack: 512 B .640 with kw,system-timer. hold one priority level',
                              *flags, *NO_MODULES, f'-DKW_CFG_HANDLER_STACK_SIZE={least - 8}')
        for kind in ('rv32imc', 'host'):
            self.accepted(kind, SOURCES[1], *two, *NO_MODULES, '-DKW_CFG_HANDLER_STACK_SIZE=512')
        # without the driver model there is no handler of a device
        # 드라이버 모델이 없으면 장치 핸들러도 없다.
        self.accepted('cortex-m3', SOURCES[1], *two, '-DKW_CFG_DRIVER_MODEL=0', *NO_MODULES, '-DKW_CFG_HANDLER_STACK_SIZE=512')

    # Bytes of code of kw_device.c and kw_irq.c (GCC 13.3, -Os, one core, ref_m3 with one loadable driver).
    # kw_device.c와 kw_irq.c의 코드 바이트 수다(GCC 13.3, -Os, 코어 하나, 로드 가능한 드라이버 하나를 둔 ref_m3).
    FUNCTIONS = {
        'cortex-m0': {'kw_dev_init': 84, 'start_one': 104, 'deps_ready': 64, 'kw_dev_get': 64, 'kw_dev_get_from': 112,
                      'ref_change': 180,
                      'kw_dev_put': 44, 'kw_dev_put_from': 96, 'kw_dev_hold_mark': 96, 'kw_dev_purge': 96, 'kw_dev_cb_purge': 168,
                      'kw_dev_find_class': 72, 'kw_irq_dispatch': 72, 'kw_pm_suspend': 148, 'kw_pm_resume': 60,
                      'kw_driver_register': 268, 'unbind': 456, 'kw_drv_class_part': 56},
        'cortex-m3': {'kw_dev_init': 80, 'start_one': 100, 'deps_ready': 64, 'kw_dev_get': 56, 'kw_dev_get_from': 124,
                      'ref_change': 192,
                      'kw_dev_put': 36, 'kw_dev_put_from': 96, 'kw_dev_hold_mark': 80, 'kw_dev_purge': 92, 'kw_dev_cb_purge': 164,
                      'kw_dev_find_class': 72, 'kw_irq_dispatch': 72, 'kw_pm_suspend': 148, 'kw_pm_resume': 64,
                      'kw_driver_register': 264, 'unbind': 444, 'kw_drv_class_part': 52},
    }
    # no modules; modules, but no loadable driver; both; no devices
    # 모듈 없음, 모듈은 있고 로드 가능한 드라이버는 없음, 둘 다 있음, 장치 없음 순이다.
    TOTAL = {'cortex-m0': (970, 1636, 2470, 28), 'cortex-m3': (984, 1630, 2444, 24)}

    def test_sizes(self):
        self.need(headers.GCC, 'arm-none-eabi-gcc')
        if not subprocess.run([headers.GCC, '-dumpfullversion'], capture_output=True, text=True).stdout.startswith('13.3'):
            self.skipTest('the sizes are those of GCC 13.3')
        builtin, loadable = self.tree('builtin'), self.tree('loadable', '--modules', 'xspmi')
        empty = self.tree('empty', None)
        for kind, design in self.TOTAL.items():
            for name, limit, flags in zip(('no modules', 'modules', 'loadable drivers', 'no devices'), design,
                                          ([*builtin, *NO_MODULES], [*builtin, *PROGRAMS],
                                           [*loadable, *MODULES], [*empty, *NO_MODULES])):
                sizes = {}
                for source in SOURCES:
                    sizes.update(self.sizes(self.accepted(kind, source, *flags)))
                if name != 'no devices':
                    self.assertIn('ref_change', {symbol.partition('.')[0] for symbol in sizes})
                else:
                    sizes = {f: n for f, n in sizes.items() if f in ('kw_dev_init', 'kw_irq_dispatch')}
                total = sum(sizes.values())
                print(f'driver core, {kind}, {name}: {total} bytes, budget {limit}')
                self.assertLessEqual(total, limit * 1.02, f'{kind} {name}')
                if name == 'loadable drivers':
                    for function, most in self.FUNCTIONS[kind].items():
                        self.assertLessEqual(sizes[function], most * 1.02, f'{kind} {function}')


if __name__ == '__main__':
    unittest.main()
