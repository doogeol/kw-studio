"""The machine: N cores on one bus, the schedules that interleave them, and the loader API."""
import heapq
import itertools

from .bus import PAGE, Bus, Region
from .cpu import NEVER, Cpu, Stop
from .elf import Elf
from .errors import EmuError, Fault

M = 0xFFFFFFFF


class Machine:
    """A system of ncores Cortex-M0 cores (ARMv6-M, no VTOR, no MPU) that share one memory bus.

    A machine step is one clock.  Schedules:
      'lockstep' (default)  every core that is not asleep executes exactly one instruction per step, in
                            core order 0..N-1; the memory effects of a core are visible to the cores
                            after it in the same step.
      'cycles'              as lockstep, but an instruction occupies its core for its Cortex-M0 cycle
                            count; its effects are applied in its first cycle.
    Both are deterministic: the same machine and program give the same run.
    """

    def __init__(self, ncores=1, schedule='lockstep'):
        self.bus = Bus()
        self.bus.code_written = self._invalidate
        self.cores = [Cpu(self, i) for i in range(ncores)]
        self.elfs = []
        self.exit_code = None                     # see exit()
                                                  # exit() 참조
        self.on_bkpt = None                       # on_bkpt(cpu, imm8) -> True: BKPT handled, go on
                                                  # on_bkpt(cpu, imm8)가 True이면 BKPT를 처리했으니 계속한다.
        self.on_fault = None                      # on_fault(cpu, reason): a fault, before its HardFault is taken
                                                  # on_fault(cpu, reason)는 fault가 나고 HardFault를 처리하기 전에 호출한다.
        self.on_sysreset = None                   # on_sysreset(machine): AIRCR.SYSRESETREQ was written
                                                  # on_sysreset(machine)은 AIRCR.SYSRESETREQ에 썼을 때 호출한다.
        self._steps, self._alone = 0, None        # see steps
                                                  # steps 참조
        self._events, self._order = [], itertools.count()                 # see at()
            # at() 참조
        self._stop, self._leave = None, False     # the argument of stop(); the fast loops have to end
                                                  # stop()의 인자다. 고속 루프를 끝내야 한다.
        self._trace = None
        self.set_schedule(schedule)

    # ---- memory map and loader ----------------------------------------------------------------------------
    # 메모리 맵과 로더

    def map_ram(self, base, size, fill=0):
        """Map RAM.  A non-zero 'fill' byte shows whether start-up code really clears its .bss."""
        self.bus.map(Region(base, size, bytearray([fill]) * size))

    def map_rom(self, base, size_or_bytes, fill=0xFF):
        """Map ROM: 'size' bytes of 'fill', or a copy of the given bytes.  Only the host can write it."""
        data = bytearray([fill]) * size_or_bytes if isinstance(size_or_bytes, int) else bytearray(size_or_bytes)
        self.bus.map(Region(base, len(data), data, rom=True))

    def map_mmio(self, base, size, read=None, write=None):
        """Map a device: read(addr, size, core_index) -> value, write(addr, size, value, core_index).
        addr is the absolute address, size is 1, 2 or 4.  A missing callback reads 0 / ignores writes."""
        self.bus.map(Region(base, size, read=read, write=write))

    def load_elf(self, path):
        """Copy the contents of an ELF file to its load addresses (RAM or ROM) and return the Elf."""
        elf = Elf(path)
        for addr, data in elf.loadable():
            self.bus.poke(addr, data)
        self.elfs.append(elf)
        return elf

    def read_bytes(self, addr, size):
        return self.bus.peek(addr, size)

    def write_bytes(self, addr, data):
        self.bus.poke(addr, bytes(data))

    def _read(self, addr, size):
        return int.from_bytes(self.bus.peek(addr, size), 'little')

    def _write(self, addr, size, value):
        self.bus.poke(addr, (value & (1 << 8 * size) - 1).to_bytes(size, 'little'))

    def read8(self, addr):
        return self._read(addr, 1)

    def read16(self, addr):
        return self._read(addr, 2)

    def read32(self, addr):
        return self._read(addr, 4)

    def write8(self, addr, value):
        self._write(addr, 1, value)

    def write16(self, addr, value):
        self._write(addr, 2, value)

    def write32(self, addr, value):
        self._write(addr, 4, value)

    def _invalidate(self, addr, size):
        """A write hit a page that holds decoded instructions: drop the ones it overlaps.  If there were
        any, code was replaced: forget the whole page and let it be plain, fast RAM again."""
        if any([cpu._forget(addr, addr + size) for cpu in self.cores]):
            for page in range(addr >> PAGE, (addr + size - 1 >> PAGE) + 1):
                for cpu in self.cores:
                    cpu._forget(page << PAGE, page + 1 << PAGE)
                self.bus.unmark_code(page)

    def symbolize(self, addr):
        """'name+0x12' for the nearest symbol of the loaded ELF files, or None."""
        hits = [hit for hit in (elf.symbol_at(addr) for elf in self.elfs) if hit]
        if not hits:
            return None
        name, offset = min(hits, key=lambda hit: hit[1])
        return f"{name}+{offset:#x}" if offset else name

    # ---- running ------------------------------------------------------------------------------------------
    # 실행

    @property
    def steps(self):
        """Machine steps so far.  Up to date at any time, so a device can use it as its clock."""
        return self._steps if self._alone is None else self._steps + self._alone.cycles

    @property
    def trace(self):
        """Per-instruction hook trace(core_index, pc, text), or None."""
        return self._trace

    @trace.setter
    def trace(self, hook):
        self._trace = hook
        for cpu in self.cores:
            cpu._trace = hook
        self._leave_loops()

    def set_schedule(self, schedule):
        if schedule not in ('lockstep', 'cycles'):
            raise EmuError(f"unknown schedule {schedule!r}")
        self.schedule = schedule
        for cpu in self.cores:
            cpu._weighted = schedule == 'cycles'
            cpu._entry_cost = 16 if cpu._weighted else 0
            cpu._busy = 0

    def reset(self):
        """Reset every core: MSP and PC from the vector table at 0.  Memory, devices and their events stay as they
        are."""
        for cpu in self.cores:
            cpu._check_caller()
        self.exit_code = None
        for cpu in self.cores:
            cpu.reset()

    def stop(self, reason):
        """Ask run() to return 'reason' at the end of the current machine step (for devices and hooks).  The first
        reason counts, except that a system reset request gives way to any other."""
        if self._stop in (None, 'sysresetreq'):
            self._stop = reason
        self._leave_loops()

    def exit(self, code):
        """stop('exit') with an exit code.  If several cores exit in the same step, the first failure counts."""
        if self._stop != 'exit' or not self.exit_code:
            self.exit_code = code
        self.stop('exit')

    def at(self, step, action):
        """Call action() at the start of machine step 'step', or of the next one if that has begun already: before
        the cores have their turn, and also while they sleep.  For devices that act on their own (timer, DMA,
        watchdog).  No core is in the middle of an instruction then, so action() may also reset the machine."""
        heapq.heappush(self._events, (step, next(self._order), action))
        self._leave_loops()

    def _leave_loops(self):
        """Make the fast loops return to _advance(): there is something new to look at."""
        self._leave = True
        for cpu in self.cores:
            cpu.attn = True

    def step(self):
        """One machine step.  Returns True if a core did something, False if all cores sleep or are halted.
        stop() has no effect here; a system reset request calls on_sysreset, and is an error without that hook."""
        self._stop = None
        ran = self._step(self.cores)
        if self._stop == 'sysresetreq':
            if not self.on_sysreset:
                raise EmuError("system reset request (AIRCR.SYSRESETREQ), but there is no on_sysreset hook")
            self.on_sysreset(self)
        return ran

    def run(self, max_steps, until=None):
        """Run for at most max_steps machine steps and return why the run ended:

          'until'        until(machine) returned true after a step, or - when until is an address - core 0
                         is about to execute the instruction at that address
          'max_steps'    the step budget is used up
          'idle'         no core can go on: all are halted, or sleep without a wake-up condition, and neither a
                         SysTick interrupt nor an event of a device is on its way (not checked while a callable
                         'until' is given)
          'exit', ...    a device or hook called stop(reason); 'sysresetreq' if nobody handles that request

        If core 0 stands at the 'until' address already, it goes past it first, so calling run() again goes on
        to the next arrival.
        """
        if all((cpu.sp, cpu.pc) in ((0, 0), (0xFFFFFFFC, 0xFFFFFFFE)) for cpu in self.cores):
            raise EmuError("run: no core has a stack and a program; load an ELF file, then call reset()")
        self.exit_code = None
        cond = until if callable(until) else None
        stop_pc = None if until is None or cond else until & ~1
        return self._advance(self.cores, max_steps, stop_pc, cond, self.on_sysreset)

    # ---- the engine ---------------------------------------------------------------------------------------
    # 실행 엔진

    def _advance(self, cores, max_steps, stop_pc=None, cond=None, on_sysreset=None):
        """Steps in which only the given cores take part, for run() and Cpu.call().  The first of them is the one
        that may arrive at stop_pc.  Returns the reason why it ended, see run()."""
        if self.bus.caller is not None:
            raise EmuError("a device callback or hook cannot run the machine in the middle of an instruction")
        first, end, self._stop, ran = cores[0], self._steps + max_steps, None, True
        alone = len(cores) == 1
        # steps of the core up to which it only leaves the stop address, where it stands already
        # 이미 멈춰 있는 정지 주소를 벗어나기만 하는 코어 스텝 수의 상한
        leaving = first.steps if first.pc == stop_pc and not first.sleeping and not first._busy else -1
        try:
            while self._steps < end:
                if stop_pc is not None and first._stop_at is None and first.steps > leaving:
                    first._forget(stop_pc, stop_pc + 2)               # the stop address is never cached while armed
                        # 중단 주소가 활성화된 동안에는 그 주소를 절대 캐시하지 않는다
                    first._stop_at = stop_pc
                if ran and not cond and self._trace is None and first._stop_at == stop_pc and \
                        (limit := self._before_event(end)) > self._steps:
                    self._leave = False
                    ran = self._run_alone(first, limit) if alone else self._run_lanes(cores, limit)
                else:
                    ran = self._step(cores)
                if self._stop is not None:
                    reason, self._stop = self._stop, None
                    if reason != 'sysresetreq' or not on_sysreset:
                        return reason
                    on_sysreset(self)
                elif not ran and not cond:
                    quiet = min(cpu.quiet() for cpu in cores)
                    if quiet == NEVER and not self._events:
                        return 'idle'
                    quiet = max(0, min(quiet, self._before_event(end) - self._steps))
                    self._steps += quiet                              # skip the time in which nothing happens
                        # 아무 일도 일어나지 않는 시간은 건너뛴다.
                    for cpu in cores:
                        cpu.cycles += quiet
                        cpu._skew += quiet
                if cond and cond(self):
                    return 'until'
            return 'max_steps'
        except Stop:
            return 'until'
        finally:
            first._stop_at = None

    def _before_event(self, end):
        """The last step up to 'end' before a device wants to act."""
        return min(end, self._events[0][0] - 1) if self._events else end

    def _step(self, cores):
        """One step, the general way.  Returns True if a core did something."""
        self._steps += 1
        if self._events and self._events[0][0] <= self._steps:
            self._run_events()
        ran = False
        try:
            for cpu in cores:
                ran |= cpu.tick()
        except Stop:                              # raised by the first core, so nobody has moved: no step took place
                                                  # 첫 코어에서 발생해 아무도 움직이지 않았다. 한 스텝도 진행되지 않았다.
            self._steps -= 1
            raise
        return ran

    def _run_events(self):
        due = []
        while self._events and self._events[0][0] <= self._steps:
            due.append(heapq.heappop(self._events))
        for _, _, action in due:                  # not in the loop above: an action may schedule the next one
                                                  # 앞의 루프 안에서는 처리하지 않는다. 동작 하나가 다음 동작을 예약할 수 있다.
            action()

    # Two loops for the usual case, in which nothing but the cores has to be looked at.  They do what _step() does, for
    # speed without its calls, up to step 'end' or until _leave_loops().  Cpu.tick() stays the definition of a clock: it
    # is called for every core that needs attention.  Both return False after a step in which no core was running.
    # 코어만 살피면 되는 일반적인 경우를 위한 루프 두 개다. 속도를 위해 _step() 호출 없이 같은 일을 스텝 'end' 또는
    # _leave_loops()까지 수행한다. 한 클록의 정의는 여전히 Cpu.tick()이며 처리가 필요한 코어마다 호출한다. 둘 다 실행 중인 코어가
    # 없는 스텝 뒤에 False를 반환한다.

    def _run_lanes(self, cores, end):
        """Several cores."""
        weighted = self.schedule == 'cycles'
        lanes = [(cpu, cpu._regs, cpu._hist.append) for cpu in cores]
        try:
            for self._steps in range(self._steps + 1, end + 1):
                ran = False
                for cpu, R, note in lanes:
                    if cpu._busy:                 # cycle-weighted: inside an instruction or an exception entry
                                                  # 사이클 가중 방식으로 명령 실행 또는 예외 진입 도중이다.
                        cpu._busy -= 1
                        cpu._skew += 1
                        cpu.cycles = now = cpu.cycles + 1
                    elif cpu.attn:
                        ran |= cpu.tick()
                        continue
                    else:
                        cpu.cycles = now = cpu.cycles + 1
                        pc = R[15]
                        try:
                            op = cpu._code.get(pc) or cpu._fetch(pc)
                            note(pc)
                            extra = op()
                            if weighted:
                                cpu._busy += op.cyc - 1 + (extra or 0)
                        except Fault as fault:
                            cpu._fault(fault.args[0])
                        except Stop:
                            cpu.cycles -= 1
                            raise
                    ran = True
                    if now >= cpu._st_fire:
                        cpu._st_sync()
                if self._leave or not ran:
                    break
            return ran
        except Stop:                              # as in _step()
                                                  # _step()과 같다.
            self._steps -= 1
            raise

    def _run_alone(self, cpu, end):
        """One core.  Its clock counts the steps meanwhile; nobody else can see the clocks inside an instruction, so
        in the cycle-weighted schedule they are added at once."""
        R, note, code, weighted = cpu._regs, cpu._hist.append, cpu._code, self.schedule == 'cycles'
        end += cpu.cycles - self._steps           # as a clock of the core
                                                  # 코어의 한 클록으로 처리한다.
        self._steps, self._alone = self._steps - cpu.cycles, cpu
        try:
            while cpu.cycles < end and not self._leave:
                if cpu._busy:                     # inside an instruction or an exception entry
                                                  # 명령 실행 도중 또는 예외 진입 중
                    clocks = min(cpu._busy, end - cpu.cycles)
                    cpu._busy -= clocks
                    cpu._skew += clocks
                    cpu.cycles += clocks
                elif cpu.attn and cpu._service():
                    cpu.tick()                    # one clock asleep, as in the other loop
                                                  # 다른 루프처럼 한 클록 동안 잠든다.
                    return False
                elif not cpu._busy:
                    limit = min(end, cpu._st_fire)
                    try:
                        while cpu.cycles < limit:
                            cpu.cycles += 1
                            pc = R[15]
                            try:
                                op = code[pc]
                            except KeyError:
                                op = cpu._fetch(pc)
                            note(pc)
                            extra = op()
                            clocks = op.cyc - 1 + (extra or 0) if weighted else 0
                            if cpu.attn:          # something to look at: the rest of the instruction comes after it
                                                  # 확인할 항목이 있다. 명령의 나머지는 그 뒤에 실행한다.
                                cpu._busy += clocks
                                break
                            cpu._skew += clocks
                            cpu.cycles += clocks
                    except Fault as fault:
                        cpu._fault(fault.args[0])
                    except Stop:
                        cpu.cycles -= 1
                        raise
                    if cpu.cycles > end:          # the budget ends inside this instruction
                                                  # 이 명령 도중에 허용량을 다 쓴다
                        cpu._busy += cpu.cycles - end
                        cpu._skew -= cpu.cycles - end
                        cpu.cycles = end
                if cpu.cycles >= cpu._st_fire:
                    cpu._st_sync()
            return True
        finally:
            self._steps, self._alone = self._steps + cpu.cycles, None
