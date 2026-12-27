"""Every header below include/kw/ compiles alone, whatever a source includes before it: for the host and for every CPU kind, with
and without the driver model. The headers that a consumer of a device class needs also as a module reads them."""
import os
import re
import subprocess
import unittest

from test_driver_headers import CLANG, GCC, KINDS, ROOT, STUB, WARN, cores
from tooltest import ToolTest

# Not alone: a part of a source, and the header that needs the include path and an option of its component.
# 단독으로 검사하지 않는 경우다. 소스의 일부인 파일과 해당 구성 요소의 include 경로 및 옵션이 필요한 헤더다.
PARTS = {'kw/heap_impl.h': 'needs the names that malloc.c gives it', 'kw/kw_fs.h': 'KW_CFG_FS and littlefs'}


def headers():
    top = os.path.join(ROOT, 'include')
    return sorted(os.path.relpath(os.path.join(folder, f), top) for folder, _, files in os.walk(top) for f in files if f.endswith('.h'))


class Alone(ToolTest):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.names = [h for h in headers() if h not in PARTS and '/arch/' not in h]

    def compile(self, kind, names, *flags):
        """One source for each header, all in one run of the compiler, which only looks at them. Returns what it says."""
        arch, cpu, number = KINDS[kind]
        cc = {'arm': GCC, 'riscv': CLANG, 'sim': os.environ.get('CC', 'cc')}[arch]
        if not cc:
            self.skipTest(f'no compiler for {kind}')
        soc = {'arm': ('soc/kwref_arm', 'boards/ref_m3'), 'riscv': ('soc/kwref_rv32',), 'sim': ('soc/sim',)}[arch]
        include = ['include', f'arch/{arch}/include', *soc, *(() if kind == 'host' else ('lib/libc/include',))]
        more = {'arm': (), 'riscv': ('--target=riscv32-unknown-elf',), 'sim': ('-DKW_CFG_SIM_BUS=1',)}[arch]
        sources = []
        for name in names:
            stem = re.sub(r'\W', '_', name)
            sources.append(self.write(f'{stem}.c', f'#include <{name}>\nextern int {stem};\n'))
        return subprocess.run([cc, *more, '-fsyntax-only', *(() if kind == 'host' else ('-ffreestanding',)), *cpu, *WARN,
                               f'-DKW_CPU_KIND={number}', '-include', 'kw/kw_config.h', *cores(1), *flags,
                               *(f'-I{os.path.join(ROOT, d)}' for d in include), f'-I{self.path("gen")}', f'-I{STUB}', *sources],
                              capture_output=True, text=True, timeout=300)

    def test_alone(self):
        self.assertGreater(len(self.names), 40)
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)
        classes = [h for h in self.names if h.startswith('kw/drivers/')] + ['kw/device.h', 'kw/emmc.h', 'kw/fmt.h', 'kw/kw.h', 'kw/storage.h']
        # Without the driver model there is no device to call: a source of such a firmware includes no class header.
        # 드라이버 모델이 없으면 호출할 장치도 없다. 그런 펌웨어의 소스는 클래스 헤더를 포함하지 않는다.
        others = [h for h in self.names if h not in classes] + ['kw/drivers/storage.h', 'kw/fmt.h', 'kw/kw.h', 'kw/storage.h']
        for kind in KINDS:
            for names, flags in ((self.names, ()), (others, ('-DKW_CFG_DRIVER_MODEL=0',)), (classes, ('-DKW_MODULE_BUILD',))):
                with self.subTest(kind=kind, flags=flags):
                    r = self.compile(kind, names, *flags)
                    if KINDS[kind][0] == 'riscv' and 'unknown target triple' in r.stderr:
                        self.skipTest('this clang knows no RISC-V')
                    self.assertEqual(r.returncode, 0, r.stderr[:3000])

    def test_a_missing_include_is_seen(self):
        self.write('gen/broken.h', 'wrong f(void);\n')
        r = self.compile('host', ['kw/crc.h', 'broken.h'])
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('broken.h:1', r.stderr)


if __name__ == '__main__':
    unittest.main()
