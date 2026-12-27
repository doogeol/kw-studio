"""SoC "kwref_arm_t", PLACEHOLDER test chip: what its hooks find in the emulator tests. See class Numbers of
tests/emu/devices.py."""
from devices import Registers

SYS_BASE = 0x40060000                   # node "sys" of soc.dtsi
                                        # soc.dtsi의 "sys" 노드
POWER_ON = 1                            # reset reason of contract 5.2
                                        # 규약 5.2의 리셋 원인


def devices(rig):
    system = rig.map(SYS_BASE, 0x100, Registers({0: 0, 4: POWER_ON}))
    rig.reset_reason = POWER_ON
    for bit, device in enumerate((rig.host, rig.nor, rig.uart)):
        if device:                      # the board may leave it out
                                        # 보드에 따라 생략할 수 있다
            device.clocked = lambda mask=1 << bit: system.now[0] & mask
