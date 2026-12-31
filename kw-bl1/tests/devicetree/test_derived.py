"""The facts of every board, and what a derived chip or board changes in them.  Also what else belongs to a board of this
project: its presets, and the record of its bus accesses.

usage: test_derived.py TREES        TREES = folder with the generated files of every board (CMakeLists.txt of this folder)

facts/<board>.h is the record of devicetree_facts.h of a board.  After a wanted change, and for a new board, compare the new
file in TREES/<board>/ with what you expect and copy it there.
"""
import json
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
BOARDS = sorted(d for d in os.listdir(os.path.join(ROOT, 'boards')) if not d.startswith('.'))

SMALL_CHIP = {'CHIP_ID': (0x4B01, 0x4B02), 'CODE_RAM_SIZE': (0x20000, 0x18000), 'DATA_RAM_SIZE': (0x10000, 0xC000),
              'EMMC0_BASE': (0x40010000, 0x40018000), 'EMMC0_FIFO': (0x200, None), 'EMMC0_PWR': (None, 15)}
NO_DW_MSHC = {'HAS_DW_MSHC': (1, None), 'DW_MSHC_INPUT_HZ': (0, None)}
OTHER_HOST = {**NO_DW_MSHC, 'HAS_DWCMSHC': (None, 1), 'DWCMSHC_INPUT_HZ': (None, 0)}


def cpu(chip, accept, kind, poll, loop):
    return {'CHIP_ID': (0x4B01, chip), 'CPU_ACCEPT': (2, accept), 'CPU_KIND': (1, kind), 'VECTOR_RELAY': (1, 0),
            'POLL_CYCLES': (9, poll), 'LOOP_CYCLES': (14, loop)}


# derived tree, its base, {fact: (value of the base, value here)}; None = the fact is not there
# 파생 트리, 기반 트리, {항목: (기반 값, 현재 값)} 순이다. None이면 해당 항목이 없다.
DERIVED = (
    # derived chip: less RAM, the other eMMC host at another address
    # 파생 칩은 RAM이 더 적고 다른 주소에 다른 eMMC 호스트가 있다.
    ('ref_m0_s', 'ref_m0', dict(SMALL_CHIP, **OTHER_HOST)),
    ('ref_m0_s_rec', 'ref_m0_rec', dict(SMALL_CHIP, **OTHER_HOST)),
    # silicon revision: nothing the board uses; with the clock controller in use the erratum of its driver
    # 실리콘 리비전의 차이 중 보드가 쓰는 것은 없다. 클록 컨트롤러를 쓰면 드라이버의 정오표 항목이 적용된다.
    ('ref_m0_r2', 'ref_m0', {}),
    ('ref_m0_r2.clkc', 'ref_m0.clkc', {'CLKC_ERRATUM_PLL_SLOW_LOCK': (0, 1)}),
    # derived board: no eMMC; the numbers of the node stay
    # 파생 보드는 eMMC가 없다. 노드의 수치는 유지된다.
    ('ref_m0_n', 'ref_m0', {'BOARD_ID': (1, 2), 'BOOT_MEDIA': (0x301, 3), 'BOOT_EMMC': (1, 0), **NO_DW_MSHC}),
    ('ref_m0_rec', 'ref_m0', {'BOOT_STREAM': (0, 1), 'HAS_XUART': (None, 1)}),
    ('custom_m0', 'ref_m0_n', {'BOOT_STREAM': (0, 1), 'HAS_XUART': (None, 1)}),
    ('ref_m0_user', 'ref_m0', {'BOOT_MEDIA': (0x301, 0x302), 'BOOT_EMMC': (1, 2)}),
    # derived chip on a derived board, which has no eMMC, so no driver changes
    # 파생 보드에 파생 칩을 쓴다. eMMC가 없으므로 드라이버 변경이 없다.
    ('ref_m0_s_n', 'ref_m0_n', SMALL_CHIP),
    # vector base register and PLL
    # 벡터 기준 주소 레지스터와 PLL
    ('ref_m0_v', 'ref_m0_user', {'CHIP_ID': (0x4B01, 0x4B70), 'VECTOR_RELAY': (1, 0), 'HAS_CLOCK': (0, 1), 'HAS_CLKC': (None, 1),
                                 'CLKC_PLL_HZ': (None, 8000000), 'CLKC_ERRATUM_PLL_SLOW_LOCK': (None, 0)}),
    # the chip with the Cortex-M3, not derived from the first one: other devices at other addresses, another card clock
    # Cortex-M3를 쓰는 칩은 첫 칩에서 파생되지 않았다. 다른 주소에 다른 장치가 있고 카드 클록도 다르다.
    ('ref_m3', 'ref_m0', dict(cpu(0x4B03, 8, 3, 6, 8), BOARD_ID=(1, 0x11), EMMC0_BASE=(0x40010000, 0x40005000), EMMC0_DIV_ID=(10, 30),
                              EMMC0_DIV_XFER=(0, 1), DW_MSHC_INPUT_HZ=(0, 24000000), SPI0_BASE=(0x40020000, 0x40004000),
                              UART0_BASE=(0x40030000, 0x40001000), CLKC_BASE=(0x40000000, None))),
    ('ref_m3_n', 'ref_m3', {'BOARD_ID': (0x11, 0x1A), 'BOOT_MEDIA': (0x301, 3), 'BOOT_EMMC': (1, 0), 'HAS_DW_MSHC': (1, None),
                            'DW_MSHC_INPUT_HZ': (24000000, None)}),
    ('ref_m3_rec', 'ref_m3', {'BOOT_STREAM': (0, 1), 'HAS_XUART': (None, 1)}),
    # other CPUs; the M4 also has the other host IP at the same address
    # 다른 CPU들이다. M4에는 같은 주소에 다른 호스트 IP도 있다.
    ('ref_m4f', 'ref_m0', dict(cpu(0x4B74, 0x30, 4, 6, 8), EMMC0_FIFO=(0x200, None), EMMC0_PWR=(None, 15), **OTHER_HOST)),
    ('ref_m7f', 'ref_m0', cpu(0x4B77, 0x1C0, 6, 3, 4)),
    ('ref_rv32', 'ref_m0', dict(cpu(0x4B7A, 0x10000, 0x10, 3, 4), SYS_BASE=(None, 0x40050000))),
)


