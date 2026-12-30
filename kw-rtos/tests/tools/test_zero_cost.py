#!/usr/bin/env python3
"""What the components diag and trig cost: nothing while their options are off, and what
data/zero_cost.tsv allows for each of diag that is on. And what the guards of the SPI chip selects, of the eMMC commands and of
the DMA channels cost.
An application (cmake/KwRtosConfig.cmake) with one image for every case, for a Cortex-M3 and a Cortex-M0. Needs cmake and
arm-none-eabi-gcc; without them the exit status is 77 (skipped)."""
import itertools
import json
import os
import re
import shutil
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem, run
from tooltest import ROOT

from kwelf import Elf, STT_FUNC

sys.path.append(os.path.join(ROOT, 'tests', 'emu'))
import ratchet                                                                  # noqa: E402

DATA = os.path.join(ROOT, 'tests', 'tools', 'data')
PARTS = 'kernel work arch arch_kernel arch_common soc boot libc libgcc crc fmt err shell'
BOARDS = {'ref_m3_r2': 0, 'emu_m0': 1}                  # board -> column of its load limit; r2: the Cortex-M3 with four cores
                                                        # 보드별 로드 한도 열이다. r2는 코어가 4개인 Cortex-M3다.
SLACK = 1.03                                            # with GCC 13.3; ratchet.py has more for the bytes of other versions
                                                        # GCC 13.3 기준이다. 다른 버전의 바이트 수는 ratchet.py에 추가로 있다.
# Names that only the components define, and the sections that go with it.
# 해당 구성 요소만 정의하는 이름과 관련 섹션이다.
OURS = re.compile(r'(__)?kw_(log|crash|sup|recovery|mline|xfer|diag|trig|image_info|build_(id|word))(_|$)|kw_status_')
SECTIONS = ('.kw_info', '.note.gnu.build-id', '.kw_logstr', '.kw_crash')
# Option -> what the rules at the end of kw/kw_config.h demand with it.
# 옵션별로 kw/kw_config.h 끝의 규칙이 함께 요구하는 항목이다.
INFO, SHELL = {'IMAGE_INFO': 1}, {'SHELL': 1}
OPTIONS = {'IMAGE_INFO': {}, 'LOG_LEVEL': INFO, 'LOG_TEXT': {}, 'LOG_KEEP': INFO, 'LOG_SYNC': {}, 'COUNTERS': {}, 'MEM_STATS': {},
           'CRASH_RECORD': INFO, 'SUPERVISE': {}, 'RECOVERY': {**INFO, 'CRASH_RECORD': 1}, 'DIAG_SHELL': {**INFO, **SHELL},
           'XFER': SHELL}


def limits():
    with open(os.path.join(DATA, 'zero_cost.tsv'), encoding='utf-8') as f:
        rows = [line.split() for line in f if line.strip() and line[0] != '#']
    return {part: (below, on, [int(n) for n in numbers]) for part, below, on, *numbers in rows}


