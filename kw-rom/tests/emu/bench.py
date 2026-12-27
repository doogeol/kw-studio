"""kw-rom: what the emulator tests have in common: command line, one line of output per case, and the check of
everything the boot contract promises an image at its first instruction."""
import argparse
import os
import sys
import traceback

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))
from devices import STARTS, Broken, Numbers, Rig        # noqa: E402
from kwemu import EmuError                      # noqa: E402
from mkimg import BL1, Maker                    # noqa: E402

HOW_NONE, HOW_CONFIRMED, HOW_TRIAL, HOW_LAST_RESORT, HOW_STREAM = range(5)
FLAG_REQUEST, FLAG_RECOVERY, FLAG_WATCHDOG = 1, 2, 4
GOLDEN = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'bus_golden.txt')


class NotHere(Exception):
    """The case does not exist on this SoC or board; the text says why."""


class Bench:
    """The ROM under test, the numbers of its SoC and board, and a maker of images for them."""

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
            ('pc', cpu.pc, table[1] & ~1), ('MSP', cpu.msp, table[0]), ('r0', cpu.regs[0], c.KW_DT_DATA_RAM_BASE),
            ('r1', cpu.regs[1], 0x4342574B), ('PRIMASK', cpu.primask, 1), ('CONTROL', cpu.control, 0),
            ('IPSR', cpu.ipsr, 0), ('NVIC enable', cpu.enabled >> 16, 0), ('NVIC pending', cpu.pending, 0),
            ('SysTick control', cpu.st_csr & 7, 4)):
        expect(what, seen, wanted)
    if rig.emmc and rig.emmc.state != rig.emmc.IDLE:
        raise Broken('the eMMC device is left in state %d: no CMD0 before the jump' % rig.emmc.state)
    if rig.emmc and rig.emmc.log and rig.emmc.log[-1][0]:       # also when the image came from another medium
                                                                # 이미지가 다른 매체에서 왔어도 적용한다
        raise Broken('the last command to the eMMC is CMD%d, not CMD0' % rig.emmc.log[-1][0])
    if rig.nor:
        expect('NOR chip select', rig.nor.selected, False)
    if rig.uart and rig.uart.ready_at > rig.m.steps:
        raise Broken('a byte is still on the line, for %d clocks: an image that sets up the UART now cuts it off' % (
            rig.uart.ready_at - rig.m.steps))
    block = {'vectors': 0, 'version': 1, 'rom': c.KW_DT_CHIP_ID << 16 | c.KW_DT_ROM_VERSION, 'reset': rig.reset_reason,
             'cores': c.KW_DT_NUM_CPUS, 'flags': 0, 'bl1_slot': 0, 'bl1_how': 0, 'fw_slot': 0, 'fw_how': 0,
             'bl1_version': image.version if image.type == BL1 else 0, 'clk_hz': c.KW_DT_RESET_HZ, 'valid': True, **block}
    if rig.wdt and rig.wdt.period:                      # a watchdog runs, whoever started it
                                                        # 누가 시작했든 watchdog이 동작 중이다
        block['flags'] |= FLAG_WATCHDOG
    for name, wanted in block.items():
        expect(name, getattr(s, name), wanted)
    for i, byte in enumerate(rig.m.read_bytes(image.load, len(image.file) - 4096)):
        if byte != image.file[4096 + i]:
            raise Broken('payload byte %d is wrong in RAM' % i)
    return s


def golden(name):
    """case -> hashes of its starts, from bus_golden.txt, for `name` = board and test; None when the file has not this board."""
    found, known = {}, False
    with open(GOLDEN, encoding='ascii') as f:
        for line in f:
            words = line.split('#')[0].split()
            known |= words[:1] == name.split()[:1]
            if words[:2] == name.split():
                found.setdefault(words[2].split('.')[0], []).append(words[3])
    return found if known else None


def main(doc, *cases, more=()):
    """Runs the cases, each a function of a Bench that returns a line of text; its docstring begins with its number.
    `more` names further arguments of the command line; they become attributes of the Bench.

    With --bus "BOARD TEST" the starts of every case are compared with the hashes of bus_golden.txt (class Bus of
    devices.py), if the file has any of this board; --bus-record prints them in the form of the file instead."""
    p = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('rom', help='rom.elf')
    p.add_argument('numbers', help='numbers of SoC and board, made by CMakeLists.txt')
    p.add_argument('image', help='image.S, assembled')
    for name in more:
        p.add_argument(name)
    p.add_argument('--bus', metavar='NAME', help='board and test in bus_golden.txt')
    p.add_argument('--bus-record', action='store_true', help='print the hashes, compare nothing')
    a = p.parse_args()
    wanted = golden(a.bus) if a.bus and not a.bus_record else None
    with open(a.image, 'rb') as f:
        code = f.read()
    chip, failed = Numbers(a.numbers), 0
    for case in cases:
        name = case.__doc__.split(':')[0]
        bench = Bench(a.rom, chip, code)
        for extra in more:
            setattr(bench, extra, getattr(a, extra))
        del STARTS[:]
        try:
            text = case(bench)
            if wanted is not None:
                expect('bus hashes of the starts', STARTS, wanted.get(name, []))
                text += '; bus of %d starts as recorded' % len(STARTS)
            print('%-4s pass  %s' % (name, text), flush=True)
            if a.bus_record:
                print(''.join('%s %s.%d %s\n' % (a.bus, name, i, h) for i, h in enumerate(STARTS, 1)), end='', flush=True)
        except NotHere as why:
            print('%-4s n/a   %s' % (name, why), flush=True)
        except (AssertionError, EmuError) as error:
            failed += 1
            where = traceback.extract_tb(error.__traceback__)
            line = [f.lineno for f in where if f.filename == case.__code__.co_filename]
            print('%-4s FAIL  %s (line %s of %s)' % (name, error, line[-1] if line else '?',
                                                     os.path.basename(case.__code__.co_filename)), flush=True)
    sys.exit(1 if failed else 0)