def text(tree):
    with open(os.path.join(TREES, tree, 'devicetree_facts.h')) as f:
        return f.read()


def facts(tree):
    return {name: int(value, 0) for name, value in re.findall(r'^#define KW_DT_(\w+) (\w+)$', text(tree), re.M)}


class Derived(unittest.TestCase):
    maxDiff = None

    def test_facts_of_every_board(self):
        self.assertEqual(sorted(f[:-2] for f in os.listdir(os.path.join(HERE, 'facts')) if f.endswith('.h')), BOARDS)
        for board in BOARDS:
            with open(os.path.join(HERE, 'facts', board + '.h')) as f:
                self.assertEqual(text(board), f.read(), board)

    def test_a_derived_tree_differs_in_the_listed_facts_only(self):
        for tree, base, changes in DERIVED:
            old, new = facts(base), facts(tree)
            self.assertEqual({n: (old.get(n), new.get(n)) for n in old.keys() | new.keys() if old.get(n) != new.get(n)}, changes, tree)

    def test_every_derived_board_is_in_the_table(self):
        listed = {tree for tree, _, _ in DERIVED}
        for board in BOARDS:
            with open(os.path.join(ROOT, 'boards', board, 'board.cmake')) as f:
                if 'KW_BOARD_BASE' in f.read():
                    self.assertIn(board, listed)


class Boards(unittest.TestCase):
    def test_a_chip_accepts_every_kind_its_cpu_executes(self):
        """Contract 9.1.  A CPU with FPU also runs the images that do not use it; BL1 itself is built without."""
        runs = {1: {1}, 2: {1, 2}, 3: {3}, 4: {4}, 6: {6}, 0x10: {0x10}}
        fpu = {'ref_m4f': {5}, 'ref_m7f': {7, 8}}
        for board in BOARDS:
            f = facts(board)
            wanted = runs[f['CPU_KIND']] | fpu.get(board, set())
            self.assertEqual({n for n in range(32) if f['CPU_ACCEPT'] >> n & 1}, wanted, board)

    def test_card_clock(self):
        """Contract 3.1: at most 400 kHz during the identification, then at most 20 MHz; and not much less."""
        for board in BOARDS:
            f = facts(board)
            hz = f.get('DW_MSHC_INPUT_HZ') or f.get('DWCMSHC_INPUT_HZ') or f['CLOCK_HZ']
            if f['BOOT_EMMC']:
                slow, fast = (hz / (2 * f['EMMC0_DIV_' + n] or 1) for n in ('ID', 'XFER'))
                self.assertTrue(200e3 <= slow <= 400e3 and 4e6 <= fast <= 20e6, (board, slow, fast))

    def test_every_board_has_its_presets(self):
        with open(os.path.join(ROOT, 'CMakePresets.json')) as f:
            presets = json.load(f)
        names = sorted(p['name'] for p in presets['configurePresets'] if not p.get('hidden'))
        self.assertEqual(names, sorted(n + twin for n in BOARDS + ['host'] for twin in ('', '-make')))
        for kind in ('buildPresets', 'testPresets'):
            self.assertEqual(sorted(p['name'] for p in presets[kind]), names)
        for p in presets['configurePresets']:
            if p['name'] in BOARDS:
                self.assertEqual(p['cacheVariables'], {'KW_BOARD': p['name']})

    def test_bus_accesses_are_recorded(self):
        """A board without a record would pass sim.start without the comparison."""
        with open(os.path.join(ROOT, 'tests', 'emu', 'bus_golden.txt')) as f:
            recorded = {line.split()[0] for line in f if not line.startswith('#')}

        def setting(folder, listing, variable, base):
            """The value of a variable for a board or chip: its own, or that of the nearest base."""
            with open(os.path.join(ROOT, *folder.split('/'), listing)) as f:
                values = dict(re.findall(r'^set\((\w+) ([^\s)]+)', f.read(), re.M))
            return values.get(variable) or setting(folder.split('/')[0] + '/' + values[base], listing, variable, base)
        for board in BOARDS:
            soc = setting('boards/' + board, 'board.cmake', 'KW_SOC', 'KW_BOARD_BASE')
            if setting('soc/' + soc, 'soc.cmake', 'KW_CPU', 'KW_SOC_BASE') == 'cortex-m0':
                self.assertIn(board, recorded, 'record it: tests/emu/test_start.py --record')


if __name__ == '__main__':
    TREES = sys.argv.pop(1)
    unittest.main()
