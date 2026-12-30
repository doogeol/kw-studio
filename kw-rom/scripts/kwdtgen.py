#!/usr/bin/env python3
"""kw-rom: turns the devicetree of a board into C, a list of numbers and a list of sources.

usage: kwdtgen.py --root DIR --in FILE.pp -b DIR [-b DIR ...] --cpu KW_CPU --out DIR

FILE.pp is board.dts after the C preprocessor, with its line markers: they give every error its place, and the list of the
files that were read. -b names the directories of the bindings, the first one with classes.json. --cpu is what the compiler
was told; the cpu nodes must say the same. cmake/kw_dts.cmake calls this program.

Written into --out, each file only when its text changes:
    devicetree_facts.h          one #define per number: for C, assembly and the linker script
    devicetree_generated.h, .c  configuration and device object of every enabled device, and the roles (KW_DEV_*)
    devicetree_generated.cmake  the sources of these devices, the files that were read, the numbers the build needs
The same input gives the same bytes: no date, no absolute path, no loop over a set. An error is one line "file:line: error:
Enn: text" and exit code 1. doc/devicetree.md describes the notation, the bindings and the numbers E01 to E18."""
import argparse
import ast
import json
import operator
import os
import re
from collections import namedtuple
from pathlib import Path

# property, name of the number, least, most, written in hexadecimal; all but kw,coreid-reg are required
# 속성, 수치 이름, 최솟값, 최댓값, 16진수 표기 여부다. kw,coreid-reg를 제외하고 모두 필수다.
ROOT = (('kw,chip-id', 'CHIP_ID', 1, 0xFFFE, True), ('kw,rom-version', 'ROM_VERSION', 1, 0xFFFF, False),
        ('kw,cpu-accept', 'CPU_ACCEPT', 1, 0xFFFFFFFF, True), ('kw,board-id', 'BOARD_ID', 0, 0xFFFF, True))
CPUS = (('kw,reset-hz', 'RESET_HZ', 1000, 0xFFFFFFFF, False), ('kw,poll-cycles', 'POLL_CYCLES', 1, 0xFFFF, False),
        ('kw,loop-cycles', 'LOOP_CYCLES', 1, 0xFFFF, False), ('kw,coreid-reg', 'COREID_REG', 0, 0xFFFFFFFF, True))
MEMORY = (('kw,rom', 'ROM'), ('kw,code-ram', 'CODE_RAM'), ('kw,data-ram', 'DATA_RAM'))
ROLES = (('kw,boot-mmc', 'BOOT_MMC', 'mmc'), ('kw,boot-flash', 'BOOT_FLASH', 'flash'),
         ('kw,recovery-uart', 'RECOVERY_UART', 'serial'), ('kw,watchdog', 'WATCHDOG', 'watchdog'))
# KW_CPU (without its extensions for RISC-V) -> CPU kinds of contract 9.1, bit n = kind n: those that are this CPU, and all
# whose images it can execute
# KW_CPU(RISC-V는 확장 제외)를 규약 9.1의 CPU 종류로 변환한다. 비트 n은 종류 n이며 해당 CPU와 그 CPU가 이미지를 실행할 수 있는
# 모든 종류를 표시한다.
KINDS = {'cortex-m0': (0x2, 0x6), 'cortex-m0plus': (0x6, 0x6), 'cortex-m3': (0x8, 0xE), 'cortex-m4': (0x30, 0x3E),
         'cortex-m7': (0x1C0, 0x1FE), 'riscv': (0x10000, 0x10000)}
FOR_CMAKE = ('ROM_SIZE', 'BOOT_STREAM', 'VECTOR_RELAY', 'NUM_CPUS')
IGNORED = ('model', 'device_type', 'ranges', '#address-cells', '#size-cells')      # accepted without a meaning here
    # 허용하지만 여기서는 의미를 부여하지 않는다
TYPES = {'u8': ('uint8_t ', 0xFF), 'u16': ('uint16_t ', 0xFFFF), 'u32': ('uint32_t ', 0xFFFFFFFF),
         'dev': ('const struct kw_device *', 0)}
