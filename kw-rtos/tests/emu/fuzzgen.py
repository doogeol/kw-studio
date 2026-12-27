"""Generator of random C functions for the differential fuzz test.

A function takes a few integers of random types, computes with local variables and arrays of random
types - arithmetic, bitwise operations, shifts, comparisons, casts, division, loops with small bounds,
array indexing, switch - and returns an integer.  The generated C has no undefined or unspecified
behaviour as long as it is compiled with -fwrapv (signed arithmetic wraps):
  * shift counts are masked to the width of the (explicitly cast) left operand; left shifts are unsigned;
  * divisors are never zero, and never negative (so INT_MIN / -1 cannot happen); array indices are masked;
  * every variable is initialised; expressions have no side effects.
So the host result is a valid oracle for the Cortex-M0 build of the same source.
"""

TYPES = [(f"{'' if signed else 'u'}int{bits}_t", bits, signed) for bits in (8, 16, 32, 64) for signed in (1, 0)]
WIDE = [t for t in TYPES if t[1] >= 32]
CONSTANTS = ("0", "1", "2", "3", "7", "-1", "-2", "0x7f", "0x80", "0xff", "0x100", "0x7fff", "0x8000", "0xffff",
             "0x10000", "0x7fffffff", "0x80000000u", "0xffffffffu", "0x100000000ll", "0x7fffffffffffffffll",
             "0x8000000000000000ull", "0xffffffffffffffffull", "(-128)", "(-32768)", "(-0x7fffffff - 1)")
VECTORS = 12                                      # calls of each function
                                                  # 함수별 호출 횟수
MASK = (1 << 64) - 1


class Rng:
    """xorshift64*: the same seed gives the same program with every Python version."""

    def __init__(self, seed):
        self.state = (seed * 0x9E3779B97F4A7C15 + 0x2545F4914F6CDD1D) & MASK or 1

    def below(self, n):
        x = self.state
        x ^= x >> 12
        x ^= x << 25 & MASK
        x ^= x >> 27
        self.state = x
        return ((x * 0x2545F4914F6CDD1D & MASK) >> 33) % n

    def pick(self, items):
        return items[self.below(len(items))]

    def chance(self, percent):
        return self.below(100) < percent


