import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import unittest

from elfbuild import build
from tooltest import ToolTest
import kwlint

A, X = 2, 4
GCC = shutil.which('arm-none-eabi-gcc')
# A stand-in for gcc-nm where the format of its output is not the point: every object is a list of output lines.
# 출력 형식이 중요하지 않은 경우의 gcc-nm 대역이다. 오브젝트 하나를 출력 줄 목록 하나로 나타낸다.
NM = f'''#!{sys.executable}
import os, sys
for name in sys.argv[1:]:
    os.path.exists(name) or sys.exit(f"nm: {{name}}: no such file")
    print((f"\\n{{name}}:\\n" if len(sys.argv) > 2 else "") + open(name).read(), end="")
'''


def attributes(**tags):
    body = b''.join(bytes((int(k[1:]), v)) for k, v in tags.items())
    sub = b'\x01' + struct.pack('<I', 5 + len(body)) + body
    return b'A' + struct.pack('<I', 4 + 6 + len(sub)) + b'aeabi\0' + sub


def code(words, mark='$t', attrs=None, symbols=(), flags=0x05000200, etype=2):
    body = b''.join(struct.pack('<H', w) for w in words)
    sections = [('.text', 1, A | X, 0x1000, 0x1000, body)]
    if attrs is not None:
        sections.append(('.ARM.attributes', 0x70000003, 0, 0, 0, attrs))
    marks = [(mark, 0x1000, 0, 0, '.text')] if mark else []
    return build(sections, marks + [('f', 0x1001, len(body), 0x12, '.text'), *symbols], flags=flags, etype=etype)