U32 = {'type': 'u32'}
# The keys that each kind of entry in a binding file has, with the type of the value.
# 바인딩 파일에서 항목 종류별로 쓰는 키와 값의 타입이다.
NONE = {'compatible': str, 'class': str}
DRIVER = {**NONE, 'driver': str, 'source': str, 'cfg': list, 'defines': list}
CLASS = {'ops': str, 'header': str, 'sources': list, 'cfg': list}
DEFINE = {'prop': str, 'default': int}
FIELD = {**DEFINE, 'name': str, 'type': str, 'reg': int, 'parent': str, 'min': int, 'max': int, 'enum': list}
OPTIONAL = ('defines', 'prop', 'reg', 'parent', 'default', 'min', 'max', 'enum')


OPERATORS = {ast.Add: operator.add, ast.Sub: operator.sub, ast.Mult: operator.mul, ast.Div: operator.floordiv,
             ast.LShift: operator.lshift, ast.RShift: operator.rshift, ast.BitOr: operator.or_, ast.BitAnd: operator.and_,
             ast.Invert: operator.invert, ast.USub: operator.neg, ast.UAdd: operator.pos}


class Error(SystemExit):
    """Not caught, it ends the program with its text and exit code 1."""


def check(right, at, code, text, *values):
    """`at`: a place (file, line), or anything that has one in .where"""
    if not right:
        raise Error('%s:%d: error: %s: %s' % (*getattr(at, 'where', at), code, text % values))


def in_range(number, f):
    return (isinstance(number, int) and f.get('min', 0) <= number <= min(TYPES[f['type']][1], f.get('max', 0xFFFFFFFF))
            and number in f.get('enum', [number]))


def calculate(node):
    """Value of an expression of numbers. The operators and their order are those of C, but C and Python round the quotient of
    a negative number in different directions: such a division is refused."""
    if isinstance(node, ast.BinOp):
        a, b = calculate(node.left), calculate(node.right)
        if isinstance(node.op, ast.Div) and min(a, b) < 0:
            raise ValueError
        return OPERATORS[type(node.op)](a, b)
    return OPERATORS[type(node.op)](calculate(node.operand)) if isinstance(node, ast.UnaryOp) else node.value


# ---- source text -> tree ---------------------------------------------------------------------------------------------
# 소스 텍스트를 트리로 변환
Prop = namedtuple('Prop', 'kind value where')                       # kind: boolean, cells, string, ref
    # 종류는 boolean, cells, string, ref다


class Node:
    def __init__(self, name, where):
        self.name, self.where, self.label, self.props, self.children = name, where, None, {}, {}
        self.binding, self.driver, self.cls = {}, None, None        # a device: its binding, driver and class,
            # 장치의 바인딩, 드라이버와 클래스,
        self.on, self.bus, self.values, self.defines = False, None, [], []      # enabled, node of its bus, its numbers
            # 활성화 여부, 버스 노드와 수치

    def walk(self):
        yield self
        for child in self.children.values():
            yield from child.walk()

    def known(self, names):
        for name, p in self.props.items():
            check(name in names or name in IGNORED, p, 'E06', 'node "%s": unknown property "%s"', self.name, name)

    def get(self, name, kind, optional=False):
        p = self.props.get(name)
        check(p or optional, self, 'E07', 'node "%s": "%s" is missing', self.name, name)
        check(not p or p.kind == kind, p, 'E08', 'node "%s": "%s" is of the wrong kind, not %s', self.name, name, kind)
        return p

    def number(self, name, field, optional=False):
        p = self.get(name, 'cells', optional)
        check(not p or len(p.value) == 1 and in_range(p.value[0], field), p, 'E08',
              'node "%s": "%s" is not one number in the range allowed', self.name, name)
        return p and p.value[0]

    def reg(self, count, optional=False):
        p = self.get('reg', 'cells', optional)
        check(not p or len(p.value) == count and all(in_range(v, U32) for v in p.value), p, 'E08',
              'node "%s": "reg" must be %s', self.name, ('<n>', '<base size>')[count - 1])
        return p.value if p else [None, None]

    def named(self):
        """People read the address in the name of a node, the ROM uses the one in "reg"."""
        p = self.props.get('reg')
        check(not p or self.name.partition('@')[2].lower() == '%x' % p.value[0], p, 'E15',
              'node "%s": "reg" says that its name ends in @%x', self.name, p and p.value[0])


