"""The ARMv6-M rule set of kwlint.py against the decoder of the in-tree simulator: two readings of one manual."""
import random
import unittest

import tooltest                                            # noqa: F401  (puts scripts/ on the path)
import kwlint
from kwemu import Machine
from kwemu.errors import EmuError, Fault
from kwemu.thumb import make_decoder

core, memory = Machine().cores[0], {}
decode = make_decoder(core, core._raw, memory.__getitem__)


def legal(hw1, hw2=0):
    """True, False, or None for UDF, which both refuse to execute on purpose."""
    if hw1 & 0xFF00 == 0xDE00 or (hw1 & 0xFFF0 == 0xF7F0 and hw2 & 0xF000 == 0xA000):
        return None
    memory[0x100], memory[0x102] = hw1, hw2
    try:
        return not decode(0x100).text.startswith(('udf', '.inst'))
    except (EmuError, Fault):
        return False


class Cross(unittest.TestCase):
    def test_16_bit(self):
        for hw in range(0x10000):
            if not kwlint.wide(hw) and legal(hw) is not None:
                self.assertEqual(kwlint.check16(hw, 'v6m') is None, legal(hw), f'{hw:04x}')

    def test_32_bit(self):
        rng = random.Random(1)
        fixed = (0x8800, 0x8811, 0x8812, 0x8813, 0x880A, 0x8F4F, 0x8F5F, 0x8F6F, 0xD000, 0xF800, 0x8010, 0x8011, 0x8D10, 0x8F10, 0xA000)
        pairs = [(a, b) for a in range(0xE800, 0x10000) for b in (*fixed, *(rng.randrange(65536) for _ in range(20)))]
        pairs += [(a, b) for a in (*range(0xF380, 0xF390), 0xF3EF, 0xF3BF, *range(0xF7F0, 0xF800)) for b in range(65536)]
        for a, b in pairs:
            if legal(a, b) is not None:
                self.assertEqual(kwlint.check32(a, b, 'v6m') is None, legal(a, b), f'{a:04x} {b:04x}')


if __name__ == '__main__':
    unittest.main()
