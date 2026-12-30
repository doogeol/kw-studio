#!/usr/bin/env python3
"""Turns a devicetree into C: the numbers and the device objects of one build of BL1.

  kwdtgen.py --root DIR --in FILE.pp -b dts/bindings [-b DIR ...] --cpu CPU --out GEN_DIR

FILE.pp is the text of a board after the C preprocessor, with its line markers.  doc/devicetree.md describes the notation (a
small subset of devicetree source), the properties and the bindings.  Written into GEN_DIR, only when a text changes:

  devicetree_facts.h          plain "#define" lines for C, assembly and the linker script
  devicetree_generated.h, .c  configuration structures, device objects and the roles of the devices
  devicetree_generated.cmake  driver sources, the files read, the facts the build needs

An error is one line "file:line: error: Enn: text" and the exit status 1.  Nothing is written then.
"""
import argparse
import bisect
import json
import operator
import os
import re
import sys
from pathlib import Path

IGNORED = {'model', 'device_type', 'ranges', '#address-cells', '#size-cells'}
ROLES = (('kw,boot-mmc', 'BOOT_MMC', 'mmc'), ('kw,boot-flash', 'BOOT_FLASH', 'flash'),
         ('kw,recovery-uart', 'RECOVERY_UART', 'serial'), ('kw,watchdog', 'WATCHDOG', 'watchdog'), ('kw,clock', 'CLOCK', 'clock'))
MEDIA_ROLES = {1: 'kw,boot-mmc', 2: 'kw,boot-mmc', 3: 'kw,boot-flash'}      # medium of the boot contract -> role
    # 부팅 규약의 매체별 역할
CPU_NUMBERS = {'kw,clock-hz': 1000, 'kw,poll-cycles': 1, 'kw,loop-cycles': 1, 'kw,cpu-kind': 0}   # least value: no bound becomes 0
    # 최솟값을 두어 어떤 한도도 0이 되지 않게 한다.
DATA_AREA, SHARED_BLOCK = 4096, 48              # bytes at the end and at the start of data RAM (contract 6 and 5)
                                                # 데이터 RAM 끝과 시작 부분의 바이트 수(규약 6과 5)
C_TYPE = {'u8': 'uint8_t ', 'u16': 'uint16_t ', 'u32': 'uint32_t ', 'dev': 'const struct kw_device *'}
HEX = re.compile(r'(_BASE|_SIZE|^CHIP_ID|^CPU_ACCEPT|^BOARD_ID|^CPU_KIND|^BOOT_MEDIA)$')
LEVELS = (('|',), ('&',), ('<<', '>>'), ('+', '-'), ('*', '/'))             # as in C, weakest first
    # C와 같으며 우선순위가 낮은 것부터 나열한다.
