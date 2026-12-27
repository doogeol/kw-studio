"""ARMv6-M reference interpreter for the tests of kwemu, transcribed from the manual (Arm DDI 0419E).

It shares nothing with the simulator.  An instruction is found with the encoding diagrams of A6.7 and B4.2 by the
procedure of D5.1: the obligatory bits select the diagram, a wrong "should be" bit, written (0) or (1), makes the
instruction UNPREDICTABLE, and a pattern without a diagram is UNDEFINED.  Operations are the pseudo-code of the
manual on Python integers.  It is slow and is meant to be: the code should read like the manual.

Scope: what an instruction can cause by itself, so SVCall, HardFault, exception return and lockup, but no NVIC, SysTick
or MPU.  A value that the manual calls UNKNOWN keeps its old value, and bit 0 of a stacked PC is ignored instead of
being UNPREDICTABLE; both is what the simulator documents.
"""
import re

WORD = 2 ** 32
NMI, HARDFAULT, SVCALL = 2, 3, 11


class Undefined(Exception):
    """UNDEFINED instruction, or BKPT without a debugger: a synchronous HardFault."""


class Unpredictable(Exception):
    """The manual does not define what happens."""


class MemFault(Exception):
    """A memory access was refused: a synchronous HardFault."""


class Lockup(Exception):
    """A fault at priority -1 or -2 (B1.5.15)."""


class ImplementationDefined(Exception):
    """The manual allows more than one outcome."""


# ---- A2.2, A6.4: arithmetic ------------------------------------------------------------------------------------
# ---- A2.2, A6.4 산술 연산

def SInt(x, n=32):
    return x - 2 ** n if x >= 2 ** (n - 1) else x


def SignExtend(x, n):
    return SInt(x, n) % WORD


def AddWithCarry(x, y, carry_in):
    unsigned_sum, signed_sum = x + y + carry_in, SInt(x) + SInt(y) + carry_in
    result = unsigned_sum % WORD
    return result, int(result != unsigned_sum), int(SInt(result) != signed_sum)


def NOT(x):
    return WORD - 1 - x


def LSL_C(x, shift):
    extended_x = x * 2 ** shift
    return extended_x % WORD, extended_x // WORD % 2


def LSR_C(x, shift):
    return x // 2 ** shift, x // 2 ** (shift - 1) % 2


def ASR_C(x, shift):
    extended_x = SInt(x) % 2 ** (shift + 32)
    return extended_x // 2 ** shift, extended_x // 2 ** (shift - 1) % 2


def ROR_C(x, shift):
    m = shift % 32
    result = x // 2 ** m | x * 2 ** (32 - m) % WORD
    return result, result // 2 ** 31


def Shift_C(value, shift_c, amount, carry_in):
    return (value, carry_in) if amount == 0 else shift_c(value, amount)


# ---- D5.1: encoding diagrams -----------------------------------------------------------------------------------
# ---- D5.1 인코딩 도표

class Diagram:
    """One encoding diagram: '010001110 Rm:4 (0)(0)(0)' has 9 obligatory bits, a 4-bit field and 3 should-be bits."""

    def __init__(self, text, operation, see, unpredictable):
        self.name, self.operation, self.see, self.unpredictable = operation.__name__, operation, see, unpredictable
        must = should = ''
        fields = []
        for soft, name, size, hard in re.findall(r'\(([01])\)|([A-Za-z]\w*):(\d+)|([01])', text):
            must += hard or '.' * int(size or 1)
            should += soft or '.' * int(size or 1)
            if name:
                fields.append((name, len(must), int(size)))
        self.width = len(must)
        self.mask, self.value = mask_and_value(must)
        self.should_mask, self.should_value = mask_and_value(should)
        self.fields = [(name, self.width - end, 2 ** size - 1) for name, end, size in fields]


def mask_and_value(pattern):
    return int(re.sub('[01]', '1', pattern).replace('.', '0'), 2), int(pattern.replace('.', '0'), 2)


DIAGRAMS = {16: [], 32: []}


def encoding(text, see=None, unpredictable=None):
    """Attach an encoding diagram to an operation.  see: this diagram does not apply ("SEE ..."); unpredictable: the
    encoding-specific pseudo-code says UNPREDICTABLE.  Both are functions of the fields."""
    def register(operation):
        diagram = Diagram(text, operation, see, unpredictable)
        DIAGRAMS[diagram.width].append(diagram)
        return operation
    return register


