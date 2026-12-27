"""Directed tests of every ARMv6-M instruction class and of the flag corner cases.

Each case is a few assembly lines (assembled with arm-none-eabi-as), the state before, the state the
ARMv6-M ARM (DDI 0419) pseudo-code requires after, and a one-line reason.  State notation, all hex:
    r0=80000000         a register (r0-r12, sp, lr, msp, psp, primask, control)
    NzCv                APSR flags, upper case = set; flags not named are clear before / unchanged after
    [20000100]=1234     a memory word
    @label+4            the address of a label of the case
A case starts with poison values in r0-r12; every register, flag and special register that the 'after'
state does not name must be unchanged, so a case also proves that the instruction writes nothing else.
"""
import harness
from kwemu import EmuError

POISON = [0x5A5A0000 | i << 8 | i for i in range(13)]
STACK, LR = 0x20000800, 0xFFFFFFFF
CASES = []


def T(code, before='', after='', why=''):
    CASES.append((code, before, after, why))


# ---- ADDS: AddWithCarry(x, y, 0); C = carry out of bit 31, V = signed overflow --------------------------
# ---- ADDS는 AddWithCarry(x, y, 0)이다. C는 비트 31에서 나온 캐리, V는 부호 있는 오버플로다.
T("adds r0, r1, r2", "r1=0 r2=0", "r0=0 nZcv", "0+0: only Z")
T("adds r0, r1, r2", "r1=FFFFFFFF r2=1", "r0=0 nZCv", "wraps to 0: Z and carry; -1+1 is no signed overflow")
T("adds r0, r1, r2", "r1=7FFFFFFF r2=1", "r0=80000000 NzcV", "INT_MAX+1: signed overflow, negative, no carry")
T("adds r0, r1, r2", "r1=80000000 r2=80000000", "r0=0 nZCV", "INT_MIN+INT_MIN: carry and signed overflow")
T("adds r0, r1, r2", "r1=80000000 r2=7FFFFFFF", "r0=FFFFFFFF Nzcv", "INT_MIN+INT_MAX=-1: neither carry nor overflow")
T("adds r0, r1, r2", "r1=FFFFFFFF r2=FFFFFFFF", "r0=FFFFFFFE NzCv", "-1+-1=-2: carry, no signed overflow")
T("adds r0, r1, r2", "r1=1 r2=1 NZCV", "r0=2 nzcv", "all four flags are rewritten")
T("adds r0, r1, #7", "r1=FFFFFFF9", "r0=0 nZCv", "imm3 form: 0xFFFFFFF9+7 wraps to 0")
T("adds r0, r1, #0", "r1=80000000 C", "r0=80000000 Nzcv", "imm3 = 0: value kept, carry recomputed to 0")
T("adds r0, #255", "r0=7FFFFF01", "r0=80000000 NzcV", "imm8 form crossing INT_MAX")
T("adds r0, #1", "r0=FFFFFFFF", "r0=0 nZCv", "imm8 form wrapping to 0")

# ---- SUBS / CMP: AddWithCarry(x, NOT(y), 1); C = NOT borrow ----------------------------------------------
# ---- SUBS / CMP는 AddWithCarry(x, NOT(y), 1)이다. C는 빌림 비트를 반전한 값이다.
T("subs r0, r1, r2", "r1=5 r2=5", "r0=0 nZCv", "equal: Z, and C because there is no borrow")
T("subs r0, r1, r2", "r1=0 r2=1", "r0=FFFFFFFF Nzcv", "0-1 borrows: C clear")
T("subs r0, r1, r2", "r1=80000000 r2=1", "r0=7FFFFFFF nzCV", "INT_MIN-1: signed overflow, no borrow")
T("subs r0, r1, r2", "r1=7FFFFFFF r2=FFFFFFFF", "r0=80000000 NzcV", "INT_MAX-(-1): signed overflow, borrow")
T("subs r0, r1, r2", "r1=0 r2=80000000", "r0=80000000 NzcV", "0-INT_MIN is not representable: V, borrow")
T("subs r0, r1, r2", "r1=FFFFFFFF r2=FFFFFFFF", "r0=0 nZCv", "-1 - -1 = 0")
T("subs r0, r1, r2", "r1=3 r2=2 NZV", "r0=1 nzCv", "3-2=1: C set, the old flags are gone")
T("subs r0, r1, #1", "r1=0", "r0=FFFFFFFF Nzcv", "imm3 form with borrow")
T("subs r0, r1, #7", "r1=7", "r0=0 nZCv", "imm3 form, equal")
T("subs r0, #255", "r0=FF", "r0=0 nZCv", "imm8 form, equal")
T("subs r0, #1", "r0=80000000", "r0=7FFFFFFF nzCV", "imm8 form, INT_MIN-1")
T("cmp r0, #0", "r0=0", "nZCv", "0-0")
T("cmp r0, #1", "r0=0", "Nzcv", "0-1: negative with borrow")
T("cmp r0, #255", "r0=100", "nzCv", "0x100-0xFF=1")
T("cmp r0, #1", "r0=80000000", "nzCV", "INT_MIN-1 overflows")
T("cmp r0, r1", "r0=80000000 r1=1", "nzCV", "register form (T1), INT_MIN-1")
T("cmp r0, r1", "r0=7FFFFFFF r1=80000000", "NzcV", "INT_MAX-INT_MIN = 0xFFFFFFFF: overflow and borrow")
T("cmp r0, r1", "r0=1 r1=2", "Nzcv", "1-2=-1")
T("cmp r8, r1", "r8=12345678 r1=12345678", "nZCv", "high register form (T2), equal")
T("cmp r0, r9", "r0=1 r9=2", "Nzcv", "high register form, 1-2")
T("cmp r10, r11", "r10=2 r11=1", "nzCv", "both high, 2-1")

# ---- CMN: flags of x + y ------------------------------------------------------------------------------------
# ---- CMN은 x + y의 플래그를 설정한다.
T("cmn r0, r1", "r0=1 r1=FFFFFFFF", "nZCv", "1+(-1)=0 with carry")
T("cmn r0, r1", "r0=7FFFFFFF r1=1", "NzcV", "INT_MAX+1")
T("cmn r0, r1", "r0=80000000 r1=80000000", "nZCV", "INT_MIN+INT_MIN")
T("cmn r0, r1", "r0=0 r1=0 NCV", "nZcv", "0+0 clears N, C, V")

