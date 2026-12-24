"""Exceptions of the simulator."""


class Fault(Exception):
    """Synchronous fault of the instruction being executed (bus error, undefined instruction, ...).

    Internal: the core that executes the instruction turns it into a HardFault, or into a lockup
    EmuError when a HardFault cannot be taken.
    """


class Cause(str):
    """The text of a Fault on ARMv7-M with what its fault status registers need: the exception number, the bit of CFSR,
    and the address of a data access that has failed. ici: the register of an LDM or STM whose access failed, which goes
    into the stacked xPSR if the machine has the option of that name."""
    ici = 0

    def __new__(cls, text, number, status=0, addr=None):
        self = super().__new__(cls, text)
        self.number, self.status, self.addr = number, status, addr
        return self


class EmuError(Exception):
    """The simulation cannot continue: lockup, UNPREDICTABLE behaviour, or misuse of the API.

    Attributes: reason (one line), core (index of the core, or None), report (multi-line text with the
    registers, the last executed PCs and the nearest ELF symbols when a core is involved).
    """

    def __init__(self, reason, cpu=None):
        self.reason = reason
        self.core = cpu.index if cpu is not None else None
        self.report = cpu.report(reason) if cpu is not None else f"kwemu: {reason}"
        super().__init__(self.report)
