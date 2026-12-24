"""Compile checks of drivers/core/kw_device.c and kw_irq.c with the devicetree of a board: every Arm CPU kind, numbers of
cores, with and without loadable drivers, a board without devices; configurations that must not compile; code sizes."""
import os
import subprocess
import sys
import unittest

import test_driver_headers as headers
from tooltest import ROOT

sys.path.insert(0, os.path.join(ROOT, 'tests', 'devicetree'))
import dt_run                                                                                           # noqa: E402

SOURCES = ('drivers/core/kw_device.c', 'drivers/core/kw_irq.c')
MODULES = '-DKW_CFG_DRIVER_MODULES=1'
cores = headers.cores


class Core(headers.Compile):
    def tree(self, name, *args):
        """-I options for the generated files of ref_m3 (args for kwdtgen.py), or of a board without devices (None)."""
        out, include = self.path(name), self.path('include')
        if not os.path.isdir(include):
            dt_run.headers(include)
        if args == (None,):
            bindings = os.path.join(ROOT, 'dts', 'bindings')
            dt_run.must([*dt_run.TOOL, 'board', '--image', name, '--source-dir', ROOT, '-b' + bindings, '-o', out])
        else:
            dt_run.generate(out, [os.path.join(ROOT, 'boards', 'ref_m3', 'board.dts')], dt_run.search_path(['kwref_arm']),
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
                    self.both(kind, *builtin, *cores(n), '-DKW_CFG_DRIVER_MODULES=0')
                    self.both(kind, *builtin, *cores(n), MODULES)
                    self.both(kind, *loadable, *cores(n), MODULES)
                self.both(kind, *loadable, MODULES, '-DKW_CFG_DRIVER_DEBUG=1')
                self.both(kind, *builtin, '-DKW_CFG_DRIVER_MODEL=0', '-DKW_CFG_DRIVER_MODULES=0')

    def test_board_without_devices(self):
        """Also with -O2, where GCC follows a result through more of the file and warns more."""
        empty = self.tree('empty', None)
        for kind in (*headers.ARM, 'host'):
            for level in ('-Os', '-O2'):
                for modules in (0, 1):
                    self.both(kind, *empty, level, f'-DKW_CFG_DRIVER_MODULES={modules}')

    def test_refused_configurations(self):
        """What would end as devices that never work is an error of the compiler."""
        builtin, loadable = self.tree('builtin'), self.tree('loadable', '--modules', 'xspmi')
        empty = self.tree('empty', None)
        other_core = [*cores(2), '-DKW_CFG_IRQ_CORE=1']
        self.rejected('cortex-m3', SOURCES[0], 'KW_CFG_IRQ_CORE != 0: early devices are probed on the boot core',
                      *builtin, *other_core)
        self.both('cortex-m3', *empty, *other_core)                             # no early device
        self.both('cortex-m3', *builtin, *other_core, '-DKW_CFG_DRIVER_MODEL=0', '-DKW_CFG_DRIVER_MODULES=0')
        self.rejected('cortex-m3', SOURCES[0], 'has devices for loadable drivers', *loadable, '-DKW_CFG_DRIVER_MODULES=0')

    # Bytes of code, measured when the design was made (GCC 13.3, -Os, one core, ref_m3 with one loadable driver).
    FUNCTIONS = {
        'cortex-m0': {'kw_dev_init': 144, 'start_one': 104, 'deps_ready': 64, 'kw_dev_open': 74, 'kw_dev_close': 40,
                      'file_ok': 30, 'kw_dev_find_class': 72, 'kw_irq_dispatch': 100, 'kw_pm_suspend': 148,
                      'kw_pm_resume': 60, 'kw_driver_register': 264},
        'cortex-m3': {'kw_dev_init': 148, 'start_one': 100, 'deps_ready': 64, 'kw_dev_open': 74, 'kw_dev_close': 38,
                      'file_ok': 28, 'kw_dev_find_class': 72, 'kw_irq_dispatch': 96, 'kw_pm_suspend': 148,
                      'kw_pm_resume': 64, 'kw_driver_register': 252},
    }
    TOTAL = {'cortex-m0': (1314, 1942, 32), 'cortex-m3': (1306, 1930, 28)}      # built-in only, with modules, no devices

    def test_sizes(self):
        self.need(headers.GCC, 'arm-none-eabi-gcc')
        if not subprocess.run([headers.GCC, '-dumpfullversion'], capture_output=True, text=True).stdout.startswith('13.3'):
            self.skipTest('the sizes are those of GCC 13.3')
        builtin, loadable = self.tree('builtin'), self.tree('loadable', '--modules', 'xspmi')
        empty = self.tree('empty', None)
        for kind, design in self.TOTAL.items():
            for name, limit, flags in zip(('built-in', 'modules', 'no devices'), design,
                                          ([*builtin, '-DKW_CFG_DRIVER_MODULES=0'], [*loadable, MODULES],
                                           [*empty, '-DKW_CFG_DRIVER_MODULES=0'])):
                sizes = {}
                for source in SOURCES:
                    sizes.update(self.sizes(self.accepted(kind, source, *flags)))
                if name == 'no devices':
                    sizes = {f: n for f, n in sizes.items() if f in ('kw_dev_init', 'kw_irq_dispatch')}
                total = sum(sizes.values())
                print(f'driver core, {kind}, {name}: {total} bytes, design {limit}')
                self.assertLessEqual(total, limit * 1.05, f'{kind} {name}')
                if name == 'modules':
                    for function, most in self.FUNCTIONS[kind].items():
                        self.assertLessEqual(sizes[function], most * 1.05, f'{kind} {function}')


if __name__ == '__main__':
    unittest.main()