# ---- ADCS: AddWithCarry(x, y, C) ----------------------------------------------------------------------------
# ---- ADCS는 AddWithCarry(x, y, C)다.
T("adcs r0, r1", "r0=FFFFFFFF r1=0 C", "r0=0 nZCv", "-1+0+1 wraps to 0")
T("adcs r0, r1", "r0=7FFFFFFF r1=0 C", "r0=80000000 NzcV", "INT_MAX+0+1 overflows through the carry in")
T("adcs r0, r1", "r0=FFFFFFFF r1=FFFFFFFF C", "r0=FFFFFFFF NzCv", "-1+-1+1=-1 with carry out")
T("adcs r0, r1", "r0=1 r1=2", "r0=3 nzcv", "carry in clear: plain add")
T("adcs r0, r1", "r0=80000000 r1=7FFFFFFF C", "r0=0 nZCv", "INT_MIN+INT_MAX+1=0: carry out, no overflow")
T("adcs r0, r1", "r0=7FFFFFFF r1=7FFFFFFF C", "r0=FFFFFFFF NzcV", "two positives give a negative")

# ---- SBCS: AddWithCarry(x, NOT(y), C), i.e. x - y - NOT(C) --------------------------------------------------
# ---- SBCS는 AddWithCarry(x, NOT(y), C), 즉 x - y - NOT(C)다.
T("sbcs r0, r1", "r0=5 r1=3 C", "r0=2 nzCv", "C set: plain 5-3")
T("sbcs r0, r1", "r0=5 r1=3", "r0=1 nzCv", "C clear: one more is subtracted")
T("sbcs r0, r1", "r0=0 r1=0", "r0=FFFFFFFF Nzcv", "0-0-1 borrows")
T("sbcs r0, r1", "r0=0 r1=0 C", "r0=0 nZCv", "0-0-0")
T("sbcs r0, r1", "r0=80000000 r1=0", "r0=7FFFFFFF nzCV", "INT_MIN-0-1 overflows")
T("sbcs r0, r1", "r0=7FFFFFFF r1=FFFFFFFF C", "r0=80000000 NzcV", "INT_MAX-(-1) overflows, borrow")
T("sbcs r0, r1", "r0=7FFFFFFF r1=FFFFFFFF", "r0=7FFFFFFF nzcv", "INT_MAX-(-1)-1 fits; still an unsigned borrow")

# ---- RSBS Rd, Rn, #0: AddWithCarry(NOT(x), 0, 1) ------------------------------------------------------------
# ---- RSBS Rd, Rn, #0은 AddWithCarry(NOT(x), 0, 1)이다.
T("rsbs r0, r1, #0", "r1=0", "r0=0 nZCv", "0-0: NOT(0)+1 carries out")
T("rsbs r0, r1, #0", "r1=1", "r0=FFFFFFFF Nzcv", "0-1")
T("rsbs r0, r1, #0", "r1=80000000", "r0=80000000 NzcV", "-INT_MIN is not representable")
T("rsbs r0, r1, #0", "r1=FFFFFFFF", "r0=1 nzcv", "0-(-1)=1 with borrow")
T("rsbs r0, r1, #0", "r1=7FFFFFFF", "r0=80000001 Nzcv", "0-INT_MAX")

# ---- logical operations: N and Z from the result, C and V unchanged ---------------------------------------
# ---- 논리 연산은 결과로 N과 Z를 정하고 C와 V는 유지한다.
T("ands r0, r1", "r0=F0F0F0F0 r1=FF00FF00 CV", "r0=F000F000 NzCV", "AND; C and V survive")
T("ands r0, r1", "r0=F0F0F0F0 r1=0F0F0F0F", "r0=0 nZcv", "disjoint bits")
T("eors r0, r1", "r0=FFFFFFFF r1=FFFFFFFF C", "r0=0 nZCv", "x^x=0")
T("eors r0, r1", "r0=80000000 r1=1", "r0=80000001 Nzcv", "EOR")
T("orrs r0, r1", "r0=80000000 r1=1 V", "r0=80000001 NzcV", "ORR; V survives")
T("orrs r0, r1", "r0=0 r1=0", "r0=0 nZcv", "0|0")
T("bics r0, r1", "r0=FFFFFFFF r1=7FFFFFFF", "r0=80000000 Nzcv", "x AND NOT(y)")
T("bics r0, r1", "r0=1234 r1=FFFFFFFF C", "r0=0 nZCv", "clearing every bit")
T("mvns r0, r1", "r1=0", "r0=FFFFFFFF Nzcv", "NOT(0)")
T("mvns r0, r1", "r1=FFFFFFFF CV", "r0=0 nZCV", "NOT(-1)")
T("tst r0, r1", "r0=80000000 r1=80000000 C", "NzCv", "flags of the AND, no register written")
T("tst r0, r1", "r0=1 r1=2", "nZcv", "no common bit")

# ---- moves ------------------------------------------------------------------------------------------------
# ---- 값 이동
T("movs r0, #0", "NCV", "r0=0 nZCV", "MOVS imm8: N and Z only")
T("movs r0, #255", "Z", "r0=FF nzcv", "largest imm8")
T("movs r0, r1", "r1=80000000 CV", "r0=80000000 NzCV", "MOVS Rd, Rm is LSLS #0: N and Z only")
T("movs r0, r1", "r1=0 N", "r0=0 nZcv", "zero")
T("mov r0, r1", "r1=0 NCV", "r0=0", "MOV (T1) changes no flag")
T("mov r8, r0", "r0=CAFEF00D", "r8=CAFEF00D", "low to high")
T("mov r0, r12", "r12=DEADBEEF", "r0=DEADBEEF", "high to low")
T("mov r0, sp", "", "r0=20000800", "reading SP")
T("mov sp, r0", "r0=20000407", "sp=20000404", "bits 1:0 of SP are always zero")
T("mov lr, r0", "r0=12345679", "lr=12345679", "LR is an ordinary register here")
T("Lmovpc: mov r0, pc", "", "r0=@Lmovpc+4", "the PC reads as the instruction address + 4")
T("mov pc, r0\n mov r1, r8\nLmovt: mov r2, r9", "r0=@Lmovt", "r2=5A5A0909",
  "MOV PC is a plain branch: an even target does not leave Thumb state")

