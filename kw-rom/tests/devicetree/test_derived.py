#!/usr/bin/env python3
"""kw-rom: the numbers of every board are the recorded ones, and a derivative differs from its base in what it states only.

usage: test_derived.py DIR        (DIR/<board>/devicetree_facts.h, made when the build was configured)

facts/<board>.h is the recorded file. After a change that is meant, copy the new one there and look at the difference."""
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
BOARDS = os.path.join(HERE, '..', '..', 'boards')
DIR = None

# board -> (board it is compared with, number -> value here); None: the number does not exist here
# 보드를 (비교할 보드, 수치별 현재 값)으로 대응시킨다. None이면 여기에 해당 수치가 없다.
DWCMSHC = {'EMMC0_FIFO': None, 'EMMC0_PWR': '15', 'HAS_DW_MSHC': None, 'DW_MSHC_ERRATUM_RESET_TWICE': None,
           'DW_MSHC_INPUT_HZ': None, 'HAS_DWCMSHC': '1', 'DWCMSHC_ERRATUM_RESET_TWICE': '0', 'DWCMSHC_INPUT_HZ': '0'}
NO_EMMC = {'BOOT_MEDIA': '0x00000003', 'BOOT_EMMC': '0'}
DERIVED_CHIP = {'CHIP_ID': '0x00004B02', 'ROM_VERSION': '3', 'CODE_RAM_SIZE': '0x00018000', 'DATA_RAM_SIZE': '0x0000C000',
                'NUM_CPUS': '1', 'EMMC0_BASE': '0x40018000'}
DIFFERENCES = {
    'direct_m0': ('custom_m0', {}),  # storage and UART both restricted to firmware
    'custom_m0': ('ref_m0', dict(NO_EMMC, HAS_DW_MSHC=None, DW_MSHC_ERRATUM_RESET_TWICE=None,
                                  DW_MSHC_INPUT_HZ=None)),  # new boot policy, same hardware
    'ref_m0_r2': ('ref_m0', {'ROM_VERSION': '2', 'DW_MSHC_ERRATUM_RESET_TWICE': '1'}),                  # silicon revision
        # 실리콘 리비전
    'ref_m0_h': ('ref_m0', {'CHIP_ID': '0x00004B71', 'ROM_VERSION': '32625', **DWCMSHC}),               # other host IP
        # 다른 호스트 IP
    'ref_m0_s': ('ref_m0', {**DERIVED_CHIP, **DWCMSHC}),                                                # derived chip
        # 파생 칩
    'ref_m0_n': ('ref_m0', {**NO_EMMC, 'HAS_DW_MSHC': None, 'DW_MSHC_ERRATUM_RESET_TWICE': None,
                            'DW_MSHC_INPUT_HZ': None}),                                                     # derived board
                                # 파생 보드
    'ref_m0_s_n': ('ref_m0_n', {**DERIVED_CHIP, 'EMMC0_FIFO': None, 'EMMC0_PWR': '15'}),                # both
        # 둘 다
    'ref_m0_t': ('ref_m0', {'CHIP_ID': '0x00004B72', 'ROM_VERSION': '32626', 'RESET_HZ': '12000000', 'EMMC0_DIV_ID': '15',
                            'EMMC0_DIV_XFER': '1', 'UART0_DIV': '104', 'SYS_BASE': '0x40060000', 'STRAP_BASE': '0x40070000'}),
    'ref_m4f': ('ref_m3', {'CHIP_ID': '0x00004B74', 'ROM_VERSION': '32628', 'CPU_ACCEPT': '0x00000030', **DWCMSHC,
                           'DWCMSHC_INPUT_HZ': '24000000'}),
    'ref_m7f': ('ref_m3', {'CHIP_ID': '0x00004B77', 'ROM_VERSION': '32631', 'CPU_ACCEPT': '0x000001C0', 'POLL_CYCLES': '3',
                           'LOOP_CYCLES': '4'})}


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def numbers(board):
    return dict(re.findall(r'^#define KW_DT_(\w+) (\S+)$', read(os.path.join(DIR, board, 'devicetree_facts.h')), flags=re.M))


class Derived(unittest.TestCase):
    def test_recorded(self):
        boards = sorted(n for n in os.listdir(BOARDS) if os.path.isdir(os.path.join(BOARDS, n)))
        self.assertEqual(sorted(n[:-2] for n in os.listdir(os.path.join(HERE, 'facts'))), boards)
        for board in boards:
            with self.subTest(board=board):
                self.assertEqual(read(os.path.join(DIR, board, 'devicetree_facts.h')),
                                 read(os.path.join(HERE, 'facts', board + '.h')))

    def test_differences(self):
        for board, (base, stated) in DIFFERENCES.items():
            with self.subTest(board=board):
                here, there = numbers(board), numbers(base)
                self.assertEqual({n: here.get(n) for n in {**there, **here} if here.get(n) != there.get(n)}, stated)


if __name__ == '__main__':
    DIR = sys.argv.pop(1)
    unittest.main(verbosity=0)
