"""The global exclusive monitor: a part of the bus of some chips, not of the Cortex-M3.

LDREX and STREX of the Cortex-M3 have a monitor in each core, which knows nothing about the other cores.  A lock between
cores needs a second one on the bus that sees every write.  A Machine has it only if it is asked for: without it, STREX of
two cores succeeds on both, as on a real chip without the monitor.
"""
from .bus import PAGE

GRANULE = 3                                       # log2 of the bytes that one tag stands for (8 bytes)
                                                  # 태그 하나가 나타내는 바이트 수(8바이트)의 log2


class GlobalMonitor:
    """One tag per core: the granule of its last LDREX, gone as soon as anybody else writes there (another core, a DMA
    controller, the host)."""

    def __init__(self, bus):
        self.bus, self.tags = bus, {}
        bus.monitor = self

    def load(self, addr, core):
        self.tags[core] = addr >> GRANULE
        self.bus.watch(addr >> PAGE)

    def passes(self, addr, core):
        """True if a store exclusive of this core may write.  The tag is used up."""
        return self.tags.pop(core, None) == addr >> GRANULE

    def written(self, addr, size, core=None):
        """Somebody (core: its index, None: not a core) has written to memory."""
        if self.tags:
            first, last = addr >> GRANULE, addr + size - 1 >> GRANULE
            for other in [c for c, tag in self.tags.items() if first <= tag <= last and c != core]:
                del self.tags[other]
