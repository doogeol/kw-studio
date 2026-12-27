"""ARMv7-M (Cortex-M3) instructions: one table of all 16-bit and 32-bit encodings, and what they do.

NARROW and WIDE list every encoding: a pattern of bits, the Decoder method that handles it and the arguments of that method.
The method checks the operands and hands a few lines of Python to _build(), which makes a closure of them: the
semantics of an instruction are the lines in the table or in its method.  A closure executes exactly the instruction at
one address, as in thumb.py: operands, constants and the address of the next instruction are bound when it is decoded.

What the lines may use
  R        the register list r0..r15.  R[15] is the address of the instruction (see below), so an instruction that
           reads the PC gets the constant pc + 4 instead.
  F        the APSR flags [N, Z, C, V, Q], each 0/1 (Z may be a bool).
  M        0xFFFFFFFF, for "modulo 2**32"
  d n m t u a   the numbers of the registers in the encoding, and the names given to _build(): k is the immediate
  faults   a line raises Fault before anything is changed, and R[15] is written last, so a faulting instruction leaves the
           core as it was (memory already written by STM and STRD stays).

IT blocks  An instruction in an IT block behaves differently from the same bits outside.  R[15] therefore carries the
           ITSTATE above the address, (ITSTATE << 32 | address), and the decode cache is keyed by that number: the IT
           instruction goes to such a "place", and every instruction of the block binds the next one.  Outside of a block
           nothing has to be looked at.  Everything outside of this file and cpu7.py sees the plain address.

Cycles     closure.cyc is the count of table 3-1 of the Cortex-M3 Technical Reference Manual (DDI 0337H) for memory without
           wait states; a closure returns the cycles that depend on the operands (a taken branch, a skipped instruction).
           Exact: data processing, MUL, MLA and MLS, branches that are not taken, the extra cycles of unaligned accesses.
           Upper bounds, the chip may be faster:
             - every load and store counts 2, every LDM, STM, LDRD, STRD 1 + N.  A chip overlaps neighbouring single loads
               and stores (three loads in a row take 4 instead of 6) and needs 1 for STR with an immediate offset;
             - UMULL and SMULL count 5 (3 to 5), UMLAL and SMLAL 7 (4 to 7), UDIV and SDIV 12 (2 to 12): the chip ends
               early depending on the operands;
             - MRS, MSR and CPS count 2 (1 or 2), IT counts 1 (0 if it is folded into the instruction before).
           Estimates, the chip may be faster or slower: the pipeline refill P of a taken branch is 1 to 3 cycles, which
           depends on the size and alignment of the target and on an early guess of the address; REFILL = 2 is used, and the
           3 that the manual names for LDR PC, TBB and TBH.  DMB and DSB count 1, their minimum; ISB counts 1 + REFILL.
           An instruction that its IT block skips counts 1; the manual gives no number.

Encodings  UNPREDICTABLE ones raise EmuError, because code that depends on them must not pass a test by accident; that
           includes a wrong should-be bit.  UNDEFINED ones do, too, unless the Machine was made with undefined='fault':
           then they take the UsageFault of the architecture.  UDF always takes that fault: software uses it on purpose.
           The DSP instructions of the Cortex-M4 are UNDEFINED here.  Coprocessor instructions, the floating-point ones among
           them, always take the UsageFault NOCP: the Cortex-M3 has no coprocessor.

Section numbers refer to the ARMv7-M Architecture Reference Manual, DDI 0403E.
"""
from functools import lru_cache

from .bus import PAGE
from .errors import EmuError, Fault
from .thumb import COND, REG

M = 0xFFFFFFFF
REFILL, LOAD_REFILL = 2, 3                        # P after a branch, and after LDR PC, TBB, TBH
                                                  # 분기 및 LDR PC, TBB, TBH 이후의 P
UNDEFINSTR, INVSTATE, INVPC, NOCP, UNALIGNED, DIVBYZERO = 1 << 16, 1 << 17, 1 << 18, 1 << 19, 1 << 24, 1 << 25   # CFSR
    # CFSR 레지스터

SPECIAL = {0: 'apsr', 1: 'iapsr', 2: 'eapsr', 3: 'xpsr', 5: 'ipsr', 6: 'epsr', 7: 'iepsr', 8: 'msp', 9: 'psp',
           16: 'primask', 17: 'basepri', 18: 'basepri_max', 19: 'faultmask', 20: 'control'}

# The condition of B<c> and of an IT block, as an expression.
# B<c>와 IT 블록의 조건을 식으로 나타낸다.
TEST = ('F[1]', 'not F[1]', 'F[2]', 'not F[2]', 'F[0]', 'not F[0]', 'F[3]', 'not F[3]', 'F[2] and not F[1]',
        'not F[2] or F[1]', 'F[0] == F[3]', 'F[0] != F[3]', 'not F[1] and F[0] == F[3]', 'F[1] or F[0] != F[3]', 'True')

# ---- the table --------------------------------------------------------------------------------------------------
# A pattern has one character per bit.  0 and 1 select the row; - and + are "should be zero" and "should be one": another
# value is UNPREDICTABLE.  Letters are fields; the bits of one letter form one number, also when they are not neighbours.
# d n m t u a: registers; i: immediate; S: set the flags; r: register list; P U W: addressing; k: kind of shift.
# The first row that fits counts.
# 표에서 패턴 한 글자는 한 비트다. 0과 1로 행을 고른다. -는 0, +는 1이어야 하며 다른 값은 UNPREDICTABLE이다. 문자는 필드다. 같은
# 문자에 해당하는 비트는 떨어져 있어도 한 숫자를 이룬다. d n m t u a는 레지스터, i는 즉시값, S는 플래그 설정, r은 레지스터 목록, P
# U W는 주소 지정, k는 시프트 종류다. 처음 일치한 행을 쓴다.

NARROW = [
    ('00000 00000 mmm ddd', 'move_low'),
    ('00000 iiiii mmm ddd', 'shift_imm', 'lsl'),
    ('00001 iiiii mmm ddd', 'shift_imm', 'lsr'),
    ('00010 iiiii mmm ddd', 'shift_imm', 'asr'),
    ('0001100 mmm nnn ddd', 'alu_reg', 'add'),
    ('0001101 mmm nnn ddd', 'alu_reg', 'sub'),
    ('0001110 iii nnn ddd', 'alu_imm', 'add'),
    ('0001111 iii nnn ddd', 'alu_imm', 'sub'),
    ('00100 ddd iiiiiiii', 'alu_imm', 'mov'),
    ('00101 nnn iiiiiiii', 'alu_imm', 'cmp'),
    ('00110 ddd iiiiiiii', 'alu_imm', 'add'),
    ('00111 ddd iiiiiiii', 'alu_imm', 'sub'),
    ('0100000000 mmm ddd', 'alu_reg', 'and'),
    ('0100000001 mmm ddd', 'alu_reg', 'eor'),
    ('0100000010 mmm ddd', 'shift_reg', 'lsl'),
    ('0100000011 mmm ddd', 'shift_reg', 'lsr'),
    ('0100000100 mmm ddd', 'shift_reg', 'asr'),
    ('0100000101 mmm ddd', 'alu_reg', 'adc'),
    ('0100000110 mmm ddd', 'alu_reg', 'sbc'),
    ('0100000111 mmm ddd', 'shift_reg', 'ror'),
    ('0100001000 mmm nnn', 'alu_reg', 'tst'),
    ('0100001001 nnn ddd', 'alu_imm', 'rsb'),                                   # RSBS Rd, Rn, #0
        # RSBS Rd, Rn, #0 명령
    ('0100001010 mmm nnn', 'alu_reg', 'cmp'),
    ('0100001011 mmm nnn', 'alu_reg', 'cmn'),
    ('0100001100 mmm ddd', 'alu_reg', 'orr'),
    ('0100001101 nnn ddd', 'multiply'),
    ('0100001110 mmm ddd', 'alu_reg', 'bic'),
    ('0100001111 mmm ddd', 'alu_reg', 'mvn'),
    ('01000100 d mmmm ddd', 'high', 'add'),
    ('01000101 d mmmm ddd', 'high', 'cmp'),
    ('01000110 d mmmm ddd', 'high', 'mov'),
    ('010001110 mmmm ---', 'branch_reg', 'bx'),
    ('010001111 mmmm ---', 'branch_reg', 'blx'),
    ('01001 ttt iiiiiiii', 'load_literal', 'ldr', 4),
    ('0101000 mmm nnn ttt', 'store_reg', 'str'),
    ('0101001 mmm nnn ttt', 'store_reg', 'strh'),
    ('0101010 mmm nnn ttt', 'store_reg', 'strb'),
    ('0101011 mmm nnn ttt', 'load_reg', 'ldrsb'),
    ('0101100 mmm nnn ttt', 'load_reg', 'ldr'),
    ('0101101 mmm nnn ttt', 'load_reg', 'ldrh'),
    ('0101110 mmm nnn ttt', 'load_reg', 'ldrb'),
    ('0101111 mmm nnn ttt', 'load_reg', 'ldrsh'),
    ('01100 iiiii nnn ttt', 'store_imm', 'str', 4),
    ('01101 iiiii nnn ttt', 'load_imm', 'ldr', 4),
    ('01110 iiiii nnn ttt', 'store_imm', 'strb', 1),
    ('01111 iiiii nnn ttt', 'load_imm', 'ldrb', 1),
    ('10000 iiiii nnn ttt', 'store_imm', 'strh', 2),
    ('10001 iiiii nnn ttt', 'load_imm', 'ldrh', 2),
    ('10010 ttt iiiiiiii', 'store_imm', 'str', 4),                              # base: SP
        # 기준 레지스터는 SP다.
    ('10011 ttt iiiiiiii', 'load_imm', 'ldr', 4),
    ('10100 ddd iiiiiiii', 'address', 4),
    ('10101 ddd iiiiiiii', 'add_sp', 'add'),
    ('101100000 iiiiiii', 'add_sp', 'add'),
    ('101100001 iiiiiii', 'add_sp', 'sub'),
    ('1011 0 0 i 1 iiiii nnn', 'compare_branch', 'cbz'),
    ('1011 1 0 i 1 iiiii nnn', 'compare_branch', 'cbnz'),
    ('1011001000 mmm ddd', 'extend', 'sxth'),
    ('1011001001 mmm ddd', 'extend', 'sxtb'),
    ('1011001010 mmm ddd', 'extend', 'uxth'),
    ('1011001011 mmm ddd', 'extend', 'uxtb'),
    ('1011010 r rrrrrrrr', 'push'),
    ('1011110 r rrrrrrrr', 'pop'),
    ('10110110011 i -- kk', 'cps'),
    ('1011101000 mmm ddd', 'rev', 'rev'),
    ('1011101001 mmm ddd', 'rev', 'rev16'),
    ('1011101011 mmm ddd', 'rev', 'revsh'),
    ('10111110 iiiiiiii', 'bkpt'),
    ('10111111 iiii 0000', 'hint'),
    ('10111111 cccc iiii', 'it'),
    ('11000 nnn rrrrrrrr', 'multiple', 'stmia'),
    ('11001 nnn rrrrrrrr', 'multiple', 'ldmia'),
    ('11011110 iiiiiiii', 'udf'),
    ('11011111 iiiiiiii', 'svc'),
    ('1101 cccc iiiiiiii', 'branch_if', 9),
    ('11100 iiiiiiiiiii', 'branch', 'b', 12),
]

