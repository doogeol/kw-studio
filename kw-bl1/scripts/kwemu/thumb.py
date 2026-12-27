"""ARMv6-M instruction decoder and instruction semantics.

make_decoder() returns decode(pc).  decode() reads the instruction at pc and returns a closure that
executes exactly that instruction: operands and the address of the next instruction are bound at decode
time, so executing a cached instruction is one call.  The closures follow the pseudo-code of the ARMv6-M
Architecture Reference Manual (DDI 0419), chapters A2.2 (integer arithmetic, shifts) and A6.7.

Conventions
  R        the register list r0..r15.  R[15] is the address of the instruction being executed; an
           instruction that reads the PC uses the constant pc + 4 instead.
  F        the APSR flags [N, Z, C, V], each 0/1 (Z may be a bool).
  faults   a closure raises Fault before it changes any register, and it writes R[15] last, so a faulting
           instruction leaves the state of the core untouched (memory already written by PUSH/STM stays).
  cycles   closure.cyc is the Cortex-M0 cycle count; a taken conditional branch returns its extra
           cycles.  closure.size is the length in bytes, closure.text the disassembly.

UNDEFINED encodings (UDF, IT, CBZ, every 32-bit instruction that is not BL/MSR/MRS/DSB/DMB/ISB), BKPT without a
debugger and SVC with interrupts masked raise Fault, which the CPU turns into a HardFault.  UNPREDICTABLE encodings
raise SimError: code that depends on them is broken and should not pass a test by accident.  That includes a wrong
should-be bit, written (0) or (1) in the encoding diagrams (A5.1.1): it does not make the instruction a different one.
"""
from .bus import PAGE, Fault, SimError

M = 0xFFFFFFFF
REG = ('r0', 'r1', 'r2', 'r3', 'r4', 'r5', 'r6', 'r7', 'r8', 'r9', 'r10', 'r11', 'r12', 'sp', 'lr', 'pc')
COND = ('eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le')
SPECIAL = {0: 'apsr', 1: 'iapsr', 2: 'eapsr', 3: 'xpsr', 5: 'ipsr', 6: 'epsr', 7: 'iepsr',
           8: 'msp', 9: 'psp', 16: 'primask', 20: 'control'}


