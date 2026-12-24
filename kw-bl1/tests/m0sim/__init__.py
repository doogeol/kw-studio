"""m0sim: an instruction-level simulator of one Cortex-M0, for the tests of BL1's machine code.

It belongs to kw-bl1 and is trimmed to what a boot loader does: Thread mode on the main stack with interrupts masked,
HardFault, a system reset request, RAM, ROM and device registers given by Python functions.  Everything else a
Cortex-M0 has (interrupts, SysTick, the process stack, sleep, return from an exception) ends the run with a
SimError, so code that starts to use it does not pass by accident.

Time is counted in CPU cycles of a Cortex-M0 without wait states: Machine.cycles.  A device may use it as its clock.

    m = Machine()
    m.map_rom(0, table)                         the vectors; word 3 is the handler of HardFault
    m.map_ram(0x20000000, 0x1000, fill=0xA5)
    m.map_mmio(0x40000000, 0x100, read, write)  read(addr, size) -> value, write(addr, size, value)
    m.start(sp, pc, r0=..., r1=...)
    m.run(max_cycles, until=address)            'until', 'max_cycles', or the reason a device gave to stop()

A Fault raised by a device function is a bus error: the CPU takes HardFault.
"""
from .bus import Fault, SimError
from .machine import Machine

__all__ = ['Machine', 'Fault', 'SimError']
