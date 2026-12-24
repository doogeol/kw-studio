"""Board "ref_m0_t", PLACEHOLDER test board: its straps in the emulator tests. See class Numbers of tests/emu/devices.py."""
from devices import Registers

STRAPS = 0x40070000                     # node "strap" of board.dts
MEDIA = (1, 3)                          # what board_media() returns with the straps below: eMMC boot areas, SPI NOR


def devices(rig):
    rig.map(STRAPS, 0x100, Registers({0: 0}))
