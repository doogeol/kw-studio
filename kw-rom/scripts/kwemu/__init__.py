"""kwemu: an instruction-level simulator of one or more Cortex-M0 cores on one memory bus, for the tests of the ROM.

Plain Python, standard library only. README.md says what is modelled and what is not; tests/emu/test_kwemu.py tests the simulator
itself."""
from .elf import Elf
from .errors import EmuError, Fault
from .machine import Machine

__all__ = ['Machine', 'Elf', 'EmuError', 'Fault']
