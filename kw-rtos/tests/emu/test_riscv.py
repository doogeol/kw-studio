"""The RISC-V port without a compiler for it.

FrontEnd: every C file of a firmware goes through the front end of the host clang, for several configurations.
Text: the assembly files of arch/riscv go through the preprocessor of clang and are then executed by the interpreter below:
start, parking, trap entry and exit, switch, nested traps.  The C functions they call are Python functions that destroy
every register that a C function may destroy.

It is no replacement for an assembler and a CPU: it knows the instructions that the two files use, checks their operands and
runs them as the manuals describe them.  Nothing here says that an assembler accepts the files or that a chip runs them.

Exit status 77: no clang that knows RISC-V.
"""
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CLANG = shutil.which('clang')
MARCH = '-march=rv32imc_zicsr_zifencei'
MARCH_A = '-march=rv32imac_zicsr_zifencei'
# What the devicetree of a board would say.
# 보드의 devicetree가 제공할 정보다.
FACTS = {'KW_DT_CODE_RAM_BASE': '0x10000000', 'KW_DT_CODE_RAM_SIZE': '0x20000', 'KW_DT_DATA_RAM_BASE': '0x20000000',
         'KW_DT_DATA_RAM_SIZE': '0x10000', 'KW_DT_LOADER_RAM_SIZE': '0x4000', 'KW_DT_NUM_CPUS': '3', 'KW_DT_IRQ_LINES': '32',
         'KW_DT_NUM_IRQS': '5', 'KW_DT_NUM_HW_IRQS': '0', 'KW_DT_IRQ_PRIO_LEVELS': '7', 'KW_DT_IRQ_PRIO_MIN': '4',
         'KW_DT_CLINT_REG_BASE': '0x02000000'}
INCLUDE = ('include', 'arch/riscv/include', 'soc/kwref_rv32', 'kernel', 'arch/common', 'lib/libc/include')


def clang(march, defines, *args):
    cmd = [CLANG, '--target=riscv32-unknown-elf', march, '-mabi=ilp32', '-ffreestanding', '-std=c11', '-DKW_CPU_KIND=0x10u',
           '-DKW_CFG_IDLE_STACK_SIZE=256', *(f'-D{k}={v}' for k, v in {**FACTS, **defines}.items()),
           *(f'-I{os.path.join(ROOT, d)}' for d in INCLUDE), *args]
    return subprocess.run(cmd, capture_output=True, text=True, errors='replace', timeout=120)


# ---- interpreter -------------------------------------------------------------------------------------------------------
# ---- 인터프리터
REGS = ('zero ra sp gp tp t0 t1 t2 s0 s1 a0 a1 a2 a3 a4 a5 a6 a7 s2 s3 s4 s5 s6 s7 s8 s9 s10 s11 t3 t4 t5 t6').split()
CALLER_SAVED = 'ra t0 t1 t2 a0 a1 a2 a3 a4 a5 a6 a7 t3 t4 t5 t6'.split()
THREAD_REGS = [r for r in REGS if r not in ('zero', 'gp', 'tp')]
CSRS = {'mstatus': 0x300, 'mie': 0x304, 'mtvec': 0x305, 'mstatush': 0x310, 'mepc': 0x341, 'mcause': 0x342, 'mtval': 0x343,
        'mnstatus': 0x744, 'mhartid': 0xF14}
MIE, MPIE, MPP = 0x8, 0x80, 0x1800
# Operands of every instruction the files may use: r register, i 12-bit signed, u 5-bit unsigned, w 32-bit, l code address,
# m offset(register), a (register), s address, c CSR, f fence set.
# 파일에서 쓸 수 있는 명령의 피연산자다. r은 레지스터, i는 부호 있는 12비트, u는 부호 없는 5비트, w는 32비트, l은 코드 주소, m은
# 오프셋(레지스터), a는 (레지스터), s는 주소, c는 CSR, f는 fence 집합이다.
FORMS = {'addi': 'rri', 'add': 'rrr', 'mul': 'rrr', 'mv': 'rr', 'li': 'rw', 'la': 'rs', 'lw': 'rm', 'lbu': 'rm', 'sw': 'rm', 'sb': 'rm',
         'sc.w': 'rra', 'csrr': 'rc', 'csrw': 'cr', 'csrc': 'cr', 'csrci': 'cu', 'csrsi': 'cu', 'beqz': 'rl', 'bnez': 'rl', 'bne': 'rrl',
         'bgeu': 'rrl', 'j': 'l', 'jr': 'r', 'call': 'l', 'ret': '', 'ecall': '', 'mret': '', 'fence': 'ff', 'fence.i': ''}
DIRECTIVES = ('.section', '.global', '.weak', '.type', '.size', '.option', '.balign')
M32 = 0xFFFFFFFF


class TextError(Exception):
    """The text is not what an assembler would take."""


class Broken(Exception):
    """The program did something that it must not do."""


