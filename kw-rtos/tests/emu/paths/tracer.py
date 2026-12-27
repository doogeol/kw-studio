"""Follows core 0 of a simulated firmware instruction by instruction and says what one call has cost: cycles, the longest
stretch with interrupts masked, the functions it went through, jumps through a pointer, locks, reads of a given object.

A jump through a pointer is every write to the program counter that is neither a direct branch nor the return of the
innermost open call. A shadow stack of return addresses tells the two apart: one for each thread, one for the handlers. So
BLX counts, a BX to another place than the caller, and a veneer that ends in POP {r0, pc}. So does a switch that jumps
through a table: TBB and TBH, or the helper of the compiler for a CPU without them, which is called and never returns. A BL
into the middle of its own function is no call: that is how a Cortex-M0 jumps farther than 2 KB.

A lock is an outermost lock section. With one core that is every change from interrupts on to interrupts masked, whoever
makes it. With several cores a masked stretch counts if a spinlock or the kernel lock is taken in it."""
import bisect
import re

EXC_RETURN = 0xF0000000                                         # and above: the end of a handler
                                                                # 이 값 이상이면 핸들러의 끝이다.


class Watch:
    """Replaces the views of one page of readable memory: counts the reads of [lo, hi)."""

    def __init__(self, view, shift, base, lo, hi, seen):
        self.view, self.shift, self.base, self.lo, self.hi, self.seen = view, shift, base, lo, hi, seen

    def __getitem__(self, i):
        for k in range(i.start, i.stop) if isinstance(i, slice) else (i,):      # LDM reads a slice of words
            # LDM은 연속된 워드들을 읽는다.
            self.seen[0] += self.lo <= self.base + (k << self.shift) < self.hi
        return self.view[i]


