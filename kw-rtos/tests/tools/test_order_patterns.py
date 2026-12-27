"""kw_atomic_get() and kw_atomic_set() are compiler barriers on every CPU kind, with every backend and in module files:
tests/build/order_patterns.c compiled in 18 ways. The boards test two of them in their own configuration."""
import os
import shutil
import subprocess
import sys
import unittest

from tooltest import ROOT, ToolTest

GCC = shutil.which('arm-none-eabi-gcc')
HERE = os.path.join(ROOT, 'tests', 'build')
CASES = (                                       # -mcpu, KW_CPU_KIND, cores, flags
                                                # -mcpu, KW_CPU_KIND, 코어 수, 플래그 순이다.
    ('cortex-m0', 'CM0', 1, ''),
    ('cortex-m0plus', 'CM0P', 1, ''),
    ('cortex-m3', 'CM3', 1, '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE'),
    ('cortex-m3', 'CM3', 1, ''),
    ('cortex-m0', 'CM0', 2, '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK'),
    ('cortex-m3', 'CM3', 4, '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE -DKW_SOC_HAS_GLOBAL_MONITOR=1'),
    ('cortex-m7', 'CM7', 2, '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK'),
    ('cortex-m0', 'CM0', 1, '-DKW_MODULE_BUILD=1'),
    ('cortex-m3', 'CM3', 4, '-DKW_MODULE_BUILD=1 -DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE'))


class OrderPatterns(ToolTest):
    def patterns(self, optimize, cpu, kind, cores, flags):
        """The result of order_patterns.py for one way to compile."""
        obj = self.path('t.o')
        folders = ['include', 'arch/arm/include', 'soc/kwref_arm', 'boards/ref_m3']
        if 'KW_MODULE_BUILD' in flags:          # a module file sees the CPU, not the chip
                                                # 모듈 파일은 CPU만 알고 칩 정보는 모른다.
            folders = folders[:2]
        r = subprocess.run([GCC, optimize, f'-mcpu={cpu}', '-mthumb', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wundef',
                            '-ffreestanding', '-ffunction-sections', f'-DKW_CPU_KIND=KW_CPU_KIND_{kind}',
                            f'-DKW_CFG_NUM_CORES={cores}', *flags.split(), *(f'-I{os.path.join(ROOT, f)}' for f in folders),
                            '-c', os.path.join(HERE, 'order_patterns.c'), '-o', obj], capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr[:2000])
        return subprocess.run([sys.executable, '-B', os.path.join(HERE, 'order_patterns.py'), 'arm-none-eabi-objdump', obj],
                              capture_output=True, text=True, timeout=60)

    def setUp(self):
        if not GCC:
            self.skipTest('no arm-none-eabi-gcc')
        super().setUp()

    def test_all(self):
        for optimize in ('-Os', '-O2'):
            for case in CASES:
                with self.subTest(optimize=optimize, case=case):
                    self.expect(self.patterns(optimize, *case), 0, 'ok')

    def test_control(self):
        """Without the compiler barrier the tool finds merged accesses."""
        self.expect(self.patterns('-O2', 'cortex-m0', 'CM0', 1, '-Dkw_barrier()=((void)0)'), 1, 'merged')

    def test_usage(self):
        r = subprocess.run([sys.executable, '-B', os.path.join(HERE, 'order_patterns.py'), 'arm-none-eabi-objdump'],
                           capture_output=True, text=True, timeout=60)
        self.expect(r, 2, 'order_patterns.py OBJDUMP')


if __name__ == '__main__':
    unittest.main()
