#!/usr/bin/env python3
"""Run an inherited board-defined rom_main() from reset on a simulated Cortex-M0."""
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
sys.path.insert(0, str(ROOT / 'tests' / 'emu'))
import runner  # noqa: E402
from bench import Bench, FLAG_RECOVERY, FLAG_REQUEST, HOW_CONFIRMED, HOW_STREAM, Numbers, arrived  # noqa: E402
from devices import BOOT_AREAS, NOR, REQ_MAGIC, STREAM  # noqa: E402
from test_stream import Files  # noqa: E402

# An invented register supplies a stop strap and the SoC's UART permission.
STRAPS = 0x40070000
HEADER = """#ifndef KW_BOARD_ENTRY_BASE_H
#define KW_BOARD_ENTRY_BASE_H
#include <ref_m0/kw_board.h>
#define ENTRY_STRAPS rd32(0x%Xu)
#define soc_stream_allowed() (!(ENTRY_STRAPS & 2u))
#endif
""" % STRAPS

# The board chooses reset, then UART, then NOR. The default board prefers eMMC.
MAIN = """#include <kw/rom_main.h>

void rom_main(void)
{
    soc_early_init();
    rom_boot_prepare();
    if (ENTRY_STRAPS & 1u)
        rom_fault();
    rom_scan_medium(KW_MEDIUM_STREAM);  /* invalid as storage, even if the UART exists */
    if (rom_try_recovery() == KW_RJ_NONE && (rom_req & KW_REQ_RECOVERY))
        SHARE->flags |= KW_INFO_F_RECOVERY;
    rom_scan_medium(KW_MEDIUM_NOR);
    rom_fault();
}
"""


class BoardMain(unittest.TestCase):
    @classmethod
    def configure(cls, board):
        runner.run(['cmake', '-S', '.', '-B', 'build/' + board, '-G', 'Unix Makefiles',
                    '-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake', '-DKW_BOARD=' + board], cls.root)

    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory(prefix='entry-')
        cls.addClassCleanup(folder.cleanup)
        cls.root = Path(folder.name).resolve() / 'kw-rom'
        runner.copy_project(ROOT, cls.root)
        base = cls.root / 'boards' / 'entry_base'
        leaf = cls.root / 'boards' / 'entry_leaf'
        base.mkdir()
        leaf.mkdir()
        (base / 'board.cmake').write_text('set(KW_BOARD_BASE ref_m0)\nset(KW_BOARD_MAIN main.c)\n')
        (base / 'kw_board.h').write_text(HEADER)
        (base / 'main.c').write_text(MAIN)
        (leaf / 'board.cmake').write_text('set(KW_BOARD_BASE entry_base)\n')
        cls.bench = cls.build('entry_leaf')

    @classmethod
    def build(cls, board):
        cls.configure(board)
        build = cls.root / 'build' / board
        runner.run(['cmake', '--build', str(build), '-j', '1', '--target', 'rom_bin', 'numbers.txt_made', 'sim_image'],
                   cls.root)
        emu = build / 'tests' / 'emu'
        return Bench(build / 'rom.elf', Numbers(emu / 'numbers.txt'), (emu / 'image.bin').read_bytes())

    def rig(self, straps):
        self.recovery = self.bench.make.bl1(7)
        self.factory = self.bench.make.firmware(5, confirmed=True)
        rig = self.bench.rig(sender=Files(self.recovery.file))
        rig.m.map_mmio(STRAPS, 4, read=lambda addr, width, core: straps)
        rig.install(BOOT_AREAS, 1, self.bench.make.bl1(11, confirmed=True))
        rig.install(NOR, 3, self.factory)
        return rig

    def test_reset_before_media(self):
        rig = self.rig(1)
        rig.request(0xABCD0710)
        self.assertEqual(rig.m.run(5000), 'sysresetreq')
        self.assertFalse(rig.m.cores[0].fault_reason)
        self.assertEqual(rig.m.read_bytes(rig.chip.KW_DT_DATA_RAM_BASE + 36, 12),
                         struct.pack('<III', REQ_MAGIC, 0xABCD0700, 0xABCD0700 ^ 0xffffffff))
        self.assertIsNone(rig.uart.first_use)
        self.assertEqual(rig.nor.codes, [])
        self.assertEqual(rig.emmc.log, [])

    def test_recovery_first(self):
        rig = self.rig(0)
        rig.boot()
        arrived(rig, self.recovery, medium=STREAM, bl1_how=HOW_STREAM, reject=(0,) * 4)
        self.assertEqual(rig.nor.codes, [])
        self.assertEqual(rig.emmc.log, [])

    def test_gated_recovery(self):
        rig = self.rig(2)
        rig.request(0x10)
        rig.boot()
        arrived(rig, self.factory, medium=NOR, fw_slot=3, fw_how=HOW_CONFIRMED, flags=FLAG_REQUEST | FLAG_RECOVERY)
        self.assertIsNone(rig.uart.first_use)
        self.assertEqual(rig.emmc.log, [])

    def test_override_without_boot_services(self):
        """The leaf owns the first instruction in C, even before consuming the KW request."""
        leaf = self.root / 'boards' / 'entry_override'
        leaf.mkdir()
        (leaf / 'board.cmake').write_text('set(KW_BOARD_BASE entry_base)\nset(KW_BOARD_MAIN product.c)\n')
        (leaf / 'product.c').write_text('#include <kw/rom_main.h>\n'
                                        'void rom_main(void) { soc_early_init(); rom_fault(); }\n')
        rig = self.build('entry_override').rig()
        rig.request(0x10)
        self.assertEqual(rig.m.run(5000), 'sysresetreq')
        self.assertFalse(rig.m.cores[0].fault_reason)
        self.assertEqual(rig.m.read_bytes(rig.chip.KW_DT_DATA_RAM_BASE + 36, 12),
                         struct.pack('<III', REQ_MAGIC, 0x10, 0xffffffef))
        self.assertIsNone(rig.uart.first_use)
        self.assertEqual((rig.nor.codes, rig.emmc.log), ([], []))

    def test_no_uart(self):
        """A board without a recovery UART may still call the optional service."""
        leaf = self.root / 'boards' / 'entry_no_uart'
        leaf.mkdir()
        (leaf / 'board.cmake').write_text('set(KW_BOARD_BASE entry_base)\n')
        (leaf / 'board.dts').write_text('#include <ref_m0/board.dts>\n'
                                        '/ { chosen { /delete-property/ kw,recovery-uart; }; };\n'
                                        '&uart0 { status = "disabled"; };\n')
        bench = self.build('entry_no_uart')
        rig = bench.rig()
        rig.m.map_mmio(STRAPS, 4, read=lambda addr, width, core: 0)
        factory = bench.make.firmware(9, confirmed=True)
        rig.install(NOR, 3, factory)
        rig.request(0x10)
        rig.boot()
        arrived(rig, factory, medium=NOR, fw_slot=3, fw_how=HOW_CONFIRMED, flags=FLAG_REQUEST | FLAG_RECOVERY)
        self.assertIsNone(rig.uart)

    def test_missing_main(self):
        broken = self.root / 'boards' / 'entry_missing'
        broken.mkdir()
        (broken / 'board.cmake').write_text('set(KW_BOARD_BASE entry_base)\nset(KW_BOARD_MAIN missing.c)\n')
        with self.assertRaisesRegex(runner.Failed, 'KW_BOARD_MAIN'):
            self.configure('entry_missing')


if __name__ == '__main__':
    if not shutil.which('arm-none-eabi-gcc'):
        sys.exit(77)
    runner.stop_on_sigterm()
    unittest.main(verbosity=0)
