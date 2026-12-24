"""Chip "kwc1t", PLACEHOLDER test chip: what its hooks find in the simulator tests. See class Numbers of tests/sim/devices.py."""
from devices import Registers

SYS_BASE = 0x40060000                   # KW_CHIP_SYS_BASE of chip.h
POWER_ON = 1                            # reset reason of contract 5.2


def devices(rig):
    system = rig.map(SYS_BASE, 0x100, Registers({0: 0, 4: POWER_ON}))
    rig.reset_reason = POWER_ON
    for bit, device in enumerate((rig.host, rig.nor, rig.uart)):
        if device:                      # the board may leave it out
            device.clocked = lambda mask=1 << bit: system.now[0] & mask
