"""Random C functions whose result is defined by the language, for the comparison of the core with the host.

Every function may use integers of all widths, 64-bit ones included, shifts, bit fields, structures passed and returned by
value, switches, division, unaligned access through memcpy(), loops and recursion.  Built with -fwrapv there is no
undefined behaviour: shift counts are masked, divisors are positive and not zero, indices are masked, every variable has a
value, and an expression has no side effect that another part of it could see.  A bit field wider than an int is read with
a cast: GCC computes in its exact width, clang in its declared type.
"""

TYPES = {f"{'' if signed else 'u'}int{bits}_t": (bits, signed) for bits in (8, 16, 32, 64) for signed in (True, False)}
LITERALS = ('0', '1', '3', '-1', '-7', '0x80', '0xffu', '0x8000', '0xffffu', '0x7fffffff', '0x80000000u', '0xffffffffu', '0x00ff00ffu',
            '0xab00ab00u', '0x5a5a5a5au', '0x3fc00u', '4095', '4096', '0x123456789all', '0xfedcba9876543210ull', '0x8000000000000000ull')
CALLS = 10                                          # per function
                                                    # 함수당 개수


class Shape:
    """A structure type: plain members, an array, bit fields."""

    def __init__(self, rng, number):
        self.name, self.members, lines = f"struct s{number}", [], []
        self.cast = {}                              # of the wide bit fields
                                                    # 폭이 넓은 비트 필드의 값
        for i in range(rng.randrange(1, 4)):
            kind = rng.choice(list(TYPES))
            self.members.append(f"m{i}")
            lines.append(f"{kind} m{i};")
        for i in range(rng.randrange(2, 6)):
            wide = rng.random() < 0.2
            width = rng.randrange(1, 60 if wide else 32)
            kind = rng.choice(('uint64_t', 'int64_t') if wide else ('uint32_t', 'int32_t'))
            self.members.append(f"b{i}")
            self.cast[f"b{i}"] = f"({kind})" if wide else ''
            lines.append(f"{kind} b{i} : {width};")
        rng.shuffle(lines)
        self.size = rng.choice((2, 4, 8))
        lines.append(f"{rng.choice(list(TYPES))} v[{self.size}];")
        self.text = f"{self.name} {{ {' '.join(lines)} }};"