# ---- ADD with high registers, SP and PC: no flags --------------------------------------------------------
# ---- 상위 레지스터, SP, PC를 쓰는 ADD는 플래그를 바꾸지 않는다.
T("add r0, r8", "r0=FFFFFFFF r8=2 Z", "r0=1", "wraps, and no flag changes")
T("add r8, r0", "r8=10 r0=20", "r8=30", "high destination")
T("add r0, r1", "r0=1 r1=2", "r0=3", "low registers in encoding T2")
T("add r0, sp", "r0=4", "r0=20000804", "SP as operand")
T("add sp, r0", "r0=13", "sp=20000810", "0x20000800+0x13, bits 1:0 dropped")
T("add sp, #16", "", "sp=20000810", "ADD SP, #imm7*4")
T("add sp, #508", "", "sp=200009FC", "largest imm7*4")
T("sub sp, #16", "", "sp=200007F0", "SUB SP, #imm7*4")
T("sub sp, #508", "", "sp=20000604", "largest imm7*4")
T("add r0, sp, #0", "", "r0=20000800", "ADD Rd, SP, #imm8*4")
T("add r0, sp, #1020", "", "r0=20000BFC", "largest imm8*4")
T("Laddpc: add r0, pc", "r0=10", "r0=@Laddpc+14", "PC operand is the instruction address + 4")
T("Ladd2pc: add pc, r0\n mov r1, r8\n mov r1, r8\n mov r2, r9", "r0=2", "r2=5A5A0909",
  "computed branch to instruction address + 4 + 2")
T("add pc, r0\n mov r1, r8\n mov r1, r8\n mov r2, r9", "r0=3", "r2=5A5A0909",
  "bit 0 of the sum is dropped; no interworking")
T(".balign 4\nLadr: adr r0, Ladrt\n nop\n nop\n nop\nLadrt:", "", "r0=@Ladr+8", "ADR: Align(PC,4)+imm8*4")
T(".balign 4\n nop\nLadr2: adr r0, Ladr2t\n nop\n nop\nLadr2t:", "", "r0=@Ladr2+6",
  "ADR from an address that is 2 mod 4: the PC is aligned down first")

# ---- shifts by immediate ------------------------------------------------------------------------------------
# ---- 즉시값에 따른 시프트
T("lsls r0, r1, #1", "r1=80000001", "r0=2 nzCv", "bit 31 goes to C")
T("lsls r0, r1, #31", "r1=80000001 C", "r0=80000000 Nzcv", "C = bit 1 = 0")
T("lsls r0, r1, #4", "r1=0FFFFFFF", "r0=FFFFFFF0 Nzcv", "last bit out is bit 28 = 0")
T("lsrs r0, r1, #1", "r1=80000001", "r0=40000000 nzCv", "bit 0 goes to C")
T("lsrs r0, r1, #31", "r1=80000001 C", "r0=1 nzcv", "C = bit 30 = 0")
T("lsrs r0, r1, #32", "r1=80000001", "r0=0 nZCv", "imm5 = 0 means 32: result 0, C = bit 31")
T("lsrs r0, r1, #32", "r1=7FFFFFFF C", "r0=0 nZcv", "C = bit 31 = 0")
T("asrs r0, r1, #1", "r1=80000001", "r0=C0000000 NzCv", "sign kept, bit 0 to C")
T("asrs r0, r1, #31", "r1=80000001 C", "r0=FFFFFFFF Nzcv", "C = bit 30 = 0")
T("asrs r0, r1, #32", "r1=80000001", "r0=FFFFFFFF NzCv", "imm5 = 0 means 32: all sign bits, C = bit 31")
T("asrs r0, r1, #32", "r1=7FFFFFFF C", "r0=0 nZcv", "positive value: 0, C = 0")

# ---- shifts by register: the count is Rm<7:0> -----------------------------------------------------------
# ---- 레지스터에 따른 시프트의 이동량은 Rm<7:0>이다.
T("lsls r0, r1", "r0=80000001 r1=0 C", "r0=80000001 NzCv", "count 0: value and carry unchanged, N Z from the value")
T("lsls r0, r1", "r0=80000001 r1=0", "r0=80000001 Nzcv", "count 0 with C clear: stays clear")
T("lsls r0, r1", "r0=80000001 r1=1", "r0=2 nzCv", "count 1")
T("lsls r0, r1", "r0=80000001 r1=1F C", "r0=80000000 Nzcv", "count 31: C = bit 1 = 0")
T("lsls r0, r1", "r0=80000001 r1=20", "r0=0 nZCv", "count 32: result 0, C = bit 0")
T("lsls r0, r1", "r0=80000001 r1=21 C", "r0=0 nZcv", "count 33: result 0, C = 0")
T("lsls r0, r1", "r0=FFFFFFFF r1=FF C", "r0=0 nZcv", "count 255")
T("lsls r0, r1", "r0=80000001 r1=100 C", "r0=80000001 NzCv", "count 0x100: only bits 7:0 count, so 0")
T("lsrs r0, r1", "r0=80000001 r1=0 C", "r0=80000001 NzCv", "count 0")
T("lsrs r0, r1", "r0=80000001 r1=1", "r0=40000000 nzCv", "count 1")
T("lsrs r0, r1", "r0=80000001 r1=1F C", "r0=1 nzcv", "count 31: C = bit 30 = 0")
T("lsrs r0, r1", "r0=80000001 r1=20", "r0=0 nZCv", "count 32: result 0, C = bit 31")
T("lsrs r0, r1", "r0=80000001 r1=21 C", "r0=0 nZcv", "count 33")
T("lsrs r0, r1", "r0=FFFFFFFF r1=FF C", "r0=0 nZcv", "count 255")
T("asrs r0, r1", "r0=80000001 r1=0", "r0=80000001 Nzcv", "count 0")
T("asrs r0, r1", "r0=80000001 r1=1", "r0=C0000000 NzCv", "count 1")
T("asrs r0, r1", "r0=80000001 r1=1F C", "r0=FFFFFFFF Nzcv", "count 31: C = bit 30 = 0")
T("asrs r0, r1", "r0=80000001 r1=20", "r0=FFFFFFFF NzCv", "count 32: all sign bits, C = bit 31")
T("asrs r0, r1", "r0=80000001 r1=21", "r0=FFFFFFFF NzCv", "count 33: as 32")
T("asrs r0, r1", "r0=80000001 r1=FF", "r0=FFFFFFFF NzCv", "count 255: as 32")
T("asrs r0, r1", "r0=40000001 r1=20 C", "r0=0 nZcv", "count 32 of a positive value")
T("asrs r0, r1", "r0=40000001 r1=1F", "r0=0 nZCv", "count 31 of a positive value: C = bit 30 = 1")
T("rors r0, r1", "r0=80000001 r1=0", "r0=80000001 Nzcv", "count 0: nothing changes, C stays clear")
T("rors r0, r1", "r0=80000001 r1=0 C", "r0=80000001 NzCv", "count 0: C stays set")
T("rors r0, r1", "r0=80000001 r1=1", "r0=C0000000 NzCv", "count 1: C = bit 31 of the result")
T("rors r0, r1", "r0=80000001 r1=1F C", "r0=3 nzcv", "count 31 = rotate left by 1")
T("rors r0, r1", "r0=80000001 r1=20", "r0=80000001 NzCv", "count 32: value unchanged, C = bit 31")
T("rors r0, r1", "r0=1 r1=20 C", "r0=1 nzcv", "count 32: C = bit 31 = 0")
T("rors r0, r1", "r0=80000001 r1=21", "r0=C0000000 NzCv", "count 33 = rotate by 1")
T("rors r0, r1", "r0=80000001 r1=FF C", "r0=3 nzcv", "count 255 = rotate by 31")
T("rors r0, r1", "r0=12345678 r1=4", "r0=81234567 NzCv", "count 4")