WIDE = [
    # load / store multiple, dual, exclusive; table branch (A5.3.5, A5.3.6)
    # 다중, 이중, 배타적 로드와 저장 및 테이블 분기(A5.3.5, A5.3.6)
    ('1110100010 W 0 nnnn rrrrrrrrrrrrrrrr', 'multiple', 'stmia'),
    ('1110100010 W 1 nnnn rrrrrrrrrrrrrrrr', 'multiple', 'ldmia'),
    ('1110100100 W 0 nnnn rrrrrrrrrrrrrrrr', 'multiple', 'stmdb'),
    ('1110100100 W 1 nnnn rrrrrrrrrrrrrrrr', 'multiple', 'ldmdb'),
    ('111010000100 nnnn tttt dddd iiiiiiii', 'store_exclusive', 4),
    ('111010000101 nnnn tttt ++++ iiiiiiii', 'load_exclusive', 4),
    ('111010001100 nnnn tttt ++++ 0100 dddd', 'store_exclusive', 1),
    ('111010001100 nnnn tttt ++++ 0101 dddd', 'store_exclusive', 2),
    ('111010001101 nnnn ++++ ---- 0000 mmmm', 'table_branch', 1),
    ('111010001101 nnnn ++++ ---- 0001 mmmm', 'table_branch', 2),
    ('111010001101 nnnn tttt ++++ 0100 ++++', 'load_exclusive', 1),
    ('111010001101 nnnn tttt ++++ 0101 ++++', 'load_exclusive', 2),
    ('11101000 U 1 1 0 nnnn tttt uuuu iiiiiiii', 'dual', 'strd', 0, 1),         # P = 0, W = 1: post-indexed
        # P = 0, W = 1이면 후위 인덱스 방식이다.
    ('11101000 U 1 1 1 nnnn tttt uuuu iiiiiiii', 'dual', 'ldrd', 0, 1),
    ('11101001 U 1 W 0 nnnn tttt uuuu iiiiiiii', 'dual', 'strd', 1),
    ('11101001 U 1 W 1 nnnn tttt uuuu iiiiiiii', 'dual', 'ldrd', 1),
    # data processing, shifted register (A5.3.11)
    # 시프트한 레지스터로 데이터 처리(A5.3.11)
    ('11101010000 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'and'),
    ('11101010001 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'bic'),
    ('11101010010 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'orr'),
    ('11101010011 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'orn'),
    ('11101010100 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'eor'),
    ('11101011000 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'add'),
    ('11101011010 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'adc'),
    ('11101011011 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'sbc'),
    ('11101011101 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'sub'),
    ('11101011110 S nnnn - iii dddd iikk mmmm', 'wide_reg', 'rsb'),
    # data processing, modified immediate (A5.3.1)
    # 변형한 즉시값으로 데이터 처리(A5.3.1)
    ('11110 i 00000 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'and'),
    ('11110 i 00001 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'bic'),
    ('11110 i 00010 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'orr'),
    ('11110 i 00011 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'orn'),
    ('11110 i 00100 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'eor'),
    ('11110 i 01000 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'add'),
    ('11110 i 01010 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'adc'),
    ('11110 i 01011 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'sbc'),
    ('11110 i 01101 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'sub'),
    ('11110 i 01110 S nnnn 0 iii dddd iiiiiiii', 'wide_imm', 'rsb'),
    # data processing, plain immediate (A5.3.3)
    # 일반 즉시값으로 데이터 처리(A5.3.3)
    ('11110 i 100000 1111 0 iii dddd iiiiiiii', 'address', 1),
    ('11110 i 101010 1111 0 iii dddd iiiiiiii', 'address', -1),
    ('11110 i 100000 nnnn 0 iii dddd iiiiiiii', 'wide_imm12', 'add'),
    ('11110 i 101010 nnnn 0 iii dddd iiiiiiii', 'wide_imm12', 'sub'),
    ('11110 j 100100 iiii 0 jjj dddd jjjjjjjj', 'move_half', 'movw'),
    ('11110 j 101100 iiii 0 jjj dddd jjjjjjjj', 'move_half', 'movt'),
    ('11110 - 1100 1 0 nnnn 0 000 dddd 00 - kkkkk', 'undefined'),               # SSAT16
        # SSAT16 명령
    ('11110 - 1100 s 0 nnnn 0 iii dddd ii - kkkkk', 'saturate', 'ssat'),
    ('11110 - 1110 1 0 nnnn 0 000 dddd 00 - kkkkk', 'undefined'),               # USAT16
        # USAT16 명령
    ('11110 - 1110 s 0 nnnn 0 iii dddd ii - kkkkk', 'saturate', 'usat'),
    ('11110 - 110100 nnnn 0 iii dddd ii - kkkkk', 'extract', 'sbfx'),
    ('11110 - 111100 nnnn 0 iii dddd ii - kkkkk', 'extract', 'ubfx'),
    ('11110 - 110110 nnnn 0 iii dddd ii - kkkkk', 'insert'),
    # branches and miscellaneous control (A5.3.4)
    # 분기와 기타 제어(A5.3.4)
    ('11110 0 11100 - nnnn 10 - 0 kk -- iiiiiiii', 'msr'),
    ('11110 0 111010 ++++ 10 - 0 - 000 iiiiiiii', 'hint'),
    ('11110 0 111011 ++++ 10 - 0 ++++ 0010 ++++', 'clrex'),
    ('11110 0 111011 ++++ 10 - 0 ++++ 0100 iiii', 'barrier', 'dsb'),
    ('11110 0 111011 ++++ 10 - 0 ++++ 0101 iiii', 'barrier', 'dmb'),
    ('11110 0 111011 ++++ 10 - 0 ++++ 0110 iiii', 'barrier', 'isb'),
    ('11110 0 11111 - ++++ 10 - 0 dddd iiiiiiii', 'mrs'),
    ('11110 1 111111 iiii 1010 iiiiiiiiiiii', 'udf'),
    ('11110 s 111 xxxxxxx 10 x 0 x xxxxxxxxxxx', 'undefined'),                  # what is left of condition 111x
        # 조건 111x에서 남은 부분
    ('11110 s cccc iiiiii 10 j 0 k iiiiiiiiiii', 'branch_if', 21),
    ('11110 s iiiiiiiiii 10 j 1 k iiiiiiiiiii', 'branch', 'b', 25),
    ('11110 s iiiiiiiiii 11 j 1 k iiiiiiiiiii', 'branch', 'bl', 25),
    # data processing, register (A5.3.12, A5.3.15)
    # 레지스터로 데이터 처리(A5.3.12, A5.3.15)
    ('11111010000 S nnnn 1111 dddd 0000 mmmm', 'shift_reg', 'lsl'),
    ('11111010001 S nnnn 1111 dddd 0000 mmmm', 'shift_reg', 'lsr'),
    ('11111010010 S nnnn 1111 dddd 0000 mmmm', 'shift_reg', 'asr'),
    ('11111010011 S nnnn 1111 dddd 0000 mmmm', 'shift_reg', 'ror'),
    ('111110100000 1111 1111 dddd 1 - kk mmmm', 'extend', 'sxth'),
    ('111110100001 1111 1111 dddd 1 - kk mmmm', 'extend', 'uxth'),
    ('111110100100 1111 1111 dddd 1 - kk mmmm', 'extend', 'sxtb'),
    ('111110100101 1111 1111 dddd 1 - kk mmmm', 'extend', 'uxtb'),
    ('111110101001 nnnn 1111 dddd 1000 mmmm', 'rev', 'rev'),
    ('111110101001 nnnn 1111 dddd 1001 mmmm', 'rev', 'rev16'),
    ('111110101001 nnnn 1111 dddd 1010 mmmm', 'rev', 'rbit'),
    ('111110101001 nnnn 1111 dddd 1011 mmmm', 'rev', 'revsh'),
    ('111110101011 nnnn 1111 dddd 1000 mmmm', 'rev', 'clz'),
    # multiply, divide (A5.3.16, A5.3.17)
    # 곱셈과 나눗셈(A5.3.16, A5.3.17)
    ('111110110000 nnnn 1111 dddd 0000 mmmm', 'multiply'),
    ('111110110000 nnnn aaaa dddd 0000 mmmm', 'accumulate', 'mla', 'R[d] = R[a] + R[n] * R[m] & M'),
    ('111110110000 nnnn aaaa dddd 0001 mmmm', 'accumulate', 'mls', 'R[d] = R[a] - R[n] * R[m] & M'),
    ('111110111000 nnnn tttt dddd 0000 mmmm', 'multiply_long', 'smull', 5),
    ('111110111010 nnnn tttt dddd 0000 mmmm', 'multiply_long', 'umull', 5),
    ('111110111100 nnnn tttt dddd 0000 mmmm', 'multiply_long', 'smlal', 7),
    ('111110111110 nnnn tttt dddd 0000 mmmm', 'multiply_long', 'umlal', 7),
    ('111110111001 nnnn ++++ dddd 1111 mmmm', 'divide', 'sdiv'),
    ('111110111011 nnnn ++++ dddd 1111 mmmm', 'divide', 'udiv'),
    # coprocessors (A5.3.18): the Cortex-M3 has none
    # 보조 프로세서(A5.3.18)는 Cortex-M3에 없다.
    ('111x 1100000x xxxx xxxx xxxx xxxx xxxx', 'undefined'),
    ('111x 1111xxxx xxxx xxxx xxxx xxxx xxxx', 'undefined'),
    ('111x 11xxxxxx xxxx xxxx xxxx xxxx xxxx', 'coprocessor'),
]

# Single loads and stores (A5.3.7 to A5.3.10): the same forms for every size and sign.
# 단일 로드와 저장(A5.3.7~A5.3.10)은 크기와 부호에 관계없이 같은 형태다.
for _bits, _name in (('0 {} 00', 'ldrb'), ('0 {} 01', 'ldrh'), ('0 {} 10', 'ldr'), ('1 {} 00', 'ldrsb'), ('1 {} 01', 'ldrsh')):
    _low, _high, _any = ('1111100' + _bits.format(_u) for _u in '01U')
    WIDE += [(_any + ' 1 1111 tttt iiiiiiiiiiii', 'load_literal', _name, 1),
             (_high + ' 1 nnnn tttt iiiiiiiiiiii', 'load_imm', _name, 1),
             (_low + ' 1 nnnn tttt 000000 kk mmmm', 'load_reg', _name),
             (_low + ' 1 nnnn tttt 1 PUW iiiiiiii', 'load_indexed', _name)]
for _bits, _name in (('00', 'strb'), ('01', 'strh'), ('10', 'str')):
    WIDE += [(f'11111000 x {_bits} 0 1111 xxxx xxxxxxxxxxxx', 'undefined'),
             (f'11111000 1 {_bits} 0 nnnn tttt iiiiiiiiiiii', 'store_imm', _name, 1),
             (f'11111000 0 {_bits} 0 nnnn tttt 000000 kk mmmm', 'store_reg', _name),
             (f'11111000 0 {_bits} 0 nnnn tttt 1 PUW iiiiiiii', 'store_indexed', _name)]


def _compile(rows, width):
    """Turn the rows into (mask, value, mask and value of the should-be bits, fields, handler, arguments) and sort them
    into lists by the top bits of the encoding, for a short search.  A field is (letter, ((shift, mask, left shift), ...))."""
    top = {16: 10, 32: 23}[width]
    lists = [[] for _ in range(1 << width - top)]
    for pattern, handler, *arguments in rows:
        bits = pattern.replace(' ', '')
        if len(bits) != width:
            raise ValueError(f"the pattern {pattern!r} has {len(bits)} bits")
        mask, value, should, should_value = (int(''.join('1' if bit in chosen else '0' for bit in bits), 2)
                                             for chosen in ('01', '1', '-+', '+'))
        fields = []
        for letter in sorted(set(bits) - set('01-+x')):
            parts, left = [], bits.count(letter)
            for run in _runs(bits, letter):
                left -= run[1]
                parts.append((width - run[0] - run[1], (1 << run[1]) - 1, left))
            fields.append((letter, tuple(parts)))
        row = mask, value, should, should_value, tuple(fields), handler, tuple(arguments)
        for key in range(len(lists)):
            if (key << top ^ value) & mask >> top << top == 0:
                lists[key].append(row)
    return top, lists


def _runs(bits, letter):
    """(position, length) of every group of neighbouring bits with this letter, from the left."""
    runs, at = [], 0
    while (at := bits.find(letter, at)) >= 0:
        end = at
        while end < len(bits) and bits[end] == letter:
            end += 1
        runs.append((at, end - at))
        at = end
    return runs


ROWS = {2: _compile(NARROW, 16), 4: _compile(WIDE, 32)}


# ---- closures from lines of text ----------------------------------------------------------------------------------
# 텍스트 행에서 만든 클로저

NAMES = ('R', 'F', 'cpu', 'npc', 'd', 'n', 'm', 't', 'u', 'a', 'k', 'c', 'call', 'regs', 'mask', 'lo', 'hi')


@lru_cache(maxsize=None)
def _factory(lines):
    """The function that makes closures with these lines as their body.  Instructions of the same kind share it: the text is
    compiled once per process, and an instruction costs one call when it is executed."""
    source = f"def factory({', '.join(NAMES)}):\n def op():\n" + ''.join(f"  {line}\n" for line in lines) + " return op\n"
    space = {'M': M}
    exec(compile(source, f"<cmsim {lines[0]}>", 'exec'), space)
    return space['factory']


# Second operand: (value, carry out of the shifter) by kind of shift; k is the amount.  LSR and ASR go up to 32.
# 두 번째 피연산자는 시프트 종류별 (값, 시프터의 캐리 출력)이다. k는 시프트 양이다. LSR과 ASR은 최대 32까지다.
SHIFTED = {'': ('R[m]', None), 'const': ('k', None),
           'lsl': ('(R[m] << k & M)', 'R[m] >> 32 - k & 1'),
           'lsr': ('(R[m] >> k)', 'R[m] >> k - 1 & 1'),
           'asr': ('((R[m] ^ 0x80000000) - 0x80000000 >> k & M)', 'R[m] >> k - 1 & 1'),
           'ror': ('((R[m] >> k | R[m] << 32 - k) & M)', 'R[m] >> k - 1 & 1'),
           'rrx': ('(F[2] << 31 | R[m] >> 1)', 'R[m] & 1')}
LOGICAL = {'and': '{x} & {y}', 'bic': '{x} & ~{y}', 'orr': '{x} | {y}', 'orn': '{x} | {y} ^ M', 'eor': '{x} ^ {y}',
           'mov': '{y}', 'mvn': '{y} ^ M'}
# Arithmetic: the plain result, and the operands of AddWithCarry(x, y, carry) for the flags.
# 산술 연산의 일반 결과와 플래그 계산용 AddWithCarry(x, y, carry)의 피연산자
ARITHMETIC = {'add': ('{x} + {y}', '{x}', '{y}', ''), 'adc': ('{x} + {y} + F[2]', '{x}', '{y}', ' + F[2]'),
              'sub': ('{x} - {y}', '{x}', '{y} ^ M', ' + 1'), 'sbc': ('{x} - {y} - 1 + F[2]', '{x}', '{y} ^ M', ' + F[2]'),
              'rsb': ('{y} - {x}', '{x} ^ M', '{y}', ' + 1')}
COMPARE = {'tst': 'and', 'teq': 'eor', 'cmp': 'sub', 'cmn': 'add'}                # these without a destination
    # 이 명령들은 목적지가 없다.
COMPARES = {plain: name for name, plain in COMPARE.items()}
SIGNED = '((R[{0}] ^ 0x80000000) - 0x80000000)'
SIZES = {'b': 1, 'h': 2, 'r': 4}                                                  # by the last letter of ldrb, ldrh, ldr
    # ldrb, ldrh, ldr의 마지막 글자로 구분한다.
# A value loaded into the PC: an interworking branch, or an exception return (A2.3.1, LoadWritePC).
# PC에 로드한 값은 명령 집합 전환이 가능한 분기 또는 예외 복귀다(A2.3.1, LoadWritePC).
JUMP = ('if x & 1 and x < 0xF0000000:', ' R[15] = x - 1', 'else:', ' cpu._bx_write_pc(x)')
NEXT = 'R[15] = npc'


def expand_imm(imm12):
    """ThumbExpandImm_C (A5.3.2): (value, carry out or None if the carry stays)."""
    byte = imm12 & 0xFF
    if imm12 >> 10:                                       # 1bcdefgh rotated right by 8..31
                                                          # 1bcdefgh를 오른쪽으로 8..31비트 회전한다.
        value, count = byte | 0x80, imm12 >> 7
        value = (value >> count | value << 32 - count) & M
        return value, value >> 31
    return byte * (1, 0x00010001, 0x01000100, 0x01010101)[imm12 >> 8], None


def bad(*registers):
    """Registers that most 32-bit instructions do not take: SP and PC (A5.1.2, A5.1.3)."""
    return any(r in (13, 15) for r in registers)


class Fields:
    """The fields of one encoding by their letter, and where it stands: pc, size, npc (the place of the next instruction),
    it (inside an IT block), last (the last instruction of it, or none), cond (its condition, 14: always)."""

    S = None                                              # a 16-bit instruction sets the flags outside of an IT block
                                                          # 16비트 명령은 IT 블록 밖에서 플래그를 설정한다.
    n = m = t = u = a = d = i = 0


class Decoder:
    """decode(place) -> closure, for one core and one set of memory access functions.

    access, user   (read8, read16, read32, write8, write16, write32) for the core as it is, and with the rights of
                   unprivileged code for LDRT and its relatives
    fetch          reads one halfword of code
    unchecked      access has no rights to check: LDM and STM may use the memory pages directly"""

    def __init__(self, cpu, access, user, fetch, unchecked):
        self.cpu, self.fetch, self.unchecked = cpu, fetch, unchecked
        self.read = dict(zip((1, 2, 4), access))
        self.write = dict(zip((1, 2, 4), access[3:]))
        self.user_read = dict(zip((1, 2, 4), user))
        self.user_write = dict(zip((1, 2, 4), user[3:]))
        self.load_words, self.store_words = self._block_access(access[2], access[5])

    def __call__(self, place):
        f = Fields()
        f.pc = pc = place & M
        code = self.fetch(pc)
        f.size = 2
        if code >= 0xE800:
            code, f.size = code << 16 | self.fetch(pc + 2 & M), 4
        f.code = code
        state = place >> 32                               # ITSTATE: condition in 7:4, position in 4:0
                                                          # ITSTATE의 7:4는 조건, 4:0은 위치다.
        f.it, f.last, f.cond = bool(state), not state & 7, state >> 4 if state else 14
        f.next = pc + f.size & M                          # the address of the next instruction, its place is npc
                                                          # 다음 명령의 주소로 npc에 둔다.
        f.npc = f.next | ((state & 0xE0 | state << 1 & 0x1F) << 32 if state & 7 else 0)
        f.pc4 = pc + 4 & M                                # the PC as an instruction reads it
                                                          # 명령이 읽는 PC 값
        top, lists = ROWS[f.size]
        for mask, value, should, should_value, fields, handler, arguments in lists[code >> top]:
            if code & mask == value:
                if code & should != should_value:
                    self.refuse(f, "a bit that should be 0 or 1 has the other value")
                for letter, parts in fields:
                    number = 0
                    for shift, bits, left in parts:
                        number |= (code >> shift & bits) << left
                    setattr(f, letter, number)
                return getattr(self, handler)(f, *arguments)
        return self.undefined(f)

    # ---- helpers ------------------------------------------------------------------------------------------------
    # 보조 함수

    def _build(self, f, name, operands, *lines, cycles=1, always=False, **names):
        """The closure with these lines.  In an IT block the condition goes in front of them."""
        if f.cond != 14 and not always:
            lines = (f'if not ({TEST[f.cond]}):', ' R[15] = npc', f' return {1 - cycles}', *lines)   # skipped: 1 cycle
                # 건너뛰면 1사이클이다.
            name += COND[f.cond]
        op = _factory(lines)(self.cpu._regs, self.cpu.flags, self.cpu, *(names.get(name_, getattr(f, name_, None))
                                                                        for name_ in NAMES[3:]))
        op.text, op.cyc, op.size = f"{name} {operands}".rstrip(), cycles, f.size
        return op

    def _word(self, f):
        return f"{f.code:04x}" if f.size == 2 else f"{f.code >> 16:04x} {f.code & 0xFFFF:04x}"

    def refuse(self, f, why):
        raise EmuError(f"UNPREDICTABLE instruction {self._word(f)} at {f.pc:#010x}: {why}", self.cpu)

    def undefined(self, f):
        text = f"undefined instruction {self._word(f)}"
        if self.cpu.machine.undefined == 'error':
            raise EmuError(f"{text} at {f.pc:#010x}: not an instruction of the Cortex-M3", self.cpu)
        return self._build(f, f".inst {self._word(f)}", "; undefined", 'cpu._usage_fault(k, c)', k=text, c=UNDEFINSTR)

    def no_registers(self, f, *registers):
        if bad(*registers):
            self.refuse(f, "SP or PC as an operand")

    def ends_block(self, f):
        if f.it and not f.last:
            self.refuse(f, "a branch inside an IT block that is not its last instruction")

    def not_in_block(self, f):
        if f.it:
            self.refuse(f, "not permitted in an IT block")

    def _block_access(self, read32, write32):
        """load_words(addr, count) -> values and store_words(addr, registers) for LDM, STM, LDRD, STRD, PUSH and POP."""
        cpu, R, unchecked = self.cpu, self.cpu._regs, self.unchecked
        rpages, wpages = cpu.machine.bus.rpages, cpu.machine.bus.wpages

        def check(addr, count):
            if addr & 3:                                  # these never support unaligned addresses, CCR or not (A3.2.1)
                                                          # CCR과 관계없이 정렬되지 않은 주소는 지원하지 않는다(A3.2.1).
                cpu._usage_fault(f"unaligned multi-word access at {addr:#010x}", UNALIGNED)
            if (addr ^ addr + 4 * count - 4 & M) >> 29:   # B3.1; a word that faults comes first
                                                          # B3.1에 따라 fault가 나는 워드가 우선한다.
                return True

        def load_words(addr, count):
            if unchecked and not addr & 3 and (first := (addr & 255) >> 2) + count <= 64 and addr >> PAGE in rpages:
                return rpages[addr >> PAGE][2][first:first + count].tolist()
            crosses = check(addr, count)
            values = [read32(addr + 4 * i & M) for i in range(count)]
            if crosses:
                raise EmuError(f"UNPREDICTABLE: multi-word access at {addr:#010x} across a 0.5 GB boundary", cpu)
            return values

        def store_words(addr, registers):
            if unchecked and not addr & 3 and (at := (addr & 255) >> 2) + len(registers) <= 64 and addr >> PAGE in wpages:
                words = wpages[addr >> PAGE][2]
                for r in registers:
                    words[at] = R[r]
                    at += 1
                return
            crosses = check(addr, len(registers))
            for i, r in enumerate(registers):
                write32(addr + 4 * i & M, R[r])
            if crosses:
                raise EmuError(f"UNPREDICTABLE: multi-word access at {addr:#010x} across a 0.5 GB boundary", cpu)

        return load_words, store_words

    def _continuable(self, f, call, regs):
        """call for an LDM or STM of regs on a machine with the option ici: the Cause of a fault names the register."""
        if f.it or not self.cpu.machine.ici:              # in an IT block these bits of xPSR hold the ITSTATE
                                                          # IT 블록에서 xPSR의 이 비트들은 ITSTATE를 담는다.
            return call

        def access(addr, what):
            try:
                return call(addr, what)
            except Fault as fault:
                cause = fault.args[0]
                if cause.addr is not None:
                    cause.ici = regs[(cause.addr - addr & M) >> 2]
                raise
        return access

    # ---- data processing ----------------------------------------------------------------------------------------
    # 데이터 처리

    def _alu(self, f, name, operand, shift='', k=0, c=None):
        """name Rd, Rn, <second operand>.  shift: a key of SHIFTED; c: the carry of an expanded constant."""
        compare, plain = name in COMPARE, COMPARE.get(name, name)
        S = not f.it if f.S is None else f.S
        y, carry = SHIFTED[shift]
        if c is not None:
            carry = 'c'
        mask = 'M' if f.d != 13 or compare else '0xFFFFFFFC'                      # SP has no low bits
            # SP에는 하위 비트가 없다.
        if not (S or compare):
            template = LOGICAL[plain] if plain in LOGICAL else ARITHMETIC[plain][0]
            result = template.format(x='R[n]', y=y)
            lines = f'R[d] = {result} & {mask}' if plain in ARITHMETIC or f.d == 13 else f'R[d] = {result}',
        elif plain in LOGICAL:
            lines = (*(('c = ' + carry,) if carry and carry != 'c' else ()), 'r = ' + LOGICAL[plain].format(x='R[n]', y=y),
                     *(() if compare else ('R[d] = r',)),
                     'F[0] = r >> 31; F[1] = r == 0' + ('; F[2] = c' if carry else ''))
        else:
            _, first, second, plus = ARITHMETIC[plain]
            lines = (f'x = {first.format(x='R[n]')}; y = {second.format(y=y)}; s = x + y{plus}; r = s & M',
                     *(() if compare else (f'R[d] = r & {mask}' if f.d == 13 else 'R[d] = r',)),
                     'F[0] = r >> 31; F[1] = r == 0; F[2] = s >> 32; F[3] = ((x ^ r) & (y ^ r)) >> 31')
        registers = ([] if compare else [REG[f.d]]) + ([] if plain in ('mov', 'mvn') else [REG[f.n]])
        return self._build(f, name + ('s' if S and not compare else ''), ', '.join(registers + [operand]), *lines, NEXT,
                           k=k, c=c)

    def alu_imm(self, f, name):
        if f.code >> 13 == 1 and name in ('add', 'sub'):                          # ADDS Rdn, #imm8
            # ADDS Rdn, #imm8 명령
            f.n = f.d
        return self._alu(f, name, f"#{f.i}", 'const', f.i)

    def alu_reg(self, f, name):
        if f.code >> 10 == 0x10 and name not in COMPARE:                          # ANDS Rdn, Rm
            # ANDS Rdn, Rm 명령
            f.n = f.d
        return self._alu(f, name, REG[f.m])

    def move_low(self, f):                                # MOVS Rd, Rm: LSLS with a count of 0
                                                          # MOVS Rd, Rm은 횟수가 0인 LSLS다.
        self.not_in_block(f)
        return self._alu(f, 'mov', REG[f.m])

    def shift_imm(self, f, kind):
        return self._shift(f, kind, f.i or 32)

    def _shift(self, f, kind, k):
        """LSL, LSR, ASR, ROR, RRX with a constant: a MOV with a shifted operand."""
        op = self._alu(f, 'mov', '', kind, k)
        op.text = op.text.replace('mov', kind, 1).rstrip(', ')
        op.text += f", {REG[f.m]}" + ('' if kind == 'rrx' else f", #{k}")
        return op

    def high(self, f, name):
        """ADD, CMP, MOV with any two registers; never sets the flags of its result.  Writing the PC is a plain branch."""
        d, m, f.S = f.d, f.m, 0
        if name == 'cmp':
            f.n = d
            if d < 8 and m < 8 or d == 15 or m == 15:
                self.refuse(f, "CMP with two low registers or with PC")
            return self._alu(f, name, REG[m])
        f.n = d
        if d != 15:
            return self._alu(f, name, REG[m], 'const' if m == 15 else '', f.pc4)
        self.ends_block(f)
        if name == 'add' and m == 15:
            self.refuse(f, "ADD PC, PC")
        value = 'k' if m == 15 else 'R[m]' if name == 'mov' else 'k + R[m]'
        return self._build(f, name, f"pc, {'pc, ' if name == 'add' else ''}{REG[m]}", f'R[15] = {value} & 0xFFFFFFFE',
                           cycles=1 + REFILL, k=f.pc4)

    def _check_wide(self, f, name):
        """(name, refused): what an instruction with Rn or Rd = 15 really is, and whether it does not take these registers."""
        if f.d == 15 and f.S and name in COMPARES:
            name = COMPARES[name]
            refused = f.n == 15 if name in ('cmp', 'cmn') else bad(f.n)
        elif name in ('orr', 'orn'):
            name = {'orr': 'mov', 'orn': 'mvn'}[name] if f.n == 15 else name
            refused = bad(f.d) or f.n == 13
        elif name in ('add', 'sub') and f.n == 13:
            refused = f.d == 15
        else:
            refused = bad(f.d) or (f.n == 15 if name in ('add', 'sub') else bad(f.n))
        return name, refused

    def wide_imm(self, f, name):
        if f.i >> 8 in (1, 2, 3) and not f.i & 0xFF:
            self.refuse(f, "a repeated constant of zero")
        name, refused = self._check_wide(f, name)
        if refused:
            self.refuse(f, "SP or PC as an operand")
        value, carry = expand_imm(f.i)
        return self._alu(f, name, f"#{value}", 'const', value, carry if COMPARE.get(name, name) in LOGICAL else None)

    def wide_imm12(self, f, name):                        # ADDW, SUBW
                                                          # ADDW, SUBW 명령
        f.S = 0
        if f.d == 15 or f.d == 13 and f.n != 13:
            self.refuse(f, "SP or PC as an operand")
        op = self._alu(f, name, f"#{f.i}", 'const', f.i)
        op.text = op.text.replace(name, name + 'w', 1)
        return op

    def wide_reg(self, f, name):
        kind = ('lsl', 'lsr', 'asr', 'ror')[f.k]
        k = f.i
        if not k:
            kind, k = (('', 0), ('lsr', 32), ('asr', 32), ('rrx', 1))[f.k]
        name, refused = self._check_wide(f, name)
        if name == 'mov' and not kind:                    # MOV (register) takes SP, too, without setting flags
                                                          # MOV(레지스터)는 플래그를 설정하지 않고 SP도 받는다.
            refused = bad(f.d, f.m) if f.S else 15 in (f.d, f.m) or f.d == f.m == 13
        elif name == 'mov':
            if bad(f.d, f.m):
                self.refuse(f, "SP or PC as an operand")
            return self._shift(f, kind, k)
        elif bad(f.m) or name in ('add', 'sub') and f.n == f.d == 13 and not (kind == '' or kind == 'lsl' and k <= 3):
            refused = True
        if refused:
            self.refuse(f, "SP or PC as an operand")
        return self._alu(f, name, REG[f.m] + ('' if not kind else ', rrx' if kind == 'rrx' else f", {kind} #{k}"), kind, k)

    def shift_reg(self, f, kind):
        """Rd = Rn shifted by the low byte of Rm.  A count of 0 leaves the carry alone."""
        if f.size == 2:
            f.n = f.d
        self.no_registers(f, f.d, f.n, f.m)
        S = not f.it if f.S is None else f.S
        value, carry = {'lsl': ('x << s & M', 'x << s >> 32 & 1'),
                        'lsr': ('x >> s', 'x >> s - 1 & 1'),
                        'asr': ('x >> s & M', 'x >> s - 1 & 1'),
                        'ror': ('(x >> (s & 31) | x << 32 - (s & 31)) & M', 'r >> 31')}[kind]
        return self._build(f, kind + ('s' if S else ''), f"{REG[f.d]}, {REG[f.n]}, {REG[f.m]}",
                           f"x = {SIGNED.format('n') if kind == 'asr' else 'R[n]'}; s = R[m] & 255; r = {value}", 'R[d] = r',
                           *(('F[0] = r >> 31; F[1] = r == 0', f'if s: F[2] = {carry}') if S else ()), NEXT)

    def address(self, f, scale):                          # ADR
                                                          # ADR 명령
        if f.size == 4:
            self.no_registers(f, f.d)
        value = (f.pc4 & ~3) + f.i * scale & M
        return self._build(f, 'adr', f"{REG[f.d]}, {value:#010x}", 'R[d] = k', NEXT, k=value)

    def add_sp(self, f, name):                            # ADD Rd, SP, #imm8 * 4; ADD or SUB SP, #imm7 * 4
                                                          # ADD Rd, SP, #imm8 * 4와 ADD 또는 SUB SP, #imm7 * 4
        f.S, f.n = 0, 13
        if f.code >> 12 == 11:
            f.d = 13
        return self._alu(f, name, f"#{f.i * 4}", 'const', f.i * 4)

    def move_half(self, f, name):                         # j is i:imm3:imm8, below imm4
                                                          # j는 imm4 아래의 i:imm3:imm8이다.
        self.no_registers(f, f.d)
        value = f.i << 12 | f.j
        if name == 'movw':
            return self._build(f, name, f"{REG[f.d]}, #{value}", 'R[d] = k', NEXT, k=value)
        return self._build(f, name, f"{REG[f.d]}, #{value}", 'R[d] = R[d] & 0xFFFF | k', NEXT, k=value << 16)

    def extend(self, f, name):                            # SXTB, SXTH, UXTB, UXTH, the 32-bit ones after a rotation
                                                          # SXTB, SXTH, UXTB, UXTH 중 32비트 명령은 회전 뒤에 적용한다.
        k = getattr(f, 'k', 0) * 8
        if f.size == 4:
            self.no_registers(f, f.d, f.m)
        width, sign = ('0xFF', '0x80') if name[-1] == 'b' else ('0xFFFF', '0x8000')
        value = f"({'R[m]' if not k else '(R[m] >> k | R[m] << 32 - k)'} & {width})"
        value = f"({value} ^ {sign}) - {sign} & M" if name[0] == 's' else value
        return self._build(f, name, f"{REG[f.d]}, {REG[f.m]}" + (f", ror #{k}" if k else ''), 'R[d] = ' + value, NEXT, k=k)

    def rev(self, f, name):                               # REV, REV16, REVSH, RBIT, CLZ
                                                          # REV, REV16, REVSH, RBIT, CLZ 명령
        if f.size == 4:
            if f.n != f.m:
                self.refuse(f, "the two fields for Rm differ")
            self.no_registers(f, f.d, f.m)
        value = {'rev': '(x & 0xFF) << 24 | (x & 0xFF00) << 8 | x >> 8 & 0xFF00 | x >> 24',
                 'rev16': '(x & 0x00FF00FF) << 8 | x >> 8 & 0x00FF00FF',
                 'revsh': '(((x & 0xFF) << 8 | x >> 8 & 0xFF) ^ 0x8000) - 0x8000 & M',
                 'rbit': 'int(format(x, "032b")[::-1], 2)', 'clz': '32 - x.bit_length()'}[name]
        return self._build(f, name, f"{REG[f.d]}, {REG[f.m]}", 'x = R[m]', 'R[d] = ' + value, NEXT)

    def extract(self, f, name):                           # SBFX, UBFX: k is the width - 1, i the lowest bit
                                                          # SBFX, UBFX에서 k는 폭 - 1, i는 최하위 비트다.
        self.no_registers(f, f.d, f.n)
        if f.i + f.k > 31:
            self.refuse(f, "a bit field beyond bit 31")
        sign = 1 << f.k
        value = 'R[n] >> k & mask' if name == 'ubfx' else '((R[n] >> k & mask) ^ c) - c & M'
        return self._build(f, name, f"{REG[f.d]}, {REG[f.n]}, #{f.i}, #{f.k + 1}", 'R[d] = ' + value, NEXT,
                           k=f.i, c=sign, mask=2 * sign - 1)

    def insert(self, f):                                  # BFI, BFC: k is the highest bit, i the lowest one
                                                          # BFI, BFC에서 k는 최상위 비트, i는 최하위 비트다.
        if bad(f.d) or f.n == 13:
            self.refuse(f, "SP or PC as an operand")
        if f.k < f.i:
            self.refuse(f, "a bit field that ends before it begins")
        width = f.k - f.i + 1
        mask = (1 << width) - 1 << f.i
        if f.n == 15:
            return self._build(f, 'bfc', f"{REG[f.d]}, #{f.i}, #{width}", 'R[d] &= mask', NEXT, mask=mask ^ M)
        return self._build(f, 'bfi', f"{REG[f.d]}, {REG[f.n]}, #{f.i}, #{width}", 'R[d] = R[d] & ~mask | R[n] << k & mask', NEXT,
                           k=f.i, mask=mask)

    def saturate(self, f, name):                          # SSAT, USAT: k holds the number of bits, s the kind of shift
                                                          # SSAT, USAT에서 k는 비트 수, s는 시프트 종류다.
        self.no_registers(f, f.d, f.n)
        count = f.i
        bits = f.k + 1 if name == 'ssat' else f.k
        lowest, highest = (-1 << bits - 1, (1 << bits - 1) - 1) if name == 'ssat' else (0, (1 << bits) - 1)
        value = SIGNED.format('n')
        if f.s:
            value += ' >> k'
        elif count:
            value = '((R[n] << k & M ^ 0x80000000) - 0x80000000)'
        shift = f", {'asr' if f.s else 'lsl'} #{count}" if count else ''
        return self._build(f, name, f"{REG[f.d]}, #{bits}, {REG[f.n]}{shift}", 'x = ' + value,
                           'if x < lo: x = lo; F[4] = 1', 'elif x > hi: x = hi; F[4] = 1', 'R[d] = x & M', NEXT,
                           k=count, lo=lowest, hi=highest)

    # ---- multiply and divide ------------------------------------------------------------------------------------
    # 곱셈과 나눗셈

    def multiply(self, f):                                # MULS Rdm, Rn, Rdm sets N and Z only
                                                          # MULS Rdm, Rn, Rdm은 N과 Z만 설정한다.
        if f.size == 2:
            f.m = f.d
        self.no_registers(f, f.d, f.n, f.m)
        S = f.size == 2 and not f.it
        return self._build(f, 'muls' if S else 'mul', f"{REG[f.d]}, {REG[f.n]}, {REG[f.m]}", 'R[d] = r = R[n] * R[m] & M',
                           *(('F[0] = r >> 31; F[1] = r == 0',) if S else ()), NEXT)

    def accumulate(self, f, name, line):                  # MLA, MLS
                                                          # MLA, MLS 명령
        self.no_registers(f, f.d, f.n, f.m, f.a)
        return self._build(f, name, ', '.join(REG[r] for r in (f.d, f.n, f.m, f.a)), line, NEXT, cycles=2)

    def multiply_long(self, f, name, cycles):             # t is RdLo, d is RdHi
                                                          # t는 RdLo, d는 RdHi다.
        self.no_registers(f, f.t, f.d, f.n, f.m)
        if f.t == f.d:
            self.refuse(f, "the same register for both halves of the result")
        product = f"{SIGNED.format('n')} * {SIGNED.format('m')}" if name[0] == 's' else 'R[n] * R[m]'
        return self._build(f, name, ', '.join(REG[r] for r in (f.t, f.d, f.n, f.m)),
                           f"x = {product}{' + (R[d] << 32 | R[t])' if name.endswith('lal') else ''}",
                           'R[t] = x & M; R[d] = x >> 32 & M', NEXT, cycles=cycles)

    def divide(self, f, name):                            # rounds towards zero; -2**31 / -1 is -2**31
                                                          # 0 쪽으로 버린다. -2**31 / -1은 -2**31이다.
        self.no_registers(f, f.d, f.n, f.m)
        first, second = (SIGNED.format('n'), SIGNED.format('m')) if name == 'sdiv' else ('R[n]', 'R[m]')
        quotient = 'x // y' if name == 'udiv' else '(x // y if (x < 0) == (y < 0) else -(-x // y)) & M'
        return self._build(f, name, f"{REG[f.d]}, {REG[f.n]}, {REG[f.m]}", f'x = {first}; y = {second}',
                           f'R[d] = {quotient} if y else cpu._divide_by_zero()', NEXT, cycles=12)

    # ---- load and store -----------------------------------------------------------------------------------------
    # 로드와 저장

    def _load(self, f, name, address, text, before='', after='', user=False, k=0):
        """LDR and its relatives into Rt.  before / after: lines around the access, which use a as the address."""
        size, suffix = SIZES[name[-1]], 't' if user else ''
        call = (self.user_read if user else self.read)[size]
        if f.t == 15 and size < 4:
            return self._preload(f, name, text)
        if f.t == 13 and size < 4:
            self.refuse(f, "SP as the destination of a load of less than a word")
        lines, value = [before] if before else [], f'call({address})'
        if name[3:4] == 's':
            sign = 0x80 if size == 1 else 0x8000
            value = f'({value} ^ {sign}) - {sign} & M'
        if f.t != 15:
            if f.t == 13:
                value += ' & 0xFFFFFFFC'
            lines += [f'v = {value}', after, 'R[t] = v', NEXT] if after else [f'R[t] = {value}', NEXT]
            return self._build(f, name + suffix, f"{REG[f.t]}, {text}", *lines, cycles=2, call=call, k=k)
        self.ends_block(f)
        lines += [f'x = {address}', 'if x & 3: cpu._unpredictable("LDR PC from an address that is no multiple of 4")',
                  'x = call(x)', *([after] if after else []), *JUMP]
        return self._build(f, name, f"pc, {text}", *lines, cycles=2 + LOAD_REFILL, call=call, k=k)

    def _preload(self, f, name, text):
        """Loads of less than a word into the PC are hints: PLD, PLI and unallocated ones.  They do nothing."""
        literal, indexed = f.n == 15, f.code >> 16 & 0x80 == 0 and f.code & 0x800
        if indexed and not literal and f.code >> 8 & 7 != 4 or literal and name == 'ldrh':
            self.refuse(f, "a preload with an addressing mode that it does not have")
        if not indexed and not literal and not f.code >> 16 & 0x80:
            self.no_registers(f, f.m)
        hint = {'ldrb': 'pld', 'ldrsb': 'pli'}.get(name, 'unallocated_hint')
        return self._build(f, hint, text, NEXT)

    def _store(self, f, name, address, text, before='', after='', user=False, k=0):
        size = SIZES[name[-1]]
        if f.size == 4 and (f.t == 15 or f.t == 13 and size < 4):
            self.refuse(f, "PC as the register that is stored, or SP in a store of less than a word")
        return self._build(f, name + ('t' if user else ''), f"{REG[f.t]}, {text}", *([before] if before else []),
                           f'call({address}, R[t])', *([after] if after else []), NEXT, cycles=2,
                           call=(self.user_write if user else self.write)[size], k=k)

    def _imm(self, access, f, name, scale):
        if f.code >> 12 == 9:
            f.n = 13
        k = f.i * scale
        return access(f, name, 'R[n] + k & M' if k else 'R[n]', f"[{REG[f.n]}{f', #{k}' if k else ''}]", k=k)

    def load_imm(self, f, name, scale):
        return self._imm(self._load, f, name, scale)

    def store_imm(self, f, name, scale):
        return self._imm(self._store, f, name, scale)

    def _reg(self, access, f, name):
        k = getattr(f, 'k', 0)
        if f.size == 4 and (name[0] == 's' or f.t != 15 or name == 'ldr'):        # the hints look for themselves
            # 힌트는 직접 확인한다.
            self.no_registers(f, f.m)
        return access(f, name, 'R[n] + (R[m] << k) & M' if k else 'R[n] + R[m] & M',
                      f"[{REG[f.n]}, {REG[f.m]}{f', lsl #{k}' if k else ''}]", k=k)

    def load_reg(self, f, name):
        return self._reg(self._load, f, name)

    def store_reg(self, f, name):
        return self._reg(self._store, f, name)

    def load_literal(self, f, name, scale):
        f.n = 15
        offset = f.i * scale * (1 if f.size == 2 or f.U else -1)
        address = (f.pc4 & ~3) + offset & M
        return self._load(f, name, 'k', f"[pc, #{offset}] ; {address:#010x}", k=address)

    def _indexed(self, access, f, name):
        """8-bit offset, added or subtracted, before (P) or after the access, with the base updated (W) or not."""
        if not (f.P or f.W):
            return self.undefined(f)
        k, base = f.i if f.U else -f.i, REG[f.n]
        if f.P and f.U and not f.W:                       # LDRT, STRT: the rights of unprivileged code
                                                          # LDRT, STRT에는 비특권 코드의 권한을 적용한다.
            self.no_registers(f, f.t)
            return access(f, name, 'R[n] + k & M', f"[{base}{f', #{k}' if k else ''}]", user=True, k=k)
        amount = f"#{'-' if not f.U else ''}{f.i}"
        if not f.W:
            return access(f, name, 'R[n] + k & M', f"[{base}, {amount}]", k=k)
        if f.n == f.t and not (f.t == 15 and name[-1] != 'r'):
            self.refuse(f, "the base register is updated and loaded or stored")
        mask = 'M' if f.n != 13 else '0xFFFFFFFC'
        if f.P:
            return access(f, name, 'a', f"[{base}, {amount}]!", 'a = R[n] + k & M', f'R[n] = a & {mask}', k=k)
        return access(f, name, 'a', f"[{base}], {amount}", 'a = R[n]', f'R[n] = a + k & {mask}', k=k)

    def load_indexed(self, f, name):
        return self._indexed(self._load, f, name)

    def store_indexed(self, f, name):
        return self._indexed(self._store, f, name)

    def dual(self, f, name, P, W=None):                   # LDRD, STRD
                                                          # LDRD, STRD 명령
        W = f.W if W is None else W
        k, amount = (4 * f.i, '#') if f.U else (-4 * f.i, '#-')
        self.no_registers(f, f.t, f.u)
        load, registers = name == 'ldrd', f"{REG[f.t]}, {REG[f.u]}"
        if W and f.n in (f.t, f.u) or load and f.t == f.u or f.n == 15 and (W or not load):
            self.refuse(f, "a combination of registers that it does not take")
        access = 'R[t], R[u] = call(a, 2)' if load else 'call(a, regs)'
        call, regs = self.load_words if load else self.store_words, (f.t, f.u)
        if f.n == 15:
            address = f.pc4 + k & M
            if f.pc4 & 3:
                self.refuse(f, "LDRD (literal) at an address that is no multiple of 4")
            return self._build(f, name, f"{registers}, [pc, {amount}{4 * f.i}] ; {address:#010x}", 'R[t], R[u] = call(k, 2)', NEXT,
                               cycles=3, call=call, k=address)
        text = f"[{REG[f.n]}, {amount}{4 * f.i}]" if P else f"[{REG[f.n]}], {amount}{4 * f.i}"
        lines = ['a = R[n] + k & M' if P else 'a = R[n]', access, *(['R[n] = a' if P else 'R[n] = a + k & M'] if W else []), NEXT]
        return self._build(f, name, f"{registers}, {text}{'!' if P and W else ''}", *lines, cycles=3, call=call, regs=regs, k=k)

    def push(self, f):
        f.r = f.r & 0xFF | (f.r & 0x100) << 6
        f.n = 13
        return self.multiple(f, 'stmdb')

    def pop(self, f):
        f.r = f.r & 0xFF | (f.r & 0x100) << 7
        f.n = 13
        return self.multiple(f, 'ldmia')

    def multiple(self, f, name):
        """LDM, STM, PUSH, POP: after (ia) or before (db) the base address, with the base updated or not."""
        n, regs, load = f.n, tuple(i for i in range(16) if f.r >> i & 1), name[0] == 'l'
        size = 4 * len(regs)
        if f.size == 2:                                   # the 16-bit LDM updates a base that it does not load
                                                          # 16비트 LDM은 직접 로드하지 않는 기준 레지스터를 갱신한다.
            W = not (load and n in regs)
            wrong = not regs
        else:
            W = f.W
            wrong = n == 15 or len(regs) < 2 or 13 in regs or 15 in regs and (not load or 14 in regs) or W and n in regs
        if wrong:
            self.refuse(f, "a register list or a base register that it does not take")
        up = name.endswith('ia')
        operands = f"{REG[n]}{'!' if W else ''}, {{{', '.join(REG[r] for r in regs)}}}"
        if n == 13 and W and name in ('stmdb', 'ldmia'):
            name, operands = 'pop' if load else 'push', operands[5:]
        update = [f"R[n] = a{' + k & M' if up else ''}"] if W else []
        start, cycles = 'a = R[n]' if up else 'a = R[n] - k & M', 1 + len(regs)
        if not load:
            return self._build(f, name, operands, start, 'call(a, regs)', *update, NEXT, cycles=cycles,
                               call=self._continuable(f, self.store_words, regs), regs=regs, k=size)
        if 15 not in regs:
            return self._build(f, name, operands, start, 'for r, x in zip(regs, call(a, c)): R[r] = x', *update, NEXT,
                               cycles=cycles, call=self._continuable(f, self.load_words, regs), regs=regs, k=size, c=len(regs))
        self.ends_block(f)
        return self._build(f, name, operands, start, '*v, x = call(a, c)', 'for r, y in zip(regs, v): R[r] = y', *update, *JUMP,
                           cycles=cycles + REFILL, call=self._continuable(f, self.load_words, regs), regs=regs[:-1], k=size,
                           c=len(regs))

    def load_exclusive(self, f, size):
        if bad(f.t) or f.n == 15:
            self.refuse(f, "SP or PC as an operand")
        k = 4 * f.i
        return self._build(f, 'ldrex' + {1: 'b', 2: 'h', 4: ''}[size], f"{REG[f.t]}, [{REG[f.n]}{f', #{k}' if k else ''}]",
                           'R[t] = cpu._load_exclusive(R[n] + k & M, c, call)', NEXT, cycles=2, call=self.read[size], c=size, k=k)

    def store_exclusive(self, f, size):
        if bad(f.d, f.t) or f.n == 15 or f.d in (f.n, f.t):
            self.refuse(f, "a combination of registers that it does not take")
        k = 4 * f.i
        return self._build(f, 'strex' + {1: 'b', 2: 'h', 4: ''}[size],
                           f"{REG[f.d]}, {REG[f.t]}, [{REG[f.n]}{f', #{k}' if k else ''}]",
                           'R[d] = cpu._store_exclusive(R[n] + k & M, c, call, R[t])', NEXT,
                           cycles=2, call=self.write[size], c=size, k=k)

    def clrex(self, f):
        return self._build(f, 'clrex', '', 'cpu._exclusive = False', NEXT)

    # ---- branches -----------------------------------------------------------------------------------------------
    # 분기

    def _target(self, f, bits):
        """The target of a branch with an offset of this many bits, sign included.  In the encodings of 25 bits J1 and J2 are
        stored inverted if the sign is 0, in those of 21 bits they are not (and stand in the other order)."""
        offset = f.i * 2
        if bits == 25:
            offset |= (~(f.j ^ f.s) & 1) << 23 | (~(f.k ^ f.s) & 1) << 22 | f.s << 24
        elif bits == 21:
            offset |= f.s << 20 | f.k << 19 | f.j << 18
        sign = 1 << bits - 1
        return f.pc4 + (offset ^ sign) - sign & M

    def branch_if(self, f, bits):
        self.not_in_block(f)
        target = self._target(f, bits)
        return self._build(f, 'b' + COND[f.c], f"{target:#010x}", f'if {TEST[f.c]}:', ' R[15] = k', f' return {REFILL}', NEXT,
                           k=target)

    def branch(self, f, name, bits):                      # B, BL
                                                          # B, BL 명령
        self.ends_block(f)
        target = self._target(f, bits)
        return self._build(f, name, f"{target:#010x}", *(('R[14] = c',) if name == 'bl' else ()), 'R[15] = k',
                           cycles=1 + REFILL, k=target, c=f.next | 1)

    def branch_reg(self, f, name):                        # BX, BLX
                                                          # BX, BLX 명령
        self.ends_block(f)
        if name == 'blx':
            if f.m == 15:
                self.refuse(f, "BLX PC")
            return self._build(f, name, REG[f.m], 'x = R[m]', 'R[14] = c', 'R[15] = x & 0xFFFFFFFE',
                               'if not x & 1: cpu.thumb = 0; cpu.attn = True', cycles=1 + REFILL, c=f.next | 1)
        return self._build(f, name, REG[f.m], 'x = k' if f.m == 15 else 'x = R[m]', *JUMP, cycles=1 + REFILL, k=f.pc4)

    def compare_branch(self, f, name):                    # CBZ, CBNZ
                                                          # CBZ, CBNZ 명령
        self.not_in_block(f)
        target = f.pc4 + 2 * f.i & M
        return self._build(f, name, f"{REG[f.n]}, {target:#010x}", 'if R[n]:' if name == 'cbnz' else 'if not R[n]:',
                           ' R[15] = k', f' return {REFILL}', NEXT, k=target)

    def table_branch(self, f, size):                      # TBB, TBH
                                                          # TBB, TBH 명령
        self.no_registers(f, f.m)
        if f.n == 13:
            self.refuse(f, "SP as the base register")
        self.ends_block(f)
        name, index = ('tbb', 'R[m]') if size == 1 else ('tbh', '2 * R[m]')
        return self._build(f, name, f"[{REG[f.n]}, {REG[f.m]}{', lsl #1' if size == 2 else ''}]",
                           f"R[15] = k + 2 * call({'k' if f.n == 15 else 'R[n]'} + {index} & M) & M",
                           cycles=3 + LOAD_REFILL, call=self.read[size], k=f.pc4)

    # ---- system -------------------------------------------------------------------------------------------------
    # 시스템

    def it(self, f):
        """If-Then: the next one to four instructions run under a condition."""
        self.not_in_block(f)
        if f.c == 15 or f.c == 14 and f.i.bit_count() != 1:
            self.refuse(f, "a condition that IT does not have")
        length = 4 - (f.i & -f.i).bit_length() + 1
        rest = ''.join('t' if f.i >> 3 - i & 1 == f.c & 1 else 'e' for i in range(length - 1))
        return self._build(f, 'it' + rest, (COND + ('al',))[f.c], 'R[15] = k', k=f.next | (f.c << 4 | f.i) << 32)

    def hint(self, f):
        """NOP, YIELD, WFE, WFI, SEV and DBG; unallocated ones are NOPs."""
        action = {2: 'cpu._wfe()', 3: 'cpu._wfi()', 4: 'cpu._sev()'}.get(f.i)
        name = {0: 'nop', 1: 'yield', 2: 'wfe', 3: 'wfi', 4: 'sev'}.get(f.i)
        if name is None:
            name = f"dbg #{f.i & 15}" if f.size == 4 and f.i >> 4 == 15 else f"nop {{{f.i}}}"
        return self._build(f, name, '', *([action] if action else []), NEXT)

    def barrier(self, f, name):
        if name == 'isb':
            self.not_in_block(f)
        return self._build(f, name, '' if f.i == 15 else f"#{f.i}", NEXT, cycles=1 + REFILL if name == 'isb' else 1)

    def cps(self, f):                                     # i: disable; k: the masks, 2 = PRIMASK, 1 = FAULTMASK
                                                          # i는 비활성화, k는 마스크다. 2는 PRIMASK, 1은 FAULTMASK다.
        self.not_in_block(f)
        if not f.k:
            self.refuse(f, "CPS without a mask")
        return self._build(f, 'cpsid' if f.i else 'cpsie', ('', 'f', 'i', 'if')[f.k], 'cpu._cps(c, k)', NEXT, cycles=2, k=f.k, c=f.i)

    def mrs(self, f):
        if bad(f.d) or f.i not in SPECIAL:
            self.refuse(f, "MRS of an unallocated register, or to SP or PC")
        return self._build(f, 'mrs', f"{REG[f.d]}, {SPECIAL[f.i]}", 'R[d] = cpu._mrs(k)', NEXT, cycles=2, k=f.i)

    def msr(self, f):                                     # k is the mask: 2 writes the flags, the others are of the DSP extension
                                                          # k는 마스크다. 2는 플래그를 쓰고 나머지는 DSP 확장에 속한다.
        if bad(f.n) or f.i not in SPECIAL or f.k != 2:
            self.refuse(f, "MSR to an unallocated register, from SP or PC, or to the GE flags")
        return self._build(f, 'msr', f"{SPECIAL[f.i]}, {REG[f.n]}", 'cpu._msr(k, R[n])', NEXT, cycles=2, k=f.i)

    def svc(self, f):
        return self._build(f, 'svc', f"#{f.i}", NEXT, 'cpu._svc()')

    def bkpt(self, f):                                    # ignores the condition of an IT block
                                                          # IT 블록의 조건을 무시한다.
        return self._build(f, 'bkpt', f"#{f.i}", 'cpu._bkpt(k)', NEXT, always=True, k=f.i)

    def udf(self, f):
        return self._build(f, 'udf', f"#{f.i}", 'cpu._usage_fault(k, c)', k=f"UDF #{f.i}", c=UNDEFINSTR)

    def coprocessor(self, f):
        return self._build(f, f".inst {self._word(f)}", "; coprocessor", 'cpu._usage_fault(k, c)', c=NOCP,
                           k=f"coprocessor instruction {self._word(f)}: the Cortex-M3 has no coprocessor and no FPU")