class Parser:
    """The whole text as one string without line markers; `places` says where each of its lines came from."""

    def __init__(self, path, root):
        self.root_dir = os.path.realpath(root)
        lines, self.places, self.inputs, self.pos, wrapper = [], [], [], 0, None
        file, number = self.shown(path), 1
        for line in Path(path).read_text(encoding='utf-8').split('\n'):
            m = re.match(r'#\s+(\d+)\s+"(.*?)"', line)
            if not m:
                lines.append(line)
                self.places.append((file, number))
                number += 1
                continue
            file, number = self.shown(m[2]), int(m[1])
            wrapper = wrapper or file                               # the first file only includes the others
                # 첫 파일은 다른 파일들을 포함하기만 한다
            if file not in (wrapper, *self.inputs) and file[0] != '<':
                self.inputs.append(file)
        self.text, self.tree, self.labels = '\n'.join(lines), Node('/', ([*self.inputs, file][0], 1)), {}
        self.top()
        for p in [p for node in self.tree.walk() for p in node.props.values() if p.kind in ('cells', 'ref')]:
            for value in p.value if p.kind == 'cells' else [p.value]:
                check(isinstance(value, int) or value in self.labels, p, 'E02', 'no node has the label "%s"', value)

    def shown(self, file):
        return file if file[0] == '<' else os.path.relpath(os.path.realpath(file), self.root_dir).replace(os.sep, '/')

    def take(self, pattern):
        """The match when the text goes on like this, blanks left out; else None."""
        self.pos = re.compile(r'\s*').match(self.text, self.pos).end()
        m = re.compile(pattern).match(self.text, self.pos)
        self.pos = m.end() if m else self.pos
        return m

    def here(self):
        self.take('')
        return self.places[self.text.count('\n', 0, self.pos)]

    def need(self, pattern, what):
        where, m = self.here(), self.take(pattern)
        found = '"%s"' % self.text[self.pos:self.pos + 20].split('\n')[0]
        check(m, where, 'E01', 'expected %s, found %s', what, found if found != '""' else 'the end of the text')
        return m

    def labelled(self, where, code):
        name = self.need(r'&(\w+)', '"/ {" or &label')[1]
        check(name in self.labels, where, code, 'no node has the label "%s"', name)
        return self.labels[name]

    def top(self):
        while self.take(r'(/dts-v1/\s*;)?\s*(?=.)'):
            where = self.here()
            if self.take(r'/delete-node/'):
                node = self.labelled(where, 'E17')
                self.need(';', '";"')
                self.delete(next(n for n in self.tree.walk() if node in n.children.values()), node)
            elif self.take(r'/\s*\{'):
                self.body(self.tree, where)
            else:
                node = self.labelled(where, 'E02')
                self.need(r'\{', '"{"')
                self.body(node, where)

    def delete(self, parent, node):
        del parent.children[node.name]
        for gone in node.walk():
            self.labels.pop(gone.label, None)

    def body(self, node, opened):
        while not self.take(r'\}'):
            check(self.take(r'(?=.)'), opened, 'E01', 'node "%s" is not closed', node.name)
            where, word = self.here(), self.take(r'/delete-(node|property)/')
            if word:
                name, among = self.need(r'[\w,.+?#@-]+', 'a name')[0], node.children if word[1] == 'node' else node.props
                self.need(';', '";"')
                check(name in among, where, 'E17', 'node "%s" has no %s "%s"', node.name, word[1], name)
                self.delete(node, among[name]) if word[1] == 'node' else among.pop(name)
                continue
            label = self.take(r'([A-Za-z_]\w*)\s*:')
            name = self.need(r'[\w,.+?#-]+(@[\w,.]+)?', 'a node or a property')
            if self.take(r'\{') or (label or name[1]) and self.need(r'\{', '"{": this is no property'):
                child = node.children.setdefault(name[0], Node(name[0], where))
                if label:
                    owner = self.labels.setdefault(label[1], child)
                    check(owner is child, where, 'E03', 'the label "%s" is on node "%s" already', label[1], owner.name)
                    check(child.label in (None, label[1]), where, 'E01', 'this node has the label "%s" already', child.label)
                    child.label = label[1]
                self.body(child, where)
            else:
                node.props[name[0]] = Prop(*(self.value() if self.take('=') else ('boolean', True)), where)
                self.need(';', '";"')
        self.need(';', '";" after "}"')

    def value(self):
        m = self.take(r'"([^"\n]*)"|&(\w+)')
        if m:
            return ('ref', m[2]) if m[2] else ('string', m[1])
        self.need('<', 'a value: <...>, "text" or &label')
        cells = []
        while not self.take('>'):
            m = self.take(r'&(\w+)')
            cells.append(m[1] if m else self.integer())
        return 'cells', cells

    def integer(self):
        where, start = self.here(), self.pos
        depth = self.need(r'\w+|\(', 'a number, &label or ">"')[0] == '('
        while depth:
            depth += {'(': 1, ')': -1}.get(self.need(r'[^();{}]+|[()]', '")"')[0], 0)
        text, number = self.text[start:self.pos], None
        if '**' not in text and re.fullmatch(r'(0[xX][0-9a-fA-F]+|\d+|<<|>>|[-+*/|&~()]|\s)+', text):
            try:
                number = calculate(ast.parse(' '.join(text.split()), mode='eval').body)
            except (ArithmeticError, AttributeError, LookupError, MemoryError, SyntaxError, ValueError):
                pass
        check(in_range(number, U32), where, 'E04', '"%s" is no integer of 32 bits', text)
        return number