def decode(code, width):
    """(name, operation, fields) of a bit pattern; raises Undefined or Unpredictable."""
    found = []
    for diagram in DIAGRAMS[width]:
        if code & diagram.mask == diagram.value:
            fields = {name: code >> shift & mask for name, shift, mask in diagram.fields}
            if not (diagram.see and diagram.see(**fields)):
                found.append((diagram, fields))
    if not found:
        raise Undefined(f"no encoding diagram matches {code:0{width // 4}x}")
    (diagram, fields), = found                        # D5.1 step 3: exactly one diagram must be left
                                                      # D5.1의 3단계에서 도표가 정확히 하나 남아야 한다.
    if diagram.unpredictable and diagram.unpredictable(**fields):
        raise Unpredictable(f"{diagram.name}: operands")
    if code & diagram.should_mask != diagram.should_value:
        raise Unpredictable(f"{diagram.name}: should-be bits")
    return diagram.name, diagram.operation, fields


# ---- B1: the core ----------------------------------------------------------------------------------------------
# ---- B1 코어

class Core:
    """The programmers' model.  mem has read(address, size) and write(address, size, value), which may raise MemFault,
    and fetch(address) for one instruction halfword."""

    def __init__(self, mem, extension=False, vectors=0):
        self.mem, self.extension, self.vectors = mem, extension, vectors      # Unprivileged/Privileged Extension
            # 비특권/특권 확장
        self.r, self.SP_main, self.SP_process, self.LR, self.PC = [0] * 13, 0, 0, 0, 0
        self.N = self.Z = self.C = self.V = self.IPSR = self.PRIMASK = self.nPRIV = self.SPSEL = self.event = 0
        self.T, self.active, self.svc_pending, self.sleeping, self.name = 1, set(), False, None, None

    def R(self, n):
        if n < 13:
            return self.r[n]
        return (self.SP_process if self.SPSEL else self.SP_main) if n == 13 else self.LR if n == 14 else (self.PC + 4) % WORD

    def write(self, d, value):
        assert 0 <= value < WORD and d != 15
        if d < 13:
            self.r[d] = value
        elif d == 14:
            self.LR = value
        elif self.SPSEL:
            self.SP_process = value // 4 * 4
        else:
            self.SP_main = value // 4 * 4

    def xpsr(self):
        return self.N << 31 | self.Z << 30 | self.C << 29 | self.V << 28 | self.T << 24 | self.IPSR

    def set_flags(self, result, carry=None, overflow=None):
        self.N, self.Z = result // 2 ** 31, int(result == 0)
        self.C, self.V = self.C if carry is None else carry, self.V if overflow is None else overflow

    def CurrentModeIsPrivileged(self):
        return self.IPSR != 0 or self.nPRIV == 0

    # B2.3: every access is aligned or it faults
    # B2.3에 따라 접근할 때마다 정렬이 맞지 않으면 결함이 발생한다.
    def load(self, address, size):
        address %= WORD
        if address % size:
            raise MemFault(f"unaligned {address:#x}")
        return self.mem.read(address, size)

    def store(self, address, size, value):
        address %= WORD
        if address % size:
            raise MemFault(f"unaligned {address:#x}")
        self.mem.write(address, size, value % 2 ** (8 * size))

    def answers(self, address):
        try:
            self.load(address, 4)
            return True
        except MemFault:
            return False

    # A2.3.1: writes to the PC
    # A2.3.1의 PC 쓰기
    def BranchTo(self, address):
        self.next = address

    def BranchWritePC(self, address):
        self.BranchTo(address % WORD // 2 * 2)

    def BXWritePC(self, address):
        if self.IPSR and address >> 28 == 0xF:
            self.ExceptionReturn(address)
        else:
            self.T = address % 2
            self.BranchTo(address // 2 * 2)

    def BLXWritePC(self, address):
        self.T = address % 2
        self.BranchTo(address // 2 * 2)

    # B1.5: exceptions
    # B1.5 예외
    def ExecutionPriority(self):
        fixed = {NMI: -2, HARDFAULT: -1}                       # the configurable priorities are 0 here
                                                               # 여기서는 설정 가능한 우선순위가 0이다.
        return min([fixed.get(number, 0) for number in self.active] + [0 if self.PRIMASK else 4])

    def PushStack(self, return_address):
        sp = self.R(13)
        frameptr = (sp - 0x20) % WORD & NOT(4)
        self.write(13, frameptr)
        psr = self.xpsr() | (sp >> 2 & 1) << 9
        for i, value in enumerate((*self.r[:4], self.r[12], self.LR, return_address, psr)):
            self.store(frameptr + 4 * i, 4, value)

    def ExceptionTaken(self, number):
        self.IPSR, self.SPSEL, self.event = number, 0, 1
        self.active.add(number)
        self.svc_pending &= number != SVCALL
        self.BLXWritePC(self.load(self.vectors + 4 * number, 4))
        self.PC = self.next

    def ExceptionEntry(self, number, return_address):
        lr = 0xFFFFFFF1 if self.IPSR else 0xFFFFFFFD if self.SPSEL else 0xFFFFFFF9
        try:
            self.PushStack(return_address)
        except MemFault:
            # Derived exception, B1.5.11.  This model used to lock up here when the original exception was a HardFault
            # itself.  The manual makes that depend on the priority of the preempted code: only if it was that of a
            # HardFault there is a lockup (see also table B1-7), and HardFault() has excluded this case already.  In
            # all others the HardFault handler runs, also without a frame.
            # 파생 예외다(B1.5.11). 예전 모델은 원래 예외 자체가 HardFault라면 여기서 잠겼다. 매뉴얼에 따르면 선점된 코드의
            # 우선순위가 HardFault와 같을 때만 잠긴다(표 B1-7도 참조). 이 경우는 HardFault()가 이미 제외했다. 다른 경우에는
            # 프레임이 없어도 HardFault 핸들러가 실행된다.
            number = HARDFAULT
        self.LR = lr
        self.ExceptionTaken(number)

    def HardFault(self, return_address):
        if self.ExecutionPriority() < 0:
            raise Lockup("fault at priority -1 or -2")
        self.ExceptionEntry(HARDFAULT, return_address)

    def ExceptionReturn(self, exc_return):
        returning, nested, kind = self.IPSR, len(self.active), exc_return % 16
        if exc_return >> 4 != 0xFFFFFFF or kind not in (1, 9, 13) or returning not in self.active \
                or (nested == 1 if kind == 1 else nested != 1):
            raise Unpredictable("EXC_RETURN")
        self.SPSEL = int(kind == 13)
        self.active.discard(returning)
        thread = kind != 1
        frameptr = self.R(13)
        if thread:
            self.IPSR = 0                                      # CurrentMode = Mode_Thread
                                                               # CurrentMode가 Mode_Thread다.
        try:
            *regs, r12, lr, pc, psr = [self.load(frameptr + 4 * i, 4) for i in range(8)]
        except MemFault:
            if self.ExecutionPriority() < 0 or kind != 13 and not self.answers(frameptr + 0x1C):
                raise Lockup("unstacking") from None           # B1.5.8, integrity checks on exception returns
                                                               # B1.5.8의 예외 반환 시 무결성 검사
            if kind != 13:                                     # the xPSR can be read: HardFault or lockup (B1.5.12)
                                                               # xPSR을 읽을 수 있다. HardFault 또는 잠금 상태다(B1.5.12).
                raise ImplementationDefined from None
            self.LR = exc_return
            self.ExceptionTaken(HARDFAULT)
            return
        self.r[:4], self.r[12], self.LR = regs, r12, lr
        self.write(13, (frameptr + 0x20) % WORD | (psr >> 9 & 1) << 2)
        self.N, self.Z, self.C, self.V, self.T = (psr >> bit & 1 for bit in (31, 30, 29, 28, 24))
        self.IPSR = 0 if thread and self.nPRIV else psr & 0x3F
        if thread != (self.IPSR == 0):
            raise Unpredictable("stacked IPSR")
        self.event = 1
        self.BranchTo(pc // 2 * 2)

    # execution
    # 실행 단계
    def boundary(self):
        """What happens before the next instruction: a pending SVCall is taken, a clear T bit faults."""
        if self.svc_pending and self.ExecutionPriority() > 0:
            self.ExceptionEntry(SVCALL, self.PC)               # NextInstrAddr() of the SVC
                                                               # SVC의 NextInstrAddr()
        while not self.T:
            self.HardFault(self.PC)

    def step(self):
        """Execute one instruction, or take the HardFault that it causes."""
        saved = self.r[:], self.SP_main, self.SP_process, self.LR
        this, self.name = self.PC, 'fetch'
        try:
            code, width = self.mem.fetch(this), 16
            if code >> 11 in (0b11101, 0b11110, 0b11111):      # A5.1
                                                               # A5.1절 참조
                code, width = code << 16 | self.mem.fetch(this + 2), 32
            self.name = 'undefined'
            self.name, operation, fields = decode(code, width)
            self.next = this + width // 8
            operation(self, **fields)
            self.PC = self.next
        except (MemFault, Undefined):                          # abandoned: ThisInstrAddr(), registers restored (B1.5.10)
                                                               # 중단한 경우 ThisInstrAddr()를 쓰고 레지스터를 복원한다(B1.5.10).
            self.r[:], self.SP_main, self.SP_process, self.LR = saved
            self.HardFault(this)


# ---- A6.7, B4.2: instructions ----------------------------------------------------------------------------------
# ---- A6.7, B4.2 명령어

def arithmetic(c, d, x, y, carry_in):
    result, carry, overflow = AddWithCarry(x, y, carry_in)
    if d is not None:
        c.write(d, result)
    c.set_flags(result, carry, overflow)


def logical(c, d, result):
    if d is not None:
        c.write(d, result)
    c.set_flags(result)


def shift(c, d, value, shift_c, amount):
    result, carry = Shift_C(value, shift_c, amount, c.C)
    c.write(d, result)
    c.set_flags(result, carry)


def add_no_flags(c, d, x, y):
    result = (x + y) % WORD
    c.BranchWritePC(result) if d == 15 else c.write(d, result)


@encoding('0100000101 Rm:3 Rdn:3')
def ADC(c, Rm, Rdn):
    arithmetic(c, Rdn, c.R(Rdn), c.R(Rm), c.C)


@encoding('0001110 imm3:3 Rn:3 Rd:3')
def ADD_imm_T1(c, imm3, Rn, Rd):
    arithmetic(c, Rd, c.R(Rn), imm3, 0)


@encoding('00110 Rdn:3 imm8:8')
def ADD_imm_T2(c, Rdn, imm8):
    arithmetic(c, Rdn, c.R(Rdn), imm8, 0)


@encoding('0001100 Rm:3 Rn:3 Rd:3')
def ADD_reg_T1(c, Rm, Rn, Rd):
    arithmetic(c, Rd, c.R(Rn), c.R(Rm), 0)


@encoding('01000100 DN:1 Rm:4 Rdn:3', see=lambda DN, Rm, Rdn: DN * 8 + Rdn == 13 or Rm == 13,
          unpredictable=lambda DN, Rm, Rdn: DN * 8 + Rdn == 15 and Rm == 15)
def ADD_reg_T2(c, DN, Rm, Rdn):
    add_no_flags(c, DN * 8 + Rdn, c.R(DN * 8 + Rdn), c.R(Rm))


@encoding('10101 Rd:3 imm8:8')
def ADD_SP_imm_T1(c, Rd, imm8):
    add_no_flags(c, Rd, c.R(13), imm8 * 4)


@encoding('101100000 imm7:7')
def ADD_SP_imm_T2(c, imm7):
    add_no_flags(c, 13, c.R(13), imm7 * 4)


@encoding('01000100 DM:1 1101 Rdm:3')
def ADD_SP_reg_T1(c, DM, Rdm):
    add_no_flags(c, DM * 8 + Rdm, c.R(13), c.R(DM * 8 + Rdm))


@encoding('010001001 Rm:4 101', see=lambda Rm: Rm == 13)
def ADD_SP_reg_T2(c, Rm):
    add_no_flags(c, 13, c.R(13), c.R(Rm))


@encoding('10100 Rd:3 imm8:8')
def ADR(c, Rd, imm8):
    c.write(Rd, (c.R(15) // 4 * 4 + imm8 * 4) % WORD)


@encoding('0100000000 Rm:3 Rdn:3')
def AND(c, Rm, Rdn):
    logical(c, Rdn, c.R(Rdn) & c.R(Rm))


@encoding('00010 imm5:5 Rm:3 Rd:3')
def ASR_imm(c, imm5, Rm, Rd):
    shift(c, Rd, c.R(Rm), ASR_C, imm5 or 32)


@encoding('0100000100 Rm:3 Rdn:3')
def ASR_reg(c, Rm, Rdn):
    shift(c, Rdn, c.R(Rdn), ASR_C, c.R(Rm) % 256)


@encoding('1101 cond:4 imm8:8', see=lambda cond, imm8: cond in (14, 15))
def B_T1(c, cond, imm8):
    passed = (c.Z == 1, c.C == 1, c.N == 1, c.V == 1, c.C == 1 and c.Z == 0, c.N == c.V,
              c.N == c.V and c.Z == 0)[cond >> 1]
    if passed != bool(cond & 1):
        c.BranchWritePC(c.R(15) + SignExtend(imm8 * 2, 9))


@encoding('11100 imm11:11')
def B_T2(c, imm11):
    c.BranchWritePC(c.R(15) + SignExtend(imm11 * 2, 12))


@encoding('0100001110 Rm:3 Rdn:3')
def BIC(c, Rm, Rdn):
    logical(c, Rdn, c.R(Rdn) & NOT(c.R(Rm)))


@encoding('10111110 imm8:8')
def BKPT(c, imm8):
    raise Undefined("BKPT: HardFault without a debugger")


@encoding('11110 S:1 imm10:10 11 J1:1 1 J2:1 imm11:11')
def BL(c, S, imm10, J1, J2, imm11):
    I1, I2 = 1 - (J1 ^ S), 1 - (J2 ^ S)
    c.LR = c.R(15) | 1
    c.BranchWritePC(c.R(15) + SignExtend((((S * 2 + I1) * 2 + I2) * 1024 + imm10) * 2048 * 2 + imm11 * 2, 25))


@encoding('010001111 Rm:4 (0)(0)(0)', unpredictable=lambda Rm: Rm == 15)
def BLX(c, Rm):
    target = c.R(Rm)
    c.LR = c.R(15) - 2 | 1
    c.BLXWritePC(target)


@encoding('010001110 Rm:4 (0)(0)(0)', unpredictable=lambda Rm: Rm == 15)
def BX(c, Rm):
    c.BXWritePC(c.R(Rm))


@encoding('0100001011 Rm:3 Rn:3')
def CMN(c, Rm, Rn):
    arithmetic(c, None, c.R(Rn), c.R(Rm), 0)


@encoding('00101 Rn:3 imm8:8')
def CMP_imm(c, Rn, imm8):
    arithmetic(c, None, c.R(Rn), NOT(imm8), 1)


@encoding('0100001010 Rm:3 Rn:3')
def CMP_reg_T1(c, Rm, Rn):
    arithmetic(c, None, c.R(Rn), NOT(c.R(Rm)), 1)


@encoding('01000101 N:1 Rm:4 Rn:3', unpredictable=lambda N, Rm, Rn: N == 0 and Rm < 8 or N * 8 + Rn == 15 or Rm == 15)
def CMP_reg_T2(c, N, Rm, Rn):
    arithmetic(c, None, c.R(N * 8 + Rn), NOT(c.R(Rm)), 1)


@encoding('10110110011 im:1 (0)(0)(1)(0)')
def CPS(c, im):
    if c.CurrentModeIsPrivileged():
        c.PRIMASK = im


@encoding('111100111011 (1)(1)(1)(1) 10(0)0 (1)(1)(1)(1) 0100 option:4')
def DSB(c, option):
    pass


@encoding('111100111011 (1)(1)(1)(1) 10(0)0 (1)(1)(1)(1) 0101 option:4')
def DMB(c, option):
    pass


@encoding('111100111011 (1)(1)(1)(1) 10(0)0 (1)(1)(1)(1) 0110 option:4')
def ISB(c, option):
    pass


@encoding('0100000001 Rm:3 Rdn:3')
def EOR(c, Rm, Rdn):
    logical(c, Rdn, c.R(Rdn) ^ c.R(Rm))


@encoding('11001 Rn:3 register_list:8', unpredictable=lambda Rn, register_list: register_list == 0)
def LDM(c, Rn, register_list):
    address, base = c.R(Rn), c.R(Rn)
    for i in range(8):
        if register_list >> i & 1:
            c.write(i, c.load(address, 4))
            address += 4
    if not register_list >> Rn & 1:
        c.write(Rn, (base + 4 * register_list.bit_count()) % WORD)


@encoding('01101 imm5:5 Rn:3 Rt:3')
def LDR_imm_T1(c, imm5, Rn, Rt):
    c.write(Rt, c.load(c.R(Rn) + imm5 * 4, 4))


@encoding('10011 Rt:3 imm8:8')
def LDR_imm_T2(c, Rt, imm8):
    c.write(Rt, c.load(c.R(13) + imm8 * 4, 4))


@encoding('01001 Rt:3 imm8:8')
def LDR_literal(c, Rt, imm8):
    c.write(Rt, c.load(c.R(15) // 4 * 4 + imm8 * 4, 4))


@encoding('0101100 Rm:3 Rn:3 Rt:3')
def LDR_reg(c, Rm, Rn, Rt):
    c.write(Rt, c.load(c.R(Rn) + c.R(Rm), 4))


@encoding('01111 imm5:5 Rn:3 Rt:3')
def LDRB_imm(c, imm5, Rn, Rt):
    c.write(Rt, c.load(c.R(Rn) + imm5, 1))


@encoding('0101110 Rm:3 Rn:3 Rt:3')
def LDRB_reg(c, Rm, Rn, Rt):
    c.write(Rt, c.load(c.R(Rn) + c.R(Rm), 1))


@encoding('10001 imm5:5 Rn:3 Rt:3')
def LDRH_imm(c, imm5, Rn, Rt):
    c.write(Rt, c.load(c.R(Rn) + imm5 * 2, 2))


@encoding('0101101 Rm:3 Rn:3 Rt:3')
def LDRH_reg(c, Rm, Rn, Rt):
    c.write(Rt, c.load(c.R(Rn) + c.R(Rm), 2))


@encoding('0101011 Rm:3 Rn:3 Rt:3')
def LDRSB(c, Rm, Rn, Rt):
    c.write(Rt, SignExtend(c.load(c.R(Rn) + c.R(Rm), 1), 8))


@encoding('0101111 Rm:3 Rn:3 Rt:3')
def LDRSH(c, Rm, Rn, Rt):
    c.write(Rt, SignExtend(c.load(c.R(Rn) + c.R(Rm), 2), 16))


@encoding('00000 imm5:5 Rm:3 Rd:3', see=lambda imm5, Rm, Rd: imm5 == 0)
def LSL_imm(c, imm5, Rm, Rd):
    shift(c, Rd, c.R(Rm), LSL_C, imm5)


@encoding('0100000010 Rm:3 Rdn:3')
def LSL_reg(c, Rm, Rdn):
    shift(c, Rdn, c.R(Rdn), LSL_C, c.R(Rm) % 256)


@encoding('00001 imm5:5 Rm:3 Rd:3')
def LSR_imm(c, imm5, Rm, Rd):
    shift(c, Rd, c.R(Rm), LSR_C, imm5 or 32)


@encoding('0100000011 Rm:3 Rdn:3')
def LSR_reg(c, Rm, Rdn):
    shift(c, Rdn, c.R(Rdn), LSR_C, c.R(Rm) % 256)


@encoding('00100 Rd:3 imm8:8')
def MOV_imm(c, Rd, imm8):
    logical(c, Rd, imm8)


@encoding('01000110 D:1 Rm:4 Rd:3')
def MOV_reg_T1(c, D, Rm, Rd):
    add_no_flags(c, D * 8 + Rd, c.R(Rm), 0)


@encoding('0000000000 Rm:3 Rd:3')
def MOV_reg_T2(c, Rm, Rd):
    logical(c, Rd, c.R(Rm))


@encoding('11110011111 (0)(1)(1)(1)(1) 10(0)0 Rd:4 SYSm:8',
          unpredictable=lambda Rd, SYSm: Rd in (13, 15) or SYSm not in (0, 1, 2, 3, 5, 6, 7, 8, 9, 16, 20))
def MRS(c, Rd, SYSm):
    value = 0
    if SYSm < 8:
        if SYSm & 1:
            value += c.IPSR
        if not SYSm & 4:
            value += c.xpsr() >> 28 << 28
    elif SYSm in (8, 9):
        if c.CurrentModeIsPrivileged():
            value = c.SP_main if SYSm == 8 else c.SP_process
    elif SYSm == 16:
        value = c.PRIMASK if c.CurrentModeIsPrivileged() else 0
    else:
        value = c.SPSEL * 2 + c.nPRIV
    c.write(Rd, value)


@encoding('11110011100 (0) Rn:4 10(0)0 (1)(0)(0)(0) SYSm:8',
          unpredictable=lambda Rn, SYSm: Rn in (13, 15) or SYSm not in (0, 1, 2, 3, 5, 6, 7, 8, 9, 16, 20))
def MSR(c, Rn, SYSm):
    value = c.R(Rn)
    if SYSm < 8:
        if not SYSm & 4:
            c.N, c.Z, c.C, c.V = (value >> bit & 1 for bit in (31, 30, 29, 28))
    elif c.CurrentModeIsPrivileged():
        if SYSm == 8:
            c.SP_main = value // 4 * 4
        elif SYSm == 9:
            c.SP_process = value // 4 * 4
        elif SYSm == 16:
            c.PRIMASK = value % 2
        else:
            c.nPRIV = value % 2 if c.extension else 0
            if not c.IPSR:
                c.SPSEL = value >> 1 & 1


@encoding('0100001101 Rn:3 Rdm:3')
def MUL(c, Rn, Rdm):
    logical(c, Rdm, SInt(c.R(Rn)) * SInt(c.R(Rdm)) % WORD)


@encoding('0100001111 Rm:3 Rd:3')
def MVN(c, Rm, Rd):
    logical(c, Rd, NOT(c.R(Rm)))


@encoding('0100001100 Rm:3 Rdn:3')
def ORR(c, Rm, Rdn):
    logical(c, Rdn, c.R(Rdn) | c.R(Rm))


@encoding('1011110 P:1 register_list:8', unpredictable=lambda P, register_list: P == 0 and register_list == 0)
def POP(c, P, register_list):
    address, sp = c.R(13), c.R(13)
    values = []
    for i in range(8):
        if register_list >> i & 1:
            values.append((i, c.load(address, 4)))
            address += 4
    target = c.load(address, 4) if P else None
    for i, value in values:
        c.write(i, value)
    c.write(13, (sp + 4 * (len(values) + P)) % WORD)           # before LoadWritePC: an exception return uses the new SP
                                                               # 예외 반환은 새 SP를 쓰므로 LoadWritePC 전에 처리한다.
    if P:
        c.BXWritePC(target)


@encoding('1011010 M:1 register_list:8', unpredictable=lambda M, register_list: M == 0 and register_list == 0)
def PUSH(c, M, register_list):
    registers = [i for i in range(8) if register_list >> i & 1] + [14] * M
    address = start = (c.R(13) - 4 * len(registers)) % WORD
    for i in registers:
        c.store(address, 4, c.R(i))
        address += 4
    c.write(13, start)


def byte(x, i):
    return x // 256 ** i % 256


@encoding('1011101000 Rm:3 Rd:3')
def REV(c, Rm, Rd):
    c.write(Rd, sum(byte(c.R(Rm), i) * 256 ** (3 - i) for i in range(4)))


@encoding('1011101001 Rm:3 Rd:3')
def REV16(c, Rm, Rd):
    c.write(Rd, sum(byte(c.R(Rm), i) * 256 ** (i ^ 1) for i in range(4)))


@encoding('1011101011 Rm:3 Rd:3')
def REVSH(c, Rm, Rd):
    c.write(Rd, SInt(byte(c.R(Rm), 0), 8) * 256 % WORD + byte(c.R(Rm), 1))


@encoding('0100000111 Rm:3 Rdn:3')
def ROR_reg(c, Rm, Rdn):
    shift(c, Rdn, c.R(Rdn), ROR_C, c.R(Rm) % 256)


@encoding('0100001001 Rn:3 Rd:3')
def RSB(c, Rn, Rd):
    arithmetic(c, Rd, NOT(c.R(Rn)), 0, 1)


@encoding('0100000110 Rm:3 Rdn:3')
def SBC(c, Rm, Rdn):
    arithmetic(c, Rdn, c.R(Rdn), NOT(c.R(Rm)), c.C)


@encoding('11000 Rn:3 register_list:8', unpredictable=lambda Rn, register_list: register_list == 0)
def STM(c, Rn, register_list):
    address = c.R(Rn)
    for i in range(8):                                         # Rn in the list but not lowest: UNKNOWN, kept as it is
                                                               # Rn이 목록에 있지만 번호가 가장 작지 않으면 UNKNOWN이다. 그대로
                                                               # 유지한다.
        if register_list >> i & 1:
            c.store(address, 4, c.R(i))
            address += 4
    c.write(Rn, (c.R(Rn) + 4 * register_list.bit_count()) % WORD)


@encoding('01100 imm5:5 Rn:3 Rt:3')
def STR_imm_T1(c, imm5, Rn, Rt):
    c.store(c.R(Rn) + imm5 * 4, 4, c.R(Rt))


@encoding('10010 Rt:3 imm8:8')
def STR_imm_T2(c, Rt, imm8):
    c.store(c.R(13) + imm8 * 4, 4, c.R(Rt))


@encoding('0101000 Rm:3 Rn:3 Rt:3')
def STR_reg(c, Rm, Rn, Rt):
    c.store(c.R(Rn) + c.R(Rm), 4, c.R(Rt))


@encoding('01110 imm5:5 Rn:3 Rt:3')
def STRB_imm(c, imm5, Rn, Rt):
    c.store(c.R(Rn) + imm5, 1, c.R(Rt))


@encoding('0101010 Rm:3 Rn:3 Rt:3')
def STRB_reg(c, Rm, Rn, Rt):
    c.store(c.R(Rn) + c.R(Rm), 1, c.R(Rt))


@encoding('10000 imm5:5 Rn:3 Rt:3')
def STRH_imm(c, imm5, Rn, Rt):
    c.store(c.R(Rn) + imm5 * 2, 2, c.R(Rt))


@encoding('0101001 Rm:3 Rn:3 Rt:3')
def STRH_reg(c, Rm, Rn, Rt):
    c.store(c.R(Rn) + c.R(Rm), 2, c.R(Rt))


@encoding('0001111 imm3:3 Rn:3 Rd:3')
def SUB_imm_T1(c, imm3, Rn, Rd):
    arithmetic(c, Rd, c.R(Rn), NOT(imm3), 1)


@encoding('00111 Rdn:3 imm8:8')
def SUB_imm_T2(c, Rdn, imm8):
    arithmetic(c, Rdn, c.R(Rdn), NOT(imm8), 1)


@encoding('0001101 Rm:3 Rn:3 Rd:3')
def SUB_reg(c, Rm, Rn, Rd):
    arithmetic(c, Rd, c.R(Rn), NOT(c.R(Rm)), 1)


@encoding('101100001 imm7:7')
def SUB_SP_imm(c, imm7):
    add_no_flags(c, 13, c.R(13), NOT(imm7 * 4) + 1)


@encoding('11011111 imm8:8')
def SVC(c, imm8):
    if c.ExecutionPriority() > 0:
        c.svc_pending = True
    else:                                                      # B1.5.4: a HardFault with the ReturnAddress() of the SVC,
                                                               # B1.5.4에 따라 SVC의 ReturnAddress()를 쓰는 HardFault다.
        c.HardFault(c.next)                                    # B1.5.6: which is NextInstrAddr()
                                                               # B1.5.6에 따르면 이 주소는 NextInstrAddr()다.
        c.next = c.PC


@encoding('1011001001 Rm:3 Rd:3')
def SXTB(c, Rm, Rd):
    c.write(Rd, SignExtend(c.R(Rm) % 2 ** 8, 8))


@encoding('1011001000 Rm:3 Rd:3')
def SXTH(c, Rm, Rd):
    c.write(Rd, SignExtend(c.R(Rm) % 2 ** 16, 16))


@encoding('0100001000 Rm:3 Rn:3')
def TST(c, Rm, Rn):
    logical(c, None, c.R(Rn) & c.R(Rm))


@encoding('11011110 imm8:8')
def UDF_T1(c, imm8):
    raise Undefined("UDF")


@encoding('111101111111 imm4:4 1010 imm12:12')
def UDF_T2(c, imm4, imm12):
    raise Undefined("UDF.W")


@encoding('1011001011 Rm:3 Rd:3')
def UXTB(c, Rm, Rd):
    c.write(Rd, c.R(Rm) % 2 ** 8)


@encoding('1011001010 Rm:3 Rd:3')
def UXTH(c, Rm, Rd):
    c.write(Rd, c.R(Rm) % 2 ** 16)


@encoding('10111111 opA:4 0000')                               # A5.2.5: unallocated hints execute as NOP
                                                               # A5.2.5에 따라 할당되지 않은 힌트는 NOP처럼 실행한다.
def hint(c, opA):
    if opA == 2:                                               # WFE
                                                               # WFE 명령
        if c.event:
            c.event = 0
        else:
            c.sleeping = 'wfe'
    elif opA == 3:                                             # WFI; nothing can be pending in this model
                                                               # WFI 명령이다. 이 모델에는 대기 중인 예외가 있을 수 없다.
        c.sleeping = 'wfi'
    elif opA == 4:                                             # SEV
                                                               # SEV 명령
        c.event = 1
