"""kwemu: an instruction-level simulator of multi-core ARMv6-M (Cortex-M0 / M0+) systems.

See README.md in this directory for what is modelled and how to use it.
"""
from . import devices
from .elf import Elf
from .errors import EmuError
from .machine import Machine

__all__ = ['Machine', 'Elf', 'EmuError', 'devices']