class ZeroCost(BuildSystem):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        os.makedirs(cls.at('app'))
        shutil.copy(os.path.join(DATA, 'zero_cost.c'), cls.at('app'))
        cls.configs = {'': '', '-': '', 'plain_shell': 'KW_CFG_SHELL=1', 'info_shell': 'KW_CFG_SHELL=1 KW_CFG_IMAGE_INFO=1'}
        text = ['cmake_minimum_required(VERSION 3.21)', 'find_package(KwRtos REQUIRED)', 'project(zero C ASM)']

        def image(name, config, marks=1, parts=PARTS + ' mline diag trig'):
            text.append(f'kw_add_image({name} COMPONENTS {parts} SOURCES zero_cost.c {"CONFIG " + config if config else ""})\n'
                        f'target_compile_definitions({name}.normal PRIVATE MARKS={marks})')
        image('unmarked', '', 0, PARTS)
        image('absent', '', parts=PARTS)
        image('off', '')
        for name in 'plain_shell', 'info_shell':
            image(name, cls.configs[name])
        image('shell_absent', 'KW_CFG_SHELL=1', parts=PARTS)
        for part, (below, on, _) in limits().items():
            cls.configs[part] = f'{cls.configs[below]} {on}'.strip()
            image(part, cls.configs[part])
        with open(cls.at('app', 'CMakeLists.txt'), 'w', encoding='utf-8') as f:
            f.write('\n'.join(text) + '\n')
        for board in BOARDS:
            tree = cls.at(board)
            r = run(['cmake', '-S', cls.at('app'), '-B', tree, '-G', cls.generator, f'-DKW_BOARD={board}', f'-DKwRtos_DIR={cls.src}/cmake'])
            if r.status == 0:
                r = run(['cmake', '--build', tree, '-j', base.JOBS])
            if r.status:
                raise AssertionError(f'{board}: {r.text[-3000:]}')

    def file(self, board, name, end):
        return self.at(board, 'images', name, name + end)

    def bytes(self, board, name):
        with open(self.file(board, name, '.bin'), 'rb') as f:
            return f.read()

    def sizes(self, board, name):
        with open(self.at(board, 'images', name, 'size.json'), encoding='utf-8') as f:
            return json.load(f)['sizes']

    def test_off(self):
        """The same bytes without the lines that use the component, without the component, and with both."""
        for board in BOARDS:
            with self.subTest(board=board):
                self.assertEqual(self.bytes(board, 'unmarked'), self.bytes(board, 'absent'))
                self.assertEqual(self.bytes(board, 'absent'), self.bytes(board, 'off'))
                self.assertEqual(self.bytes(board, 'shell_absent'), self.bytes(board, 'plain_shell'))
                for name in 'off', 'plain_shell':
                    elf = Elf(self.file(board, name, '.elf'))
                    self.assertEqual([s.name for s in elf.symbols if OURS.match(s.name)], [])
                    self.assertEqual([s.name for s in elf.sections if s.name in SECTIONS], [])

    def test_on(self):
        """Every option is there, and costs no more than its row says."""
        table = []
        for board, column in BOARDS.items():
            for part, (below, _, numbers) in limits().items():
                before, after = self.sizes(board, 'off' if below == '-' else below), self.sizes(board, part)
                load, ram = after['load'] - before['load'], after['ram'] - before['ram']
                table.append(f'{board:8} {part:10} load {load:5} of {numbers[column]:5}   ram {ram:4} of {numbers[2]:4}')
                with self.subTest(board=board, part=part):
                    self.assertGreater(load + ram, 0, 'the option has no effect at all')
                    self.assertLessEqual(load, ratchet.limit(numbers[column] * SLACK))
                    self.assertLessEqual(ram, numbers[2] * SLACK)
        print('\n' + '\n'.join(table), file=sys.stderr)

    def test_pairs(self):
        """Every option and every pair of them compiles, with nothing but what the rules demand."""
        sources = [os.path.join(self.src, 'lib/utils/kw_mline.c'), os.path.join(self.src, 'tests/build/diag/calls.c')]
        folder = os.path.join(self.src, 'subsys/diag')
        sources += [os.path.join(folder, n) for n in sorted(os.listdir(folder)) if n.endswith('.c')]
        with open(os.path.join(folder, 'CMakeLists.txt'), encoding='utf-8') as f:
            guards = {file: option for option, files in re.findall(r'SOURCES_IF KW_CFG_(\w+)\s+([^)\n]*)', f.read()) for file in files.split()}
        options = self.read('ref_m3_r2', 'images', 'off', 'cflags.txt').split('\n')
        options += ['-I', self.at('ref_m3_r2', 'gen', 'source')]       # kw_build_info.h: only sets with the identity have the path
            # kw_build_info.h의 경로는 식별 정보가 있는 구성에만 있다.
        auto = self.at('ref_m3_r2', 'images', 'off', 'kw_autoconf.h')
        self.assertIn(auto, options)
        with open(auto, encoding='utf-8') as f:
            text = f.read()
        done = 0
        for chosen in [(), *itertools.combinations(OPTIONS, 1), *itertools.combinations(OPTIONS, 2), tuple(OPTIONS)]:
            on = {k: v for name in chosen for k, v in {**OPTIONS[name], name: 1}.items()}
            new = re.sub(rf'^#define KW_CFG_({"|".join(OPTIONS)}|SHELL) .*\n', '', text, flags=re.M)     # the defaults are not in it
                # 기본값은 포함하지 않는다.
            new = ''.join(f'#define KW_CFG_{name} {value}\n' for name, value in on.items()) + new
            path = self.at('pair.h')
            with open(path, 'w', encoding='utf-8') as f:
                f.write(new)
            files = [s for s in sources if on.get(guards.get(os.path.basename(s)), 1 if os.path.basename(s) not in guards else 0)]
            r = run(['arm-none-eabi-gcc', *[path if o == auto else o for o in options if o], '-fsyntax-only', *files])
            self.assertEqual(r.status, 0, (chosen, r.text[-1500:]))
            done += len(files)
        self.assertGreater(done, 200)