# ---- MULS: low 32 bits; N and Z; C and V unchanged --------------------------------------------------------
# ---- MULS는 하위 32비트를 쓰고 N과 Z를 설정하며 C와 V는 유지한다.
T("muls r0, r1, r0", "r0=10000 r1=10000 CV", "r0=0 nZCV", "2^16 * 2^16 = 2^32: low word 0")
T("muls r0, r1, r0", "r0=FFFFFFFF r1=FFFFFFFF", "r0=1 nzcv", "(2^32-1)^2 = ...00000001")
T("muls r0, r1, r0", "r0=7FFFFFFF r1=2 C", "r0=FFFFFFFE NzCv", "negative low word")
T("muls r0, r1, r0", "r0=3 r1=5 NZ", "r0=F nzcv", "3*5")
T("muls r0, r1, r0", "r0=12345678 r1=9ABCDEF0", "r0=242D2080 nzcv", "product 0x0B00EA4E242D2080")
T("muls r0, r0, r0", "r0=FFFF", "r0=FFFE0001 Nzcv", "all three operands the same register")

# ---- sign and zero extension, byte reversal: no flags ---------------------------------------------------
# ---- 부호 확장, 0 확장, 바이트 순서 뒤집기는 플래그를 바꾸지 않는다.
T("sxtb r0, r1", "r1=12345680 Z", "r0=FFFFFF80", "bit 7 set")
T("sxtb r0, r1", "r1=1234567F", "r0=7F", "bit 7 clear")
T("sxth r0, r1", "r1=12348000", "r0=FFFF8000", "bit 15 set")
T("sxth r0, r1", "r1=12347FFF", "r0=7FFF", "bit 15 clear")
T("uxtb r0, r1", "r1=123456FF", "r0=FF", "low byte")
T("uxth r0, r1", "r1=1234FFFF", "r0=FFFF", "low halfword")
T("rev r0, r1", "r1=12345678 C", "r0=78563412", "byte order reversed")
T("rev16 r0, r1", "r1=12345678", "r0=34127856", "bytes swapped in each halfword")
T("revsh r0, r1", "r1=12345680", "r0=FFFF8056", "low halfword swapped to 0x8056, then sign-extended")
T("revsh r0, r1", "r1=FFFF017F", "r0=7F01", "0x017F swapped to 0x7F01: positive")

# ---- loads ----------------------------------------------------------------------------------------------
# ---- 메모리 읽기
T("ldr r0, [r1, #4]", "r1=20000100 [20000104]=11223344", "r0=11223344", "word, immediate offset")
T("ldr r0, [r1, #124]", "r1=20000100 [2000017C]=CAFEBABE", "r0=CAFEBABE", "largest imm5*4")
T("ldr r0, [r1, r2]", "r1=20000100 r2=8 [20000108]=89ABCDEF", "r0=89ABCDEF", "register offset")
T("ldr r0, [r1, r2]", "r1=20000110 r2=FFFFFFF8 [20000108]=89ABCDEF", "r0=89ABCDEF", "the address wraps mod 2^32")
T("ldrh r0, [r1, #2]", "r1=20000100 [20000100]=AABBCCDD", "r0=AABB", "little endian: upper half at +2")
T("ldrh r0, [r1, #62]", "r1=20000100 [2000013C]=87654321", "r0=8765", "largest imm5*2, zero-extended")
T("ldrh r0, [r1, r2]", "r1=20000100 r2=0 [20000100]=AABBCCDD", "r0=CCDD", "register offset")
T("ldrb r0, [r1, #3]", "r1=20000100 [20000100]=AABBCCDD", "r0=AA", "most significant byte at +3")
T("ldrb r0, [r1, #31]", "r1=20000100 [2000011C]=7E000000", "r0=7E", "largest imm5")
T("ldrb r0, [r1, r2]", "r1=20000100 r2=1 [20000100]=AABBCCDD", "r0=CC", "register offset")
T("ldrsb r0, [r1, r2]", "r1=20000100 r2=0 [20000100]=80", "r0=FFFFFF80", "sign-extended byte")
T("ldrsb r0, [r1, r2]", "r1=20000100 r2=0 [20000100]=7F", "r0=7F", "positive byte")
T("ldrsh r0, [r1, r2]", "r1=20000100 r2=2 [20000100]=8000FFFF", "r0=FFFF8000", "sign-extended halfword")
T("ldrsh r0, [r1, r2]", "r1=20000100 r2=0 [20000100]=80007FFF", "r0=7FFF", "positive halfword")
T("ldr r0, [sp, #8]", "[20000808]=0BADF00D", "r0=0BADF00D", "SP-relative")
T("ldr r0, [sp, #1020]", "[20000BFC]=600DCAFE", "r0=600DCAFE", "largest imm8*4")
T("ldr r0, =0x87654321", "", "r0=87654321", "LDR literal")
T(".balign 4\n ldr r0, Llit1\n b 1f\n .balign 4\nLlit1: .word 0x0A0B0C0D\n1:", "", "r0=0A0B0C0D",
  "literal from an instruction at 0 mod 4")