class Program:
    """The instructions and labels of preprocessed assembly text.  Every instruction takes 4 bytes."""

    def __init__(self, text, symbols, code_base=0x10000000):
        self.code, self.labels, self.numbers, self.weak = {}, {}, [], set()
        self.symbols = dict(symbols)
        self.at, raw = code_base, []
        for line in self.expand(text.split('\n')):
            line = line.strip()
            while m := re.match(r'([\w.$]+):\s*(.*)$', line):
                if m[1].isdigit():
                    self.numbers.append((m[1], self.at))
                else:
                    if m[1] in self.labels:
                        raise TextError(f'label {m[1]} twice')
                    self.labels[m[1]] = self.at
                line = m[2]
            if not line:
                continue
            word, _, rest = line.partition(' ')
            if word.startswith('.'):
                if word not in DIRECTIVES:
                    raise TextError(f'directive {line}')
                if word == '.balign':
                    n = self.value(rest, 0)
                    if n < 4 or n & (n - 1):
                        raise TextError(line)
                    self.at = (self.at + n - 1) // n * n
                elif word == '.weak':
                    self.weak.add(rest.strip())
                continue
            raw.append((self.at, word, [x.strip() for x in rest.split(',')] if rest.strip() else [], line))
            self.at += 4
        for at, op, args, line in raw:
            try:
                self.code[at] = (op, self.operands(op, args, at))
            except (TextError, SyntaxError, NameError, TypeError) as e:
                raise TextError(f'{line}: {e}') from None

    @staticmethod
    def expand(lines):
        """.macro and .rept, as often as they nest."""
        macros, out = {}, []
        todo = [re.sub(r'(^|\s)#.*$', '', line) for line in reversed(lines)]    # an assembler drops the comments first
            # 어셈블러는 먼저 주석을 제거한다.

        def body(end, begin):
            part, depth = [], 1
            while todo:
                line = todo.pop()
                word = line.split()[0] if line.split() else ''
                depth += (word == begin) - (word == end)
                if not depth:
                    return part
                part.append(line)
            raise TextError(f'{begin} without {end}')
        while todo:
            line = todo.pop()
            words = line.replace(',', ' ').split()
            if words and words[0] == '.macro':
                macros[words[1]] = (words[2:], body('.endm', '.macro'))
            elif words and words[0] == '.rept':
                todo.extend(reversed(body('.endr', '.rept') * int(words[1], 0)))
            elif words and words[0] in macros:
                names, text = macros[words[0]]
                if len(names) != len(words) - 1:
                    raise TextError(f'{line}: {len(names)} arguments')
                values = dict(zip(names, words[1:]))
                todo.extend(re.sub(r'\\(\w+)', lambda m: values[m[1]], t) for t in reversed(text))
            else:
                out.append(line)
        return out

    def value(self, text, at):
        def name(m):
            if m[0] in self.symbols:
                return str(self.symbols[m[0]])
            if m[0] in self.labels:
                return str(self.labels[m[0]])
            raise TextError(f'unknown symbol {m[0]}')
        if not re.fullmatch(r'[\w\s.$()+*/-]+', text):
            raise TextError(f'expression {text}')
        text = re.sub(r'(?<![\w.$])\.(?![\w$])', str(at), text)
        return eval(re.sub(r'(?<![\w.$])[A-Za-z_][\w$]*', name, text).replace('/', '//'), {'__builtins__': {}})   # our own text
            # 우리가 작성한 텍스트

    def target(self, text, at):
        if m := re.fullmatch(r'(\d+)([bf])', text):
            found = [a for n, a in self.numbers if n == m[1] and (a > at if m[2] == 'f' else a <= at)]
            if not found:
                raise TextError(f'no label {text}')
            return min(found) if m[2] == 'f' else max(found)
        return self.value(text, at)

    def operands(self, op, args, at):
        if op not in FORMS:
            raise TextError('unknown instruction')
        if len(args) != len(FORMS[op]):
            raise TextError(f'{len(FORMS[op])} operands expected')
        out = []
        for form, text in zip(FORMS[op], args):
            if form == 'r':
                if text not in REGS:
                    raise TextError(f'no register {text}')
                out.append(text)
            elif form in 'iuw':
                v, (low, high) = self.value(text, at), {'i': (-2048, 2047), 'u': (0, 31), 'w': (-2**31, 2**32 - 1)}[form]
                if not low <= v <= high:
                    raise TextError(f'{text} = {v} does not fit')
                out.append(v)
            elif form in 'ma':
                m = re.fullmatch(r'(.*)\((\w+)\)', text)
                if not m or m[2] not in REGS or (form == 'a' and m[1].strip()):
                    raise TextError(f'address {text}')
                offset = self.value(m[1], at) if m[1].strip() else 0
                if not -2048 <= offset <= 2047:
                    raise TextError(f'offset {offset} does not fit')
                out.append((offset, m[2]))
            elif form == 'c':
                number = CSRS.get(text)
                if number is None:
                    number = self.value(text, at)
                if number not in CSRS.values():
                    raise TextError(f'no CSR {text}')
                out.append(number)
            elif form == 'f':
                if not re.fullmatch(r'i?o?r?w?', text) or not text:
                    raise TextError(f'fence set {text}')
                out.append(text)
            else:                                       # l, s
                                                        # l과 s 피연산자
                out.append(self.target(text, at) if form == 'l' else self.value(text, at))
        if FORMS[op].endswith('l') and op[0] == 'b' and not -4096 <= out[-1] - at < 4096:
            raise TextError('branch out of reach')
        return out


class Memory(dict):
    """Bytes.  What nobody wrote reads as noise, as after power-on."""

    def byte(self, a):
        return self.get(a, (a * 37 + 0x5B) & 0xFF)

    def word(self, a):
        if a % 4:
            raise Broken(f'misaligned {a:#x}')
        return sum(self.byte(a + i) << 8 * i for i in range(4))

    def set_word(self, a, v):
        if a % 4:
            raise Broken(f'misaligned {a:#x}')
        for i in range(4):
            self[a + i] = v >> 8 * i & 0xFF