class SpiGuard(BuildSystem):
    """What keeps others from the chip select of a flash (kw/drivers/spi.h): nothing on a board whose SPI buses have no flash, and
    no more than was measured on one that has."""
    IMAGE = 'kernel work arch arch_kernel arch_common soc boot libc libgcc crc SOURCES zero_cost_spi.c'
    NAMES = {'kw_spi_mem_owner', 'kw_spi_life', 'kw_spi_flash_life', 'kw_spi_not_held', 'kw_spi_pass', 'kw_spi_flash_cs', 'spi_pass'}
    # Bytes of the functions of spi_core.c and of xspi.c on ref_m3, without a flash and with one.
    # ref_m3에서 플래시가 없을 때와 있을 때 spi_core.c와 xspi.c 함수들의 바이트 수다.
    SIZES = {'without': (602, 1350), 'with_flash': (1030, 1654)}

    def test_size(self):
        os.makedirs(self.at('app'))
        for name in 'zero_cost_spi.c', 'zero_cost_spi.overlay.dts':
            shutil.copy(os.path.join(DATA, name), self.at('app'))
        with open(self.at('app', 'CMakeLists.txt'), 'w', encoding='utf-8') as f:
            f.write('cmake_minimum_required(VERSION 3.21)\nfind_package(KwRtos REQUIRED)\nproject(zero C ASM)\n'
                    f'kw_add_image(without COMPONENTS {self.IMAGE} DT_OVERLAYS zero_cost_spi.overlay.dts)\n'
                    f'kw_add_image(with_flash COMPONENTS {self.IMAGE})\n')
        self.expect(run(['cmake', '-S', self.at('app'), '-B', self.at('t'), '-G', self.generator, '-DKW_BOARD=ref_m3',
                         f'-DKwRtos_DIR={self.src}/cmake']), 0)
        self.expect(run(['cmake', '--build', self.at('t'), '-j', base.JOBS]), 0)
        for image, limits in self.SIZES.items():
            symbols = [s for s in Elf(self.at('t', 'images', image, image + '.elf')).symbols if s.shndx]
            self.assertEqual({s.name for s in symbols} & self.NAMES, self.NAMES if image == 'with_flash' else set())
            for pattern, limit in zip((r'kw_spi_(?!dma|flash)|spi_(check|entry|mem|is|lock_ready|ctlr_transfer)', 'xspi_'), limits):
                size = sum(s.size for s in symbols if s.type == STT_FUNC and re.match(pattern, s.name))
                with self.subTest(image=image, functions=pattern, size=size):
                    self.assertGreater(size, limit // 2)
                    self.assertLessEqual(size, ratchet.limit(limit))


class EmmcGuard(BuildSystem):
    """What keeps others from sending commands to an eMMC (drivers/mmc/mmc_owner.h): nothing on a board without one, also when a
    controller is described and switched off, and no more than was measured with each controller."""
    IMAGE = 'kernel work arch arch_kernel arch_common soc boot libc libgcc crc SOURCES zero_cost_emmc.c'
    NAMES = {'kw_mmc_owner_request', 'kw_mmc_owner_set_ios', 'kw_mmc_pass', 'kw_mmc_life', 'kw_mmc_hosts', 'mmc_doors', 'mmc_rules', 'mmc_switches'}
    # Bytes on ref_m3: functions and constants of mmc_core.c; the operations of the host; kw_dma_start(), on a
    # board with a flash. Count the validation helper even if the compiler specializes it.
    # ref_m3에서 mmc_core.c의 함수와 상수, 호스트 연산, 플래시가 있는 보드의 kw_dma_start()가 차지하는 바이트 수다.
    # 컴파일러가 검사 함수를 특수화한 경우에도 그 크기를 합산한다.
    SIZES = {'none': (0, 0, 480), 'dw': (1227, 744, 480), 'sdhci': (1227, 932, 480)}
    PARTS = (r'kw_mmc_|mmc_(rules|switches|judge|row|enter|open|close)',
             r'(dw_mshc|dwcmshc)_(request|set_ios|hw_reset)$',
             r'(kw_dma_start|dma_run|dma_shape)(?:\.|$)')

    def test_size(self):
        os.makedirs(self.at('app'))
        for name in 'zero_cost_emmc.c', 'zero_cost_emmc_none.overlay.dts', 'zero_cost_emmc_sdhci.overlay.dts':
            shutil.copy(os.path.join(DATA, name), self.at('app'))
        with open(self.at('app', 'CMakeLists.txt'), 'w', encoding='utf-8') as f:
            f.write('cmake_minimum_required(VERSION 3.21)\nfind_package(KwRtos REQUIRED)\nproject(zero C ASM)\n'
                    f'kw_add_image(none COMPONENTS {self.IMAGE} DT_OVERLAYS zero_cost_emmc_none.overlay.dts)\n'
                    f'kw_add_image(dw COMPONENTS {self.IMAGE})\n'
                    f'kw_add_image(sdhci COMPONENTS {self.IMAGE} DT_OVERLAYS zero_cost_emmc_sdhci.overlay.dts)\n')
        self.expect(run(['cmake', '-S', self.at('app'), '-B', self.at('t'), '-G', self.generator, '-DKW_BOARD=ref_m3',
                         f'-DKwRtos_DIR={self.src}/cmake']), 0)
        self.expect(run(['cmake', '--build', self.at('t'), '-j', base.JOBS]), 0)
        for image, limits in self.SIZES.items():
            symbols = [s for s in Elf(self.at('t', 'images', image, image + '.elf')).symbols if s.shndx]
            self.assertEqual({s.name for s in symbols} & self.NAMES, set() if image == 'none' else self.NAMES)
            for pattern, limit in zip(self.PARTS, limits):
                size = sum(s.size for s in symbols if re.match(pattern, s.name))
                with self.subTest(image=image, part=pattern, size=size):
                    self.assertGreaterEqual(size, limit // 2)
                    self.assertLessEqual(size, ratchet.limit(limit))


class DmaGuard(BuildSystem):
    """What keeps a DMA transfer from the registers of an eMMC host and of an SPI controller with a flash (kw/drivers/dma.h): nothing on a
    board that has neither, and no more than was measured with each of them."""
    IMAGE = 'kernel work arch arch_kernel arch_common soc boot libc libgcc crc SOURCES zero_cost_emmc.c'
    NAMES = {'kw_dma_issue_cold', 'kw_dma_no_slot', 'kw_dma_life', 'kw_dma_closed'}
    DOOR = {'kw_dma_start_owner', 'kw_dma_grants', 'kw_spi_is_mine'}
    # Overlay; bytes on ref_m3: functions and constants of dma_core.c, functions of pl080.c; names. The row `without` is what both had
    # before there was a guard.
    # 오버레이, ref_m3에서 dma_core.c의 함수와 상수 및 pl080.c 함수의 바이트 수, 이름 순이다. without 행은 보호 기능이 생기기 전
    # 두 파일의 수치다.
    CASES = {'without': ('zero_cost_dma_none', (996, 986), set()), 'emmc': ('zero_cost_spi', (1438, 1196), NAMES),
             'flash': ('zero_cost_dma_flash', (1880, 1186), NAMES | DOOR)}

    def test_size(self):
        os.makedirs(self.at('app'))
        for name in 'zero_cost_emmc.c', *(overlay + '.overlay.dts' for overlay, _, _ in self.CASES.values()):
            shutil.copy(os.path.join(DATA, name), self.at('app'))
        with open(self.at('app', 'CMakeLists.txt'), 'w', encoding='utf-8') as f:
            f.write('cmake_minimum_required(VERSION 3.21)\nfind_package(KwRtos REQUIRED)\nproject(zero C ASM)\n' +
                    ''.join(f'kw_add_image({image} COMPONENTS {self.IMAGE} DT_OVERLAYS {overlay}.overlay.dts)\n'
                            for image, (overlay, _, _) in self.CASES.items()))
        self.expect(run(['cmake', '-S', self.at('app'), '-B', self.at('t'), '-G', self.generator, '-DKW_BOARD=ref_m3',
                         f'-DKwRtos_DIR={self.src}/cmake']), 0)
        self.expect(run(['cmake', '--build', self.at('t'), '-j', base.JOBS]), 0)
        for image, (_, limits, names) in self.CASES.items():
            symbols = [s for s in Elf(self.at('t', 'images', image, image + '.elf')).symbols if s.shndx]
            self.assertEqual({s.name for s in symbols} & (self.NAMES | self.DOOR), names)
            for pattern, limit in zip((r'(kw_)?dma_(?!ram|map|unmap|sync)', r'pl080_(?!api|cfg)'), limits):
                size = sum(s.size for s in symbols if re.match(pattern, s.name))
                with self.subTest(image=image, functions=pattern, size=size):
                    self.assertGreaterEqual(size, limit // 2)
                    self.assertLessEqual(size, ratchet.limit(limit))


for _generator in base.GENERATORS[:1]:                  # what an option costs does not depend on the generator
                                                        # 옵션 비용은 생성기에 따라 달라지지 않는다.
    globals()['ZeroCostMake'] = type('ZeroCostMake', (ZeroCost, unittest.TestCase), {'generator': _generator, '__module__': __name__})
    globals()['EmmcGuardMake'] = type('EmmcGuardMake', (EmmcGuard, unittest.TestCase), {'generator': _generator, '__module__': __name__})
    globals()['DmaGuardMake'] = type('DmaGuardMake', (DmaGuard, unittest.TestCase), {'generator': _generator, '__module__': __name__})
    globals()['SpiGuardMake'] = type('SpiGuardMake', (SpiGuard, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    if not (shutil.which('cmake') and shutil.which('arm-none-eabi-gcc')):
        sys.exit(77)
    unittest.main()