class Lint(ToolTest):
    def lint(self, elf, *args, isa='v6m', cpu='cortex-m0'):
        return self.run_tool('kwlint.py', self.write('x.elf', elf), '--isa', isa, '--cpu', cpu, *args, '-o', self.path('lint.txt'))

    def test_v6m_instructions(self):
        good = [[0xF000, 0xF800], [0xF380, 0x8810], [0xF3EF, 0x8010], [0xF3EF, 0x8005], [0xF380, 0x8814], [0xF3BF, 0x8F4F], [0xF3BF, 0x8F5F],
                [0xF3BF, 0x8F6F], [0xF7F0, 0xA000], [0xDE00], [0xB672], [0xB662], [0xBF30], [0xDF00], [0xBE00], [0x4770], [0xB500]]
        for words in good:
            self.expect(self.lint(code(words)), 0)
        bad = {(0xF380, 0x8811): 'MSR to special register 17', (0xF3EF, 0x8011): 'MRS from special register 17', (0xF380, 0x8812): 'register 18',
               (0xF380, 0x8813): 'register 19', (0xF3EF, 0x800A): 'register 10', (0xF38D, 0x8810): 'from SP or PC', (0xF3EF, 0x8D10): 'to SP or PC',
               (0xB671,): 'CPS', (0xB661,): 'CPS', (0xB100,): 'CBZ', (0xBF08,): 'IT', (0xF240, 0x0001): '32-bit instruction', (0xFB90, 0xF0F1): '32-bit',
               (0xE850, 0x0F00): '32-bit', (0xBA80,): 'undefined', (0xB400,): 'no register', (0xC000,): 'no register', (0x4701,): 'low bits',
               (0x47F8,): 'BLX PC', (0x4778,): 'BX PC', (0x4500,): 'CMP', (0x44FF,): 'ADD PC', (0xF000,): 'cut by the end'}
        for words, text in bad.items():
            self.expect(self.lint(code(words)), 1, text)
            self.expect(self.lint(code(words, '$d')), 0)                      # the same bytes as data
                # 같은 바이트를 데이터로 둔다.

    def test_code_ranges(self):
        self.expect(self.lint(code([0xBF00], '$a')), 1, 'ARM-state code')
        self.expect(self.lint(code([0xBF00], None)), 1, 'no mapping symbol')
        self.expect(self.lint(build([('.text', 1, A | X, 0, 0, b'\0\0')], machine=243)), 2, 'not an ARM file')
        odd = build([('.text', 1, A | X, 0, 0, b'\0\xbf\0')], [('$t', 0, 0, 0, '.text')])
        self.expect(self.lint(odd), 1, '0x00000002: half an instruction')
        for at in (0x2000, 0xFFE):
            self.expect(self.lint(code([0xBF00], symbols=[('$t', at, 0, 0, '.text')])), 2, 'a mapping symbol lies outside')

    def test_literals(self):
        for word, text in ((0xE000ED28, 'CFSR'), (0xE000ED08, 'VTOR'), (0xE0001004, 'DWT')):
            elf = code([word & 0xFFFF, word >> 16], '$d')
            self.expect(self.lint(elf), 1, text)
            self.expect(self.lint(elf, isa='v7m', cpu='cortex-m3'), 0)
        self.expect(self.lint(code([0xED08, 0xE000], '$d'), cpu='cortex-m0plus'), 0)

    def test_mpu_literals(self):
        """A Cortex-M0 has no MPU; on a Cortex-M0+ it is an option of the SoC."""
        for low, name in ((0xED90, 'MPU_TYPE'), (0xED94, 'MPU_CTRL'), (0xED98, 'MPU_RNR'), (0xED9C, 'MPU_RBAR'), (0xEDA0, 'MPU_RASR')):
            elf = code([low, 0xE000], '$d')
            self.expect(self.lint(elf), 1, f'literal 0xe000{low:x}: {name} does not exist')
            self.expect(self.lint(elf, cpu='cortex-m0plus'), 0)
            self.expect(self.lint(elf, isa='v7m', cpu='cortex-m3'), 0)
        for low in (0xED8C, 0xEDA4):
            self.expect(self.lint(code([low, 0xE000], '$d')), 0)

    def test_v7m(self):
        self.expect(self.lint(code([0xF380, 0x8811]), isa='v7m', cpu='cortex-m3'), 0)
        self.expect(self.lint(code([0xF3EF, 0x800A]), isa='v7m', cpu='cortex-m3'), 1, 'register 10')
        self.expect(self.lint(code([0xEE30, 0x0A20]), isa='v7m', cpu='cortex-m4f'), 1, 'never enables the FPU')
        self.expect(self.lint(code([0xEE30, 0x0A20]), isa='v7m-fp', cpu='cortex-m4f'), 0)
        for hw1 in (0xEC2D, 0xED2D, 0xEE07, 0xEF00, 0xFC00, 0xFD10, 0xFE00, 0xFF00):       # both halves of the coprocessor space
            # 보조 프로세서 공간의 양쪽 절반
            self.expect(self.lint(code([hw1, 0x0B10]), isa='v7m', cpu='cortex-m3'), 1, 'coprocessor or floating-point')
            self.expect(self.lint(code([hw1, 0x0B10]), isa='v7m-fp', cpu='cortex-m4f'), 0)
        for hw1 in (0xEBAA, 0xFB90):                                                       # the neighbours: SUB.W, SDIV
            # 인접한 명령은 SUB.W와 SDIV다.
            self.expect(self.lint(code([hw1, 0xF0F1]), isa='v7m', cpu='cortex-m3'), 0)
        have = {0, 1, 2, 3, 5, 6, 7, 8, 9, 16, 17, 18, 19, 20}
        for number in range(256):
            for words, text in (((0xF380, 0x8800 | number), 'MSR to'), ((0xF3EF, 0x8000 | number), 'MRS from')):
                why = kwlint.check32(*words, 'v7m')
                self.assertEqual(why, None if number in have else f'{text} special register {number}, which ARMv7-M does not have')

    def test_vectors(self):
        """Word n of the table leads to the handler of exception n, if the image has it."""
        def table(change=(), names=(), size=16, stack=0x20000440):
            words = [stack, 0x1001, 0x1003, 0x1005, 0x1007, 0, 0, 0, 0, 0, 0, 0x1003, 0, 0, 0x1009, 0x100B]
            for n, value in change:
                words[n] = value
            functions = {'kw_reset': 0x1001, 'stop': 0x1003, 'HardFault_Handler': 0x1005, 'MemManage_Handler.lto_priv.0': 0x1007,
                         'PendSV_Handler': 0x1009, 'SysTick_Handler': 0x100B, **dict(names)}
            symbols = [('$d', 0x900, 0, 0, '.vectors'), ('table', 0x900, 0, 0x10, '.vectors'), ('$t', 0x1000, 0, 0, '.text'),
                       ('__kw_hstack_start', 0x20000040, 0, 0x10, '.text'), ('__kw_hstack_end', 0x20000440, 0, 0x10, '.text')]
            symbols += [(n, v, 2, 0x12, '.text') for n, v in functions.items() if v]
            return build([('.vectors', 1, A, 0x900, 0x900, struct.pack('<16I', *words)[:4 * size]), ('.text', 1, A | X, 0x1000, 0x1000, b'\0\xbf' * 16)], symbols)

        def go(elf):
            return self.lint(elf, '--vectors', 'table', isa='v7m', cpu='cortex-m3')

        self.expect(go(table()), 0)
        self.expect(go(table([(14, 0x100B), (15, 0x1009)])), 1, 'vector 14 is 0x100b: not PendSV_Handler, .*vector 15 is 0x1009: not SysTick_Handler')
        self.expect(go(table([(1, 0x1003)])), 1, 'vector 1 is 0x1003: not kw_reset')
        self.expect(go(table([(4, 0)])), 1, 'vector 4 is 0x0: not MemManage_Handler')
        self.expect(go(table([(2, 0x1002)])), 1, 'vector 2 is 0x1002: no function starts there')
        self.expect(go(table([(13, 0x100D)])), 1, 'vector 13 is 0x100d: no function starts there')
        self.expect(go(table([], {'NMI_Handler': 0x1011})), 1, 'vector 2 is 0x1003: not NMI_Handler')
        self.expect(go(table([], {'kw_reset': 0})), 1, 'vector 1: this image has no function kw_reset')
        for stack in (0, 0x20000040, 0x20000444, 0x20000448, 0x2000043C):
            self.expect(go(table(stack=stack)), 1, f'vector 0 is {stack:#x}: not the end of a handler stack')
        self.expect(go(table(size=15)), 1, 'no vector table of 16 words')
        self.expect(self.lint(table(), '--vectors', 'nothing', isa='v7m', cpu='cortex-m3'), 2, '--vectors nothing: no such symbol')

    def test_interrupt_lines(self):
        """Behind the 16 words: the common entry, and on the line of the devicetree that of the inter-processor interrupt."""
        def table(lines, names=(), size=None, reserved=0):
            words = [0x20000440, 0x1001, 0x1005, 0x1005, reserved, 0, 0, 0, 0, 0, 0, 0x1005, 0, 0, 0x1009, 0x100B, *lines]
            functions = {'kw_reset': 0x1001, 'HardFault_Handler': 0x1005, 'PendSV_Handler': 0x1009, 'SysTick_Handler': 0x100B,
                         'kw_arm_irq_entry': 0x100D, 'kw_arm_ipi_isr': 0x100F, **dict(names)}
            size = 4 * len(words) if size is None else size
            symbols = [('$d', 0x900, 0, 0, '.vectors'), ('table', 0x900, 0, 0x10, '.vectors'), ('kw_vectors', 0x900, size, 0x11, '.vectors'),
                       ('$t', 0x1000, 0, 0, '.text'), ('__kw_hstack_start', 0x20000040, 0, 0x10, '.text'),
                       ('__kw_hstack_end', 0x20000440, 0, 0x10, '.text')]
            symbols += [(n, v, 2, 0x12, '.text') for n, v in functions.items() if v]
            return build([('.vectors', 1, A, 0x900, 0x900, struct.pack(f'<{len(words)}I', *words)),
                          ('.text', 1, A | X, 0x1000, 0x1000, b'\0\xbf' * 16)], symbols)

        def go(elf, ipi=2, isa='v6m', count=None):
            extra = '' if count is None else f'#define KW_DT_IPI_IRQ_COUNT {count}\n'
            facts = self.write('facts.h', f'#define KW_DT_IPI_IRQ              {ipi}\n' + extra if ipi is not None else '')
            return self.lint(elf, '--vectors', 'table', '--facts', facts, isa=isa, cpu='cortex-m0')

        # Each destination needs its own vector, including the last one.
        # 마지막 목적지까지 각자 전용 벡터가 있어야 한다.
        self.expect(go(table([0x100D, 0x100D, 0x100F, 0x100F]), count=2), 0)
        self.expect(go(table([0x100D, 0x100D, 0x100F, 0x100D]), count=2), 1, 'line 3.*not kw_arm_ipi_isr')
        self.expect(go(table([0x100D, 0x100D, 0x100F]), count=2), 1, 'no word for interrupt line 3')
        one_core = {'kw_arm_ipi_isr': 0}
        self.expect(go(table([0x100D, 0x100D, 0x100F])), 0)
        self.expect(go(table([0x100D, 0x100D, 0x100D], one_core)), 0)
        self.expect(go(table([], one_core)), 0)
        self.expect(go(table([0x100D, 0x100D, 0x100D])), 1, 'vector 18 .interrupt line 2. is 0x100d: not kw_arm_ipi_isr')
        self.expect(go(table([0x100D, 0x100F, 0x100F])), 1, 'vector 17 .interrupt line 1. is 0x100f: not kw_arm_irq_entry')
        self.expect(go(table([0, 0x100D, 0x100F])), 1, 'vector 16 .interrupt line 0. is 0x0: not kw_arm_irq_entry')
        self.expect(go(table([0x100D, 0x1002, 0x100F], {'kw_arm_irq_entry': 0})), 1, 'interrupt line 1. is 0x1002: no function starts there')
        self.expect(go(table([0x100D, 0x100D])), 1, 'no word for interrupt line 2')
        self.expect(go(table([0x100D, 0x100D, 0x100D]), ipi=None), 1, 'no word for it: --facts names no line KW_DT_IPI_IRQ')
        self.expect(go(table([0x100D, 0x100D, 0x100F], size=0)), 1, 'the vector table has no size')
        # an exception that ARMv6-M does not have
        # ARMv6-M에 없는 예외
        self.expect(go(table([0x100D, 0x100D, 0x100F], reserved=0x1005)), 1, 'vector 4 is 0x1005: this CPU has no such exception')
        self.expect(go(table([0x100D, 0x100D, 0x100F], reserved=0x1005), isa='v7m'), 0)

    def test_attributes(self):
        m0, want = attributes(t6=12, t7=77, t9=1), '--attrs=6=12,7=77,9=1,!10'
        self.expect(self.lint(code([0xBF00], attrs=m0), want), 0)
        self.expect(self.lint(code([0xBF00], attrs=attributes(t6=10, t7=77, t9=2)), want), 1, 'attribute 6 is 10, must be 12')
        self.expect(self.lint(code([0xBF00], attrs=attributes(t6=12, t7=77, t9=1, t10=6)), want), 1, 'attribute 10 is 6, must be absent')
        self.expect(self.lint(code([0xBF00], attrs=attributes(t6=12, t9=1)), want), 1, 'attribute 7 is absent, must be 77')
        self.expect(self.lint(code([0xBF00], attrs=m0, flags=0x05000400), want), 1, 'hard-float file in a soft-float build')
        self.expect(self.lint(code([0xBF00]), want), 1, 'no build attributes')
        # the objects do not replace those of the ELF: they cannot show a wrong libgcc
        # 오브젝트로는 잘못된 libgcc를 찾을 수 없어 ELF 검사를 대신할 수 없다.
        self.write('a.o', '         w x\n00000000 T x\n')
        self.expect(self.lint(code([0xBF00]), want, *self.objects('a.o')), 1, 'no build attributes')
        for wrong in ('--attrs=6', '--attrs=!6=1', '--attrs=x=1'):
            self.expect(self.lint(code([0xBF00], attrs=m0), wrong), 2, 'neither TAG=VALUE nor !TAG')

    def compile(self, name, text, *flags):
        subprocess.run([GCC, '-mcpu=cortex-m0', '-mthumb', '-Os', *flags, '-c', self.write(name + '.c', text), '-o', self.path(name)], check=True)

    @unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
    def test_attributes_of_a_wrong_libgcc(self):
        """Every object is right, the library is not: only the merged attributes tell."""
        self.compile('a.o', 'long long f(long long a, long long b); long long f(long long a, long long b) { return a / b; }\n')
        for cpu, status, text in (('cortex-m0', 0, ''), ('cortex-m3', 1, 'build attribute 6 is 10, must be 12')):
            library = subprocess.run([GCC, f'-mcpu={cpu}', '-mthumb', '-print-libgcc-file-name'], capture_output=True, text=True, check=True).stdout.strip()
            subprocess.run([GCC, '-mcpu=cortex-m0', '-mthumb', '-nostdlib', '-Wl,-ef', '-Wl,--unresolved-symbols=ignore-all', self.path('a.o'),
                            library, '-o', self.path('x.elf')], check=True)
            with open(self.path('x.elf'), 'rb') as f:
                self.expect(self.lint(f.read(), '--attrs=6=12,7=77,9=1,!10', '--max', '1000'), status, text)

    def objects(self, *names, nm=None):
        self.write('list', ''.join(self.path(n) + '\n' for n in names))
        if not nm:
            nm = self.write('nm', NM)
            os.chmod(nm, 0o755)
        return '--objects', self.path('list'), '--nm', nm

    def test_weak_references(self):
        elf = code([0xBF00])
        self.write('w.o', '00000001 T f\n         w absent\n         v data\n         U other\n')
        self.write('d.o', '00000000 W absent\n00000004 V data\n')
        self.write('local.o', '00000000 t absent\n00000004 d data\n')
        self.write('a b/w x.o', '         w absent\n')
        self.expect(self.lint(elf, *self.objects('w.o')), 1, 'undefined weak symbol absent in .*w.o: .* undefined weak symbol data')
        self.assertFalse(os.path.exists(self.path('lint.txt')))
        self.expect(self.lint(elf, *self.objects('w.o', 'd.o')), 0)
        self.expect(self.lint(elf, *self.objects('w.o', 'local.o')), 1, 'symbol absent')         # a static one satisfies nobody
            # 정적 정의로는 다른 참조를 충족하지 못한다.
        self.expect(self.lint(elf, *self.objects('d.o', 'a b/w x.o')), 0)
        self.expect(self.lint(elf, *self.objects('local.o', 'a b/w x.o')), 1, 'symbol absent in .*/a b/w x.o:')      # only line ends separate
            # 줄 끝에서만 구분한다.
        in_elf = code([0xBF00], symbols=[('absent', 0x1001, 2, 0x12, '.text'), ('data', 0x1000, 0, 0x10, '.text')])
        self.expect(self.lint(in_elf, *self.objects('w.o')), 0)                                  # linker script, archive
            # 링커 스크립트와 아카이브
        riscv = build([('.text', 1, A | X, 0, 0, b'\0\0')], [('malloc', 0, 0, 0x12, '.text')], machine=243)
        self.expect(self.lint(riscv, *self.objects('d.o'), isa='none', cpu='rv32imc'), 0)
        self.expect(self.lint(riscv, *self.objects('w.o'), isa='none', cpu='rv32imc'), 1, 'symbol absent')

    def test_the_door_to_a_flash(self):
        """The driver of a flash and the driver of an SPI controller may; an application that writes the prototype itself may not."""
        elf = code([0xBF00])
        facts = self.write('dt.json', json.dumps({'devices': [
            {'driver': 'nor', 'class': 'flash', 'loadable': False}, {'driver': 'ctl', 'class': 'spi', 'loadable': False},
            {'driver': 'late', 'class': 'spi', 'loadable': True}, {'driver': 'uart', 'class': 'serial', 'loadable': False},
            {'driver': 'mover', 'class': 'dma', 'loadable': False}],
            'mmc_hosts': [], 'mmc_sources': [], 'spi_flash_cs': [{}], 'dma_closed': [[0, 1, []]]}))
        self.write('core.o', '00000001 T kw_spi_mem_owner\n00000021 T kw_spi_pass\n00000031 T kw_spi_flash_life\n')
        self.write('nor.o', '00000000 R kw_drv_nor\n         U kw_spi_mem_owner\n         U kw_spi_flash_life\n')
        self.write('ctl.o', '00000000 R kw_drv_ctl\n         U kw_spi_pass\n         U kw_spi_dma_begin\n         U kw_spi_dma_init\n')
        self.write('spi_dma.o', '00000001 T kw_spi_dma_begin\n00000001 T kw_spi_dma_init\n         U kw_dma_start_owner\n')
        self.write('dma_core.o', '00000001 T kw_dma_start_owner\n00000001 T kw_dma_issue_cold\n00000001 T kw_dma_no_slot\n00000001 T kw_dma_life\n00000001 T kw_dma_start\n')
        self.write('mover.o', '00000000 R kw_drv_mover\n         U kw_dma_issue_cold\n         U kw_dma_no_slot\n         U kw_dma_life\n')
        good = 'core.o', 'nor.o', 'ctl.o', 'spi_dma.o', 'dma_core.o', 'mover.o'
        self.expect(self.lint(elf, *self.objects(*good), '--devicetree', facts), 0)
        for i, (text, said) in enumerate((
                ('         U kw_spi_mem_owner\n', r'calls kw_spi_mem_owner\(\).*class "flash".*kw/drivers/flash.h'),
                ('         U kw_spi_pass\n', r'calls kw_spi_pass\(\).*class "spi"'), ('         w kw_spi_pass\n', r'calls kw_spi_pass'),
                ('00000000 r kw_drv_nor\n         U kw_spi_mem_owner\n', 'calls kw_spi_mem_owner'),             # static: no driver of the image
                    # 정적이므로 이미지의 드라이버가 아니다.
                ('00000000 R kw_drv_mine\n         U kw_spi_mem_owner\n', 'calls kw_spi_mem_owner'),            # no device has it
                    # 어느 장치에도 없다.
                ('00000000 R kw_drv_uart\n         U kw_spi_pass\n', 'calls kw_spi_pass'),                      # of another class
                    # 다른 클래스에 속한다.
                ('00000000 R kw_drv_late\n         U kw_spi_pass\n', 'calls kw_spi_pass'),
                ('00000000 V kw_drv_nor\n         U kw_spi_mem_owner\n', 'calls kw_spi_mem_owner'),             # weak: beside the real one
                    # weak 정의라 실제 정의와 함께 둘 수 있다.
                ('         U kw_spi_flash_life\n', r'calls kw_spi_flash_life\(\).*class "flash"'),
                *((f'         U kw_spi_dma_{f}\n', rf'calls kw_spi_dma_{f}\(\).*class "spi"') for f in ('init', 'exit', 'begin', 'end')),
                ('         U kw_dma_start_owner\n', r'calls kw_dma_start_owner\(\), which only the object of kw_spi_dma_begin\(\) may: .*kw_dma_start\(\)'),
                ('00000000 R kw_drv_ctl2\n         U kw_dma_start_owner\n', 'calls kw_dma_start_owner'),
                ('00000000 W kw_spi_dma_begin\n         U kw_dma_start_owner\n', 'calls kw_dma_start_owner'),
                ('         U kw_dma_issue_cold\n', r'calls kw_dma_issue_cold\(\).*class "dma"'), ('         w kw_dma_life\n', 'calls kw_dma_life'),
                ('         U kw_dma_no_slot\n', r'calls kw_dma_no_slot\(\).*class "dma"'))):
            with self.subTest(text):
                self.write(f'main{i}.o', text)
                r = self.lint(elf, *self.objects(*good, f'main{i}.o'), '--devicetree', facts)
                self.expect(r, 1, rf'main{i}\.o {said}')
                self.assertIn('1 findings', r.stderr)
        # what the link has loaded beside the objects, and a second name from the command line of the linker
        # 링크할 때 오브젝트 외에 로드한 항목과 링커 명령행의 두 번째 이름
        given = *self.objects(*good), '--devicetree', facts, '--map'
        self.write('lib/vendor one.a', '!<arch>\n..kw_spi_mem_owner..')
        self.write('lib/plain.a', '!<arch>\n..kw_spi_mem..kw_flash_cmd..')
        load = f'Memory\nLOAD             0x1000\nLOAD {self.path("core.o")}\nLOAD {self.path("nor.o")}\n'
        for text, status, said in (
                (load + f'LOAD {self.path("lib/plain.a")}\nLOAD linker stubs\n', 0, ''),
                (load + 'LOAD /gone/cc1.ltrans0.ltrans.o\nLOAD /gone/cc1.debug.temp.o\nLOAD /gone/cc2.lto.o\n', 0, ''),
                (load + f'LOAD {self.path("lib/vendor one.a")}\nLOAD {self.path("lib/plain.a")}\n', 1, r'vendor one\.a names kw_spi_mem_owner\(\), and it is not an object'),
                (f'LOAD {self.path("lib/plain.a")}\n', 2, 'has loaded no object of'), (load + 'LOAD gone.a\n', 2, 'gone.a')):
            with self.subTest(text):
                self.expect(self.lint(elf, *given, self.write('x.map', text)), status, *[said] if said else [])
        for name, kind, status in ('second', 0x12, 1), ('kw_spi_pass', 0x12, 0), ('$t', 0, 0), ('__start', 0x10, 0):
            twice = code([0xBF00, 0xBF00], symbols=[('kw_spi_mem_owner', 0x1003, 2, 0x12, '.text'), (name, 0x1003, 2, kind, '.text')])
            self.expect(self.lint(twice, *given[:-1]), status, *['second is another name of kw_spi_mem_owner'] if status else [])
        self.expect(self.lint(elf, *self.objects(*good), '--map', 'x.map'), 2, '--map needs --devicetree')
        self.expect(self.lint(elf, '--devicetree', facts), 2, '--devicetree needs --objects')
        self.expect(self.lint(elf, *self.objects(*good), '--devicetree', self.write('x.json', '{}')), 2, 'x.json: not the devicetree_generated.json')

    def test_the_tables_of_a_driver(self):
        """Nobody names the operations of a driver between an application and a flash, or of a DMA controller, but the device objects."""
        elf = code([0xBF00])

        def facts(name, flash, closed):
            return self.write(name, json.dumps({'devices': [
                {'driver': 'nor', 'class': 'flash', 'loadable': False}, {'driver': 'ctl', 'class': 'spi', 'loadable': False},
                {'driver': 'mover', 'class': 'dma', 'loadable': False}, {'driver': 'late', 'class': 'dma', 'loadable': True},
                {'driver': 'uart', 'class': 'serial', 'loadable': False}],
                'mmc_hosts': [], 'mmc_sources': [], 'spi_flash_cs': [{}] * flash, 'dma_closed': [[0, 1, []]] * closed}))
        both, dma, spi, none = facts('both', 1, 1), facts('dma', 0, 1), facts('spi', 1, 0), facts('none', 0, 0)
        self.write('gen.o', '01 R kw_devices\n' + ''.join(f'         U {d}_api\n         U kw_drv_{d}\n' for d in ('nor', 'ctl', 'mover', 'uart')))
        for driver in 'nor', 'ctl', 'mover':
            self.write(driver + '.o', f'01 R {driver}_api\n02 R kw_drv_{driver}\n03 T {driver}_hw_init\n')
        good = 'gen.o', 'nor.o', 'ctl.o', 'mover.o'
        self.expect(self.lint(elf, *self.objects(*good), '--devicetree', both), 0)
        for i, (text, where) in enumerate((
                ('         U mover_api\n', (both, dma)), ('         U kw_drv_mover\n', (both, dma)), ('         w mover_hw_init\n', (both, dma)),
                ('         U ctl_api\n', (both, spi)), ('         U kw_drv_ctl\n', (both, spi)), ('         U nor_hw_init\n', (both, spi)),
                ('         U nor_api\n', (both, spi)), ('01 V kw_devices\n         U nor_api\n', (both, spi)),
                ('01 V kw_drv_mover\n         U mover_api\n', (both, dma)), ('01 R kw_devices\n         U mover_hw_init\n', (both, dma)),
                ('01 R kw_drv_uart\n         U mover_api\n', (both, dma)), ('         U uart_api\n         U late_api\n         U my_api\n', ()),
                ('01 t mover_api\n', ()))):
            self.write(f'app{i}.o', text)
            for one in both, dma, spi, none:
                with self.subTest(text=text, facts=one):
                    r = self.lint(elf, *self.objects(*good, f'app{i}.o'), '--devicetree', one)
                    self.expect(r, *(1, rf'app{i}\.o uses \w+ of a driver of class "(dma|spi|flash)"') if one in where else (0,))
                    self.assertEqual('1 findings' in r.stderr, one in where)

    def test_the_closed_group_of_the_emmc(self):
        """Nobody but the sources of the eMMC stack uses what they define and kw/emmc.h does not declare."""
        elf, tree = code([0xBF00]), 'i.dir/__/__/__/'
        facts = self.write('dt.json', json.dumps({'devices': [], 'spi_flash_cs': [], 'dma_closed': [], 'mmc_hosts': [{'host': 'emmc0', 'driver': 'dw_mshc'}], 'mmc_sources': [
            'drivers/mmc/dw_mshc.c', 'drivers/mmc/mmc_core.c', 'subsys/emmc/kw_emmc.c', 'subsys/emmc/kw_emmc_erase.c',
            'subsys/emmc/kw_emmc_storage.c', '/other/root/drivers/mmc/more.c']}))
        stack = {
            tree + 'drivers/mmc/mmc_core.c.obj': '01 T kw_mmc_owner_request\n02 T kw_mmc_host_lock\n03 T kw_mmc_pass\n         U kw_mmc_hosts\n',
            tree + 'drivers/mmc/dw_mshc.c.obj': '01 R dw_mshc_api\n02 R kw_drv_dw_mshc\n03 T dw_mshc_hw_init\n         U kw_mmc_pass\n         U kw_emmc_attach\n',
            tree + 'subsys/emmc/kw_emmc.c.obj': '01 T kw_emmc_attach\n02 T kw_emmc_cmd\n03 T kw_emmc_transfer\n04 T kw_emmc_quiesce\n         U kw_mmc_owner_request\n',
            'i.dir/0123abcd/kw_emmc_storage.c.obj': '01 T kw_emmc_read\n         U kw_emmc_transfer\n',        # a path that was too long
                # 너무 길었던 경로
            'i.dir/other/root/drivers/mmc/more.c.obj': '01 T more_tune\n         U kw_mmc_pass\n',
            'gen/devicetree_generated.c.obj': '01 R kw_devices\n02 R kw_mmc_hosts\n         U dw_mshc_api\n         U kw_drv_dw_mshc\n',
            'i.dir/main.c.obj': '         U kw_emmc_read\n         U kw_emmc_quiesce\n         U kw_part_read\n'}
        for name, text in stack.items():
            self.write(name, text)
        self.expect(self.lint(elf, *self.objects(*stack), '--devicetree', facts), 0)
        plants = [('app.c.obj', name) for name in ('kw_mmc_owner_request', 'kw_mmc_host_lock', 'kw_mmc_pass', 'kw_emmc_attach', 'kw_emmc_cmd',
                                                   'kw_emmc_transfer', 'dw_mshc_api', 'kw_drv_dw_mshc', 'dw_mshc_hw_init', 'more_tune')]
        plants += [('gen/other_generated.c.obj', 'dw_mshc_api'), ('mine/kw_emmc.c.obj', 'kw_emmc_cmd'), ('mine/mmc_core.c.obj', 'kw_mmc_pass')]
        for letter in 'Uw':
            for file, name in plants:
                with self.subTest(file=file, name=name):
                    self.write(file, f'01 T mine\n         {letter} {name}\n')
                    r = self.lint(elf, *self.objects(*stack, file), '--devicetree', facts)
                    self.expect(r, 1, rf'{re.escape(file)} uses {name}, which belongs to the eMMC stack')
                    self.assertIn('1 findings', r.stderr)
        # An object that looks like one of the stack: by its path, or by a definition that the linker lets stand beside the real one.
        # 경로나 링커가 실제 정의와 함께 허용하는 정의 때문에 스택의 오브젝트처럼 보이는 경우다.
        for i, (file, text, name) in enumerate((
                (tree + 'app/drivers/mmc/mmc_core.c.obj', '', 'kw_mmc_owner_request'), (tree + 'app/drivers/mmc/dw_mshc.c.obj', '', 'kw_mmc_pass'),
                (tree + 'app/subsys/emmc/kw_emmc_erase.c.obj', '', 'kw_emmc_cmd'),
                ('mine/kw_emmc.c.obj', '01 W kw_emmc_attach\n', 'kw_mmc_owner_request'), ('mine/kw_emmc.c.obj', '04 C kw_emmc_attach\n', 'kw_mmc_pass'),
                ('mine/dw_mshc.c.obj', '01 V kw_drv_dw_mshc\n', 'kw_mmc_pass'), ('gen/other.c.obj', '01 V kw_devices\n', 'dw_mshc_api'))):
            with self.subTest(file=file, text=text):
                file = f'p{i}/' + file
                self.write(file, f'{text}         U {name}\n')
                r = self.lint(elf, *self.objects(*stack, file), '--devicetree', facts)
                self.expect(r, 1, rf'{re.escape(file)} uses {name}, which belongs to the eMMC stack')
                self.assertIn('1 findings', r.stderr)
        # The generated file is one that has the devices, and it may name the two tables of a driver only.
        # 생성 파일은 장치가 있는 파일이며 드라이버의 두 테이블만 지정할 수 있다.
        self.write('gen/devicetree_generated.c.obj', stack['gen/devicetree_generated.c.obj'] + '         U dw_mshc_hw_init\n')
        self.expect(self.lint(elf, *self.objects(*stack), '--devicetree', facts), 1, 'devicetree_generated.c.obj uses dw_mshc_hw_init')
        without = self.write('none.json', json.dumps({'devices': [], 'spi_flash_cs': [], 'dma_closed': [], 'mmc_hosts': [], 'mmc_sources': []}))      # an image without an eMMC
            # eMMC가 없는 이미지
        self.write('app.c.obj', '         U kw_emmc_cmd\n')
        self.expect(self.lint(elf, *self.objects(*stack, 'app.c.obj'), '--devicetree', without), 0)

    def test_wrong_use_of_the_object_list(self):
        self.write('w.o', '         w absent\n')
        self.write('lto.o', '00000001 C __gnu_lto_slim\n')
        elf, given = code([0xBF00]), self.objects('w.o')
        self.expect(self.lint(elf, *given[:2]), 2, 'belong together')
        self.expect(self.lint(elf, *given[2:]), 2, 'belong together')
        self.expect(self.lint(elf, *self.objects('w.o', nm=self.path('nonm'))), 2, '--nm .*nonm: No such file')
        self.expect(self.lint(elf, *self.objects('missing.o')), 2, 'list: nm: .*missing.o: no such file')
        self.expect(self.lint(elf, *self.objects()), 2, 'names no object file')
        self.expect(self.lint(elf, *self.objects('w.o', 'lto.o')), 2, 'cannot read objects built with LTO')

    @unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
    def test_weak_references_of_the_compiler(self):
        """The real gcc-nm, objects with and without -flto: a reference without a definition, then with one."""
        nm = os.path.join(os.path.dirname(GCC), 'arm-none-eabi-gcc-nm')
        for flags in ((), ('-flto',)):
            self.compile('w x.o', 'void absent(void) __attribute__((weak)); void f(void); void f(void) { absent(); }\n', *flags)
            self.compile('static.o', 'static __attribute__((used)) void absent(void) { }\n', *flags)
            for other in ((), ('-flto',)):
                self.compile('d.o', 'void absent(void); void absent(void) { }\n', *other)
                self.expect(self.lint(code([0xBF00]), *self.objects('w x.o', 'd.o', nm=nm)), 0)
            self.expect(self.lint(code([0xBF00]), *self.objects('w x.o', nm=nm)), 1, 'undefined weak symbol absent in .*w x.o')
            self.expect(self.lint(code([0xBF00]), *self.objects('w x.o', 'static.o', nm=nm)), 1, 'undefined weak symbol absent')
        # Plain nm sees only a marker in an LTO object, unless the installation has given it the plugin of GCC (xPack 10.3).
        # 설치할 때 GCC 플러그인을 제공한 경우(xPack 10.3)를 제외하면 일반 nm는 LTO 오브젝트에서 표시 하나만 본다.
        plain = os.path.join(os.path.dirname(GCC), 'arm-none-eabi-nm')
        blind = '__gnu_lto_slim' in subprocess.run([plain, self.path('w x.o')], capture_output=True, text=True).stdout
        self.expect(self.lint(code([0xBF00]), *self.objects('w x.o', nm=plain)), *((2, 'give the gcc-nm') if blind else (1, 'symbol absent')))

    def test_functions_that_only_call(self):
        allow = self.write('allow.txt', '# names\n\nlayer    # the reason\n')
        bl, blx, end = [0xF000, 0xF800], [0x4798], [0xBD10]                         # bl .+4; blx r3; pop {r4, pc}
            # bl .+4 다음 blx r3, pop {r4, pc} 순으로 실행한다.

        def elf(words, name='f', size=None, marks=()):
            body = b''.join(struct.pack('<H', w) for w in [*words, 0xBF00, 0xBF00])
            return build([('.text', 1, A | X, 0x1000, 0x1000, body)], [('$t', 0x1000, 0, 0, '.text'), *marks, (
                name, 0x1001, 2 * len(words) if size is None else size, 0x02, '.text')])

        for words, want in (([0xB510, *bl, *end], 'function of 8 bytes'), ([0xB510, 0x4B01, *blx, *end], 'function of 8 bytes'),
                            ([0xB510, 0x2101, *bl, 0x2000, *end], 'function of 12 bytes'), ([0xB510, 0x2101, *bl, 0x2000, 0x3001, *end], None),
                            ([0x2000, 0x4770], None), ([0xE7FE], None), ([*bl, *bl], 'function of 8 bytes')):       # a branch is no call
                                # 분기는 호출로 세지 않는다.
            for name, there in (('f', want), ('layer', None), ('layer.lto_priv.0', None)):
                with self.subTest(words=words, name=name):
                    self.expect(self.lint(elf(words, name), '--thin', allow), 1 if there else 0,
                                f'0x00001000 <{name}>: a {there} that only calls another one: make it inline' if there else '')
        self.expect(self.lint(elf([0xB510, *bl, *end])), 0)                         # only on demand
            # 요청할 때만 처리한다.
        literal = elf([0x4770, 0xBF00, 0x4798, 0x4798], marks=[('$d', 0x1004, 0, 0, '.text')])
        self.expect(self.lint(literal, '--thin', allow), 0)                         # an address that looks like BLX
            # BLX처럼 보이는 주소
        self.expect(self.lint(elf([0xB510, *bl, *end]), '--thin', self.path('none')), 2, 'none')

    @unittest.skipUnless(GCC, 'needs arm-none-eabi-gcc')
    def test_layers_of_the_compiler(self):
        text = 'int g(int a);\nint layer(int a);\nint layer(int a) { return g(a); }\n' \
            'int work(int a, int b);\nint work(int a, int b) { return g(a + 1) * g(b) + a; }\n'
        self.compile('x.o', text)
        with open(self.path('x.o'), 'rb') as f:
            data = f.read()
        self.expect(self.lint(data, '--thin', self.write('no.txt', '')), 1, '<layer>: a function of 8 bytes that only calls another one')
        self.expect(self.lint(data, '--thin', self.write('no.txt', 'layer\n')), 0)

    def test_damaged_files(self):
        """One wrong byte or a cut anywhere: status 0, 1 or 2, never an exception."""
        rng, good = random.Random(1), code([0xBF00, 0xF000, 0xF800, 0x4770], symbols=[('$d', 0x1006, 0, 0, '.text')])
        for _ in range(500):
            bad = bytearray(good)
            bad[rng.choice((rng.randrange(52), rng.randrange(len(bad))))] = rng.choice((0, 1, 255, rng.randrange(256)))
            self.write('x.elf', bytes(bad[:rng.choice((len(bad), len(bad), rng.randrange(len(bad))))]))
            self.assertIn(self.run_in_process(kwlint, self.path('x.elf'), '--isa', 'v6m', '--cpu', 'cortex-m0', '--thin', self.write('no.txt', '')), (0, 1, 2))


if __name__ == '__main__':
    unittest.main()