class Function:
    """One random function; callees are earlier functions without loops that it may call."""

    def __init__(self, rng, index, callees):
        self.rng, self.name, self.callees = rng, f"f{index}", callees
        self.params = [(f"a{i}", rng.pick(TYPES)) for i in range(2 + rng.below(3))]
        self.result = rng.pick(TYPES)
        self.noinline = rng.chance(50)
        self.scalars = [name for name, _ in self.params]      # readable in expressions
                                                              # 식에서 읽을 수 있다.
        self.targets = list(self.params)                      # assignable (name, type)
                                                              # 대입 가능한 (이름, 타입)
        self.arrays = []                                      # (name, type, size)
                                                              # (이름, 타입, 크기)
        self.loops = self.calls = 0
        self.lines = []
        self.body()

    # ---- expressions ----------------------------------------------------------------------------------
    # ---- 식

    def leaf(self):
        rng = self.rng
        kind = rng.below(10)
        if kind < 5:
            return rng.pick(self.scalars)
        if kind < 7 and self.arrays:
            name, _, size = rng.pick(self.arrays)
            return f"{name}[(uint32_t)({rng.pick(self.scalars)}) & {size - 1}]"
        if kind < 9:
            return rng.pick(CONSTANTS)
        return f"0x{rng.below(1 << 32):x}u" if rng.chance(60) else f"0x{rng.below(1 << 62):x}ull"

    def expr(self, depth):
        rng = self.rng
        if depth <= 0 or rng.chance(15):
            return self.leaf()
        a, kind = self.expr(depth - 1), rng.below(100)
        if kind < 30:
            return f"({a} {rng.pick('+-*&|^')} {self.expr(depth - 1)})"
        if kind < 40:
            return f"({a} {rng.pick(('<', '<=', '>', '>=', '==', '!='))} {self.expr(depth - 1)})"
        if kind < 46:
            return f"({a} {rng.pick(('&&', '||'))} {self.expr(depth - 1)})"
        if kind < 54:                                         # left shifts are done unsigned
                                                              # 왼쪽 시프트는 부호 없는 값으로 한다.
            bits = rng.pick((32, 64))
            return f"((uint{bits}_t)({a}) << (({self.expr(depth - 1)}) & {bits - 1}))"
        if kind < 62:
            name, bits, _ = rng.pick(WIDE)
            return f"(({name})({a}) >> (({self.expr(depth - 1)}) & {bits - 1}))"
        if kind < 69:                                         # divisor: 1..64, or odd and of any size
                                                              # 제수는 1~64 또는 크기에 제한이 없는 홀수다.
            name, bits, signed = rng.pick(WIDE)
            b = self.expr(depth - 1)
            b = f"(({b}) & 63) + 1" if rng.chance(40) else f"((uint{bits}_t)({b}) >> {signed}) | 1"
            return f"(({name})({a}) {rng.pick('/%')} ({name})({b}))"
        if kind < 78:
            return f"({rng.pick('-~!')}({a}))"
        if kind < 90:
            return f"(({rng.pick(TYPES)[0]})({a}))"
        if kind < 96 or not self.callees:
            return f"(({a}) ? ({self.expr(depth - 1)}) : ({self.expr(depth - 1)}))"
        callee = rng.pick(self.callees)
        self.calls += 1
        return f"{callee.name}({', '.join(f'({t[0]})({self.expr(depth - 2)})' for _, t in callee.params)})"

    # ---- statements -----------------------------------------------------------------------------------
    # ---- 문장

    def emit(self, indent, text):
        self.lines.append("    " * indent + text)

    def assignment(self, indent):
        rng = self.rng
        if self.arrays and rng.chance(25):
            name, (type_name, _, _), size = rng.pick(self.arrays)
            self.emit(indent, f"{name}[(uint32_t)({self.expr(1)}) & {size - 1}] = ({type_name})({self.expr(2)});")
            return
        name, (type_name, bits, signed) = rng.pick(self.targets)
        kind = rng.below(10)
        if kind < 5:
            self.emit(indent, f"{name} = ({type_name})({self.expr(3)});")
        elif kind < 8:
            self.emit(indent, f"{name} {rng.pick(('+=', '-=', '*=', '&=', '|=', '^='))} ({type_name})({self.expr(2)});")
        elif kind < 9 and not signed:
            self.emit(indent, f"{name} <<= (({self.expr(1)}) & {bits - 1});")       # unsigned: no overflow
                # 부호가 없어 오버플로가 없다.
        else:
            self.emit(indent, f"{name} >>= (({self.expr(1)}) & {bits - 1});")

    def block(self, indent, statements, depth):
        rng = self.rng
        for _ in range(statements):
            kind = rng.below(100)
            if kind < 55 or depth >= 2:
                self.assignment(indent)
            elif kind < 70:
                self.emit(indent, f"if ({self.expr(2)}) {{")
                self.block(indent + 1, 1 + rng.below(2), depth + 1)
                if rng.chance(50):
                    self.emit(indent, "} else {")
                    self.block(indent + 1, 1 + rng.below(2), depth + 1)
                self.emit(indent, "}")
            elif kind < 85:                                   # a loop with a small constant bound
                                                              # 작은 상수로 반복 횟수를 제한한 루프
                name = f"i{self.loops}"
                self.loops += 1
                self.emit(indent, f"for (int32_t {name} = 0; {name} < {1 + rng.below(6)}; {name}++) {{")
                self.scalars.append(name)
                self.block(indent + 1, 1 + rng.below(3), depth + 1)
                self.scalars.remove(name)
                self.emit(indent, "}")
            elif kind < 92:                                   # a loop that runs 0..7 times, depending on data
                                                              # 데이터에 따라 0~7번 실행되는 루프
                name = f"n{self.loops}"
                self.loops += 1
                self.emit(indent, f"for (int32_t {name} = (int32_t)(({self.expr(1)}) & 7); {name} > 0; {name}--) {{")
                self.scalars.append(name)
                self.block(indent + 1, 1 + rng.below(2), depth + 1)
                self.scalars.remove(name)
                self.emit(indent, "}")
            else:
                self.emit(indent, f"switch ((uint32_t)({self.expr(2)}) & 3) {{")
                for case in range(3):
                    self.emit(indent, f"case {case}:")
                    self.block(indent + 1, 1, depth + 1)
                    if rng.chance(80):
                        self.emit(indent + 1, "break;")
                self.emit(indent, "default:")
                self.block(indent + 1, 1, depth + 1)
                self.emit(indent, "}")

    def body(self):
        rng = self.rng
        for i in range(2 + rng.below(4)):                     # locals, initialised from what exists so far
                                                              # 지금까지 있는 값으로 초기화하는 지역 변수
            var_type = rng.pick(TYPES)
            self.emit(1, f"{var_type[0]} v{i} = ({var_type[0]})({self.expr(2)});")
            self.scalars.append(f"v{i}")
            self.targets.append((f"v{i}", var_type))
        for i in range(rng.below(3)):                         # arrays, filled by a loop
                                                              # 루프로 채우는 배열
            elem, size = rng.pick(TYPES), rng.pick((4, 8, 16))
            self.emit(1, f"{elem[0]} t{i}[{size}];")
            self.emit(1, f"for (int32_t i = 0; i < {size}; i++)")
            self.scalars.append("i")
            self.emit(2, f"t{i}[i] = ({elem[0]})({self.expr(2)});")
            self.scalars.remove("i")
            self.arrays.append((f"t{i}", elem, size))
        self.block(1, 3 + rng.below(6), 0)
        terms = [f"(uint64_t)({name}) * {2 * i + 3}u" for i, (name, _) in enumerate(self.targets)]
        terms += [f"(uint64_t)({name}[{rng.below(size)}])" for name, _, size in self.arrays]
        self.emit(1, f"return ({self.result[0]})({' ^ '.join(terms)});")

    def source(self):
        params = ", ".join(f"{t[0]} {name}" for name, t in self.params)
        head = f"static {'NOINLINE ' if self.noinline else ''}{self.result[0]} {self.name}({params})"
        return "\n".join([head, "{"] + self.lines + ["}", ""])

    def driver(self):
        """A function that calls this one with edge values and random values and prints one checksum."""
        lines = [f"static void run_{self.name}(uint32_t *seed)", "{", "    uint32_t h = 0;",
                 f"    for (int k = 0; k < {VECTORS}; k++) {{"]
        lines += [f"        uint64_t x{i} = argument(seed, k, {i});" for i in range(len(self.params))]
        call = ", ".join(f"({t[0]})x{i}" for i, (_, t) in enumerate(self.params))
        lines += [f"        h = mix64(h, (uint64_t){self.name}({call}));", "    }", f'    out_kv("{self.name}", h);', "}", ""]
        return "\n".join(lines)