class Hart:
    """One hart.  `calls`: {address: function(hart)}: C functions; what they return goes to a0."""

    def __init__(self, program, memory, number, calls, rng):
        self.program, self.mem, self.calls, self.rng = program, memory, calls, rng
        self.x = {r: rng.getrandbits(32) for r in REGS}                 # nothing is defined after a reset
            # 리셋 직후에는 아무것도 정의돼 있지 않다.
        self.x['zero'] = 0
        self.csr = {n: rng.getrandbits(32) for n in CSRS.values()}
        self.csr[0x300] = 0
        self.csr[0xF14] = number
        self.pc, self.trace, self.mrets, self.fences = 0, 0, 0, []

    def trap(self, cause):
        """What the hardware does."""
        ms = self.csr[0x300]
        self.csr[0x300] = ms & ~(MIE | MPIE) | MPP | (MPIE if ms & MIE else 0)
        self.csr[0x341], self.csr[0x342] = self.pc, cause
        base, mode = self.csr[0x305] & ~3, self.csr[0x305] & 3
        self.pc = base + (4 * (cause & 0xFF) if mode == 1 and cause >> 31 else 0)

    def step(self):
        if self.pc in self.calls:
            self.call_c()
            return
        if self.pc not in self.program.code:
            raise Broken(f'jump to {self.pc:#x}')
        op, a = self.program.code[self.pc]
        x, here, self.trace = self.x, self.pc, self.trace + 1
        self.pc = here + 4
        put = None
        if op in ('lw', 'lbu', 'sw', 'sb'):
            address = x[a[1][1]] + a[1][0] & M32
        if op == 'addi':
            put = x[a[1]] + a[2]
        elif op == 'add':
            put = x[a[1]] + x[a[2]]
        elif op == 'mul':
            put = x[a[1]] * x[a[2]]
        elif op == 'mv':
            put = x[a[1]]
        elif op in ('li', 'la'):
            put = a[1]
        elif op == 'lw':
            put = self.mem.word(address)
        elif op == 'lbu':
            put = self.mem.byte(address)
        elif op == 'sw':
            self.mem.set_word(address, x[a[0]])
        elif op == 'sb':
            self.mem[address] = x[a[0]] & 0xFF
        elif op == 'sc.w':
            put = 1                                                     # there is no reservation: it fails and stores nothing
                # 예약이 없어 실패하고 아무것도 저장하지 않는다.
        elif op == 'csrr':
            put = self.csr[a[1]]
        elif op == 'csrw':
            self.write_csr(a[0], x[a[1]])
        elif op == 'csrc':
            self.write_csr(a[0], self.csr[a[0]] & ~x[a[1]])
        elif op == 'csrci':
            self.write_csr(a[0], self.csr[a[0]] & ~a[1])
        elif op == 'csrsi':
            self.write_csr(a[0], self.csr[a[0]] | a[1])
        elif op in ('beqz', 'bnez'):
            if (x[a[0]] == 0) == (op == 'beqz'):
                self.pc = a[1]
        elif op == 'bne' and x[a[0]] != x[a[1]] or op == 'bgeu' and x[a[0]] >= x[a[1]]:
            self.pc = a[2]
        elif op == 'j':
            self.pc = a[0]
        elif op == 'jr':
            self.pc = x[a[0]]
        elif op == 'call':
            x['ra'], self.pc = here + 4, a[0]
        elif op == 'ret':
            self.pc = x['ra']
        elif op == 'ecall':
            self.pc = here
            self.trap(11)
        elif op == 'mret':
            ms = self.csr[0x300]
            if ms & MIE:
                raise Broken('MIE is set before mret')
            if ms & MPP != MPP:
                raise Broken('mret leaves machine mode')
            self.csr[0x300] = ms & ~MIE | MPIE | (MIE if ms & MPIE else 0)
            self.pc, self.mrets = self.csr[0x341], self.mrets + 1
        elif op.startswith('fence'):
            self.fences.append(op + (' ' + ','.join(a) if a else ''))
        if put is not None and a[0] != 'zero':
            x[a[0]] = put & M32

    def write_csr(self, number, v):
        if number == 0xF14:
            raise Broken('write to a read-only CSR')
        self.csr[number] = v & M32

    def call_c(self):
        x, sp, ra = self.x, self.x['sp'], self.x['ra']
        if sp % 16:
            raise Broken('stack misaligned at a call')
        keep = {r: x[r] for r in REGS if r not in CALLER_SAVED}
        address = self.pc
        result = self.calls[address](self)
        if self.pc != address:
            return                                                      # it went somewhere else for good
                # 다른 곳으로 간 뒤 돌아오지 않았다.
        if {r: x[r] for r in keep} != keep:
            raise Broken('the test destroyed a register')
        for r in CALLER_SAVED:
            x[r] = self.rng.getrandbits(32)
        if result is not None:
            x['a0'] = result
        self.pc = ra

    def run(self, until, limit=20000):
        for _ in range(limit):
            if until():
                return
            self.step()
        raise Broken(f'no end: pc {self.pc:#x}')


# ---- the image that the tests run -----------------------------------------------------------------------------------------
# ---- 테스트에서 실행하는 이미지
HSTACK, HARTS, HSTACK_SIZE = 0x20000100, 0x20001000, 512
DATA, LOAD, BSS, SHARED = 0x20000F00, 0x10008000, 0x20000FE0, 0x20003000
IDLE_TOP = 0x20008100
SYMBOLS = {'kw_arch_hstack': HSTACK, 'kw_rv_harts': HARTS, '__kw_data_start': DATA, '__kw_data_end': DATA + 32, '__kw_data_load': LOAD,
           '__kw_bss_start': BSS, '__kw_bss_end': BSS + 256, '__kw_shared_start': SHARED, '__kw_shared_end': SHARED + 64}