# ---- bindings --------------------------------------------------------------------------------------------------------
# 바인딩
class Bindings:
    """classes: name -> entry of classes.json, in the order of the file; known: compatible -> binding."""

    def __init__(self, dirs, root):
        self.classes, self.known, self.root, self.where, drivers = {}, {}, os.path.realpath(root), None, []
        paths = [os.path.join(p, n) for d in dirs for p, sub, names in os.walk(d) if not sub.sort() for n in sorted(names)]
        for path in [p for p in paths if p.endswith('/classes.json')]:
            for name, c in self.load(path).items():
                self.entry(c, CLASS)
                check(re.fullmatch(r'[a-z][a-z0-9_]*', name) and name not in self.classes and name != 'none',
                      self, 'E18', 'invalid or duplicate class "%s"', name)
                self.classes[name] = c
        self.fields([f for c in self.classes.values() for f in c['cfg']])
        for path in [p for p in paths if p.endswith('.json') and not p.endswith('/classes.json')]:
            b = self.load(path)
            self.entry(b, NONE if b.get('class') == 'none' else DRIVER)
            check(b['compatible'] not in self.known, self, 'E18', 'a second binding for "%s"', b['compatible'])
            self.known[b['compatible']] = b
            if b['class'] == 'none':                                # no driver: a hook needs the address
                # 드라이버가 없다. 훅이 주소를 필요로 한다.
                b['cfg'], b['defines'] = [{'name': 'base', 'type': 'u32', 'reg': 0}], []
                continue
            check(b['class'] in self.classes, self, 'E18', 'class "%s" is not in classes.json', b['class'])
            check(b['driver'] not in drivers and b['cfg'], self, 'E18', '"%s" is named twice or has no cfg', b['driver'])
            drivers.append(b['driver'])
            self.fields(b['cfg'])
            b['defines'] = [{'prop': d} if isinstance(d, str) else d for d in b.get('defines', [])]
            for d in b['defines']:
                self.entry(d, DEFINE)

    def load(self, path):
        self.where = os.path.relpath(os.path.realpath(path), self.root).replace(os.sep, '/'), 1
        try:
            return dict(json.loads(Path(path).read_text(encoding='utf-8')))
        except (OSError, TypeError, ValueError) as error:
            check(False, (self.where[0], getattr(error, 'lineno', 1)), 'E18', 'cannot be read: %s', error)

    def entry(self, entry, keys):
        check(isinstance(entry, dict), self, 'E18', '"%s" is no JSON object', entry)
        for key in [*entry, *keys]:
            check(key in keys, self, 'E18', 'unknown key "%s"', key)
            check(isinstance(entry[key], keys[key]) if key in entry else key in OPTIONAL, self, 'E18',
                  '"%s" is missing or has the wrong type', key)

    def fields(self, cfg):
        """A number comes from a property or from "reg"; a "dev" is the bus the node stands on, "parent" names its class."""
        for f in cfg:
            self.entry(f, FIELD)
            check(f['type'] in TYPES, self, 'E18', 'unknown type "%s"', f['type'])
            source, device = [k for k in ('prop', 'reg', 'parent') if k in f], f['type'] == 'dev'
            check(source == ['parent'] and f['parent'] in self.classes if device else source in (['prop'], ['reg']), self,
                  'E18', '"%s": a number needs "prop" or "reg", a "dev" needs "parent", a class', f['name'])
            check(source != ['reg'] or (f['reg'], f['type']) == (0, 'u32'), self, 'E18', '"reg" is 0, the type u32')
            check('default' not in f or in_range(f['default'], f), self, 'E18', '"%s": impossible default', f['name'])