T(".balign 4\n nop\n ldr r0, Llit2\n b 1f\n .balign 4\nLlit2: .word 0x1A1B1C1D\n1:", "", "r0=1A1B1C1D",
  "literal from an instruction at 2 mod 4: the base is Align(PC,4)")

# ---- stores ---------------------------------------------------------------------------------------------
# ---- 메모리 저장
T("str r0, [r1, #4]", "r0=A1B2C3D4 r1=20000200", "[20000204]=A1B2C3D4", "word, immediate offset")
T("str r0, [r1, r2]", "r0=A1B2C3D4 r1=20000200 r2=C", "[2000020C]=A1B2C3D4", "register offset")
T("strh r0, [r1, #2]", "r0=A1B2C3D4 r1=20000210 [20000210]=FFFFFFFF", "[20000210]=C3D4FFFF", "two bytes only")
T("strh r0, [r1, r2]", "r0=A1B2C3D4 r1=20000214 r2=0 [20000214]=FFFFFFFF", "[20000214]=FFFFC3D4", "low half")
T("strb r0, [r1, #1]", "r0=A1B2C3D4 r1=20000218 [20000218]=FFFFFFFF", "[20000218]=FFFFD4FF", "one byte only")
T("strb r0, [r1, r2]", "r0=A1B2C3D4 r1=2000021C r2=3 [2000021C]=0", "[2000021C]=D4000000", "byte at +3")
T("str r0, [sp, #4]", "r0=5EED5EED", "[20000804]=5EED5EED", "SP-relative")

# ---- PUSH / POP -----------------------------------------------------------------------------------------
# ---- PUSH / POP 명령
T("push {r0, r1, r4, lr}", "r0=11111111 r1=22222222 r4=44444444 lr=ABCD",
  "sp=200007F0 [200007F0]=11111111 [200007F4]=22222222 [200007F8]=44444444 [200007FC]=ABCD",
  "lowest register at the lowest address, SP down by 16")
T("push {r7}", "r7=77777777", "sp=200007FC [200007FC]=77777777", "one register")
T("push {lr}", "lr=12345679", "sp=200007FC [200007FC]=12345679", "LR alone")
T("push {r0-r7, lr}", "r0=A0 r7=A7 lr=A8", "sp=200007DC [200007DC]=A0 [200007F8]=A7 [200007FC]=A8",
  "nine registers: SP down by 36")
T("pop {r0, r1, r4}", "sp=20000300 [20000300]=A [20000304]=B [20000308]=C", "r0=A r1=B r4=C sp=2000030C",
  "loaded in ascending order, SP up by 12")
T("pop {r4-r7}", "sp=2003FFF0 [2003FFF0]=4 [2003FFF4]=5 [2003FFF8]=6 [2003FFFC]=7", "r4=4 r5=5 r6=6 r7=7 sp=20040000",
  "up to the end of RAM: nothing beyond the list is read")
T("pop {r2, pc}\n mov r1, r8\nLpop1: mov r3, r9", "sp=20000300 [20000300]=55 [20000304]=@Lpop1+1",
  "r2=55 r3=5A5A0909 sp=20000308", "POP to PC branches; bit 0 selects Thumb state")
T("pop {pc}\n mov r1, r8\nLpop2: mov r3, r9", "sp=20000310 [20000310]=@Lpop2+1", "r3=5A5A0909 sp=20000314",
  "PC alone")
T("push {r4, r5, lr}\n movs r4, #1\n movs r5, #2\n pop {r4, r5, pc}\nLpp: mov r1, r8\n",
  "r4=44 r5=55 lr=@Lpp+1", "r1=5A5A0808 nzcv [200007F4]=44 [200007F8]=55 [200007FC]=@Lpp+1",
  "prologue and epilogue restore r4, r5 and return through the saved LR")

# ---- STMIA / LDMIA --------------------------------------------------------------------------------------
# ---- STMIA / LDMIA 명령
T("stmia r0!, {r1, r2, r3}", "r0=20000400 r1=1 r2=2 r3=3", "r0=2000040C [20000400]=1 [20000404]=2 [20000408]=3",
  "ascending addresses, base updated")
T("stmia r0!, {r0, r1}", "r0=20000410 r1=7", "r0=20000418 [20000410]=20000410 [20000414]=7",
  "base lowest in the list: its original value is stored")
T("stmia r7!, {r0-r6}", "r7=20000440 r0=E0 r6=E6", "r7=2000045C [20000440]=E0 [20000458]=E6", "seven registers")
T("ldmia r0!, {r1, r2}", "r0=20000420 [20000420]=AA [20000424]=BB", "r0=20000428 r1=AA r2=BB", "with writeback")
T("ldmia r0!, {r4-r7}", "r0=2003FFF0 [2003FFF0]=4 [2003FFF4]=5 [2003FFF8]=6 [2003FFFC]=7", "r0=20040000 r4=4 r5=5 r6=6 r7=7",
  "up to the end of RAM")
T("ldmia r0, {r0, r1}", "r0=20000430 [20000430]=C0 [20000434]=C1", "r0=C0 r1=C1",
  "base in the list: no writeback, the loaded value stays")
T("ldmia r1, {r0, r1, r2}", "r1=20000460 [20000460]=D0 [20000464]=D1 [20000468]=D2", "r0=D0 r1=D1 r2=D2",
  "base in the middle of the list")
T("ldmia r7!, {r0-r6}", "r7=20000480 [20000480]=F0 [20000484]=F1 [20000488]=F2 [2000048C]=F3 [20000490]=F4 "
  "[20000494]=F5 [20000498]=F6", "r0=F0 r1=F1 r2=F2 r3=F3 r4=F4 r5=F5 r6=F6 r7=2000049C", "seven registers")

# ---- branches -------------------------------------------------------------------------------------------
# ---- 분기
T("b 1f\n mov r1, r8\n1: mov r2, r9", "", "r2=5A5A0909", "B forward")
T("b 2f\n1: mov r2, r9\n b 3f\n2: b 1b\n3:", "", "r2=5A5A0909", "B backward")
T("b 1f\n .space 2048\n1: mov r2, r9", "", "r2=5A5A0909", "B forward by the largest offset (PC+4+2046)")
T("b 2f\n1: mov r2, r9\n b 3f\n .space 2040\n2: b 1b\n3:", "", "r2=5A5A0909", "B backward by the largest offset (PC+4-2048)")
T("beq 1f\n mov r1, r8\n b 2f\n .space 252\n1: mov r2, r9\n2:", "Z", "r2=5A5A0909",
  "conditional branch forward by the largest offset (PC+4+254)")