PROLOGUE = """/* Generated by fuzzgen.py with seed %d - do not edit. */
#include "out.h"

static const uint64_t edges[] = {
    0, 1, 2, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0xffffffff, 0x100000000,
    0x7fffffffffffffff, 0x8000000000000000, 0xffffffffffffffff, 0x5555555555555555, 0x0123456789abcdef,
};

static NOINLINE uint64_t argument(uint32_t *seed, int k, int position)      /* edge values first, then random */
{
    if (k < 5)
        return edges[(uint32_t)(k * 7 + position * 5) %% (sizeof(edges) / sizeof(edges[0]))];
    uint64_t high = rnd(seed);
    uint64_t low = rnd(seed);
    return (high << 32 | low) >> (rnd(seed) %% 60);
}

"""


def generate(seed, first, count):
    """C source of 'count' functions named f<first>.., and their names."""
    rng = Rng(seed)
    functions = []
    for index in range(first, first + count):
        callees = [f for f in functions if not f.loops and not f.calls]
        functions.append(Function(rng, index, callees))
    main = ["int test_main(void)", "{", f"    uint32_t seed = opaque({seed & 0x7FFFFFFF | 1}u);"]
    main += [f"    run_{f.name}(&seed);" for f in functions] + ["    return 0;", "}", ""]
    text = PROLOGUE % seed + "\n".join(f.source() + "\n" + f.driver() for f in functions) + "\n".join(main)
    return text, [f.name for f in functions]