# ---- tree -> devices and numbers -------------------------------------------------------------------------------------
# 트리에서 장치와 수치 추출
class Board:
    def __init__(self, parser, bindings, cpu):
        self.labels, self.bindings, self.facts, self.places, self.devices = parser.labels, bindings, {}, {}, []
        tree, order = parser.tree, list(bindings.classes)
        chosen, cpus, soc = (tree.children.pop(n, None) or Node(n, tree.where) for n in ('chosen', 'cpus', 'soc'))
        self.numbers(tree, ROOT, ())
        for node in tree.children.values():                         # what is left are memory regions
            # 남은 것은 메모리 영역이다
            node.known(('reg',))
            node.reg(2)
            node.named()
        for node in [chosen, *cpus.children.values(), *tree.children.values()]:
            check(not node.children, node, 'E06', 'node "%s" takes no nodes', node.name)
        chosen.known([row[0] for row in MEMORY + ROLES] + ['kw,boot-media'])
        self.memory(chosen)
        self.cpus(cpus, cpu, tree)
        soc.known(())
        self.collect(soc, None)
        self.on = [d for d in self.devices if d.on and d.driver]
        self.link = sorted(self.on, key=lambda d: order.index(d.cls))
        self.roles(chosen)
        taken = list(tree.children.values())
        for d in [d for d in self.devices if d.on and not d.bus]:
            self.region(d, taken)
        for d, f, value in [(d, *v) for d in self.devices for v in d.values if d.label and v[1] is not None]:
            self.fact(d, ('%s_%s' % (d.label, f['name'])).upper(), value, 'reg' in f)
        for d in self.link:
            self.fact(d, 'HAS_' + d.driver.upper(), 1)
            for prop, value in d.defines:
                self.fact(d, (d.driver + '_' + re.sub(r'\W', '_', prop.replace('kw,', '', 1))).upper(), value)

    def fact(self, at, name, value, hexadecimal=False):
        check(name not in self.facts, at, 'E18', 'KW_DT_%s has two meanings, the first at %s', name, self.places.get(name))
        self.facts[name], self.places[name] = ('0x%08X' if hexadecimal else '%d') % value, '%s:%d' % at.where

    def numbers(self, node, table, others):
        node.known([row[0] for row in table] + list(others))
        for name, fact, least, most, hexadecimal in table:
            value = node.number(name, {**U32, 'min': least, 'max': most}, name == 'kw,coreid-reg')
            if value is not None:
                self.fact(node, fact, value, hexadecimal)

    def memory(self, chosen):
        taken = []
        for name, fact in MEMORY:
            p = chosen.get(name, 'ref', True)
            check(p and 'reg' in self.labels[p.value].props, p or chosen, 'E09', '"%s" names no node with "reg"', name)
            node = self.labels[p.value]
            base, size = self.region(node, taken)
            self.fact(node, fact + '_BASE', base, True)
            self.fact(node, fact + '_SIZE', size, True)

    @staticmethod
    def region(node, taken):
        """The addresses of a memory region or an enabled device. `taken`: the nodes it may not overlap; it joins them."""
        at, (base, size) = node.props['reg'], node.reg(2)
        check(size and not (base | size) & 3 and base + size <= 1 << 32, at, 'E15',
              '"%s" is empty, not aligned to 4 or goes beyond 32 bits', node.name)
        for other in taken:
            start, length = other.reg(2)
            check(base >= start + length or start >= base + size, at, 'E15', '"%s" overlaps "%s"', node.name, other.name)
        taken.append(node)
        return base, size

    def cpus(self, node, cpu, root):
        wanted = 'riscv' if cpu.startswith('rv') else 'arm,' + cpu
        check(node.children, node, 'E16', 'there is no cpu node')
        for i, core in enumerate(node.children.values()):
            core.known(('compatible', 'reg'))
            check(core.reg(1)[0] == i and core.get('compatible', 'string').value == wanted, core, 'E16',
                  'this cpu must have reg = <%d> and be "%s", as KW_CPU of the SoC says', i, wanted)
            core.named()
        self.fact(node, 'NUM_CPUS', len(node.children))
        self.fact(node, 'VECTOR_RELAY', bool(node.get('kw,vector-relay', 'boolean', True)))
        self.numbers(node, CPUS, ('kw,vector-relay',))
        own, executes = KINDS.get(wanted.replace('arm,', ''), (0, 0))
        check(own, node, 'E16', 'contract 9.1 has no CPU kind for "%s"', cpu)
        accept = int(self.facts['CPU_ACCEPT'], 16)
        check(accept & own and not accept & ~executes, root.props['kw,cpu-accept'], 'E16', '"kw,cpu-accept" must have a bit of '
              '0x%X, the kinds of a "%s", and none outside 0x%X, what it executes', own, cpu, executes)
        check(cpu != 'cortex-m0' or 'kw,vector-relay' in node.props, node, 'E16', 'a Cortex-M0 cannot move its vectors: without '
              '"kw,vector-relay" (armv6-m.dtsi) no exception would reach an image')

    def collect(self, parent, bus):
        """All devices below the node `parent`, which are on the bus `bus`; None: directly on that of the CPU."""
        for node in parent.children.values():
            check('compatible' in node.props, node, 'E05', 'node "%s" has no "compatible"', node.name)
            compatible, status = node.get('compatible', 'string').value, node.get('status', 'string', True)
            check(not status or status.value in ('okay', 'disabled'), status, 'E08', '"status" is "okay" or "disabled"')
            node.on, node.bus, b = not status or status.value == 'okay', bus, self.bindings.known.get(compatible, {})
            node.binding, node.driver, node.cls = b, b.get('driver'), b.get('class')
            check(node.cls or not node.on, node, 'E05', 'no binding knows "%s"', compatible)
            self.devices.append(node)
            if node.cls:
                self.read(node, node.on, node.bus, node.binding['defines'])
            self.collect(node, node)

    def read(self, node, on, bus, defines):
        """The numbers of one device. A disabled one may lack some, but what it has must be right."""
        fields = (self.bindings.classes[node.cls]['cfg'] if node.driver else []) + node.binding['cfg']
        node.known(['compatible', 'reg', *(['status'] if node.driver else []), *(f.get('prop') for f in fields + defines)])
        check(not bus or any('parent' in f for f in fields), node, 'E13',
              '"%s" is on a bus, but its driver expects an address of the CPU', node.name)
        check(not on or not node.driver or node.label, node, 'E07', 'device "%s" has no label', node.name)
        check(not on or not bus or bus.on and bus.driver, node, 'E13', '"%s" is on a bus that is not enabled', node.name)
        reg = node.reg(1 if bus else 2, not on)
        check(not bus or not reg[0] or any('reg' in f for f in fields), node.props.get('reg'), 'E08',
              'node "%s": its driver knows only device 0 of a bus', node.name)
        for f in fields:
            value = node.number(f['prop'], f, not on or 'default' in f) if 'prop' in f else reg[0] if 'reg' in f else None
            value = f.get('default') if value is None else value
            check(not on or 'parent' not in f or bus and bus.cls == f['parent'], node, 'E13',
                  '"%s" is not on a bus of class "%s"', node.name, f.get('parent'))
            node.values.append((f, value))
        node.named()
        for e in defines:
            value = node.number(e['prop'], U32, True) if 'default' in e else node.get(e['prop'], 'boolean', True)
            node.defines.append((e['prop'], e.get('default', 0) if value is None else int(value) if 'default' in e else 1))

    def roles(self, chosen):
        used, self.role = [d.bus for d in self.on], {}
        for name, role, cls in ROLES:
            p = chosen.get(name, 'ref', True)
            found = [d for d in self.on if p and d is self.labels[p.value] and d.cls == cls]
            check(found or not p, p, 'E10', '"%s" names no enabled device of class "%s"', name, cls)
            self.role[role] = p and p.value
            used += found
        self.media(chosen)
        for i, d in enumerate(self.on):
            check(d.driver not in [other.driver for other in self.on[:i]], d, 'E11', 'a second device of "%s"', d.driver)
            check(d in used, d, 'E12', 'device "%s" is enabled, but nothing uses it', d.name)

    def media(self, chosen):
        p = chosen.get('kw,boot-media', 'cells')
        media, emmc, nor = p.value, [m for m in p.value if m in (1, 2)], [m for m in p.value if m == 3]
        with_role = [bool(self.role['BOOT_MMC']), bool(self.role['BOOT_FLASH'])]
        check(0 < len(media) == len(emmc + nor) and [len(emmc), len(nor)] == with_role, p, 'E14',
              '"kw,boot-media" is one of 1 and 2 (eMMC) and 3 (NOR), each exactly when the board has a device for it')
        self.fact(p, 'BOOT_MEDIA', sum(m << 8 * i for i, m in enumerate(media)), True)
        for name, value in (('BOOT_EMMC', sum(emmc)), ('BOOT_NOR', len(nor)), ('BOOT_STREAM', self.role['RECOVERY_UART']),
                            ('HAS_WATCHDOG', self.role['WATCHDOG'])):
            self.fact(p, name, value if isinstance(value, int) else bool(value))