T("b 2f\n1: mov r2, r9\n b 3f\n .space 248\n2: beq 1b\n mov r1, r8\n3:", "Z", "r2=5A5A0909",
  "conditional branch backward by the largest offset (PC+4-256)")
T("bx r0\n mov r1, r8\nLbx1: mov r2, r9", "r0=@Lbx1+1", "r2=5A5A0909", "BX to a Thumb address")
T("bx r12\n mov r1, r8\nLbx2: mov r2, r9", "r12=@Lbx2+1", "r2=5A5A0909", "BX with a high register")
T("bx lr\n mov r1, r8\nLbx3: mov r2, r9", "lr=@Lbx3+1", "r2=5A5A0909", "BX LR")
T("Lblx: blx r0\n mov r1, r8\nLblxt: mov r2, r9", "r0=@Lblxt+1", "r2=5A5A0909 lr=@Lblx+3",
  "BLX: LR = address of the next instruction with bit 0 set")
T("Lbl1: bl Lbl1t\n mov r1, r9\n b Lbl1e\nLbl1t: mov r2, lr\n bx lr\nLbl1e:", "", "r1=5A5A0909 r2=@Lbl1+5 lr=@Lbl1+5",
  "BL forward: LR = BL address + 4, bit 0 set; the callee returns with BX LR")
T("b Lbl2\nLbl2t: mov r2, lr\n bx lr\nLbl2: bl Lbl2t\n mov r1, r9", "", "r1=5A5A0909 r2=@Lbl2+5 lr=@Lbl2+5",
  "BL backward")

# ---- special registers ----------------------------------------------------------------------------------
# ---- 특수 레지스터
T("msr APSR_nzcvq, r0", "r0=F0000000", "NZCV", "MSR APSR writes bits 31:28")
T("msr APSR_nzcvq, r0", "r0=5FFFFFFF NZCV", "nZcV", "the other bits of the source are ignored")
T("msr APSR_nzcvq, r0", "r0=0FFFFFFF NZCV", "nzcv", "all four cleared")
T("msr ipsr, r0\n msr epsr, r0\n msr iepsr, r0", "r0=FFFFFFFF Z", "", "IPSR and EPSR cannot be written")
T("msr xpsr, r0", "r0=9FFFFFFF", "NzcV", "of the XPSR only the flags can be written")
T("mrs r0, apsr", "NzCv", "r0=A0000000", "MRS APSR")
T("mrs r0, xpsr", "nZcV", "r0=50000000", "thread mode: IPSR is 0, and the EPSR T bit reads as 0")
T("mrs r0, ipsr", "NZCV", "r0=0", "IPSR alone")
T("mrs r0, epsr", "NZCV", "r0=0", "EPSR reads as 0")
T("mrs r0, iepsr", "NZCV", "r0=0", "IPSR and EPSR")
T("mrs r0, iapsr", "NZCV", "r0=F0000000", "IPSR and APSR")
T("mrs r0, eapsr", "NZ", "r0=C0000000", "EPSR and APSR")
T("msr msp, r0\n mrs r1, msp", "r0=20000FF7", "r1=20000FF4 sp=20000FF4", "MSP is the SP here; bits 1:0 are zero")
T("msr psp, r0\n mrs r1, psp", "r0=20000F03", "r1=20000F00 psp=20000F00", "PSP; the active SP is not touched")
T("msr psp, r0\n mov r1, sp", "r0=20000F03 control=2 psp=20000E00", "r1=20000F00 sp=20000F00 msp=20000800",
  "MSR PSP while the process stack is in use changes SP")
T("msr msp, r0\n mrs r1, msp", "r0=20000F03 control=2 psp=20000E00", "r1=20000F00 msp=20000F00 psp=20000E00",
  "MSR MSP while the process stack is in use leaves SP alone")
T("msr primask, r0\n mrs r1, primask", "r0=1", "r1=1 primask=1", "PRIMASK set")
T("msr primask, r0\n mrs r1, primask", "r0=FFFFFFFE primask=1", "r1=0 primask=0", "only bit 0 counts")
T("cpsid i\n mrs r1, primask", "", "r1=1 primask=1", "CPSID i sets PRIMASK")
T("cpsie i\n mrs r1, primask", "primask=1", "r1=0 primask=0", "CPSIE i clears PRIMASK")
T("msr control, r0\n isb\n mrs r1, control\n mov r2, sp", "r0=2 psp=20000E00",
  "r1=2 r2=20000E00 control=2 sp=20000E00 msp=20000800 psp=20000E00",
  "CONTROL.SPSEL = 1 in thread mode: SP is now the process stack")
T("msr control, r0\n mrs r1, control", "r0=1", "r1=0 control=0",
  "plain Cortex-M0: nPRIV is not implemented (RAZ/WI)")
T("msr control, r0\n mrs r1, control", "r0=FFFFFFFC control=2 psp=20000E00 msp=20000700",
  "r1=0 control=0 sp=20000700 psp=20000E00", "clearing SPSEL returns to the main stack")

# ---- hints and barriers: no visible effect ----------------------------------------------------------------
# ---- 힌트와 배리어는 눈에 보이는 효과가 없다.
T(".inst.n 0xbf00", "NZCV", "", "NOP")
T("nop", "NZCV", "", "the assembler's NOP for this CPU, MOV r8, r8")
T("yield", "", "", "YIELD")
T(".inst.n 0xbf50", "", "", "an unallocated hint executes as NOP")
T("dmb\n dsb\n isb", "NZCV", "", "barriers")
T("sev\n wfe", "", "", "SEV sets the event register, so WFE returns at once")

# ---- conditional branches: every condition with every flag combination -----------------------------------
# ---- 조건 분기는 모든 조건과 플래그 조합을 검사한다.
CONDITIONS = (('eq', "Z"), ('ne', "not Z"), ('cs', "C"), ('cc', "not C"), ('mi', "N"), ('pl', "not N"),
              ('vs', "V"), ('vc', "not V"), ('hi', "C and not Z"), ('ls', "not C or Z"), ('ge', "N == V"),
              ('lt', "N != V"), ('gt', "not Z and N == V"), ('le', "Z or N != V"))
