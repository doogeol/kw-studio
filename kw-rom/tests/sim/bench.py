"""kw-rom: what the simulator tests have in common: command line, one line of output per case, and the check of
everything the boot contract promises an image at its first instruction."""
import argparse
import os
import sys
import traceback

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
from devices import Broken, Numbers, Rig        # noqa: E402
from m0sim import EmuError                      # noqa: E402
from mkimg import BL1, Maker                    # noqa: E402

HOW_NONE, HOW_CONFIRMED, HOW_TRIAL, HOW_LAST_RESORT, HOW_STREAM = range(5)
FLAG_REQUEST, FLAG_RECOVERY, FLAG_WATCHDOG = 1, 2, 4


class NotHere(Exception):
    """The case does not exist on this chip or board; the text says why."""


class Bench:
    """The ROM under test, the numbers of its chip and board, and a maker of images for them."""

    def __init__(self, rom, chip, code, **rig):
        self.rom, self.chip, self.make, self.rig_options = rom, chip, Maker(chip, code), rig
        self.rigs = []

    def rig(self, **options):
        rig = Rig(self.rom, self.chip, **{**self.rig_options, **options})
        self.rigs.append(rig)
        return rig

    @property
    def medium(self):
        """The storage medium that this board tries first."""
        return self.chip.media[0]


def expect(what, seen, wanted):
    if seen != wanted:
        def text(value):
            return '0x%X' % value if isinstance(value, int) and not isinstance(value, bool) else repr(value)
        raise Broken('%s is %s, not %s' % (what, text(seen), text(wanted)))


def arrived(rig, image, **block):
    """Checks the state of contract 7 and the shared block of contract 5 on the first instruction of `image`. `block`
    names the fields of the information block that the case expects; the ones that are always the same are added here."""
    s, c, cpu = rig.shared, rig.chip, rig.m.cores[0]
    table = [int.from_bytes(image.payload[i:i + 4], 'little') for i in (0, 4)]
    for what, seen, wanted in (
            ('pc', cpu.pc, table[1] & ~1), ('MSP', cpu.msp, table[0]), ('r0', cpu.regs[0], c.KW_CHIP_DATA_BASE),
            ('r1', cpu.regs[1], 0x4342574B), ('PRIMASK', cpu.primask, 1), ('CONTROL', cpu.control, 0),
            ('IPSR', cpu.ipsr, 0), ('NVIC enable', cpu.enabled >> 16, 0), ('NVIC pending', cpu.pending, 0),
            ('SysTick control', cpu.st_csr & 7, 4)):
        expect(what, seen, wanted)
    if rig.emmc and rig.emmc.state != rig.emmc.IDLE:
        raise Broken('the eMMC device is left in state %d: no CMD0 before the jump' % rig.emmc.state)
    if rig.emmc and rig.emmc.log and rig.emmc.log[-1][0]:       # also when the image came from another medium
        raise Broken('the last command to the eMMC is CMD%d, not CMD0' % rig.emmc.log[-1][0])
    if rig.nor:
        expect('NOR chip select', rig.nor.control & 2, 0)
    if rig.uart and rig.uart.ready_at > rig.m.steps:
        raise Broken('a byte is still on the line, for %d clocks: an image that sets up the UART now cuts it off' % (
            rig.uart.ready_at - rig.m.steps))
    block = {'vectors': 0, 'version': 1, 'rom': c.KW_CHIP_ID << 16 | c.KW_ROM_VERSION, 'reset': rig.reset_reason,
             'cores': c.KW_CHIP_CORES, 'flags': 0, 'bl1_slot': 0, 'bl1_how': 0, 'fw_slot': 0, 'fw_how': 0,
             'bl1_version': image.version if image.type == BL1 else 0, 'clk_hz': c.KW_CHIP_RESET_HZ, 'valid': True, **block}
    if rig.wdt and rig.wdt.period:                      # a watchdog runs, whoever started it
        block['flags'] |= FLAG_WATCHDOG
    for name, wanted in block.items():
        expect(name, getattr(s, name), wanted)
    for i, byte in enumerate(rig.m.read_bytes(image.load, len(image.file) - 4096)):
        if byte != image.file[4096 + i]:
            raise Broken('payload byte %d is wrong in RAM' % i)
    return s


def main(doc, *cases, more=()):
    """Runs the cases, each a function of a Bench that returns a line of text; its docstring begins with its number.
    `more` names further arguments of the command line; they become attributes of the Bench."""
    p = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('rom', help='rom.elf')
    p.add_argument('numbers', help='numbers of chip and board, made by CMakeLists.txt')
    p.add_argument('image', help='image.S, assembled')
    for name in more:
        p.add_argument(name)
    a = p.parse_args()
    with open(a.image, 'rb') as f:
        code = f.read()
    chip, failed = Numbers(a.numbers), 0
    for case in cases:
        name = case.__doc__.split(':')[0]
        bench = Bench(a.rom, chip, code)
        for extra in more:
            setattr(bench, extra, getattr(a, extra))
        try:
            print('%-4s pass  %s' % (name, case(bench)), flush=True)
        except NotHere as why:
            print('%-4s n/a   %s' % (name, why), flush=True)
        except (AssertionError, EmuError) as error:
            failed += 1
            where = traceback.extract_tb(error.__traceback__)
            line = [f.lineno for f in where if f.filename == case.__code__.co_filename]
            print('%-4s FAIL  %s (line %s of %s)' % (name, error, line[-1] if line else '?',
                                                     os.path.basename(case.__code__.co_filename)), flush=True)
    sys.exit(1 if failed else 0)