C_FUNCTIONS = ('main', 'kw_rv_trap_c', 'kw_sched_swap', 'kw_idle_loop', 'kw_kernel_start', 'kw_arch_atomic_selftest', 'kw_soc_early_init',
               'kw_boot_init', 'kw_board_clock_init', 'kw_fatal_hook')
SYMBOLS.update({name: 0x1000 + 16 * i for i, name in enumerate(C_FUNCTIONS)})
GATES = 0x20000000 + 48
STOP, SEEN, GO = 0x53544F50, 0x5345454E, 0x474F4F4F
# struct kw_rv_hart and the trap frame as arch-independent numbers: a change of the layout has to be made here, too.
# struct kw_rv_hart와 트랩 프레임을 아키텍처에 독립적인 수치로 나타낸다. 배치를 바꾸면 여기도 바꿔야 한다.
H_ISTACK, H_CORE, H_NEST, H_PEND = 0, 24, 25, 26
FRAME = {r: 4 * i for i, r in enumerate('ra t0 t1 t2 s0 s1 a0 a1 a2 a3 a4 a5 a6 a7 s2 s3 s4 s5 s6 s7 s8 s9 s10 s11 t3 t4 t5 t6'.split())}
F_SIZE, F_MEPC, F_MSTATUS = 128, 112, 116
CACHE = {}


def text(march=MARCH, **defines):
    key = (march, tuple(sorted(defines.items())))
    if key not in CACHE:
        CACHE[key] = ''
        for name in ('kw_rv_reset.S', 'kw_rv_trap.S'):
            r = clang(march, {'KW_CFG_NUM_CORES': 2, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_SWLOCK', 'KW_CFG_HANDLER_STACK_SIZE': HSTACK_SIZE,
                              **defines}, '-Wall', '-Werror', '-E', '-P', '-x', 'assembler-with-cpp',
                      os.path.join(ROOT, 'arch/riscv', name))
            if r.returncode:
                raise AssertionError(r.stderr[:2000])
            CACHE[key] += r.stdout
    return CACHE[key]


