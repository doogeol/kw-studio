#!/usr/bin/env python3
"""kwdtgen.py: the kw-rtos devicetree generator. Pure standard library: no dtc, no DTB, no YAML.

board.dts (+ overlays) -> tree -> devices (dts/bindings/<class>/<driver>.json) -> const C, facts, CMake fragment.
Sub-commands: board (files of one image), bindings (kw/dtcfg/*.h, kw/class.h), check (errors only), lint (rules for driver sources)."""
import sys

from kwdt.cli import main

if __name__ == '__main__':
    sys.exit(main())