class Tracer:
    """Attach it before the run. `calls` = {address of a function: name}: the functions whose calls are measured, may be
    filled during the run; `results` = {name: dict} afterwards."""

    def __init__(self, machine, current, lock_functions=(), several=False):
        """current() -> identity of the running thread. lock_functions: addresses that take a lock (several cores)."""
        self.m, self.cpu, self.current = machine, machine.cores[0], current
        self.lock_functions, self.several = {a & ~1 for a in lock_functions}, several
        self.stacks, self.handler, self.active = {}, [], []
        self.calls, self.results, self.reads = {}, {}, [0]
        self.starts, self.ends = [], []                         # of the functions, by address: functions()
                                                                # 주소별 함수 정보는 functions()를 본다.
        self.switches = ()                                      # [(first, behind the last address)] of __gnu_thumb1_case_*
                                                                # __gnu_thumb1_case_*의 [(첫 주소, 마지막 주소 바로 뒤)] 목록
        self.on_start = {}                                      # name: function that is called at the first instruction
        self.ends_at = {}                                       # name: address whose first instruction ends the window
        self.open = None                                        # the call that is being measured
                                                                # 측정 중인 호출
        self.masked_since = None
        machine.trace = self.hook

    def functions(self, table):
        """[(address, size, name)] of the firmware: what tells a far jump from a call."""
        table = sorted(table)
        self.starts, self.ends = [a for a, _, _ in table], [a + size for a, size, _ in table]
        self.switches = [(a, a + size) for a, size, name in table if name.startswith('__gnu_thumb1_case_')]

    def far_jump(self, pc, target):
        i = bisect.bisect(self.starts, pc) - 1
        return i >= 0 and pc < self.ends[i] and self.starts[i] < target < self.ends[i]

    def watch(self, lo, size):
        """Counts reads of these bytes from now on."""
        rpages = self.m.bus.rpages
        for page in range(lo >> 8, (lo + size - 1 >> 8) + 1):
            rpages[page] = tuple(Watch(v, s, page << 8, lo, lo + size, self.reads) for s, v in enumerate(rpages[page]))

    def masked(self):
        cpu = self.cpu
        return bool(cpu.primask or getattr(cpu, 'basepri', 0))

    def hook(self, core, pc, text):
        if core:
            return
        cpu = self.cpu
        number = cpu.xpsr & 0x1FF
        if number != (self.active[-1] if self.active else 0):   # a handler begins
                                                                # 핸들러가 시작된다.
            self.active.append(number)
            self.handler.append(None)                           # its return leads out of all calls
                                                                # 반환하면 모든 호출에서 빠져나간다.
        stack = self.handler if self.active else self.stacks.setdefault(self.current(), [])
        name = self.calls.get(pc)
        if name is not None and self.open is None:
            self.begin(name, stack)
        call = self.open
        if call is not None:
            self.measure(call, pc, text)
            if self.open is None:                               # it has ended at an address
                                                                # 특정 주소에서 끝났다.
                call = None
        op, _, rest = text.partition(' ')
        op = op.removesuffix('.w').removesuffix('.n')
        if op == 'bl':
            if not self.far_jump(pc, int(rest, 16)):
                stack.append(pc + 4)
        elif op == 'blx':
            stack.append(pc + 2)
            self.jump(call)
        elif op in ('bx', 'pop', 'mov', 'ldr', 'ldm', 'ldmia', 'add', 'tbb', 'tbh'):
            target = self.target(op, rest)
            if target is None:
                return
            if target != 'table' and target >= EXC_RETURN:
                while self.handler.pop() is not None:
                    pass
                self.active.pop()
            elif target == 'table' or stack and stack[-1] != target & ~1:
                if any(lo <= pc < hi for lo, hi in self.switches):
                    stack.pop()                                 # what the BL to the helper has put there
                                                                # 도우미로 가는 BL이 그곳에 남긴 값
                self.jump(call)
            else:                                               # a return; an empty stack is the first frame of a thread
                                                                # 반환이다. 스택이 비어 있으면 스레드의 첫 프레임이다.
                if call is not None and stack is call['stack'] and len(stack) == call['depth']:
                    self.end(call)
                if stack:
                    stack.pop()

    def target(self, op, rest):
        """Where an instruction that may write the program counter leads; None: it does not write it; 'table': an address
        that no return ever has."""
        regs = self.cpu.regs
        if op == 'bx':
            return regs[{'lr': 14, 'sp': 13, 'ip': 12}.get(rest) or int(rest.lstrip('r'))]
        if op == 'pop' or op in ('ldm', 'ldmia') and rest.startswith('sp!'):
            if not rest.endswith('pc}'):
                return None
            count = sum(int(b or a) - int(a) + 1 for a, b in re.findall(r'\br(\d+)(?:-r(\d+))?', rest)) + 1
            count += len(re.findall(r'\b(?:ip|sl|fp|sb|lr)\b', rest))
            return self.m.read32(regs[13] + 4 * (count - 1))
        if op == 'ldr' and re.fullmatch(r'pc, \[sp\], #4', rest):
            return self.m.read32(regs[13])
        if op == 'mov' and rest == 'pc, lr':
            return regs[14]
        return 'table' if op in ('tbb', 'tbh') or rest.startswith('pc,') or op.startswith('ldm') and 'pc' in rest else None

    def jump(self, call):
        if call is not None and self.open is call and call['started'] is not None:
            call['jumps'] += 1

    # ---- the window ---------------------------------------------------------------------------------------------------
    # ---- 측정 구간
    def begin(self, name, stack):
        self.open = {'name': name, 'stack': stack, 'depth': len(stack), 'started': None, 'jumps': 0, 'locks': 0, 'masked': 0,
                     'functions': set(), 'section': None, 'taken': False}

    def measure(self, call, pc, text):
        now = self.cpu.cycles
        if call['started'] is None:
            call['functions'].add(pc)
            if text.startswith('push'):                         # the frame of the function around the call
                                                                # 호출을 감싸는 함수의 프레임
                return
            call['started'], call['reads'] = now, self.reads[0]
            if call['name'] in self.on_start:
                call['started'] += self.on_start[call['name']]()
        elif pc == self.ends_at.get(call['name']):
            self.end(call)
            return
        call['functions'].add(pc)
        masked = self.masked()
        if masked and call['section'] is None:
            call['section'], call['taken'] = now, False
        elif not masked and call['section'] is not None:
            self.close(call, now)
        if masked and pc in self.lock_functions:
            call['taken'] = True

    def close(self, call, now):
        call['masked'] = max(call['masked'], now - call['section'])
        call['locks'] += call['taken'] if self.several else 1
        call['section'] = None

    def end(self, call):
        now = self.cpu.cycles
        if call['section'] is not None and not self.masked():
            self.close(call, now)
        have = {'cycles': now - call['started'], 'masked': call['masked'], 'jumps': call['jumps'], 'locks': call['locks'],
                'reads': self.reads[0] - call['reads'], 'addresses': call['functions']}
        before = self.results.setdefault(call['name'], have)    # called several times: the longest one
                                                                # 여러 번 호출했으면 가장 긴 것을 고른다.
        for key in ('cycles', 'masked'):
            before[key] = max(before[key], have[key])
        before['addresses'] |= have['addresses']
        if any(before[key] != have[key] for key in ('jumps', 'locks', 'reads')):
            raise ValueError(f'{call["name"]}: jumps, locks or reads differ from one call to the next: ' +
                             ', '.join(f'{key} {before[key]} and {have[key]}' for key in ('jumps', 'locks', 'reads')))
        self.open = None