# ---- output ----------------------------------------------------------------------------------------------------------
# 출력
def device_handles(board):
    """One list for pointer checks and typed handles. The bus precedes its children in board.on."""
    kinds = board.bindings.classes
    aliases = {role for _, role, _ in ROLES}
    lines = ['#define KW_DT_CLASSES(_visit) ' + ' '.join('_visit(%s, %s)' % (c, c.upper()) for c in kinds)]
    devices = []
    for slot, node in enumerate(board.on, 1):
        name = node.label.upper()
        check(slot <= 255, node, 'E18', 'more than 255 enabled devices')
        check(name not in aliases and name != 'ABSENT', node, 'E18', 'ambiguous device handle "%s"', name)
        aliases.add(name)
        devices.append('_visit(%d, %s, kw_dev_%s)' % (slot, node.cls.upper(), node.label))
        lines.append('#define KW_DT_HANDLE_%s KW_MAKE_HANDLE(%s, %d)' % (name, node.cls, slot))
    lines.append('#define KW_DT_DEVICES(_visit) ' + ' '.join(devices))
    for _, role, cls in ROLES:
        name = board.role[role]
        target = 'KW_DT_HANDLE_' + name.upper() if name else 'KW_MAKE_HANDLE(%s, 0)' % cls
        lines.append('#define KW_DT_HANDLE_%s %s' % (role, target))
    return lines


