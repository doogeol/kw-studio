"""Three devices of Arm's Cortex-M System Design Kit (DDI 0479D), as far as the programs of tests/target/qemu use them. The
machines of QEMU have them; Board (kwrun.py) adds them to the simulated chip when the devicetree of the image has the timers
(tests/target/kernel/timers.overlay.dts). A step of the machine is one clock."""

WATCHDOG, NMI = 0x40008000, 2 - 16                      # where faults.c expects it; the exception as a line number
                                                        # faults.c가 예상하는 위치다. 예외를 라인 번호로 표시한다.


class Timer:
    """APB timer (4.2): CTRL (bit 0 on, bit 3 interrupt), VALUE, RELOAD, INTSTATUS/INTCLEAR. Counts down to 0, then starts
    again at RELOAD. The line is pended at every end of a count: a request that nobody clears comes back with the next one."""

    def __init__(self, machine, base, line, core=0):
        self.machine, self.base, self.line, self.core = machine, base, line, machine.cores[core]
        self.ctrl = self.reload = self.request = self.count = self.since = self.epoch = 0
        machine.map_mmio(base, 0x1000, self.read, self.write)

    def value(self):
        return self.count - (self.machine.steps - self.since) if self.ctrl & 1 else self.count

    def start(self, count):
        self.count, self.since, self.epoch = count, self.machine.steps, self.epoch + 1
        if self.ctrl & 1 and count:
            epoch = self.epoch
            self.machine.at(self.since + count, lambda: self.end(epoch))

    def end(self, epoch):
        if epoch != self.epoch:                         # somebody has written a register since
                                                        # 그 뒤 누군가 레지스터에 썼다.
            return
        if self.ctrl & 8:
            self.request = 1
            self.core.set_pending(self.line)
        self.start(self.reload + 1 if self.reload else 0)       # one clock at 0
                                                                # 0에서 한 클록

    def read(self, addr, size, core):
        return {0: self.ctrl, 4: self.value() & 0xFFFFFFFF, 8: self.reload, 12: self.request}.get(addr - self.base, 0)

    def write(self, addr, size, value, core):
        at = addr - self.base
        if at == 0:
            now = self.value()
            self.ctrl = value & 0xF
            self.start(now)
        elif at == 4:
            self.start(value)
        elif at == 8:
            self.reload = value
        elif at == 12 and value & 1:
            self.request = 0


class Watchdog:
    """The watchdog (4.5): its first time-out is the NMI of the core. LOAD, CONTROL (bit 0) and LOCK only."""

    def __init__(self, machine, base=WATCHDOG, core=0):
        self.machine, self.base, self.core, self.load, self.locked = machine, base, machine.cores[core], 0xFFFFFFFF, False
        machine.map_mmio(base, 0x1000, None, self.write)

    def write(self, addr, size, value, core):
        at = addr - self.base
        if at == 0xC00:
            self.locked = value != 0x1ACCE551
        elif at == 0 and not self.locked:
            self.load = value
        elif at == 8 and value & 1 and not self.locked:
            self.machine.at(self.machine.steps + self.load, lambda: self.core.set_pending(NMI))


def attach(machine, facts):
    """The devices of an image whose devicetree has the timers: both on core 0, where device lines arrive."""
    if 'KW_DT_TIMER0_REG_BASE' in facts:
        for n in range(2):
            Timer(machine, facts[f'KW_DT_TIMER{n}_REG_BASE'], facts[f'KW_DT_TIMER{n}_IRQ'])
        Watchdog(machine)
