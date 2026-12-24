#!/usr/bin/env python3
"""KW_APP() of kw/app.h in a firmware and in a program file: what compiles, and what the compiler refuses with which text; and
the record that the linker script collects. Needs arm-none-eabi-gcc: exit status 77 without it."""
import os
import re
import shutil
import subprocess
import sys
import unittest

import tooltest
from tooltest import ROOT

CC = 'arm-none-eabi-gcc'
FLAGS = ('-mcpu=cortex-m3 -mthumb -Os -std=c11 -ffreestanding -fno-common -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef '
         '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP -DKW_CFG_NUM_CORES=1 -DKW_CFG_PRIO_LEVELS=8 -DKW_CFG_DRIVER_MODEL=1 '
         '-DKW_CFG_MODULES=1 -DKW_DT_IRQ_PRIO_BITS=3 -DKW_DT_IRQ_LINES=32').split() + [f'-I{ROOT}/include', f'-I{ROOT}/arch/arm/include']
FIRMWARE, PROGRAM = [], ['-DKW_MODULE_BUILD=1']
SOURCE = '#include <kw/app.h>\nstatic int f(int n, char **v) {{ (void)v; {body} return n; }}\nKW_APP({app});\n'


def run(command):
    return subprocess.run(command, capture_output=True, text=True)


class App(tooltest.ToolTest):
    def compile(self, build, app, body=''):
        source = self.write('a.c', SOURCE.format(app=app, body=body))
        self.write('soc/kw_soc.h', '#define KW_SOC_HAS_GLOBAL_MONITOR 1\n')
        return run([CC, *FLAGS, '-I' + self.path('soc'), *build, '-c', source, '-o', self.path('a.o')])

    def test_good(self):
        for build in (FIRMWARE, PROGRAM):
            for app in ('"a", 0, f, 256, 0', '"fifteen-letters", 65535, f, 65520, KW_PRIO_LOWEST'):
                with self.subTest(app=app, build=build):
                    self.expect(self.compile(build, app, 'kw_app_exit(n);'), 0)
        self.expect(self.compile(PROGRAM, '"a", 1, f, 512, KW_MOD_PRIO_DEFAULT'), 0)

    def test_record(self):
        """24 bytes in the section that arch/common/image.ld.in keeps; nothing of the loader."""
        self.expect(self.compile(FIRMWARE, '"a", 1, f, 512, 3'), 0)
        text = run(['arm-none-eabi-objdump', '-h', self.path('a.o')]).stdout
        self.assertEqual(re.findall(r' \.kw_apps +([0-9a-f]+)', text), ['00000018'])
        self.assertNotIn('.kwm.info', text)
        with open(os.path.join(ROOT, 'arch/common/image.ld.in'), encoding='utf-8') as f:
            self.assertRegex(f.read(), r'__kw_apps_start = \.;\s+KEEP\(\*\(\.kw_apps\)\).*\s+__kw_apps_end = \.;')

    def test_refused(self):
        both = [('"", 1, f, 512, 3', 'a name has 1 to 15 characters'), ('"sixteen-letters.", 1, f, 512, 3', 'a name has 1 to 15 characters'),
                ('"a", 1, f, 512, 8', 'no such priority'), ('"a", 1, f, 512, -1', 'no such priority')]
        firmware = [('"a", 65536, f, 512, 3', 'a version is 0 to 65535'), ('"a", 1, f, 240, 3', 'a stack has'), ('"a", 1, f, 520, 3', 'a stack has'),
                    ('"a", 1, f, 65536, 3', 'a stack has'), ('"a", 1, f, 512, 255', 'no such priority')]
        for build, app, text in [(b, *x) for b in (FIRMWARE, PROGRAM) for x in both] + [(FIRMWARE, *x) for x in firmware]:
            with self.subTest(app=app, build=build):
                self.expect(self.compile(build, app), 1, text)

    def test_formats(self):
        for call, good in (('kw_printf("%d\\n", n)', True), ('kw_printf("%s\\n", n)', False), ('kw_printf("%u\\n", (uint32_t)n)', False),
                           ('kw_printf("%lu\\n", (uint32_t)n)', True), ('kw_serial_printf(0, "%d", v)', False),
                           ('kw_snprintf(0, 0, "%d %d", n)', False), ('kw_snprintf(0, 0, "%d", n)', True)):
            for build in (FIRMWARE, PROGRAM):
                with self.subTest(call=call, build=build):
                    r = self.compile(build, '"a", 1, f, 512, 3', f'(void){call};')
                    self.expect(r, 0 if good else 1, *([] if good else ['Werror=format']))

    def test_only_a_program_file_lacks_the_result(self):
        """kw_app_result() of the firmware is no export: the compiler says so, not the loader."""
        self.expect(self.compile(FIRMWARE, '"a", 1, f, 512, 3', '(void)kw_app_result("a");'), 0)
        self.expect(self.compile(PROGRAM, '"a", 1, f, 512, 3', '(void)kw_app_result("a");'), 1, 'kw_app_result')


if __name__ == '__main__':
    if not shutil.which(CC):
        print(f'skipped: no {CC}')
        sys.exit(77)
    unittest.main()