def outputs(board, inputs):
    """File name -> text."""
    first = 'generated by scripts/kwdtgen.py from %s: do not edit' % next(
        (f for f in inputs if f.endswith('board.dts')), 'the input')
    every = board.bindings.classes
    classes = [(c, e) for c, e in every.items() if any(d.cls == c for d in board.link)]

    def struct(name, fields, inner=''):
        return 'struct %s { %s%s };' % (name, inner, ' '.join('%s%s;' % (TYPES[f['type']][0], f['name']) for f in fields))

    def initial(d):
        text = ['&kw_dev_' + d.bus.label if v is None else ('0x%08X' if 'reg' in f else '%d') % v for f, v in d.values]
        n = len(every[d.cls]['cfg'])
        return '{ %s }' % ', '.join((['{ %s }' % ', '.join(text[:n])] if n else []) + text[n:])

    header = ['#ifndef DEVICETREE_GENERATED_H', '#define DEVICETREE_GENERATED_H', '#include <devicetree_facts.h>',
              '#include <kw/device.h>'] + [struct('kw_%s_cfg' % c, e['cfg']) for c, e in classes if e['cfg']]
    header += [struct(d.driver + '_cfg', d.binding['cfg'], 'struct kw_%s_cfg %s; ' % (d.cls, d.cls) if every[d.cls]['cfg']
                      else '') for d in board.link]
    # The driver definition and the device must see the same table declaration.
    header += ['extern const %s %s_api;' % (every[d.cls]['ops'], d.driver) for d in board.link]
    header += ['extern const struct kw_device kw_dev_%s;' % d.label for d in board.on]
    header += ['#define KW_DEV_%s (&kw_dev_%s)' % (r, label or 'absent') for r, label in board.role.items()]
    header += device_handles(board) + ['#endif']
    code = ['#include <devicetree_generated.h>'] + ['#include <%s>' % e['header'] for _, e in classes]
    for d in board.on:
        code += ['static const struct %s_cfg %s_cfg = %s;' % (d.driver, d.label, initial(d)),
                 'const struct kw_device kw_dev_%s = { &%s_api, &%s_cfg };' % (d.label, d.driver, d.label)]
    lists = {'CLASS_SOURCES': [s for _, e in classes for s in e['sources']],
             'DRIVER_SOURCES': [d.binding['source'] for d in board.link], 'INPUTS': inputs,
             **{name: [board.facts[name]] for name in FOR_CMAKE}}
    return {name: '\n'.join([comment % first, *lines, '']) for name, comment, lines in (
        ('devicetree_facts.h', '/* %s */', ['#define KW_DT_%s %s' % item for item in board.facts.items()]),
        ('devicetree_generated.h', '/* %s */', header), ('devicetree_generated.c', '/* %s */', code),
        ('devicetree_generated.cmake', '# %s', ['set(KW_DT_%s %s)' % (n, ' '.join(v) or '""') for n, v in lists.items()]))}


def generate(root, path, binding_dirs, cpu):
    """File name -> text; Error when something is wrong."""
    parser = Parser(path, root)
    return outputs(Board(parser, Bindings(binding_dirs, root), cpu), parser.inputs)


def main():
    p = argparse.ArgumentParser(description='Turns the devicetree of a board into C, numbers and a list of sources.')
    p.add_argument('-b', dest='bindings', action='append', required=True, help='directory of bindings; may be repeated')
    for flag, text in (('root', 'folder of the project; paths are written relative to it'), ('cpu', 'KW_CPU of the SoC'),
                       ('in', 'board.dts after the C preprocessor'), ('out', 'directory for the four files')):
        p.add_argument('--' + flag, dest=flag.replace('in', 'path'), required=True, help=text)
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    for name, text in generate(a.root, a.path, a.bindings, a.cpu).items():
        path = Path(a.out, name)
        if not path.exists() or path.read_text(encoding='utf-8') != text:
            path.write_text(text, encoding='utf-8')


if __name__ == '__main__':
    main()