NATIVE = {'march': MARCH_A, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_NATIVE', 'KW_SOC_HAS_GLOBAL_MONITOR': 1}


def program(source=None, **symbols):
    """The weak hook of the SoC is replaced by a function of the test, as a linker does it."""
    p = Program(source or text(), {**SYMBOLS, **symbols})
    for name in p.weak & set(p.labels):
        body = p.labels[name]
        for at, (op, a) in p.code.items():
            if a and a[-1] == body and op in ('call', 'j'):
                p.code[at] = (op, [*a[:-1], SYMBOLS[name]])
    return p


class Machine:
    """Threads that run arbitrary instructions, two harts, and a scheduler that makes random choices."""

    def __init__(self, source, seed, repend=0.3, mode=0):
        self.rng = rng = random.Random(seed)
        self.p, self.mem, self.count = program(source), Memory(), {'traps': 0, 'nested': 0, 'swaps': 0, 'again': 0, 'moves': 0}
        self.repend, self.want, self.nested, self.inside = repend, False, False, 0
        calls = {SYMBOLS['kw_rv_trap_c']: self.dispatch, SYMBOLS['kw_sched_swap']: self.swap}
        self.harts = []
        for i in range(2):
            h = Hart(self.p, self.mem, i, calls, rng)
            h.x.update(gp=0x66660000 + i, tp=HARTS + 32 * i)
            h.csr[0x305] = self.p.labels['kw_rv_trap_table'] | mode
            self.mem.update({HARTS + 32 * i + k: 0 for k in range(32)})
            self.mem.set_word(HARTS + 32 * i + H_ISTACK, self.top(i))
            self.mem[HARTS + 32 * i + H_CORE] = i
            self.harts.append(h)
        self.threads = []
        for i in range(4):
            top = 0x20004000 + 0x400 * i
            t = {'frame': top - F_SIZE, 'pc': 0x10010000 + 0x1000 * i, 'mie': True, 'cause': None,
                 'x': {**{r: 0 for r in THREAD_REGS}, 'sp': top, 'a0': 0xAA00 + i}}
            for k in range(0, F_SIZE, 4):               # as kw_arch_stack_init() builds it
                                                        # kw_arch_stack_init()이 만드는 형태다.
                self.mem.set_word(t['frame'] + k, 0)
            self.mem.set_word(t['frame'] + F_MEPC, t['pc'])
            self.mem.set_word(t['frame'] + F_MSTATUS, MPP | MPIE)
            self.mem.set_word(t['frame'] + FRAME['a0'], t['x']['a0'])
            self.threads.append(t)
        self.current = [0, 1]
        for i, h in enumerate(self.harts):              # threads 0 and 1 run already
                                                        # 스레드 0과 1이 이미 실행 중이다.
            h.x.update(self.threads[i]['x'])
            h.csr[0x300] = MPP | MPIE | MIE

    @staticmethod
    def top(i):
        return HSTACK + HSTACK_SIZE * (i + 1)

    def record(self, h, offset):
        return self.mem.byte(h.x['tp'] + offset)

    def dispatch(self, h):
        i, frame, cause = self.harts.index(h), h.x['a1'], h.x['a0']
        self.need(self.top(i) - HSTACK_SIZE < h.x['sp'] <= self.top(i), 'the dispatcher is not on the handler stack of its core')
        self.need(self.record(h, H_NEST) == 1 + self.inside, 'nesting depth')
        self.need(not h.csr[0x300] & MIE, 'interrupts are on in a handler')
        if self.inside:
            self.need(cause == 5 and h.x['sp'] <= frame, 'nested trap')
            return
        t = self.threads[self.current[i]]
        self.need(cause == t['cause'], 'mcause')
        self.check_frame(t, frame)
        if cause == 11:
            self.mem.set_word(frame + F_MEPC, self.mem.word(frame + F_MEPC) + 4)
        if self.want:
            self.mem[h.x['tp'] + H_PEND] = 1
        if self.nested:                                 # a fault inside the handler that comes back to it
                                                        # 핸들러 안에서 발생해 같은 핸들러로 돌아오는 결함
            keep, csr, here, mrets = dict(h.x), dict(h.csr), h.pc, h.mrets
            h.x['sp'] -= 32                             # what the handler itself has on the stack
                                                        # 핸들러 자체가 스택에 올린 내용
            before = dict(h.x)
            h.pc, self.inside = 0x10020000, 1
            h.trap(5)
            h.run(lambda: h.mrets > mrets)
            self.need(h.pc == 0x10020000 and h.x == before, 'a nested trap changed the interrupted handler')
            self.need(not h.csr[0x300] & MIE and self.record(h, H_NEST) == 1, 'a nested trap left its mark')
            h.x.update(keep)
            h.csr.update(csr)
            h.pc, h.mrets, self.inside = here, mrets, 0
            self.count['nested'] += 1

    def check_frame(self, t, frame):
        self.need(frame == t['x']['sp'] - F_SIZE, 'place of the frame')
        for r, offset in FRAME.items():
            self.need(self.mem.word(frame + offset) == t['x'][r], f'{r} in the frame')
        self.need(self.mem.word(frame + F_MEPC) == t['trap_pc'], 'mepc in the frame')
        self.need(self.mem.word(frame + F_MSTATUS) & (MIE | MPIE) == (MPIE if t['mie'] else 0), 'mstatus in the frame')

    def swap(self, h):
        i = self.harts.index(h)
        self.need(self.record(h, H_NEST) == 1 and self.record(h, H_PEND) == 0, 'state in kw_sched_swap()')
        self.need(self.top(i) - HSTACK_SIZE < h.x['sp'] <= self.top(i), 'the switch is not on the handler stack')
        self.threads[self.current[i]]['frame'] = h.x['a0']
        self.count['swaps'] += 1
        free = [t for t in range(4) if t not in self.current]
        if self.rng.random() < 0.8:
            self.current[i] = self.rng.choice(free)
        if self.rng.random() < self.repend:             # the scheduler has made a more urgent thread ready
                                                        # 스케줄러가 우선순위가 더 높은 스레드를 실행 준비 상태로 만들었다.
            self.mem[h.x['tp'] + H_PEND] = 1
            self.count['again'] += 1
        return self.threads[self.current[i]]['frame']

    @staticmethod
    def need(ok, what):
        if not ok:
            raise Broken(what)

    def trap(self):
        """Some thread runs a while and is then interrupted, or gives way with kw_rv_yield()."""
        rng, i = self.rng, self.rng.randrange(2)
        h, t = self.harts[i], self.threads[self.current[i]]
        last = t.get('hart', i)
        self.count['moves'] += last != i
        t['hart'] = i
        for r in THREAD_REGS:
            if r != 'sp' and rng.random() < 0.5:
                h.x[r] = rng.getrandbits(32)
        ecall = rng.random() < 0.4
        self.want, self.nested = ecall or rng.random() < 0.6, not ecall and rng.random() < 0.3
        mrets, t['mie'] = h.mrets, not ecall
        if ecall:                                       # kw_arch_irq_restore(): masked, a switch is pended
                                                        # kw_arch_irq_restore()에서 인터럽트는 마스킹돼 있고 전환이 대기 중이다.
            h.csr[0x300] &= ~MIE
            self.mem[h.x['tp'] + H_PEND] = 1
            h.x['ra'] = t['pc'] = 0x10010000 + 4 * rng.randrange(1 << 12)
            h.pc = self.p.labels['kw_rv_yield']
            t.update(cause=11, x={r: h.x[r] for r in THREAD_REGS}, trap_pc=h.pc, yielded=True)
        else:
            h.csr[0x300] |= MIE
            h.pc = t['pc'] = 0x10010000 + 4 * rng.randrange(1 << 12)
            t.update(cause=rng.choice((0x80000003, 0x80000007, 0x8000000B)), x={r: h.x[r] for r in THREAD_REGS}, trap_pc=h.pc, yielded=False)
            h.trap(t['cause'])
        h.run(lambda: h.mrets > mrets)
        self.count['traps'] += 1
        n = self.threads[self.current[i]]
        if n.get('yielded'):
            h.step()                                    # the ret of kw_rv_yield()
                                                        # kw_rv_yield()의 ret 명령
        self.need(h.pc == n['pc'], 'resume address')
        for r in THREAD_REGS:
            self.need(h.x[r] == n['x'][r], f'{r} of the resumed thread')
        self.need(h.x['tp'] == HARTS + 32 * i and h.x['gp'] == 0x66660000 + i, 'tp or gp')
        self.need(bool(h.csr[0x300] & MIE) == n['mie'], 'interrupt mask of the resumed thread')
        self.need(self.record(h, H_NEST) == 0 and self.record(h, H_PEND) == 0, 'the record after the trap')


def run_threads(source, seeds=5, traps=300, mode=0):
    total = {}
    for seed in range(seeds):
        m = Machine(source, seed, mode=mode)
        for _ in range(traps):
            m.trap()
        for k, v in m.count.items():
            total[k] = total.get(k, 0) + v
    return total


@unittest.skipIf(not CLANG, 'no clang')
class FrontEnd(unittest.TestCase):
    CONFIGS = ((MARCH, {'KW_CFG_NUM_CORES': 1, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_UP'}),
               (MARCH, {'KW_CFG_NUM_CORES': 1, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_UP', 'KW_CFG_TICKLESS': 1, 'KW_DT_NUM_IRQS': 0}),
               (MARCH, {'KW_CFG_NUM_CORES': 3, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_SWLOCK', 'KW_CFG_ATOMIC_SELFTEST': 1}),
               (MARCH, {'KW_CFG_NUM_CORES': 2, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_SWLOCK', 'KW_CFG_TICKLESS': 1, 'KW_CFG_IRQ_CORE': 1}),
               (MARCH_A, {'KW_CFG_NUM_CORES': 2, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_NATIVE', 'KW_SOC_HAS_GLOBAL_MONITOR': 1}))
    WARN = '-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef -fsyntax-only'.split()

    def test_c_files(self):
        files = [os.path.join(d, f) for d in ('arch/riscv', 'arch/common', 'kernel') for f in sorted(os.listdir(os.path.join(ROOT, d)))
                 if f.endswith('.c')] + ['subsys/fw/kw_fw.c', 'subsys/boot/kw_boot.c']
        self.assertGreater(len(files), 12)
        for march, defines in self.CONFIGS:
            for file in files:
                if file.endswith('kw_synclock.c'):      # needs hooks for a lock cell, which this SoC does not have
                                                        # 잠금 셀용 훅이 필요하지만 이 SoC에는 없다.
                    continue
                own = {'KW_CFG_SYS_HEAP': 1} if file.endswith('kw_sys_heap.c') else {}      # only built with it
                    # 이 기능이 있을 때만 빌드한다.
                r = clang(march, {**defines, **own}, *self.WARN, '-include', 'kw/kw_config.h', os.path.join(ROOT, file))
                self.assertEqual(r.returncode, 0, f'{file} {defines}\n{r.stderr[:2000]}')

    def test_refused_configurations(self):
        for march, defines, why in ((MARCH_A, {'KW_CFG_NUM_CORES': 2, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_NATIVE'}, 'KW_SOC_HAS_GLOBAL_MONITOR'),
                                    (MARCH, {'KW_CFG_NUM_CORES': 2, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_SWLOCK', 'KW_CFG_SMP_BARRIER': 0}, 'KW_CFG_SMP_BARRIER'),
                                    (MARCH, {'KW_CFG_NUM_CORES': 1, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_UP', 'KW_CFG_HANDLER_STACK_SIZE': 520}, 'multiples of 16')):
            r = clang(march, defines, *self.WARN, os.path.join(ROOT, 'arch/riscv/kw_rv_port.c'))
            self.assertNotEqual(r.returncode, 0, defines)
            self.assertIn(why, r.stderr)


@unittest.skipIf(not CLANG, 'no clang')
class Text(unittest.TestCase):
    def test_traps(self):
        """Threads move between two harts, handlers are interrupted by faults, switches are pended again in the switch."""
        for name, source in (('software lock', text()), ('native', text(**NATIVE))):
            for mode in (0, 1):                         # 1: a core that always indexes the table
                                                        # 1이면 항상 테이블을 인덱스로 조회하는 코어다.
                n = run_threads(source, mode=mode)
                self.assertEqual(n['traps'], 1500, name)
                for what in ('nested', 'swaps', 'again', 'moves'):
                    self.assertGreater(n[what], 100, f'{name}: {what}')

    def test_reservation_is_dropped(self):
        self.assertNotIn('sc.w', text())
        self.assertIn('sc.w', text(**NATIVE))

    def test_table(self):
        p = program()
        base = p.labels['kw_rv_trap_table']
        self.assertEqual(base % 64, 0)
        self.assertEqual(p.code[p.labels['kw_vectors']], ('j', [p.labels['kw_reset']]))
        self.assertEqual(min(p.code), p.labels['kw_vectors'])
        for i in range(32):
            self.assertEqual(p.code[base + 4 * i], ('j', [p.labels['kw_rv_trap']]))
        self.assertRegex(text(), r'\.option norvc\s+kw_rv_trap_table:')         # a compressed jump would move the slots
            # 압축 점프를 쓰면 slot 위치가 바뀐다.

    def boot(self, source, number, results=()):
        """A hart at kw_reset.  Its C functions note their name and stop it, except those that return: 0, or what `results`
        says for the name."""
        results = dict(results)
        p, mem, rng = program(source), Memory(), random.Random(number)
        for i in range(8):
            mem.set_word(LOAD + 4 * i, 0x1000 + i)
        seen = []

        def note(name, back):
            def function(h):
                seen.append((name, h.x['a0'], h.x['sp']))
                if back:
                    return results.get(name, 0) & M32
                h.pc = 0
            return function
        calls = {SYMBOLS[n]: note(n, n in ('kw_soc_early_init', 'kw_arch_atomic_selftest', 'kw_boot_init', 'kw_board_clock_init'))
                 for n in C_FUNCTIONS}
        h = Hart(p, mem, number, calls, rng)
        h.pc = p.labels['kw_vectors']
        return p, mem, h, seen

    def test_start_of_core_0(self):
        for defines in ({}, {'KW_CFG_RISCV_SMRNMI': 1, 'KW_CFG_RISCV_SMDBLTRP': 1}, {'KW_DT_NUM_CPUS': 1, 'KW_CFG_NUM_CORES': 1, 'KW_CFG_ATOMIC_BACKEND': 'KW_ATOMIC_UP'}):
            p, mem, h, seen = self.boot(text(**defines), 0)
            h.csr[0x744], h.csr[0x310] = 0, 0x400
            h.csr[0x300] = MIE
            h.run(lambda: h.pc == 0)
            top = HSTACK + HSTACK_SIZE
            self.assertEqual([(n, sp) for n, _, sp in seen], [('kw_boot_init', top), ('kw_soc_early_init', top), ('main', top)])
            self.assertEqual((h.x['tp'], h.csr[0x300] & MIE, h.csr[0x304]), (HARTS, 0, 0))
            self.assertEqual(h.csr[0x305], p.labels['kw_rv_trap_table'])
            self.assertEqual([mem.word(DATA + 4 * i) for i in range(8)], [0x1000 + i for i in range(8)])
            for start, size in ((BSS, 256), (SHARED, 64)):
                self.assertFalse(any(mem.byte(start + i) for i in range(size)))
                self.assertNotIn(start + size, mem)     # not one byte too far
                                                        # 단 1바이트도 넘지 않는다.
                self.assertNotIn(start - 1, mem)
            on = 'KW_CFG_RISCV_SMRNMI' in defines
            self.assertEqual((h.csr[0x744], h.csr[0x310]), (8, 0) if on else (0, 0x400))

    def test_start_that_does_not_fit(self):
        """The information block, then the chip, then the clocks of the board; what fails ends in kw_fatal_hook(6, NULL)."""
        info, early, hook, fatal = 'kw_boot_init', 'kw_soc_early_init', 'kw_board_clock_init', 'kw_fatal_hook'
        need, clock = {'KW_CFG_BOOT_REQUIRE_INFO': 1}, {'KW_CFG_BOARD_CLOCK_INIT': 1}
        for defines, results, want in (({'KW_CFG_BOOT': 0}, {}, [early, 'main']),
                                       ({}, {info: -11}, [info, early, 'main']),
                                       (need, {}, [info, early, 'main']),
                                       (need, {info: -11}, [info, fatal]),
                                       (clock, {}, [info, early, hook, 'main']),
                                       (clock, {hook: -13}, [info, early, hook, fatal]),
                                       ({'KW_CFG_BOOT': 0, **clock}, {hook: -13}, [early, hook, fatal]),
                                       ({**need, **clock}, {info: -11, hook: -13}, [info, fatal])):
            _, _, h, seen = self.boot(text(**defines), 0, results)
            h.run(lambda: h.pc == 0)
            self.assertEqual([n for n, _, _ in seen], want, defines)
            if want[-1] == fatal:
                self.assertEqual((seen[-1][1], h.x['a1']), (6, 0))

    def test_start_of_another_core(self):
        """The gate of kw/boot_share.h: what an earlier boot has left there releases nobody."""
        for defines in ({}, {'KW_CFG_ATOMIC_SELFTEST': 1}, {'KW_CFG_RISCV_SMRNMI': 1, 'KW_CFG_RISCV_SMDBLTRP': 1}):
            p, mem, h, seen = self.boot(text(**defines), 1)
            h.csr[0x744], h.csr[0x310] = 0, 0x400
            for i in range(64):
                mem[HARTS + i] = 0                      # core 0 has cleared .bss
                                                        # 코어 0이 .bss를 지웠다.
            cmd, ack, entry = GATES, GATES + 4, GATES + 8
            mem.set_word(cmd, GO)                       # left over
                                                        # 남은 값
            mem.set_word(ack, 0)
            mem.set_word(entry, 0xDEAD0000)
            for _ in range(200):
                h.step()
            self.assertEqual(mem.word(ack), 0)
            mem.set_word(cmd, STOP)
            h.run(lambda: mem.word(ack) == SEEN)
            for _ in range(50):
                h.step()
            mem.set_word(entry, p.labels['kw_arch_secondary_entry'])
            mem.set_word(cmd, GO)
            h.run(lambda: h.pc == p.labels['kw_arch_secondary_entry'])
            self.assertEqual(h.x['a0'], 1)
            self.assertEqual(h.fences, ['fence r,rw', 'fence.i'])
            h.run(lambda: h.pc == 0)
            top = HSTACK + 2 * HSTACK_SIZE
            want = [('kw_arch_atomic_selftest', 2, top)] if 'KW_CFG_ATOMIC_SELFTEST' in defines else []
            self.assertEqual(seen[:-1], want)
            self.assertEqual((seen[-1][0], seen[-1][2]), ('kw_kernel_start', top))
            self.assertEqual((h.x['tp'], mem.byte(HARTS + 32 + H_CORE), mem.word(HARTS + 32 + H_ISTACK)), (HARTS + 32, 1, 0))
            self.assertEqual((h.csr[0x305], h.csr[0x300] & MIE), (p.labels['kw_rv_trap_table'], 0))
            on = 'KW_CFG_RISCV_SMRNMI' in defines
            self.assertEqual((h.csr[0x744], h.csr[0x310]), (8, 0) if on else (0, 0x400))

    def test_unknown_core_stays(self):
        p, mem, h, _ = self.boot(text(), 3)             # the devicetree knows 0, 1 and 2
                                                        # devicetree에 등록된 코어는 0, 1, 2다.
        for i in range(4):
            mem.set_word(GATES + 12 * i, STOP)
        before = dict(mem)
        for _ in range(100):
            h.step()
        self.assertEqual(mem, before)
        self.assertGreaterEqual(h.pc, p.labels['kw_arch_park'])

    def fault_in_boot_code(self, source):
        """The handler must not run over the frame that lies on the same stack.  Returns (frame, sp of the dispatcher)."""
        p, mem, h, _ = self.boot(source, 0)
        h.run(lambda: h.pc == SYMBOLS['main'])
        found = []
        h.calls = {SYMBOLS['kw_rv_trap_c']: lambda h: found.extend((h.x['a1'], h.x['sp'], h.x['a0'], mem.byte(h.x['tp'] + H_NEST)))
                   or setattr(h, 'pc', 0)}
        h.x['sp'] -= 96                                 # main() is somewhere
                                                        # 어딘가에 main()이 있다.
        h.pc = 0x10010000
        h.trap(5)
        h.run(lambda: h.pc == 0)
        self.assertEqual((found[0], *found[2:]), (HSTACK + HSTACK_SIZE - 96 - F_SIZE, 5, 1))
        return found[:2]

    def test_fault_in_boot_code(self):
        frame, sp = self.fault_in_boot_code(text())
        self.assertLessEqual(sp, frame)

    def idle(self, source, pend):
        p, mem, rng = program(source), Memory(), random.Random(1)
        frames = []

        def dispatch(h):
            self.assertEqual(h.x['a0'], 11)
            mem.set_word(h.x['a1'] + F_MEPC, mem.word(h.x['a1'] + F_MEPC) + 4)

        def swap(h):
            frames.append(h.x['a0'])
            return h.x['a0']                            # as if the other threads had run and gone to sleep
                                                        # 다른 스레드가 실행된 뒤 잠든 것처럼 설정한다.
        h = Hart(p, mem, 0, {SYMBOLS['kw_rv_trap_c']: dispatch, SYMBOLS['kw_sched_swap']: swap,
                             SYMBOLS['kw_idle_loop']: lambda h: setattr(h, 'pc', 0)}, rng)
        for i in range(32):
            mem[HARTS + i] = 0
        mem.set_word(HARTS, HSTACK + HSTACK_SIZE)
        mem[HARTS + H_PEND] = pend
        h.x.update(tp=HARTS, sp=HSTACK + 64, a0=IDLE_TOP)
        h.csr[0x305] = p.labels['kw_rv_trap_table']
        h.pc = p.labels['kw_rv_enter_idle']
        h.run(lambda: h.pc == 0)
        self.assertEqual(frames, [IDLE_TOP - F_SIZE] if pend else [])
        self.assertEqual((h.x['sp'], h.csr[0x300] & MIE, mem.byte(HARTS + H_NEST), mem.byte(HARTS + H_PEND)), (IDLE_TOP, MIE, 0, 0))

    def test_enter_idle(self):
        self.idle(text(), 0)
        self.idle(text(), 1)

    def test_planted_errors(self):
        """What the tests above are worth: each of these must be found."""
        source = '\n'.join(Program.expand(text().split('\n')))
        for old, new in ((r'j     2b', 'j     3f'), (r'lw   s5,  68', 'lw   s5,  72'), (r'csrw  mepc, t0', 'csrr  t1, mepc'),
                         (r'sb    t1, 25\(tp\)', 'sb    zero, 25(tp)'), (r'mv    sp, t1', 'mv    t1, sp'), (r'bnez  t0, 3f', 'beqz  zero, 2f'),
                         (r'addi  sp, sp, 128', 'addi  sp, sp, 112'), (r'sb    zero, 26\(tp\)', 'sb    zero, 27(tp)'),
                         (r'csrr  t0, mstatus\b', 'li    t0, 0x1880'), (r'mv    a0, s0', 'mv    a0, sp')):
            loose = re.sub(r' +', ' +', old)
            self.assertRegex(source, loose, old)
            with self.assertRaises(Broken, msg=f'{old} -> {new}'):
                run_threads(re.sub(loose, new, source, count=1), seeds=3)
        source, n = re.subn(r'beqz +t1, 1f\s+mv +sp, t1', f'li sp, {HSTACK + HSTACK_SIZE}', source, count=1)
        self.assertEqual(n, 1)
        frame, sp = self.fault_in_boot_code(source)     # an entry that always takes the top of the handler stack
                                                        # 항상 핸들러 스택의 꼭대기를 쓰는 진입점
        self.assertGreater(sp, frame)                   # the test can see it
                                                        # 테스트에서 확인할 수 있다.

    def test_operands_are_checked(self):
        for line in ('addi t0, t0, 2048', 'lw t0, 4(x9)', 'csrsi 0x744, 32', 'csrr t0, mfoo', 'sw t0, 0', 'nop t0', 'li t0, nosuch',
                     'bnez t0, 9f', 'push {t0}', 'fence w', '.word 1'):
            with self.assertRaises(TextError, msg=line):
                Program(f'a:\n    {line}\n', {})


if __name__ == '__main__':
    if not CLANG or clang(MARCH, {}, '-fsyntax-only', '-x', 'c', os.devnull).returncode:
        print('test_riscv: SKIP: no clang that knows RISC-V')
        sys.exit(77)
    unittest.main()