class Function:
    def __init__(self, rng, number, shapes, earlier):
        self.rng, self.name, self.earlier = rng, f"f{number}", earlier
        self.shape = rng.choice(shapes)
        self.recursive = rng.random() < 0.3
        self.types = {f"p{i}": rng.choice(list(TYPES)) for i in range(rng.randrange(2, 6))}
        self.parameters = list(self.types.values())
        self.loops = 0
        self.result = rng.choice(list(TYPES))
        head = ', '.join(['uint32_t depth', f"{self.shape.name} s"] + [f"{kind} {name}" for name, kind in self.types.items()])
        self.head = f"static NOINLINE {self.result} {self.name}({head})"
        lines = [f"uint8_t raw[24] = {{{', '.join(str(rng.randrange(256)) for _ in range(24))}}};"]
        for i in range(rng.randrange(1, 4)):
            kind = rng.choice(list(TYPES))
            lines.append(f"{kind} l{i} = ({kind}){self.value(2)};")
            self.types[f"l{i}"] = kind
        for _ in range(rng.randrange(4, 10)):
            lines += self.statement(2)
        if self.recursive:
            some = ', '.join(f"({kind}){self.value(1)}" for kind in self.parameters)
            lines.append(f"if (depth) l0 ^= ({self.types['l0']}){self.name}(depth - 1, s, {some});")
        lines.append(f"for (int i = 0; i < 24; i++) l0 = ({self.types['l0']})(l0 * 31u + raw[i]);")
        lines.append(f"return ({self.result})({self.value(2)} + l0);")
        self.text = self.head + '\n{\n' + ''.join(f"    {line}\n" for line in lines) + '}\n'

    def leaf(self):
        kind = self.rng.random()
        if kind < 0.5:
            return self.rng.choice(list(self.types))
        if kind < 0.65:
            member = self.rng.choice(self.shape.members)
            return f"{self.shape.cast.get(member, '')}s.{member}"
        if kind < 0.75:
            return f"s.v[{self.rng.choice(list(self.types))} & {self.shape.size - 1}]"
        if kind < 0.9:
            return self.rng.choice(LITERALS)
        return f"0x{self.rng.getrandbits(32):x}u"

    def value(self, depth):
        """An expression; what it may contain gets smaller with `depth`."""
        rng = self.rng
        if depth <= 0 or rng.random() < 0.12:
            return self.leaf()
        a, kind = self.value(depth - 1), rng.random()
        if kind < 0.36:
            return f"({a} {rng.choice('+-*&|^+-')} {self.value(depth - 1)})"
        if kind < 0.52:
            of = rng.choice(('uint32_t', 'int32_t', 'uint64_t', 'int64_t', 'uint32_t'))
            count = rng.choice((str(rng.randrange(TYPES[of][0])), f"({self.leaf()} & {TYPES[of][0] - 1})"))
            to_left = rng.random() < 0.5
            return f"(({'uint64_t' if TYPES[of][0] == 64 else 'uint32_t'}){a} << {count})" if to_left else f"(({of}){a} >> {count})"
        if kind < 0.6:
            of = rng.choice(('uint32_t', 'int32_t', 'uint64_t', 'int64_t', 'int16_t', 'uint8_t'))
            mask = {8: '0x7f', 16: '0x7fff'}.get(TYPES[of][0], rng.choice(('0x7fffffff', '0xfff', '0x3f')))
            return f"(({of}){a} {rng.choice('/%')} ({of})(({self.leaf()} & {mask}) | 1))"
        if kind < 0.7:
            return f"({a} {rng.choice(('<', '<=', '>', '>=', '==', '!='))} {self.value(depth - 1)})"
        if kind < 0.78:
            return f"({self.leaf()} {rng.choice(('<', '>', '=='))} {self.leaf()} ? {a} : {self.value(depth - 1)})"
        if kind < 0.86:
            return f"({rng.choice(list(TYPES))}){a}"
        if kind < 0.9:
            return f"{rng.choice('~-!')}({a})"
        if kind < 0.93:
            return rng.choice((f"__builtin_clz((uint32_t){a} | 1)", f"__builtin_bswap32((uint32_t){a})", f"((int64_t)(int32_t){a} * (int32_t){self.leaf()})",
                               f"((uint64_t)(uint32_t){a} * (uint32_t){self.leaf()})"))
        if self.earlier and depth > 1 and self.loops == 0:
            other = rng.choice(self.earlier)
            if other.shape is self.shape and not other.recursive:
                return f"{other.name}(0, s, {', '.join(f'({kind}){self.leaf()}' for kind in other.parameters)})"
        return a

    def statement(self, depth):
        rng, kind = self.rng, self.rng.random()
        name = rng.choice(list(self.types))
        if kind < 0.34 or depth == 0:
            return [f"{name} = ({self.types[name]}){self.value(3)};"]
        if kind < 0.44:
            return [f"s.{rng.choice(self.shape.members)} {rng.choice(('=', '+=', '^=', '-='))} {self.value(2)};"]
        if kind < 0.52:
            return [f"s.v[({self.leaf()}) & {self.shape.size - 1}] = {self.value(2)};"]
        if kind < 0.68:                             # an access to an address of any alignment
                                                    # 어떤 정렬의 주소든 접근한다.
            of = rng.choice(('uint16_t', 'int16_t', 'uint32_t', 'int32_t', 'uint64_t'))
            at = rng.choice((str(rng.randrange(16)), f"((uint32_t){self.leaf()} & 15)"))
            if rng.random() < 0.5:
                return [f"{{ {of} u = ({of}){self.value(2)}; memcpy(raw + {at}, &u, sizeof u); }}"]
            return [f"{{ {of} u; memcpy(&u, raw + {at}, sizeof u); {name} = ({self.types[name]})(u + {self.leaf()}); }}"]
        if kind < 0.8:
            lines = [f"if ({self.value(2)}) {{"] + self.indented(depth) + (["} else {"] + self.indented(depth) if rng.random() < 0.5 else [])
            return lines + ["}"]
        if kind < 0.9 and self.loops < 2:
            self.loops += 1
            counter = f"i{self.loops}"
            lines = [f"for (int {counter} = 0; {counter} < {rng.randrange(1, 7)}; {counter}++) {{"] + self.indented(depth)
            self.loops -= 1
            return lines + ["}"]
        first, lines = rng.randrange(20), [f"switch ((uint32_t)({self.value(1)}) % {rng.choice((5, 9, 40))}u) {{"]
        for i in range(rng.randrange(2, 9)):
            lines += [f"case {first + i}:"] + self.indented(0) + (["    break;"] if rng.random() < 0.8 else ["    /* fall through */"])
        return lines + ["default:"] + self.indented(0) + ["    break;", "}"]

    def indented(self, depth):
        return ['    ' + line for _ in range(self.rng.randrange(1, 3)) for line in self.statement(depth - 1 if depth else 0)]


def generate(rng, first, count):
    """(C source of a program with functions `first` and up, their names)."""
    shapes = [Shape(rng, i) for i in range(3)]
    functions, lines = [], ['#include "out.h"', '#include <string.h>', ''] + [shape.text for shape in shapes] + ['']
    for number in range(first, first + count):
        functions.append(Function(rng, number, shapes, functions))
        lines.append(functions[-1].text)
    lines += ['int test_main(void)', '{', '    uint32_t h, r = 0x2545F491;']
    for function in functions:
        shape = function.shape
        lines += [f"    h = {function.name[1:]};", f"    for (int i = 0; i < {CALLS}; i++) {{", f"        {shape.name} s = {{0}};"]
        lines += [f"        s.{member} = rnd(&r) >> (i & 15);" for member in shape.members]
        arguments = []
        for i, kind in enumerate(function.parameters):
            lines.append(f"        {kind} a{i} = ({kind})(((uint64_t)rnd(&r) << 32 | rnd(&r)) >> ({'i * 13 & 63' if i % 2 else '0'}));")
            arguments.append(f"a{i}")
        lines += [f"        h = mix64(h, (uint64_t){function.name}({'(uint32_t)i % 3' if function.recursive else '0'}, s, {', '.join(arguments)}));",
                  "    }", f"    out_kv(\"{function.name}\", h);"]
    return '\n'.join(lines + ['    return 0;', '}', '']), [function.name for function in functions]