OPERATORS = {'|': operator.or_, '&': operator.and_, '<<': operator.lshift, '>>': operator.rshift, '+': operator.add,
             '-': operator.sub, '*': operator.mul, '/': lambda a, b: abs(a) // abs(b) * (1 if a * b >= 0 else -1)}


class DtError(Exception):
    def __init__(self, where, code, text):
        super().__init__('%s:%d: error: %s: %s' % (*where, code, text))


class Node:
    """props: name -> (kind, value, where); kind: 'bool', 'str', 'ref' (a label) or 'cells' (numbers, and labels as text)."""
    def __init__(self, name, parent, where):
        self.name, self.parent, self.where = name, parent, where
        self.label, self.props, self.children, self.binding = None, {}, {}, None

    def walk(self):
        return [self] + [n for child in self.children.values() for n in child.walk()]

    def get(self, prop, kind, count=1, code='E07', needed=True):
        """The value of a property: its text or label, the list of its cells, one number if count is 1; None = not there."""
        if prop not in self.props:
            if needed:
                raise DtError(self.where, code, '%s: %s is missing' % (self.name, prop))
            return None
        found, value, where = self.props[prop]
        if found != kind or kind == 'cells' and (count and len(value) != count or any(isinstance(c, str) for c in value)):
            want = {'cells': '<> with %s number(s)' % (count or 'its'), 'ref': '&label', 'str': '"text"', 'bool': 'without value'}
            raise DtError(where, 'E08', '%s: %s has to be %s' % (self.name, prop, want[kind]))
        return value[0] if kind == 'cells' and count == 1 else value

    def only(self, known):
        for prop, (_, _, where) in self.props.items():
            if prop not in known and prop not in IGNORED:
                raise DtError(where, 'E06', '%s: nobody knows the property %s' % (self.name, prop))

    def enabled(self):
        status = self.get('status', 'str', needed=False)
        if status not in (None, 'okay', 'disabled'):
            raise DtError(self.props['status'][2], 'E08', 'status is "okay" or "disabled"')
        return status != 'disabled'


class Parser:
    """Text to tree.  All reading goes through take(): it skips blanks and matches one pattern at the present place."""
    def __init__(self, text, root_dir):
        self.lines, self.starts, self.files, self.pos, self.labels = [], [], [], 0, {}
        parts, at, where, root_dir = [], 0, ('?', 1), os.path.realpath(root_dir)
        for line in text.splitlines():
            m = re.match(r'#(?:line)? (\d+) "((?:[^"\\]|\\.)*)"', line)
            if m:
                name = re.sub(r'\\(.)', r'\1', m.group(2))
                if os.path.isabs(name) and os.path.realpath(name).startswith(root_dir + os.sep):
                    name = os.path.relpath(os.path.realpath(name), root_dir)
                where = (name.replace(os.sep, '/'), int(m.group(1)))
                if not re.match(r'<|(.*/)?tree\.pp\.in$', where[0]) and where[0] not in self.files:
                    self.files.append(where[0])
                continue
            self.starts.append(at)
            self.lines.append(where)
            parts.append(line)
            at, where = at + len(line) + 1, (where[0], where[1] + 1)
        self.text = '\n'.join(parts)
        self.root = Node('/', None, ((self.files or ['?'])[0], 1))
        while re.compile(r'\s*\S').match(self.text, self.pos):
            self.top()

    def where(self):
        self.pos = re.compile(r'\s*').match(self.text, self.pos).end()
        return self.lines[bisect.bisect_right(self.starts, self.pos) - 1]

    def take(self, pattern, wanted=None):
        where = self.where()
        m = re.compile(pattern).match(self.text, self.pos)
        if m:
            self.pos = m.end()
        elif wanted:
            near = self.text[self.pos:self.pos + 20].split('\n')[0]
            raise DtError(where, 'E01', '%s expected, not %s' % (wanted, '"%s"' % near if near else 'the end'))
        return m

    def top(self):
        where = self.where()
        if self.take(r'/delete-node/'):
            self.delete(self.labels.get(self.take(r'&(\w+)', '&label').group(1)), where)
        elif self.take(r'/(?=\s*\{)'):
            self.body(self.root)
        elif not self.take(r'/dts-v1/'):
            self.body(self.lookup(self.take(r'&(\w+)(?=\s*\{)', '"/ {" or "&label {"').group(1), where))
        self.take(';', '";"')

    def lookup(self, label, where):
        if label not in self.labels:
            raise DtError(where, 'E02', 'no node has the label %s' % label)
        return self.labels[label]

    def delete(self, node, where):
        if not node:
            raise DtError(where, 'E17', 'there is no such node to delete')
        for n in node.walk():
            self.labels.pop(n.label, None)
        del node.parent.children[node.name]

    def body(self, node):
        self.take(r'\{', '"{"')
        seen = set()
        while not self.take(r'\}'):
            where = self.where()
            if self.take(r'/delete-node/'):
                self.delete(node.children.get(self.take(r'[\w,.+-]+(@[\w,]+)?', 'the name of a node').group(0)), where)
            elif self.take(r'/delete-property/'):
                if not node.props.pop(self.take(r'[\w,.+?#-]+', 'the name of a property').group(0), None):
                    raise DtError(where, 'E17', '%s has no such property to delete' % node.name)
            else:
                label = self.take(r'([A-Za-z_]\w*)\s*:')
                name = self.take(r'[\w,.+?#-]+(@[\w,]+)?', 'a node, a property or "}"').group(0)
                if name in seen:
                    raise DtError(where, 'E01', '%s: %s stands here twice' % (node.name, name))
                seen.add(name)
                if label or '@' in name or self.take(r'(?=\{)'):
                    child = node.children.setdefault(name, Node(name, node, where))
                    if label:
                        label = label.group(1)
                        if self.labels.get(label, child) is not child or child.label not in (None, label):
                            raise DtError(where, 'E03', '%s: label %s is taken, or the node has another one' % (name, label))
                        child.label, self.labels[label] = label, child
                    self.body(child)
                else:
                    node.props[name] = self.value(where) if self.take('=') else ('bool', True, where)
            self.take(';', '";"')

    def value(self, where):
        m = self.take(r'"([^"\\\n]*)"') or self.take(r'&(\w+)')
        if m:
            return 'ref' if m.group(0)[0] == '&' else 'str', m.group(1), where
        self.take('<', 'a value: <...>, "text" or &label')
        cells = []
        while not self.take('>'):
            m = self.take(r'&(\w+)')
            cells.append(m.group(1) if m else self.operand())
            if not m and not 0 <= cells[-1] < 1 << 32:
                raise DtError(where, 'E04', '%d does not fit in 32 bits' % cells[-1])
        return 'cells', cells, where

    def operand(self):
        where = self.where()
        if self.take(r'\('):
            number = self.expression(0)
            self.take(r'\)', '")"')
            return number
        if self.take('~'):
            return ~self.operand() & 0xFFFFFFFF
        word = self.take(r'\w+', 'a number, an expression in parentheses or &label').group(0)
        if not re.fullmatch(r'0[xX][0-9a-fA-F]+|0|[1-9]\d*', word):
            raise DtError(where, 'E04', '"%s" is no integer' % word)
        return int(word, 0)

    def expression(self, level):
        if level == len(LEVELS):
            return self.operand()
        left = self.expression(level + 1)
        while True:
            where, m = self.where(), self.take('|'.join(map(re.escape, LEVELS[level])))
            if not m:
                return left
            right = self.expression(level + 1)
            if m.group(0) == '/' and not right or m.group(0) in ('<<', '>>') and not 0 <= right < 32:
                raise DtError(where, 'E04', '%d %s %d has no value' % (left, m.group(0), right))
            left = OPERATORS[m.group(0)](left, right)


def read_bindings(folders):
    """(classes in their order, {compatible: binding}).  Every mistake in these files is E18."""
    classes, bindings = {}, {}

    def need(condition, path, text):
        if not condition:
            raise DtError((path, 1), 'E18', text)

    def load(path):
        try:
            return json.loads(Path(path).read_text('utf-8'))
        except ValueError as e:
            raise DtError((path, getattr(e, 'lineno', 1)), 'E18', str(e))

    def check(path, entry, known, needed):
        need(isinstance(entry, dict) and needed <= set(entry) <= known, path, 'a key is unknown or missing: %s' % json.dumps(entry))
        for m in entry.get('cfg', []):
            dev = m.get('type') == 'dev'
            keys = {'name', 'type', 'prop'} | ({'parent', 'class'} if dev else {'reg', 'default', 'min', 'max', 'enum', 'offset'})
            need(m.get('type') in C_TYPE and set(m) <= keys and re.fullmatch(r'[a-z]\w*', str(m.get('name'))) and
                 len({'prop', 'reg', 'parent'} & set(m)) == 1 and m.get('reg', 0) == 0 and m.get('parent', True) is True and
                 m.get('offset', True) is True and (not dev or m.get('class') in classes), path, 'wrong cfg entry %s' % json.dumps(m))
        for d in entry.get('defines', []):
            need(isinstance(d, str) or isinstance(d, dict) and set(d) == {'prop', 'default'}, path, 'wrong define %s' % json.dumps(d))

    for folder in folders:
        path = os.path.join(folder, 'classes.json')
        for name, entry in load(path).items() if folder is folders[0] or os.path.exists(path) else ():
            need(re.fullmatch(r'[a-z][a-z0-9_]*', name), path, 'invalid class name %s' % name)
            need(name not in classes and name != 'none', path, 'the class %s is listed twice, or called "none"' % name)
            check(path, entry, {'ops', 'header', 'sources', 'cfg'}, {'ops', 'header'})
            classes[name] = entry
        for path in sorted(map(str, Path(folder).glob('*/*.json'))):
            b = load(path)
            none = isinstance(b, dict) and b.get('class') == 'none'
            keys = {'compatible', 'class'} | (set() if none else {'driver', 'source', 'cfg'})
            check(path, b, keys | (set() if none else {'defines'}), keys)
            need(none or b['class'] in classes and b['cfg'], path, 'the class is not in classes.json, or cfg is empty')
            need(b['compatible'] not in bindings, path, 'a second binding for %s' % b['compatible'])
            b['common'] = classes.get(b['class'], {}).get('cfg', [])
            b['fields'] = b['common'] + b.get('cfg', [])
            b['defines'] = [(d, 'bool', 0) if isinstance(d, str) else (d['prop'], 'cells', d['default']) for d in b.get('defines', [])]
            bindings[b['compatible']] = b
    return classes, bindings


class Tree:
    """The checked tree.  facts: (name, number) in their order; active: the enabled devices in link order; roles."""
    def __init__(self, parser, classes, bindings, cpu):
        self.labels, self.classes, self.bindings, self.roles, self.regions = parser.labels, classes, bindings, {}, []
        self.files, root = parser.files or ['?'], parser.root
        for node in root.walk():
            for kind, value, where in node.props.values():
                for label in [value] if kind == 'ref' else [c for c in value if isinstance(c, str)] if kind == 'cells' else []:
                    parser.lookup(label, where)
        root.only({'kw,chip-id', 'kw,cpu-accept', 'kw,board-id'})
        for name in ('chosen', 'cpus', 'soc'):
            if name not in root.children:
                raise DtError(root.where, 'E16' if name == 'cpus' else 'E07', 'the tree has no node %s' % name)
        self.chosen, cpus, soc = (root.children[n] for n in ('chosen', 'cpus', 'soc'))
        self.chosen.only({'kw,code-ram', 'kw,data-ram', 'kw,loader-ram-size', 'kw,boot-media'} | {r[0] for r in ROLES})
        soc.only(set())
        self.facts = [(p[3:].upper().replace('-', '_'), root.get(p, 'cells')) for p in ('kw,chip-id', 'kw,cpu-accept', 'kw,board-id')]
        self.facts += self.memory(root) + self.cpu(cpus, cpu)
        self.devices = [n for child in soc.children.values() for n in child.walk()]
        for node in self.devices:
            self.device(node, node.parent is not soc)
        self.active = [n for n in self.devices if n.binding and n.binding['class'] != 'none' and n.enabled()]
        self.slots = list(self.active)     # tree order: the bus comes before its children
        self.active.sort(key=lambda n: list(classes).index(n.binding['class']))     # stable: the order of the nodes stays
            # 안정적으로 정렬해 노드 순서를 유지한다.
        self.uses()
        aliases = {'ABSENT'} | {role for _, role, _ in ROLES}
        for slot, node in enumerate(self.slots, 1):
            if slot > 255 or node.label.upper() in aliases:
                raise DtError(node.where, 'E18', 'too many devices or ambiguous handle %s' % node.label)
            aliases.add(node.label.upper())
        self.facts += self.media()
        self.facts += [('%s_%s' % (node.label.upper(), m['name'].upper()), n) for node in self.devices for m, n in self.numbers(node)]
        for node in self.active:
            driver = node.binding['driver'].upper()
            self.facts.append(('HAS_' + driver, 1))
            for prop, kind, default in node.binding['defines']:
                number = node.get(prop, kind, needed=False)
                self.facts.append((driver + '_' + re.sub(r'\W', '_', re.sub('^kw,', '', prop)).upper(),
                                   default if number is None else number))
        for twice in [n for i, (n, _) in enumerate(self.facts) if n in dict(self.facts[:i])]:
            raise DtError(root.where, 'E18', 'two facts have the name KW_DT_%s' % twice)

    def memory(self, root):
        nodes, facts = [], {}
        for prop in ('kw,code-ram', 'kw,data-ram'):
            node = self.labels[self.chosen.get(prop, 'ref', code='E09')]
            if node.parent is not root or 'reg' not in node.props:
                raise DtError(self.chosen.props[prop][2], 'E09', '%s names %s, which is no memory' % (prop, node.name))
            nodes.append(node)
            name = prop[3:].upper().replace('-', '_')
            facts[name + '_BASE'], facts[name + '_SIZE'] = node.get('reg', 'cells', 2)
        for node in root.children.values():
            if node.name not in ('chosen', 'cpus', 'soc'):
                node.only({'reg'})
                self.region(node)
        loader = facts['LOADER_RAM_SIZE'] = self.chosen.get('kw,loader-ram-size', 'cells')
        given = self.chosen.props
        for where, wrong, text in (
                (given['kw,data-ram'][2], nodes[0] is nodes[1], 'kw,code-ram and kw,data-ram name the same memory'),
                (nodes[1].props['reg'][2], facts['DATA_RAM_SIZE'] < SHARED_BLOCK + DATA_AREA,
                 'data RAM has no room for the shared block and the loader data area'),
                (given['kw,loader-ram-size'][2], not loader or loader % 4 or loader >= facts['CODE_RAM_SIZE'],
                 'the loader area has to be a part of code RAM')):
            if wrong:
                raise DtError(where, 'E15', text)
        return list(facts.items())

    @staticmethod
    def named(node, address):
        if not re.fullmatch('0*%x' % address, node.name.partition('@')[2], re.I):
            raise DtError(node.props['reg'][2], 'E15', '%s begins at %x: a node is named after its address' % (node.name, address))

    def region(self, node, used=True):
        """The addresses of a memory or a device.  Those in use have no address in common."""
        (base, size), where = node.get('reg', 'cells', 2), node.props['reg'][2]
        self.named(node, base)
        if not size or size % 4 or base % 4 or base + size > 1 << 32:
            raise DtError(where, 'E15', '%s is empty, no multiple of 4, or too long' % node.name)
        for name, low, high in self.regions if used else ():
            if base < high and low < base + size:
                raise DtError(where, 'E15', '%s overlaps %s' % (node.name, name))
        if used:
            self.regions.append((node.name, base, base + size))

    def cpu(self, cpus, cpu):
        want, numbers = 'riscv' if cpu.startswith('rv') else 'arm,' + cpu, []
        cpus.only({'kw,vector-relay'} | set(CPU_NUMBERS))
        for node in cpus.children.values():
            node.only({'compatible', 'reg'})
            numbers.append(node.get('reg', 'cells'))
            if node.get('compatible', 'str') != want:
                raise DtError(node.props['compatible'][2], 'E16', '%s is not "%s", the CPU of the build' % (node.name, want))
        if not numbers or sorted(numbers) != list(range(len(numbers))):
            raise DtError(cpus.where, 'E16', 'the cpus are not numbered from 0: %s' % numbers)
        for node, number in zip(cpus.children.values(), numbers):
            self.named(node, number)
        for prop, least in CPU_NUMBERS.items():
            if cpus.get(prop, 'cells') < least:
                raise DtError(cpus.props[prop][2], 'E08', '%s has to be at least %d' % (prop, least))
        return [('VECTOR_RELAY', bool(cpus.get('kw,vector-relay', 'bool', needed=False)))] + \
            [(p[3:].upper().replace('-', '_'), cpus.get(p, 'cells')) for p in CPU_NUMBERS]

    def device(self, node, on_bus):
        """The properties of one node below soc against its binding, enabled or not."""
        name = node.get('compatible', 'str', code='E05')
        b = node.binding = self.bindings.get(name)
        if not b:
            if node.enabled():
                raise DtError(node.props['compatible'][2], 'E05', '%s: no binding knows "%s"' % (node.name, name))
            return
        none, bus = b['class'] == 'none', any('parent' in m for m in b['fields'])
        node.only({'compatible', 'reg', 'status'} - ({'status'} if none else set()) | {m.get('prop') for m in b['fields']} |
                  {d[0] for d in b['defines']})
        if not none and node.enabled() and not node.label:
            raise DtError(node.where, 'E07', '%s: an enabled device needs a label' % node.name)
        if on_bus != bus:
            raise DtError(node.where, 'E08', '%s: "%s" %s' % (node.name, name, 'needs a bus as its parent' if bus else 'is on no bus'))
        reg = node.get('reg', 'cells', 1 if bus else 2, needed=none or node.enabled())
        if bus and reg:
            raise DtError(node.props['reg'][2], 'E08', '%s: a bus here has one place: reg = <0>' % node.name)
        if bus and reg is not None:
            self.named(node, reg)
        elif reg:
            self.region(node, node.enabled())
        for prop, kind, _ in b['defines']:
            node.get(prop, kind, needed=False)
        self.numbers(node)
        for m in b['fields']:
            if m['type'] == 'dev' and ('parent' in m or node.enabled() or m['prop'] in node.props):
                self.partner(node, m)

    def partner(self, node, m):
        """The device another one works with: its bus, or the one a property names."""
        other = node.parent if 'parent' in m else self.labels[node.get(m['prop'], 'ref')]
        if self.bindings.get(other.get('compatible', 'str', code='E05'), {}).get('class') != m['class']:
            raise DtError(node.where, 'E08', '%s: %s is no device of class %s' % (node.name, other.name, m['class']))
        if node.enabled() and not other.enabled():
            raise DtError(node.where, 'E13', '%s is enabled, but %s is not' % (node.name, other.name))
        return other

    @staticmethod
    def numbers(node):
        """[(cfg entry, number)] of a labelled device; a property that a disabled node lacks is left out."""
        out, b = [], node.binding if node.label else None
        for m in [] if not b else [{'name': 'base', 'type': 'u32', 'reg': 0}] if b['class'] == 'none' else b['fields']:
            if m['type'] != 'dev':
                prop = m.get('prop', 'reg')
                cells = node.get(prop, 'cells', 0 if 'reg' in m else 1, needed=node.enabled() and 'default' not in m)
                number = m.get('default') if cells is None else cells[0] if 'reg' in m else cells
                if number is None:
                    continue
                most = min(m.get('max', 1 << 32), (1 << int(m['type'][1:])) - 1)
                if 'offset' in m and 'reg' in node.props:           # of a register: it lies inside the window
                    # 레지스터가 창 안에 들어간다.
                    most = min(most, node.get('reg', 'cells', 2)[1] - 4)
                if not m.get('min', 0) <= number <= most or number not in m.get('enum', [number]):
                    where = node.props[prop][2] if prop in node.props else node.where
                    raise DtError(where, 'E08', '%s: %s = %d is out of range' % (node.name, prop, number))
                out.append((m, number))
        return out

    def uses(self):
        """Roles name enabled devices of their class; every enabled device has a use, every driver one device."""
        used, drivers = [], {}
        for prop, name, cls in ROLES:
            label = self.chosen.get(prop, 'ref', needed=False)
            node = self.roles[name] = self.labels[label] if label else None
            if node and (node not in self.active or node.binding['class'] != cls):
                raise DtError(self.chosen.props[prop][2], 'E10', '%s: %s is no enabled device of class %s' % (prop, node.name, cls))
            used.append(node)
        for node in self.active:
            other = drivers.setdefault(node.binding['driver'], node)
            if other is not node:
                raise DtError(node.where, 'E11', '%s and %s: a driver serves one device' % (other.name, node.name))
            used += [self.partner(node, m) for m in node.binding['fields'] if m['type'] == 'dev']
        for node in self.active:
            if node not in used:
                raise DtError(node.where, 'E12', '%s is enabled, but no role in chosen and no enabled device uses it' % node.name)

    def media(self):
        media = self.chosen.get('kw,boot-media', 'cells', 0)
        where, roles = self.chosen.props['kw,boot-media'][2], [MEDIA_ROLES.get(m) for m in media]
        if not media or sorted(map(str, roles)) != sorted({r for r in MEDIA_ROLES.values() if r in self.chosen.props}):
            raise DtError(where, 'E14', 'kw,boot-media lists each device that kw,boot-mmc (1 or 2) and kw,boot-flash (3) name, once')
        return [('BOOT_MEDIA', sum(m << 8 * i for i, m in enumerate(media))), ('BOOT_EMMC', sum(m for m in media if m < 3)),
                ('BOOT_NOR', 3 in media), ('BOOT_STREAM', bool(self.roles['RECOVERY_UART'])),
                ('HAS_WATCHDOG', bool(self.roles['WATCHDOG'])), ('HAS_CLOCK', bool(self.roles['CLOCK']))]


def device_handles(tree):
    """Keep the slot number local to this build. Zero never resolves to a device."""
    lines = ['#define KW_DT_CLASSES(_visit) ' + ' '.join('_visit(%s, %s)' % (c, c.upper()) for c in tree.classes)]
    devices = []
    for slot, node in enumerate(tree.slots, 1):
        cls = node.binding['class']
        devices.append('_visit(%d, %s, kw_dev_%s)' % (slot, cls.upper(), node.label))
        lines.append('#define KW_DT_HANDLE_%s KW_MAKE_HANDLE(%s, %d)' % (node.label.upper(), cls, slot))
    lines.append('#define KW_DT_DEVICES(_visit) ' + ' '.join(devices))
    for _, role, cls in ROLES:
        node = tree.roles[role]
        target = 'KW_DT_HANDLE_' + node.label.upper() if node else 'KW_MAKE_HANDLE(%s, 0)' % cls
        lines.append('#define KW_DT_HANDLE_%s %s' % (role, target))
    return lines


def texts(tree):
    """{file name: its lines without the first one}"""
    facts, classes = dict(tree.facts), tree.classes
    used = [c for c in classes if any(n.binding['class'] == c for n in tree.active)]

    def members(entries):
        return ' '.join('%s%s;' % (C_TYPE[m['type']], m['name']) for m in entries)

    def initial(node, entries):
        numbers = {m['name']: ('0x%08X' if 'reg' in m else '%d') % n for m, n in tree.numbers(node)}
        return ', '.join('&kw_dev_' + tree.partner(node, m).label if m['type'] == 'dev' else numbers[m['name']] for m in entries)

    h = ['#ifndef DEVICETREE_GENERATED_H', '#define DEVICETREE_GENERATED_H', '#include <devicetree_facts.h>', '#include <kw/device.h>']
    h += ['struct kw_%s_cfg { %s };' % (c, members(classes[c]['cfg'])) for c in used if classes[c].get('cfg')]
    c = ['#include <devicetree_generated.h>'] + ['#include <%s>' % classes[name]['header'] for name in used]
    objects = []
    for node in tree.active:
        cls, driver, own, common = (node.binding[k] for k in ('class', 'driver', 'cfg', 'common'))
        h.append('struct %s_cfg { %s%s };' % (driver, 'struct kw_%s_cfg %s; ' % (cls, cls) if common else '', members(own)))
        h.append('extern const %s %s_api;' % (classes[cls]['ops'], driver))
        objects += ['static const struct %s_cfg %s_cfg = { %s%s };' % (
            driver, node.label, '{ %s }, ' % initial(node, common) if common else '', initial(node, own)),
                    'const struct kw_device kw_dev_%s = { &%s_api, &%s_cfg };' % (node.label, driver, node.label)]
    h += ['extern const struct kw_device kw_dev_%s;' % n.label for n in tree.active]
    h += ['#define KW_DEV_%s (&kw_dev_%s)' % (r[1], tree.roles[r[1]].label if tree.roles[r[1]] else 'absent') for r in ROLES]
    h += device_handles(tree)
    cmake = [('CLASS_SOURCES', [s for name in used for s in classes[name].get('sources', [])]),
             ('DRIVER_SOURCES', [n.binding['source'] for n in tree.active]),
             ('INPUTS', ['"%s"' % f if ' ' in f else f for f in tree.files]),
             ('BOOT_STREAM', ['%d' % facts['BOOT_STREAM']]), ('VECTOR_RELAY', ['%d' % facts['VECTOR_RELAY']])]
    return {'devicetree_facts.h': ['#define KW_DT_%s %s' % (n, ('0x%08X' if HEX.search(n) else '%d') % v) for n, v in tree.facts],
            'devicetree_generated.h': h + ['#endif'], 'devicetree_generated.c': c + objects,
            'devicetree_generated.cmake': ['set(%s)' % ' '.join(['KW_DT_' + name] + values) for name, values in cmake]}


def main(argv=None):
    p = argparse.ArgumentParser(description='Turns a devicetree into the numbers and device objects of a build.')
    p.add_argument('--root', required=True, help='the project folder: files below it are named from there')
    p.add_argument('--in', dest='input', required=True, help='the preprocessed text of the board')
    p.add_argument('-b', dest='bindings', action='append', required=True, help='folder of bindings; the first has classes.json')
    p.add_argument('--cpu', required=True, help='KW_CPU of the build')
    p.add_argument('--out', required=True, help='folder of the generated files')
    a = p.parse_args(argv)
    try:
        tree = Tree(Parser(Path(a.input).read_text('utf-8'), a.root), *read_bindings(a.bindings), a.cpu)
    except DtError as e:
        print(e, file=sys.stderr)
        return 1
    os.makedirs(a.out, exist_ok=True)
    for name, lines in texts(tree).items():
        mark = '# %s' if name.endswith('.cmake') else '/* %s */'
        lines[:0] = [mark % ('generated by scripts/kwdtgen.py from %s: do not edit' % tree.files[0])]
        path, text = Path(a.out, name), '\n'.join(lines) + '\n'
        if not path.exists() or path.read_text('utf-8') != text:
            path.write_text(text, 'utf-8')
    return 0


if __name__ == '__main__':
    sys.exit(main())
