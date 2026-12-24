"""Independent proof of the ARMv7-M (Cortex-M3) core of kwemu.

Written against the interface of the simulator (scripts/kwemu/README.md) and the architecture manual (Arm DDI 0403), not
against its source: the reference here must not share a mistake with the core.  run.py starts everything.

  spec.py          the arithmetic of the manual and a state that one instruction changes
  cases.py         the case table: per instruction group the assembly text and a function with the expected effect
  world.py         machines, assembling, the only place that knows the option names of kwemu.Machine
  test_*.py        run(out, quick, seed) -> list of harness.Group
"""