for cond, rule in CONDITIONS:
    for bits in range(16):
        N, Z, C, V = bits >> 3 & 1, bits >> 2 & 1, bits >> 1 & 1, bits & 1
        taken = eval(rule)
        flags = ''.join(name if on else name.lower() for name, on in zip("NZCV", (N, Z, C, V)))
        T(f"b{cond} 1f\n mov r0, r8\n b 2f\n1: mov r0, r9\n2:", flags, f"r0=5A5A0{9 if taken else 8:X}0{9 if taken else 8:X}",
          f"b{cond} is taken if and only if {rule}")


def parse(spec, symbols):
    """Turn a state description into {name: value}, [(address, value)] and the flag letters."""
    state, memory, flags = {}, [], ''
    for token in spec.split():
        if '=' not in token:
            flags += token
            continue
        name, text = token.split('=')
        if text.startswith('@'):
            label, _, offset = text[1:].partition('+')
            value = (symbols[label] & ~1) + int(offset or '0', 16)
        else:
            value = int(text, 16)
        if name.startswith('['):
            memory.append((int(name[1:-1], 16), value))
        else:
            state[name] = value
    return state, memory, flags


def resolve(state):
    """'sp' names the stack pointer that CONTROL.SPSEL selects."""
    if 'sp' in state:
        state['psp' if state.get('control', 0) & 2 else 'msp'] = state.pop('sp')
    return state


def read_state(cpu):
    state = {f"r{i}": cpu.regs[i] for i in range(13)}
    state.update(lr=cpu.lr, msp=cpu.msp, psp=cpu.psp, primask=cpu.primask, control=cpu.control,
                 flags=''.join(c if cpu.xpsr >> 31 - i & 1 else c.lower() for i, c in enumerate("NZCV")))
    return state


def run_cases(out):
    group = harness.Group("instructions (directed)")
    lines = ["    .syntax unified", "    .cpu cortex-m0", "    .thumb",
             '    .section .vectors, "a"', f"    .word {STACK:#x}", "    .rept 47", "    .word trap + 1", "    .endr",
             "    .text", "trap:", "    b trap"]
    for i, (code, _, _, _) in enumerate(CASES):
        lines += [f"case_{i}:", "    " + code.replace("\n", "\n    "), f"end_{i}:", "    b .", "    .ltorg"]
    machine, elf, _ = harness.machine_for(harness.assemble(out, "insn", "\n".join(lines) + "\n"))
    cpu = machine.cores[0]
    for i, (code, before, after, why) in enumerate(CASES):
        what = f"case {i} `{code.splitlines()[0].strip()}` [{before}] ({why})"
        state, memory, flags = parse(before, elf.symbols)
        start = {f"r{j}": POISON[j] for j in range(13)}
        start.update(lr=LR, msp=STACK, psp=0, primask=0, control=0)
        start.update(resolve(state))
        machine.reset()
        for name in ('msp', 'psp', 'control', 'primask', 'lr'):
            setattr(cpu, name, start[name])
        for j in range(13):
            cpu.regs[j] = start[f"r{j}"]
        for addr, value in memory:
            machine.write32(addr, value)
        cpu.xpsr = sum(1 << 31 - "NZCV".index(c) for c in flags if c.isupper()) | 1 << 24
        cpu.pc = elf.symbol(f"case_{i}")
        expected = read_state(cpu)
        try:
            reason = machine.run(3000, until=elf.symbol(f"end_{i}"))
        except EmuError as error:
            group.check(False, f"{what}: {error.reason}")
            continue
        state, memory, flags = parse(after, elf.symbols)
        expected.update({name: value for name, value in state.items() if name != 'sp'})
        expected.update(resolve({'control': expected['control'], **state}))
        expected['flags'] = ''.join(next((f for f in flags if f.upper() == c), old)
                                    for c, old in zip("NZCV", expected['flags']))
        got = read_state(cpu)
        wrong = [f"{name} = {got[name] if name == 'flags' else format(got[name], '08x')}, expected "
                 f"{want if name == 'flags' else format(want, '08x')}"
                 for name, want in expected.items() if got[name] != want]
        wrong += [f"[{addr:08x}] = {machine.read32(addr):08x}, expected {value:08x}"
                  for addr, value in memory if machine.read32(addr) != value]
        if reason != 'until':
            wrong.insert(0, f"did not reach its end (pc = {cpu.pc:#x}, {reason})")
        group.check(not wrong, f"{what}: " + "; ".join(wrong))
    return group


# BL across the whole +-16 MB range.  The linker script puts each piece at a fixed address, so the offsets
# and therefore the encodings S:I1:I2:imm10:imm11 are known.
# BL의 ±16 MB 범위 전체를 검사한다. 링커 스크립트가 각 조각을 고정 주소에 두므로 오프셋과 S:I1:I2:imm10:imm11 인코딩을 알 수 있다.
FAR_LD = """
SECTIONS {
  .text    0x00000000 : { *(.vectors) *(.text) }
  .blmax   0x00001000 : { *(.blmax) }      /* BL with the largest forward offset  */
  .tmin    0x00002006 : { *(.tmin) }       /* target of the largest backward one  */
  .far1    0x00100000 : { *(.far1) }       /* 1 MB: needs imm10                   */
  .far2    0x00400000 : { *(.far2) }       /* 4 MB: needs I2                      */
  .far3    0x00900000 : { *(.far3) }       /* 9 MB: needs I1                      */
  .tmax    0x01001004 : { *(.tmax) }       /* 0x1002 + 4 + 0xFFFFFE               */
  .blmin   0x01002000 : { *(.blmin) }      /* 0x2006 = 0x01002002 + 4 - 0x1000000 */
}
"""
FAR_ASM = """
    .syntax unified
    .cpu cortex-m0
    .thumb
    .section .vectors, "a"
    .word 0x20000800
    .word start + 1
    .text
start:
    bl far1
    bl far2
    bl far3
    bl go_max
    bl go_min
    b .
    .section .far1, "ax"
far1:
    movs r1, #1
    bx lr
    .section .far2, "ax"
far2:
    movs r2, #2
    push {lr}
    bl back                 @ 4 MB backward
    pop {pc}
    .section .far3, "ax"
far3:
    movs r3, #3
    bx lr
    .text
back:
    movs r7, #7
    bx lr
go_max:
    ldr r0, =site_max + 1
    bx r0
go_min:
    ldr r0, =site_min + 1
    bx r0
    .ltorg
    .section .blmax, "ax"
site_max:
    mov r6, lr
    bl tmax
    bx r6
    .section .tmax, "ax"
tmax:
    movs r4, #4
    bx lr
    .section .blmin, "ax"
site_min:
    mov r6, lr
    bl tmin
    bx r6
    .section .tmin, "ax"
tmin:
    movs r5, #5
    bx lr
"""