def make_decoder(cpu):
    """Return decode(pc) for one CPU (machine.Machine) and its bus."""
    R, F, bus = cpu.regs, cpu.flags, cpu.bus
    read8, read16, read32, write8, write16, write32 = (bus.read8, bus.read16, bus.read32,
                                                       bus.write8, bus.write16, bus.write32)
    rpages, wpages, fetch = bus.rpages, bus.wpages, bus.fetch
    refill = 2                                # cycles to refill the pipeline after a taken branch
                                              # 분기 후 파이프라인을 다시 채우는 사이클 수
    bx_write_pc = cpu.bx_write_pc

    # ---- shift (immediate), add, subtract, move, compare ----------------------------------------------
    # 시프트(즉시값), 덧셈, 뺄셈, 이동, 비교

    def lsl_imm(d, m, n, npc):                # n = 1..31; carry = last bit shifted out
                                              # n = 1..31이며 캐리는 시프트로 밀려난 마지막 비트다.
        def op():
            x = R[m] << n
            R[d] = r = x & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = x >> 32 & 1
            R[15] = npc
        return op

    def movs(d, m, npc):                      # LSLS #0: N and Z only
                                              # LSLS #0은 N과 Z만 바꾼다.
        def op():
            R[d] = r = R[m]
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def lsr_imm(d, m, n, npc):                # n = 1..32
                                              # n의 범위는 1..32다.
        def op():
            x = R[m]
            R[d] = r = x >> n
            F[0] = 0; F[1] = r == 0; F[2] = x >> (n - 1) & 1
            R[15] = npc
        return op

    def asr_imm(d, m, n, npc):                # n = 1..32
                                              # n의 범위는 1..32다.
        def op():
            x = R[m]
            x -= x >> 31 << 32                # the value as a signed number
                                              # 부호 있는 수로 해석한 값
            R[d] = r = x >> n & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = x >> (n - 1) & 1
            R[15] = npc
        return op

    # AddWithCarry(x, y, c): C = carry out of bit 31, V = both operands have the sign the result lacks.
    # AddWithCarry(x, y, c)에서 C는 비트 31의 자리올림이며 V는 두 피연산자의 부호가 같고 결과의 부호가 다르면 켜진다.
    def add_reg(d, n, m, npc):
        def op():
            x = R[n]; y = R[m]; s = x + y
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & (y ^ r)) >> 31
            R[15] = npc
        return op

    def add_imm(d, n, y, npc):
        def op():
            x = R[n]; s = x + y
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & (y ^ r)) >> 31
            R[15] = npc
        return op

    # x - y is AddWithCarry(x, NOT(y), 1): C = no borrow, V = operands differ in sign and so do x and r.
    # x - y는 AddWithCarry(x, NOT(y), 1)이다. 빌림이 없으면 C가 켜지고 피연산자의 부호가 다르면서 x와 r의 부호도 다르면 V가
    # 켜진다.
    def sub_reg(d, n, m, npc):
        def op():
            x = R[n]; y = R[m]; s = x + (y ^ M) + 1
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ y) & (x ^ r)) >> 31
            R[15] = npc
        return op

    def sub_imm(d, n, y, npc):
        def op():
            x = R[n]; s = x + (y ^ M) + 1
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ y) & (x ^ r)) >> 31
            R[15] = npc
        return op

    def cmp_reg(n, m, npc):
        def op():
            x = R[n]; y = R[m]; s = x + (y ^ M) + 1; r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ y) & (x ^ r)) >> 31
            R[15] = npc
        return op

    def cmp_imm(n, y, npc):
        def op():
            x = R[n]; s = x + (y ^ M) + 1; r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ y) & (x ^ r)) >> 31
            R[15] = npc
        return op

    def mov_imm(d, value, npc):               # value = 0..255: N is always 0
                                              # value가 0..255라 N은 항상 0이다.
        def op():
            R[d] = value
            F[0] = 0; F[1] = value == 0
            R[15] = npc
        return op

    # ---- data processing (010000): d is Rdn / Rn, m is Rm ---------------------------------------------
    # 데이터 처리(010000)에서 d는 Rdn / Rn, m은 Rm이다.

    def ands(d, m, npc):
        def op():
            R[d] = r = R[d] & R[m]
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def eors(d, m, npc):
        def op():
            R[d] = r = R[d] ^ R[m]
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def orrs(d, m, npc):
        def op():
            R[d] = r = R[d] | R[m]
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def bics(d, m, npc):
        def op():
            R[d] = r = R[d] & (R[m] ^ M)
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def mvns(d, m, npc):
        def op():
            R[d] = r = R[m] ^ M
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def tst(d, m, npc):
        def op():
            r = R[d] & R[m]
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def muls(d, m, npc):                      # C and V are not changed
                                              # C와 V는 바뀌지 않는다.
        def op():
            R[d] = r = R[d] * R[m] & M
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    # Shifts by register use Rm<7:0>.  A count of 0 changes neither the value nor the carry.
    # 레지스터로 시프트할 때는 Rm<7:0>을 쓴다. 횟수가 0이면 값과 자리올림이 모두 유지된다.
    def lsl_reg(d, m, npc):
        def op():
            n = R[m] & 0xFF; r = R[d]
            if n:                             # n = 32: result 0, C = bit 0; n > 32: result 0, C = 0
                                              # n = 32이면 결과는 0, C는 비트 0이다. n > 32이면 결과는 0, C도 0이다.
                x = r << n
                R[d] = r = x & M
                F[2] = x >> 32 & 1
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def lsr_reg(d, m, npc):
        def op():
            n = R[m] & 0xFF; r = R[d]
            if n:                             # n = 32: result 0, C = bit 31; n > 32: result 0, C = 0
                                              # n = 32이면 결과는 0, C는 비트 31이다. n > 32이면 결과는 0, C도 0이다.
                F[2] = r >> (n - 1) & 1
                R[d] = r = r >> n
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def asr_reg(d, m, npc):
        def op():
            n = R[m] & 0xFF; r = R[d]
            if n:                             # n >= 32: every bit, and C, is a copy of the sign bit
                                              # n >= 32이면 모든 비트와 C가 부호 비트의 복사본이다.
                x = r - (r >> 31 << 32)
                F[2] = x >> (n - 1) & 1
                R[d] = r = x >> n & M
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def ror_reg(d, m, npc):
        def op():
            n = R[m] & 0xFF; r = R[d]
            if n:                             # rotate by n mod 32; C = bit 31 of the result
                                              # n mod 32만큼 회전한다. C는 결과의 비트 31이다.
                n &= 31
                R[d] = r = (r >> n | r << 32 - n) & M
                F[2] = r >> 31
            F[0] = r >> 31; F[1] = r == 0
            R[15] = npc
        return op

    def adcs(d, m, npc):
        def op():
            x = R[d]; y = R[m]; s = x + y + F[2]
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & (y ^ r)) >> 31
            R[15] = npc
        return op

    def sbcs(d, m, npc):                      # AddWithCarry(x, NOT(y), C)
                                              # AddWithCarry(x, NOT(y), C) 연산
        def op():
            x = R[d]; y = R[m] ^ M; s = x + y + F[2]
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & (y ^ r)) >> 31
            R[15] = npc
        return op

    def rsbs(d, m, npc):                      # RSBS Rd, Rm, #0: AddWithCarry(NOT(Rm), 0, 1)
                                              # RSBS Rd, Rm, #0은 AddWithCarry(NOT(Rm), 0, 1)이다.
        def op():
            x = R[m] ^ M; s = x + 1
            R[d] = r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & r) >> 31
            R[15] = npc
        return op

    def cmn(d, m, npc):
        def op():
            x = R[d]; y = R[m]; s = x + y; r = s & M
            F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & (y ^ r)) >> 31
            R[15] = npc
        return op

    ALU = ((ands, 'ands'), (eors, 'eors'), (lsl_reg, 'lsls'), (lsr_reg, 'lsrs'), (asr_reg, 'asrs'),
           (adcs, 'adcs'), (sbcs, 'sbcs'), (ror_reg, 'rors'), (tst, 'tst'), (rsbs, 'rsbs'), (cmp_reg, 'cmp'),
           (cmn, 'cmn'), (orrs, 'orrs'), (muls, 'muls'), (bics, 'bics'), (mvns, 'mvns'))

    # ---- high registers, branch and exchange ----------------------------------------------------------
    # Writes to SP drop bits 1:0; writes to PC by ADD and MOV are plain branches (no interworking).
    # 상위 레지스터와 분기 및 교환. SP에 쓰면 비트 1:0을 버린다. ADD와 MOV로 PC에 쓰면 명령어 집합을 전환하지 않고 일반 분기를
    # 한다.

    def add_hi(d, m, pc4, npc):
        mask = 0xFFFFFFFC if d == 13 else M
        if d == 15:
            def op():
                R[15] = pc4 + R[m] & 0xFFFFFFFE
        elif m == 15:
            def op():
                R[d] = R[d] + pc4 & mask
                R[15] = npc
        else:
            def op():
                R[d] = R[d] + R[m] & mask
                R[15] = npc
        return op

    def mov_hi(d, m, pc4, npc):
        mask = 0xFFFFFFFE if d == 15 else 0xFFFFFFFC if d == 13 else M
        if m == 15:
            def op():
                R[15] = npc
                R[d] = pc4 & mask
        else:
            def op():
                R[15] = npc
                R[d] = R[m] & mask
        return op

    def bx(m):
        def op():
            target = R[m]
            if target & 1 and target < 0xF0000000:
                R[15] = target - 1
            else:                             # exception return, or a branch that clears the T bit
                                              # 예외에서 복귀하거나 T 비트를 지우는 분기
                bx_write_pc(target)
        return op

    def blx(m, npc):                          # BLXWritePC: never an exception return
                                              # BLXWritePC는 예외 복귀를 하지 않는다.
        def op():
            target = R[m]
            R[14] = npc | 1
            R[15] = target & 0xFFFFFFFE
            if not target & 1:
                cpu.thumb = 0
                cpu.attn = True
        return op

    # ---- load and store -------------------------------------------------------------------------------
    # 메모리 읽기와 쓰기

    def load_imm(read, t, n, imm, npc):
        def op():
            R[t] = read(R[n] + imm & M)
            R[15] = npc
        return op

    def load_reg(read, t, n, m, npc):
        def op():
            R[t] = read(R[n] + R[m] & M)
            R[15] = npc
        return op

    def load_signed(read, sign, t, n, m, npc):     # LDRSB / LDRSH
                                                   # LDRSB / LDRSH 명령
        def op():
            R[t] = (read(R[n] + R[m] & M) ^ sign) - sign & M
            R[15] = npc
        return op

    def load_literal(t, addr, npc):
        def op():
            R[t] = read32(addr)
            R[15] = npc
        return op

    def store_imm(write, t, n, imm, npc):
        def op():
            write(R[n] + imm & M, R[t])
            R[15] = npc
        return op

    def store_reg(write, t, n, m, npc):
        def op():
            write(R[n] + R[m] & M, R[t])
            R[15] = npc
        return op

    # PUSH, POP, STM and LDM.  Words that all lie in one page of plain memory go through its word view at once.
    # An access across a 0.5 GB boundary is UNPREDICTABLE (B3.1), as is one across the end of the address space
    # (A3.1); if one of its words faults, that comes first.
    # PUSH, POP, STM, LDM을 처리한다. 모든 워드가 일반 메모리 한 페이지 안에 있으면 해당 워드 뷰로 바로 접근한다. 0.5 GB
    # 경계(B3.1)나 주소 공간의 끝(A3.1)을 넘는 접근은 UNPREDICTABLE이다. 어느 워드에서든 폴트가 나면 먼저 처리한다.
    def load_words(addr, count):
        if not addr & 3 and (first := (addr & 255) >> 2) + count <= 64 and addr >> PAGE in rpages:
            return rpages[addr >> PAGE][2][first:first + count].tolist()
        values = [read32(addr + 4 * i & M) for i in range(count)]
        if (addr ^ addr + 4 * count - 4 & M) >> 29:
            crosses_boundary(addr)
        return values

    def store_words(addr, regs):
        if not addr & 3 and (at := (addr & 255) >> 2) + len(regs) <= 64 and addr >> PAGE in wpages:
            words = wpages[addr >> PAGE][2]
            for r in regs:
                words[at] = R[r]
                at += 1
            return
        for i, r in enumerate(regs):
            write32(addr + 4 * i & M, R[r])
        if (addr ^ addr + 4 * len(regs) - 4 & M) >> 29:
            crosses_boundary(addr)

    def crosses_boundary(addr):
        raise SimError(f"UNPREDICTABLE: multi-word access at {addr:#010x} across a 0.5 GB boundary")

    def push(regs, npc):
        size = 4 * len(regs)

        def op():
            sp = R[13] - size & M
            store_words(sp, regs)
            R[13] = sp
            if sp < cpu.sp_min:
                cpu.sp_min = sp
            R[15] = npc
        return op

    def pop(regs, npc):
        count = len(regs)

        def op():
            sp = R[13]
            for r, value in zip(regs, load_words(sp, count)):
                R[r] = value
            R[13] = sp + 4 * count & M
            R[15] = npc
        return op

    def pop_pc(regs):                         # the PC is loaded last: LoadWritePC, an interworking branch
                                              # PC는 마지막에 읽는다. LoadWritePC는 명령어 집합을 전환할 수 있는 분기다.
        count = len(regs) + 1

        def op():
            sp = R[13]
            *values, target = load_words(sp, count)
            for r, value in zip(regs, values):
                R[r] = value
            R[13] = sp + 4 * count & M
            if target & 1 and target < 0xF0000000:
                R[15] = target - 1
            else:                             # exception return, or a branch that clears the T bit
                                              # 예외에서 복귀하거나 T 비트를 지우는 분기
                bx_write_pc(target)
        return op

    def stm(n, regs, npc):                    # STMIA Rn!, {regs}; Rn in the list is stored as it was
                                              # STMIA Rn!, {regs}에서 목록에 Rn이 있으면 원래 값을 저장한다.
        size = 4 * len(regs)

        def op():
            base = R[n]
            store_words(base, regs)
            R[n] = base + size & M
            R[15] = npc
        return op

    def ldm(n, regs, npc):                    # LDMIA Rn(!), {regs}; no writeback when Rn is loaded
                                              # LDMIA Rn(!), {regs}에서 Rn을 읽어 채우면 갱신된 주소를 다시 쓰지 않는다.
        count, writeback = len(regs), n not in regs

        def op():
            base = R[n]
            for r, value in zip(regs, load_words(base, count)):
                R[r] = value
            if writeback:
                R[n] = base + 4 * count & M
            R[15] = npc
        return op

    # ---- data without flags ---------------------------------------------------------------------------
    # 플래그를 바꾸지 않는 데이터 처리

    def set_const(d, value, npc):             # ADR
                                              # ADR 명령
        def op():
            R[d] = value
            R[15] = npc
        return op

    def sub_sp(imm, npc):
        def op():
            R[13] = sp = R[13] - imm & M
            if sp < cpu.sp_min:
                cpu.sp_min = sp
            R[15] = npc
        return op

    def add_const(d, n, imm, npc):            # ADD Rd, SP, #imm / ADD SP, #imm
                                              # ADD Rd, SP, #imm / ADD SP, #imm 명령
        def op():
            R[d] = R[n] + imm & M
            R[15] = npc
        return op

    def extend(d, m, mask, sign, npc):        # SXTH, SXTB (sign bit given), UXTH, UXTB (sign = 0)
                                              # SXTH, SXTB는 주어진 부호 비트를 쓰고 UXTH, UXTB는 부호가 0이다.
        def op():
            R[d] = ((R[m] & mask) ^ sign) - sign & M
            R[15] = npc
        return op

    def rev(d, m, npc):
        def op():
            x = R[m]
            R[d] = (x & 0xFF) << 24 | (x & 0xFF00) << 8 | x >> 8 & 0xFF00 | x >> 24
            R[15] = npc
        return op

    def rev16(d, m, npc):
        def op():
            x = R[m]
            R[d] = (x & 0x00FF00FF) << 8 | x >> 8 & 0x00FF00FF
            R[15] = npc
        return op

    def revsh(d, m, npc):
        def op():
            x = R[m]
            R[d] = (((x & 0xFF) << 8 | x >> 8 & 0xFF) ^ 0x8000) - 0x8000 & M
            R[15] = npc
        return op

    # ---- branches -------------------------------------------------------------------------------------
    # 분기

    TESTS = (lambda: F[1], lambda: not F[1], lambda: F[2], lambda: not F[2],
             lambda: F[0], lambda: not F[0], lambda: F[3], lambda: not F[3],
             lambda: F[2] and not F[1], lambda: not F[2] or F[1],
             lambda: F[0] == F[3], lambda: F[0] != F[3],
             lambda: not F[1] and F[0] == F[3], lambda: F[1] or F[0] != F[3])

    def branch_if(test, target, npc):
        def op():
            if test():
                R[15] = target
                return refill
            R[15] = npc
        return op

    def branch(target):
        def op():
            R[15] = target
        return op

    def branch_link(target, npc):
        def op():
            R[14] = npc | 1
            R[15] = target
        return op

    # ---- system ---------------------------------------------------------------------------------------
    # 시스템

    def nop(npc):
        def op():
            R[15] = npc
        return op

    def cps(disable, npc):
        def op():
            cpu.primask = disable
            R[15] = npc
        return op

    def svc(imm):
        def op():
            if not cpu.primask:
                raise cpu.unmodelled(f"SVC #{imm} with interrupts enabled")
            raise Fault(f"SVC #{imm} with interrupts masked")
        return op

    def unmodelled(text):
        def op():
            raise cpu.unmodelled(text)
        return op

    def undefined(text):
        def op():
            raise Fault(text)
        return op

    def msr(sysm, n, npc):
        def op():
            cpu.write_special(sysm, R[n])
            R[15] = npc
        return op

    def mrs(d, sysm, npc):
        def op():
            R[d] = cpu.read_special(sysm)
            R[15] = npc
        return op

    # ---- decoder --------------------------------------------------------------------------------------
    # 디코더

    def finish(op, text, cycles=1, size=2):
        op.text, op.cyc, op.size = text, cycles, size
        return op

    def unpredictable(pc, code, why):
        raise SimError(f"UNPREDICTABLE instruction {code} at {pc:#010x}: {why}")

    def reglist(bits, extra=None):
        regs = tuple(i for i in range(8) if bits >> i & 1) + ((extra,) if extra else ())
        return regs, '{' + ', '.join(REG[r] for r in regs) + '}'

    def decode(pc):
        hw = fetch(pc)
        npc, pc4 = pc + 2, pc + 4
        top = hw >> 11
        d, n, m, r8 = hw & 7, hw >> 3 & 7, hw >> 6 & 7, hw >> 8 & 7
        imm5, imm8 = hw >> 6 & 31, hw & 0xFF
        X = REG

        if top < 3:                                               # LSLS / LSRS / ASRS Rd, Rm, #imm5
            # LSLS / LSRS / ASRS Rd, Rm, #imm5 명령
            if top == 0 and imm5 == 0:
                return finish(movs(d, n, npc), f"movs {X[d]}, {X[n]}")
            make, name = ((lsl_imm, 'lsls'), (lsr_imm, 'lsrs'), (asr_imm, 'asrs'))[top]
            count = imm5 or 32
            return finish(make(d, n, count, npc), f"{name} {X[d]}, {X[n]}, #{count}")
        if top == 3:                                              # ADDS / SUBS Rd, Rn, Rm or #imm3
            # ADDS / SUBS Rd, Rn, Rm 또는 #imm3
            make, name, operand = ((add_reg, 'adds', X[m]), (sub_reg, 'subs', X[m]),
                                   (add_imm, 'adds', f"#{m}"), (sub_imm, 'subs', f"#{m}"))[hw >> 9 & 3]
            return finish(make(d, n, m, npc), f"{name} {X[d]}, {X[n]}, {operand}")
        if top < 8:                                               # MOVS / CMP / ADDS / SUBS Rd, #imm8
            # MOVS / CMP / ADDS / SUBS Rd, #imm8 명령
            if top == 4:
                return finish(mov_imm(r8, imm8, npc), f"movs {X[r8]}, #{imm8}")
            if top == 5:
                return finish(cmp_imm(r8, imm8, npc), f"cmp {X[r8]}, #{imm8}")
            make, name = (add_imm, 'adds') if top == 6 else (sub_imm, 'subs')
            return finish(make(r8, r8, imm8, npc), f"{name} {X[r8]}, #{imm8}")
        if hw >> 10 == 0x10:                                      # data processing
            # 데이터 처리
            make, name = ALU[hw >> 6 & 15]
            return finish(make(d, n, npc), f"{name} {X[d]}, {X[n]}")
        if hw >> 10 == 0x11:                                      # high registers, BX, BLX
            # 상위 레지스터, BX, BLX
            kind, hm, hd = hw >> 8 & 3, hw >> 3 & 15, hw >> 4 & 8 | hw & 7
            if kind == 3:
                if hw & 7 or hm == 15:
                    unpredictable(pc, f"{hw:04x}", "BX/BLX with non-zero low bits or with PC")
                if hw & 0x80:
                    return finish(blx(hm, npc), f"blx {X[hm]}", 1 + refill)
                return finish(bx(hm), f"bx {X[hm]}", 1 + refill)
            if kind == 1:
                if hd < 8 and hm < 8 or hd == 15 or hm == 15:
                    unpredictable(pc, f"{hw:04x}", "CMP with two low registers or with PC")
                return finish(cmp_reg(hd, hm, npc), f"cmp {X[hd]}, {X[hm]}")
            if kind == 0 and hd == 15 and hm == 15:
                unpredictable(pc, f"{hw:04x}", "ADD PC, PC")
            make, name = (add_hi, 'add') if kind == 0 else (mov_hi, 'mov')
            return finish(make(hd, hm, pc4, npc), f"{name} {X[hd]}, {X[hm]}", 1 + refill if hd == 15 else 1)
        if top == 9:                                              # LDR Rt, [PC, #imm8 * 4]
            # LDR Rt, [PC, #imm8 * 4] 명령
            addr = (pc4 & ~3) + imm8 * 4 & M
            return finish(load_literal(r8, addr, npc), f"ldr {X[r8]}, [pc, #{imm8 * 4}] ; {addr:#010x}", 2)
        if hw >> 12 == 5:                                         # load / store with register offset
            # 레지스터 오프셋을 쓰는 읽기와 쓰기
            kind = hw >> 9 & 7
            name = ('str', 'strh', 'strb', 'ldrsb', 'ldr', 'ldrh', 'ldrb', 'ldrsh')[kind]
            text = f"{name} {X[d]}, [{X[n]}, {X[m]}]"
            if kind < 3:
                return finish(store_reg((write32, write16, write8)[kind], d, n, m, npc), text, 2)
            if kind == 3 or kind == 7:
                read, sign = (read8, 0x80) if kind == 3 else (read16, 0x8000)
                return finish(load_signed(read, sign, d, n, m, npc), text, 2)
            return finish(load_reg((read32, read16, read8)[kind - 4], d, n, m, npc), text, 2)
        if 12 <= top < 18:                                        # load / store with immediate offset
            # 즉시값 오프셋을 쓰는 읽기와 쓰기
            scale, read, write = ((4, read32, write32), (1, read8, write8), (2, read16, write16))[top - 12 >> 1]
            name = ('str', 'ldr', 'strb', 'ldrb', 'strh', 'ldrh')[top - 12]
            text = f"{name} {X[d]}, [{X[n]}, #{imm5 * scale}]"
            if top & 1:
                return finish(load_imm(read, d, n, imm5 * scale, npc), text, 2)
            return finish(store_imm(write, d, n, imm5 * scale, npc), text, 2)
        if top == 18:                                             # STR / LDR Rt, [SP, #imm8 * 4]
            # STR / LDR Rt, [SP, #imm8 * 4] 명령
            return finish(store_imm(write32, r8, 13, imm8 * 4, npc), f"str {X[r8]}, [sp, #{imm8 * 4}]", 2)
        if top == 19:
            return finish(load_imm(read32, r8, 13, imm8 * 4, npc), f"ldr {X[r8]}, [sp, #{imm8 * 4}]", 2)
        if top == 20:                                             # ADR Rd, label
            # ADR Rd, label 명령
            addr = (pc4 & ~3) + imm8 * 4 & M
            return finish(set_const(r8, addr, npc), f"adr {X[r8]}, {addr:#010x}")
        if top == 21:                                             # ADD Rd, SP, #imm8 * 4
            # ADD Rd, SP, #imm8 * 4 명령
            return finish(add_const(r8, 13, imm8 * 4, npc), f"add {X[r8]}, sp, #{imm8 * 4}")
        if top == 22 or top == 23:                                # miscellaneous
            # 기타
            kind = hw >> 8 & 15
            if kind == 0:                                         # ADD / SUB SP, #imm7 * 4
                # ADD / SUB SP, #imm7 * 4 명령
                imm = (hw & 0x7F) * 4
                if hw & 0x80:
                    return finish(sub_sp(imm, npc), f"sub sp, #{imm}")
                return finish(add_const(13, 13, imm, npc), f"add sp, #{imm}")
            if kind == 2:                                         # SXTH, SXTB, UXTH, UXTB
                # SXTH, SXTB, UXTH, UXTB 명령
                name, mask, sign = (('sxth', 0xFFFF, 0x8000), ('sxtb', 0xFF, 0x80),
                                    ('uxth', 0xFFFF, 0), ('uxtb', 0xFF, 0))[m]
                return finish(extend(d, n, mask, sign, npc), f"{name} {X[d]}, {X[n]}")
            if kind == 4 or kind == 5 or kind == 12 or kind == 13:   # PUSH / POP
                # PUSH / POP 명령
                if not hw & 0x1FF:
                    unpredictable(pc, f"{hw:04x}", "PUSH/POP of no register")
                if kind < 8:
                    regs, text = reglist(imm8, 14 if hw & 0x100 else None)
                    return finish(push(regs, npc), f"push {text}", 1 + len(regs))
                regs, text = reglist(imm8)
                if hw & 0x100:                                    # N + 4 cycles on the M0, N counts the PC
                    # M0에서는 N + 4사이클이며 N에 PC도 포함한다.
                    return finish(pop_pc(regs), f"pop {text[:-1]}{', ' if regs else ''}pc}}",
                                  3 + len(regs) + refill)
                return finish(pop(regs, npc), f"pop {text}", 1 + len(regs))
            if kind == 6:                                         # CPSIE i / CPSID i
                # CPSIE i / CPSID i 명령
                if hw & 0xFFEF == 0xB662:
                    disable = hw >> 4 & 1
                    return finish(cps(disable, npc), 'cpsid i' if disable else 'cpsie i')
                if hw & 0xFFE0 == 0xB660:
                    unpredictable(pc, f"{hw:04x}", "CPS with flags other than I")
            if kind == 10 and m != 2:                             # REV, REV16, REVSH
                # REV, REV16, REVSH 명령
                make, name = ((rev, 'rev'), (rev16, 'rev16'), None, (revsh, 'revsh'))[m]
                return finish(make(d, n, npc), f"{name} {X[d]}, {X[n]}")
            if kind == 14:
                return finish(undefined(f"BKPT #{imm8} without a debugger"), f"bkpt #{imm8}")
            if kind == 15 and not hw & 0xF:                       # hints; unallocated ones are NOPs
                # 힌트 명령이다. 할당되지 않은 것은 NOP로 처리한다.
                hint = hw >> 4 & 15
                if 2 <= hint <= 4:
                    name = ('wfe', 'wfi', 'sev')[hint - 2]
                    return finish(unmodelled(name), name)
                return finish(nop(npc), {0: 'nop', 1: 'yield'}.get(hint, f"hint #{hint}"))
            return finish(undefined(f"undefined instruction {hw:04x}"), f".inst {hw:#06x} ; undefined")
        if top == 24 or top == 25:                                # STMIA / LDMIA
            # STMIA / LDMIA 명령
            regs, text = reglist(imm8)
            if not regs:
                unpredictable(pc, f"{hw:04x}", "STM/LDM of no register")
            if top == 24:
                return finish(stm(r8, regs, npc), f"stmia {X[r8]}!, {text}", 1 + len(regs))
            return finish(ldm(r8, regs, npc), f"ldmia {X[r8]}{'' if r8 in regs else '!'}, {text}", 1 + len(regs))
        if top == 26 or top == 27:                                # B<cond>, UDF, SVC
            # B<cond>, UDF, SVC 명령
            cond = hw >> 8 & 15
            if cond == 14:
                return finish(undefined(f"UDF #{imm8}"), f"udf #{imm8}")
            if cond == 15:
                return finish(svc(imm8), f"svc #{imm8}")
            target = pc4 + ((imm8 ^ 0x80) - 0x80) * 2 & M
            return finish(branch_if(TESTS[cond], target, npc), f"b{COND[cond]} {target:#010x}")
        if top == 28:                                             # B
            # B 명령
            target = pc4 + (((hw & 0x7FF) ^ 0x400) - 0x400) * 2 & M
            return finish(branch(target), f"b {target:#010x}", 1 + refill)

        hw2 = fetch(pc4 - 2)                                      # 32-bit instructions
            # 32비트 명령어
        npc, code = pc4, f"{hw:04x} {hw2:04x}"
        if top == 30 and hw2 & 0xD000 == 0xD000:                  # BL: offset S:I1:I2:imm10:imm11:0
            # BL의 오프셋은 S:I1:I2:imm10:imm11:0이다.
            s = hw >> 10 & 1
            offset = (hw & 0x3FF) << 12 | (hw2 & 0x7FF) << 1
            offset |= (~(hw2 >> 13 ^ s) & 1) << 23 | (~(hw2 >> 11 ^ s) & 1) << 22
            target = pc4 + offset - (s << 24) & M
            return finish(branch_link(target, npc), f"bl {target:#010x}", 2 + refill, 4)
        if hw2 & 0xD000 == 0x8000:                                # 10(0)0...
            # 비트 패턴 10(0)0...
            sysm, kind = hw2 & 0xFF, hw2 >> 4 & 15
            if hw & 0xFFE0 == 0xF380:                             # MSR: 11110011100(0)nnnn 10(0)0(1000)ssssssss
                # MSR의 비트 패턴은 11110011100(0)nnnn 10(0)0(1000)ssssssss다.
                rn = hw & 15
                if sysm not in SPECIAL or rn in (13, 15) or hw & 0x10 or hw2 & 0x2F00 != 0x0800:
                    unpredictable(pc, code, "MSR to an unallocated register, from SP/PC, or with a wrong should-be bit")
                return finish(msr(sysm, rn, npc), f"msr {SPECIAL[sysm]}, {X[rn]}", 2 + refill, 4)
            if hw & 0xFFE0 == 0xF3E0:                             # MRS: 11110011111(01111) 10(0)0ddddssssssss
                # MRS의 비트 패턴은 11110011111(01111) 10(0)0ddddssssssss다.
                rd = hw2 >> 8 & 15
                if sysm not in SPECIAL or rd in (13, 15) or hw != 0xF3EF or hw2 & 0x2000:
                    unpredictable(pc, code, "MRS of an unallocated register, to SP/PC, or with a wrong should-be bit")
                return finish(mrs(rd, sysm, npc), f"mrs {X[rd]}, {SPECIAL[sysm]}", 2 + refill, 4)
            if hw & 0xFFF0 == 0xF3B0 and 4 <= kind <= 6:          # barriers: 111100111011(1111) 10(0)0(1111)kkkkoooo
                # 배리어의 비트 패턴은 111100111011(1111) 10(0)0(1111)kkkkoooo다.
                if hw != 0xF3BF or hw2 & 0x2F00 != 0x0F00:
                    unpredictable(pc, code, "DSB/DMB/ISB with a wrong should-be bit")
                return finish(nop(npc), ('dsb', 'dmb', 'isb')[kind - 4], 2 + refill, 4)
        return finish(undefined(f"undefined instruction {code}"), f".inst {code} ; undefined", 1, 4)

    return decode
