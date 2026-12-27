"""Board "ref_m0_t", PLACEHOLDER test board: its straps in the emulator tests. See class Numbers of tests/emu/devices.py."""
from devices import Registers

STRAPS = 0x40070000                     # node "strap" of board.dts
                                        # board.dts의 "strap" 노드
MEDIA = (1, 3)                          # what board_media() returns with the straps below: eMMC boot areas, SPI NOR
                                        # 아래 스트랩 설정에서 board_media()는 eMMC 부팅 영역과 SPI NOR를 차례로 반환한다


def devices(rig):
    rig.map(STRAPS, 0x100, Registers({0: 0}))