def run_far_calls(out):
    group = harness.Group("instructions (BL range)")
    path = harness.assemble(out, "insn_far", FAR_ASM, FAR_LD)
    machine = harness.Machine()
    for base in (0x0, 0x100000, 0x400000, 0x900000, 0x1001000):
        machine.map_rom(base, 0x3000)
    machine.map_ram(0x20000000, 0x1000)
    elf = machine.load_elf(path)
    machine.reset()
    cpu = machine.cores[0]
    # hw1 = 11110:S:imm10, hw2 = 11:J1:1:J2:imm11 with J = NOT(I) EOR S
    # hw1 = 11110:S:imm10, hw2 = 11:J1:1:J2:imm11이며 J = NOT(I) EOR S다.
    group.equal((machine.read16(0x1002), machine.read16(0x1004)), (0xF3FF, 0xD7FF),
                "encoding of BL +0xFFFFFE (S=0, I1=I2=1, so J1=J2=0, all offset bits set)")
    group.equal((machine.read16(0x1002002), machine.read16(0x1002004)), (0xF400, 0xD000),
                "encoding of BL -0x1000000 (S=1, I1=I2=0, so J1=J2=0, no offset bit set)")
    group.equal(machine.run(200, until=elf.symbol("start") + 20), 'until', "the five calls return to the caller")
    for i, name in ((1, "1 MB forward"), (2, "4 MB forward"), (3, "9 MB forward"),
                    (4, "largest forward offset"), (5, "largest backward offset"), (7, "4 MB backward")):
        group.equal(cpu.regs[i], i, f"BL {name}: the callee ran (r{i})")
    return group


# How the simulator treats encodings outside the instruction set (see thumb.py):
# UNDEFINED ones give a HardFault with the stacked PC at the instruction, UNPREDICTABLE ones an EmuError.
# 명령어 집합 밖의 인코딩을 처리하는 방식이다(thumb.py 참조). UNDEFINED이면 스택의 PC가 해당 명령을 가리키는 상태로 HardFault가
# 발생하며 UNPREDICTABLE이면 EmuError가 난다.
UNDEFINED = (("udf #1", 2), (".inst.w 0xf7f0a000", 4, "UDF.W"), (".inst.n 0xbf18", 2, "IT (ARMv7-M)"),
             (".inst.n 0xb100", 2, "CBZ (ARMv7-M)"), (".inst.n 0xba80", 2, "unallocated REV variant"),
             (".inst.n 0xb650", 2, "SETEND"), (".inst.w 0xf3af8000", 4, "NOP.W (ARMv7-M)"),
             (".inst.w 0xfb90f0f1", 4, "SDIV (ARMv7-M)"), (".inst.w 0xe92d4010", 4, "PUSH.W (ARMv7-M)"),
             (".inst.w 0xf3bf8f2f", 4, "CLREX (ARMv7-M)"), (".inst.w 0xf3bf8f3f", 4, "unallocated barrier 3"),
             (".inst.w 0xf3bf8f7f", 4, "SB (ARMv8-M)"))
UNPREDICTABLE = ((".inst.n 0xb663", "CPSIE with the F flag"), (".inst.n 0x4500", "CMP (T2) with two low registers"),
                 (".inst.n 0x4701", "BX with non-zero low bits"), (".inst.n 0x4778", "BX PC"), (".inst.n 0x47f8", "BLX PC"),
                 (".inst.n 0x44ff", "ADD PC, PC"), (".inst.n 0xb400", "PUSH of no register"),
                 (".inst.n 0xc800", "LDM of no register"), (".inst.w 0xf3ef8004", "MRS of special register 4"),
                 (".inst.w 0xf3808804", "MSR of special register 4"), (".inst.w 0xf38d8800", "MSR from SP"),
                 (".inst.w 0xf38f8800", "MSR from PC"), (".inst.w 0xf3ef8d00", "MRS to SP"),
                 (".inst.w 0xf3ef8f00", "MRS to PC"), (".inst.w 0xf3808400", "MSR APSR_g (ARMv7-M): a wrong should-be bit"),
                 (".inst.w 0xf3b08f5f", "DMB with a wrong should-be bit"))


def run_policy(out):
    group = harness.Group("instructions (undefined, unpredictable)")
    lines = ["    .syntax unified", "    .cpu cortex-m0", "    .thumb", '    .section .vectors, "a"',
             f"    .word {STACK:#x}", "    .word trap + 1", "    .word trap + 1", "    .word fault + 1", "    .text",
             "trap:", "    b trap",
             "fault:",                              # r7 = stacked PC; then skip r6 bytes and return
                                                    # 스택에 저장한 PC를 r7에 넣고 r6바이트를 건너뛴 뒤 반환한다.
             "    ldr r7, [sp, #24]", "    adds r0, r7, r6", "    str r0, [sp, #24]", "    bx lr"]
    cases = [(code, size, (rest or [code])[0], True) for code, size, *rest in UNDEFINED] + \
            [(code, 0, name, False) for code, name in UNPREDICTABLE]
    for i, (code, _, _, _) in enumerate(cases):
        lines += [f"case_{i}:", "    " + code, f"end_{i}:", "    b ."]
    machine, elf, _ = harness.machine_for(harness.assemble(out, "insn_policy", "\n".join(lines) + "\n"))
    cpu = machine.cores[0]
    for i, (code, size, name, undefined) in enumerate(cases):
        machine.reset()
        start = cpu.pc = elf.symbol(f"case_{i}")
        cpu.regs[6], cpu.regs[7] = size, 0
        try:
            reason = machine.run(100, until=elf.symbol(f"end_{i}"))
            group.check(undefined and reason == 'until' and cpu.regs[7] == start,
                        f"{name}: HardFault with the stacked PC at the instruction (r7 = {cpu.regs[7]:#x}, {reason})")
        except EmuError as error:
            group.check(not undefined and 'UNPREDICTABLE' in error.reason, f"{name}: {error.reason}")
    return group


def run(out, quick):
    return [run_cases(out), run_far_calls(out), run_policy(out)]
