"""m0sim: an instruction-level simulator of multi-core ARMv6-M (Cortex-M0 / M0+) systems.

This copy belongs to the chain test. It was taken over once by hand and is changed here only; see README.md in this directory.
"""
from .errors import EmuError
from .machine import Machine

__all__ = ['Machine', 'EmuError']
