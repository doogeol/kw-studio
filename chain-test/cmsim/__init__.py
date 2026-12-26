"""cmsim: an instruction-level simulator of multi-core Cortex-M0 and Cortex-M3 systems.

This copy belongs to the chain test. It was taken over once by hand and is changed here only; see README.md in this directory.
"""
from .errors import EmuError
from .machine import Machine

__all__ = ['Machine', 'EmuError']
