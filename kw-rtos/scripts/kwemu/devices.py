"""Small MMIO helper devices for tests.  Create one, then attach(machine)."""
import collections


class Console:
    """Debug console and test exit.

        base + 0   DATA    write: append the low byte to the console output
        base + 4   EXIT    write: stop the run (reason 'exit'); the value is the exit code, see Machine.exit()
        base + 8   RXDATA  read: take the oldest byte of the input; 0 without one
        base + 12  STATUS  read: bit 0 a byte of the input waits, bit 1 always 1 (room for output)

    data collects all bytes, by_core[i] those written by core i.  feed() adds input.  on_output(byte), if set, is called for
    every byte written; on_empty(), if set, whenever the firmware looks for input and there is none: it may call feed().
    """

    def __init__(self, base=0x40000000):
        self.base, self.data, self.by_core, self.input = base, bytearray(), {}, collections.deque()
        self.on_output = self.on_empty = None

    def attach(self, machine):
        self.machine = machine
        machine.map_mmio(self.base, 16, self._read, self._write)
        return self

    def feed(self, data):
        self.input.extend(data)

    def _read(self, addr, size, core):
        if addr == self.base + 8:
            return self.input.popleft() if self.input else 0
        if addr != self.base + 12:
            return 0
        if not self.input and self.on_empty:
            self.on_empty()
        return 3 if self.input else 2

    @property
    def text(self):
        return self.data.decode('utf-8', 'replace')

    @property
    def exit_code(self):
        return self.machine.exit_code

    def _write(self, addr, size, value, core):
        if addr == self.base:
            self.data.append(value & 0xFF)
            self.by_core.setdefault(core, bytearray()).append(value & 0xFF)
            if self.on_output:
                self.on_output(value & 0xFF)
        elif addr == self.base + 4:
            self.machine.exit(value)


class Smp:
    """What a multi-core test needs from the SoC.

        base + 0  COREID  read: index of the core that reads the register
        base + 4  NCORES  read: number of cores
        base + 8  IPI     write: pend interrupt 'irq' on every core whose bit is set in the value
        base + 12 ACK     only with acknowledge=True. Then the block keeps one request per core: a write to IPI sets it, a write
                          of 1 << core to ACK takes it back, and the interrupt is pended when a request appears. One that
                          comes while an earlier one of that core is still there is the same one: lost for a handler that
                          has looked already, but acknowledges only now.  A read gives the requests.
    """

    def __init__(self, base=0x40001000, irq=0, acknowledge=False):
        self.base, self.irq, self.acknowledge, self.requests = base, irq, acknowledge, 0

    def attach(self, machine):
        self.machine = machine
        machine.map_mmio(self.base, 16 if self.acknowledge else 12, self._read, self._write)
        return self

    def _read(self, addr, size, core):
        if addr == self.base + 12:
            return self.requests
        return core if addr == self.base else len(self.machine.cores) if addr == self.base + 4 else 0

    def _write(self, addr, size, value, core):
        if addr == self.base + 12:
            self.requests &= ~value
        elif addr == self.base + 8:
            if self.acknowledge:
                value &= ~self.requests
                self.requests |= value
            for cpu in self.machine.cores:
                if value >> cpu.index & 1:
                    cpu.set_pending(self.irq)
