"""The porting contract (scripts/kwcli/data/port_contract.json) as a program uses it: which items an image needs, the C file
that uses each of them once (kwcheck.py port-probe) and the comparison of a port with it (kwcheck.py port).

An item is one thing that an architecture, a chip or a board has to provide. Keys of the table:
  id        what KW_PORT_TODO() and every list of results name
  layer     arch, soc or board: who provides it
  kind      function  a linked symbol            inline  a function that may live in a header, or a macro of that form
            call      a macro used like a function                     macro  a macro that must be defined
            asm       an assembler macro         file    a file of the layer or of a base
            set       a variable of board.cmake or soc.cmake           dt     a node, /path/property or a fact KW_DT_*
            start     a rule for the start code, which only a run can prove
            rule      a rule of this file, function rule_<name>
  name      the symbol, file, variable or rule; decl: its C declaration; header: where it is declared
  probe     C statement that uses it; without one its address is taken with the type of decl
  when      terms that must all hold, else the item does not apply: NAME, !NAME, NAME=V, NAME>V over the options and the facts
            of the image, arch=<name>, and the name of a file (with a dot), which a directory of the board has or has not
  level     the port level that needs it: 0 builds, 1 boots, 2 one core, 3 all cores, 4 drivers and boot chain
  stub      what a generator writes: the body of a function, or whole lines
  any_of    ids: the item is there when one of them is; it has no kind of its own
  optional  true: absent is no finding
  tests     the items of the conformance run that exercise it, rows of the second list, "tests"
  doc       for doc/porting/CONTRACT.md

A result is DONE, MISSING, PLACEHOLDER (it stands there, but something says that it is not finished) or SKIP."""
import collections
import glob
import json
import os
import re

import kwconf
import kwelf
import kwsize
from kwelf import ElfError

CONTRACT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'kwcli', 'data', 'port_contract.json')
DONE, MISSING, PLACEHOLDER, SKIP = 'DONE', 'MISSING', 'PLACEHOLDER', 'SKIP'
LAYERS = ('arch', 'soc', 'board')
KINDS = ('function', 'inline', 'call', 'macro', 'asm', 'file', 'set', 'dt', 'start', 'rule')
COMPILED = ('function', 'inline', 'call', 'macro', 'asm')
ITEM_KEYS = {'id', 'layer', 'kind', 'name', 'decl', 'header', 'probe', 'when', 'level', 'stub', 'any_of', 'optional', 'tests', 'doc'}
TEST_KEYS = {'name', 'level', 'when', 'doc'}
TERM = re.compile(r'(!?)([\w.]+)(?:([=>])(\w+))?$')
IMAGE = 'port_conf'                     # the image of tests/port that holds the probe
                                        # 프로브를 포함한 tests/port 이미지
HAS, VALUE = 'kw_port_has.', 'kw_port_value.'       # absolute symbols of the probe: an item that may be absent; a number
                                                    # 프로브의 절대 심벌 중 생략 가능한 항목과 숫자
LOADER_DATA = 4096                      # end of the data RAM: every loader overwrites it (boot contract)
                                        # 데이터 RAM의 끝이다. 부트 규약에 따라 모든 로더가 덮어쓴다.


class PortError(Exception):
    pass


# ---- the table
# ---- 테이블

def load_contract(path=CONTRACT):
    """(items by id, tests by name), both in the order of the file. Raises PortError with the first mistake in it."""
    def bad(row, text):
        raise PortError(f'{path}: {row.get("id") or row.get("name")}: {text}')
    try:
        with open(path, encoding='utf-8') as f:
            table = json.load(f)
    except (OSError, ValueError) as e:
        raise PortError(f'{path}: {e}') from None
    if table.get('format') != 1 or set(table) != {'format', 'items', 'tests'}:
        raise PortError(f'{path}: expected format 1 with "items" and "tests"')
    items, tests = {}, {}
    for t in table['tests']:
        if set(t) != TEST_KEYS or t['name'] in tests or t['level'] not in range(1, 5):
            bad(t, f'a test has the keys {" ".join(sorted(TEST_KEYS))}, a level from 1 to 4 and a name of its own')
        tests[t['name']] = t
    for i in table['items']:
        group = 'any_of' in i
        need = {'id', 'layer', 'level', 'when', 'doc'} | (set() if group else {'kind'} if i.get('kind') == 'start' else {'kind', 'name'})
        if set(i) - ITEM_KEYS or need - set(i):
            bad(i, f'unknown keys {sorted(set(i) - ITEM_KEYS)}, missing keys {sorted(need - set(i))}')
        if i['id'] in items or i['layer'] not in LAYERS or i['level'] not in range(5) or not group and i['kind'] not in KINDS:
            bad(i, 'the id exists twice, or layer, kind or level is none that there is')
        if i.get('kind') in ('function', 'inline') and ('decl' not in i or 'header' not in i):
            bad(i, 'a function needs decl and header')
        if i.get('kind') == 'call' and 'probe' not in i:
            bad(i, 'a call needs a probe')
        for name in i.get('tests', ()):
            if name not in tests:
                bad(i, f'there is no test {name}')
        items[i['id']] = i
    for row in (*items.values(), *tests.values()):
        for term in row['when']:
            if not TERM.match(term):
                bad(row, f'"{term}" is no condition')
        for other in row.get('any_of', ()):
            if other not in items:
                bad(row, f'there is no item {other}')
    return items, tests


def number(text):
    try:
        return int(text.rstrip('uU'), 0)
    except ValueError:
        return None


def holds(when, facts):
    """facts: {name: text}, that of an option or a fact; a file name of a term is a key there when the file exists. A name that
    is not there is 0."""
    for term in when:
        no, name, op, want = TERM.match(term).groups()
        have = facts.get(name, '0')
        if op == '>':
            good = (number(have) or 0) > int(want, 0)
        elif op:
            good = have == want or None not in (number(have), number(want)) and number(have) == number(want)
        else:
            good = number(have) != 0
        if good == bool(no):
            return False
    return True


def failed_terms(when, facts):
    return ' '.join(t for t in when if not holds([t], facts))


def options_of(folder, arch):
    """{name: text} of the options (kw_autoconf.cmake) and facts (devicetree_*.h) of an object set."""
    facts = {'arch': arch}
    with open(os.path.join(folder, 'kw_autoconf.cmake'), encoding='utf-8') as f:
        facts.update(('KW_CFG_' + n, v) for n, v in re.findall(r'^set\(CFG_(\w+) "(.*)"\)$', f.read(), re.M))
    for name in ('devicetree_generated.h', 'devicetree_facts.h'):
        with open(os.path.join(folder, 'gen', name), encoding='utf-8') as f:
            facts.update(re.findall(r'^#define (KW_DT_\w+)[ \t]+(\w+)', f.read(), re.M))
    return facts


# ---- the probe
# ---- 프로브

def may_be_absent(items):
    """Ids whose absence is no error of the compiler."""
    return {i for i, item in items.items() if item.get('optional')} | {o for item in items.values() for o in item.get('any_of', ())}


def probe_text(items, facts):
    """(C text, assembler text, {'c'|'S': [(line, id)]}) for the items that apply."""
    absent, wanted = may_be_absent(items), [i for i in items.values() if i.get('kind') in COMPILED and holds(i['when'], facts)]
    headers = list(dict.fromkeys(['kw/kw_arch.h', *(i['header'] for i in wanted if i['kind'] != 'asm')]))
    out = {'c': ['/* Generated by scripts/kwcheck.py port-probe from the porting contract. Do not edit. Uses every item that this image',
                 ' * needs once, so that the compiler and the linker find what is missing. Nothing here is ever called. */',
                 *(f'#include <{h}>' for h in headers), '#include "probe.h"', ''],
           'S': ['/* Generated by scripts/kwcheck.py port-probe from the porting contract. Do not edit. */',
                 *(f'#include <{h}>' for h in dict.fromkeys(i['header'] for i in wanted if i['kind'] == 'asm'))]}
    where, calls = {'c': [], 'S': []}, []
    for i in wanted:
        text, name = out['S' if i['kind'] == 'asm' else 'c'], i['name']
        where['S' if i['kind'] == 'asm' else 'c'].append((len(text) + 1, i['id']))
        if i['kind'] == 'asm':
            text.append(f'.purgem {name}')                                  # an error if there is no such macro
                # 해당 매크로가 없으면 오류다.
            continue
        soft, body = i['id'] in absent, i.get('probe')
        if soft:
            text.append(f'#ifdef {name}')
            text.append(f'__asm__(".global {HAS}{i["id"]}\\n.set {HAS}{i["id"]}, 1");')
        elif i['kind'] == 'macro':
            text += [f'#ifndef {name}', f'#error "{i["id"]}: {name} is not defined"', '#endif']
        if i['kind'] in ('function', 'inline') and not body:
            left, right = i['decl'].split(name, 1)
            body = f'{{ {left}(*volatile use){right} = {name}; (void)use; }}'
        if body:
            function = 'kw_port_use_' + re.sub(r'\W', '_', i['id'])
            text.append(f'static void {function}(void) {{ {body} }}')
            calls.append((function, name if soft else None))
        if soft:
            text.append('#endif')
    c = out['c']
    c += ['static void kw_port_numbers(void)', '{',
          f'    __asm__ volatile(".global {VALUE}stack_align\\n.set {VALUE}stack_align, %c0" : : "i"(KW_ARCH_STACK_ALIGN));', '}',
          'void (*const kw_port_uses[])(void) = {', '    kw_port_numbers,']
    for function, macro in calls:
        c += [f'#ifdef {macro}', f'    {function},', '#endif'] if macro else [f'    {function},']
    c += ['};', 'const unsigned kw_port_use_count = sizeof kw_port_uses / sizeof kw_port_uses[0];']
    return '\n'.join(c) + '\n', '\n'.join(out['S']) + '\n', where


def write_probe(a):
    """kwcheck.py port-probe"""
    items, _ = load_contract(a.contract)
    c, asm, where = probe_text(items, options_of(a.config, a.arch))
    os.makedirs(a.output, exist_ok=True)
    kwconf.write_if_changed(os.path.join(a.output, 'probe.c'), c)
    kwconf.write_if_changed(os.path.join(a.output, 'probe_asm.S'), asm)
    kwconf.write_if_changed(os.path.join(a.output, 'probe.map'),
                            ''.join(f'{"probe.c" if k == "c" else "probe_asm.S"}:{line} {i}\n' for k, rows in where.items() for line, i in rows))
    return 0


def read_map(path):
    """{file: [(first line, id)]}"""
    found = collections.defaultdict(list)
    if os.path.exists(path):
        with open(path, encoding='utf-8') as f:
            for file, line, item in re.findall(r'^(\S+):(\d+) (\S+)$', f.read(), re.M):
                found[file].append((int(line), item))
    return found


def log_findings(text, where, items):
    """({id: first error line that is about it}, first error line that is about none). where: read_map()."""
    names = {}
    for i in items.values():
        if i.get('kind') in (*COMPILED, 'dt'):                              # files and variables are looked at directly
            # 파일과 변수는 직접 확인한다.
            names.setdefault(i['name'].rsplit('/', 1)[-1], i['id'])
    found, other = {}, ''
    error = re.compile(r'error:|undefined reference|CMake Error|Assert|^\S+\.dtsi?:\d+|^kw\w+: error', re.I)
    lines = text.split('\n')
    for n, line in enumerate(lines):
        if not error.search(line):
            continue
        if line.startswith('CMake Error'):                                  # its text stands in the next paragraph
            # 해당 텍스트는 다음 문단에 있다.
            line = ' '.join(x.strip() for x in lines[n + 1:n + 8]).strip() or line
        m = re.search(r'(probe(?:_asm)?\.[cS]):(\d+)', line)
        item = None
        if m and m.group(1) in where and 'undefined reference' not in line:
            item = next((i for first, i in reversed(where[m.group(1)]) if first <= int(m.group(2))), None)
        if item is None:
            item = next((names[w] for w in re.findall(r'[\w,.-]*\w', line) if w in names), None)
        if item is None and re.search(r'which has status = |no node has the label|unknown label|is disabled', line):
            item = 'rule.derive.dangling'
        if item in items:
            found.setdefault(item, line.strip()[:200])
        elif not other:
            other = line.strip()[:200]
    return found, other


# ---- a port
# ---- 포트

class Port:
    """What the rules look at. name: the board. chain, soc_chain: names, base first. dirs, soc_dirs: directories, derivative
    first. values: {variable: text} of both chains. boards: {name: Port of another board without a build}. folder: the build
    directory of the image, None without a build."""

    def __init__(self, name, chain, soc_chain, dirs, soc_dirs, values, cpu='', arch=''):
        self.name, self.chain, self.soc_chain, self.dirs, self.soc_dirs = name, chain, soc_chain, dirs, soc_dirs
        self.values, self.cpu, self.arch = values, cpu, arch
        self.boards, self.roots, self.root, self.bindings = {}, [], '', []
        self.folder, self.elf, self.facts, self.dt, self.log = None, None, {'arch': arch}, None, ''

    def read(self, tree, log):
        """What the build left. log: the output of a build that failed, else ''. Without the devicetree and the options only
        the files of chip and board can be judged."""
        self.log, folder = log, os.path.join(tree, 'images', IMAGE)
        self.tree = tree
        if not os.path.exists(os.path.join(folder, 'kw_autoconf.cmake')):
            return
        self.folder = folder
        self.facts = options_of(folder, self.arch)
        for d in self.dirs:
            self.facts.update((f, '1') for f in os.listdir(d))
        self.dt = json.loads(self.text('gen/devicetree_generated.json'))
        # After a compiler error an older image may still lie there. The gates run on a new one only.
        # 컴파일 오류 후 이전 이미지가 남아 있을 수 있다. 검사는 새 이미지에서만 실행한다.
        if os.path.exists(self.at(IMAGE + '.elf')) and (not log or re.search(r'^kw(size|lint): ', log, re.M)):
            self.elf = kwelf.Elf(self.at(IMAGE + '.elf'))

    def at(self, name):
        return os.path.join(self.folder, name)

    def text(self, name):
        with open(self.at(name), encoding='utf-8') as f:
            return f.read()

    def fact(self, name, default=0):
        value = number(self.facts.get(name, ''))
        return default if value is None else value

    def identity(self):
        """(chip id, board id), or None if one of them is not set."""
        ids = [number(self.values.get(f'KW_BOARD_BOOT_{n}_ID', '')) for n in ('CHIP', 'BOARD')]
        return None if None in ids else tuple(ids)

    def budgets(self):
        return [p for d in reversed(self.dirs) if os.path.exists(p := os.path.join(d, 'budgets.conf'))]


def same_identity(a, b):
    """Board id 0 stands for every board of its chip."""
    return a[0] == b[0] and (a[1] == b[1] or 0 in (a[1], b[1]))


def sources(folder):
    """Every text file of a chip or board that a compiler or CMake reads."""
    return [p for p in sorted(glob.glob(os.path.join(glob.escape(folder), '**', '*'), recursive=True))
            if p.endswith(('.c', '.S', '.h', '.inc', '.dts', '.dtsi', '.cmake')) and os.path.isfile(p)]


def read_text(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read()


# Rules: rule_<name with _>(port) -> (status, detail). Those that need more than the files of chip and board are in NEED.
# 규칙 형식은 rule_<밑줄로 구분한 이름>(port) -> (상태, 상세 정보)다. 칩과 보드 파일 외에 더 필요한 것이 있는 규칙은 NEED에 있다.

def rule_files_alone(p):
    inside = tuple(os.path.realpath(r) + os.sep for r in p.roots)
    for folder in (*p.dirs, *p.soc_dirs):
        for path in sources(folder):
            if not os.path.realpath(path).startswith(inside):
                return MISSING, f'{path} is a link to {os.path.realpath(path)}'
            text = read_text(path)
            for name in re.findall(r'^[ \t]*(?:#[ \t]*include|/include/|include[ \t]*\()[ \t]*["<(]?([^">)\n]+)', text, re.M):
                name = name.strip().strip('"')
                if '${' in name:
                    continue
                bases = [os.path.dirname(path), *(os.path.join(r, d) for r in p.roots for d in ('soc', 'boards', 'include'))]
                if os.path.isabs(name) or '..' in name.split('/') and not any(
                        os.path.realpath(os.path.join(b, name)).startswith(inside) and os.path.exists(os.path.join(b, name)) for b in bases):
                    return MISSING, f'{path} includes {name}, which is outside {" ".join(p.roots)}'
    return DONE, ''


def rule_dt_placeholder(p):
    return (PLACEHOLDER, 'the root has kw,placeholder: the numbers are invented') if p.dt['placeholder'] else (DONE, '')


def rule_mem_overlap(p):
    blocks = [(base, size, name) for name, (base, size) in p.dt['memory'].items() if base is not None and size]
    named = {(b, s) for b, s, _ in blocks}
    blocks += [(r['base'], r['size'], r['path']) for r in p.dt.get('ram', ()) if (r['base'], r['size']) not in named]
    blocks += [(b, s, d['name']) for d in p.dt['devices'] for b, s in d['reg']]
    named = {b for b, _, _ in blocks}
    for name in p.facts:                                                    # hardware without a driver
        # 드라이버가 없는 하드웨어
        if name.endswith('_REG_BASE') and p.fact(name) not in named:
            named.add(p.fact(name))
            blocks.append((p.fact(name), p.fact(name[:-4] + 'SIZE'), name[6:-9].lower()))
    blocks.sort()
    for (a, size, one), (b, _, two) in zip(blocks, blocks[1:]):
        if a + size > b:
            return MISSING, f'{one} at {a:#x}..{a + size:#x} overlaps {two} at {b:#x}'
    return DONE, f'{len(blocks)} blocks'


def rule_mem_loader(p):
    limit = p.fact('KW_DT_CODE_RAM_BASE') + p.fact('KW_DT_CODE_RAM_SIZE') - p.fact('KW_DT_LOADER_RAM_SIZE')
    end = p.elf.load_range()[1]
    return (DONE, f'{limit - end} bytes free') if end <= limit else (MISSING, f'the image ends at {end:#x}, the area of the loader begins at {limit:#x}')


def allocated(p):
    return [s for s in p.elf.sections if s.flags & 2 and s.size]            # 2: SHF_ALLOC
        # 2는 SHF_ALLOC이다.


def rule_mem_share(p):
    base = p.fact('KW_DT_DATA_RAM_BASE')
    end = base + (48 + 12 * (p.fact('KW_DT_NUM_CPUS', 1) - 1) + 7) // 8 * 8
    for s in allocated(p):
        if s.name != '.kw_boot_share' and base <= s.addr < end:
            return MISSING, f'{s.name} starts at {s.addr:#x}, inside the information block {base:#x}..{end:#x}'
    return DONE, ''


def rule_mem_retain(p):
    top, found = p.fact('KW_DT_DATA_RAM_BASE') + p.fact('KW_DT_DATA_RAM_SIZE') - LOADER_DATA, []
    if p.fact('KW_CFG_CRASH_RECORD'):
        area = next((s for s in p.elf.sections if s.name == '.kw_crash'), None)
        if area is None or area.addr + area.size != top:
            return MISSING, f'.kw_crash does not end at {top:#x}'
        if p.elf.symbol('__kw_data_free_end') != area.addr:
            return MISSING, '__kw_data_free_end is not the start of .kw_crash'
        for s in allocated(p):
            if s is not area and s.addr < top and s.addr + s.size > area.addr:
                return MISSING, f'{s.name} overlaps .kw_crash'
        found.append('crash record')
    if p.fact('KW_CFG_LOG_KEEP'):
        kept = next((s for s in p.elf.sections if s.name == '.kw_noinit'), None)
        if kept is not None and kept.addr + kept.size > top:
            return MISSING, f'.kw_noinit ends at {kept.addr + kept.size:#x}, above {top:#x}'
        found.append('log')
    return (DONE, ', '.join(found)) if found else (SKIP, 'nothing is kept: !KW_CFG_CRASH_RECORD !KW_CFG_LOG_KEEP')


def rule_irq_range(p):
    lines, levels, ipi, used = p.fact('KW_DT_IRQ_LINES'), p.fact('KW_DT_IRQ_PRIO_LEVELS'), p.fact('KW_DT_IPI_IRQ', None), {}
    rows = [(line, prio, d['name']) for d in (*p.dt['devices'], *p.dt.get('hardware', ())) for line, prio in d['irqs']]
    for line, prio, name in rows:
        if line >= lines or prio >= levels:
            return MISSING, f'{name}: line {line}, priority {prio}: the chip has {lines} lines and {levels} priorities'
        if used.setdefault(line, name) != name:
            return MISSING, f'line {line} belongs to {used[line]} and to {name}'
        if ipi is not None and line != ipi and prio > p.fact('KW_DT_IPI_IRQ_PRIO'):
            return MISSING, f'{name}: priority {prio} is less urgent than that of the inter-processor interrupt'
    return DONE, f'{len(rows)} lines'


def rule_stack_size(p):
    align = p.elf.symbol(VALUE + 'stack_align')
    if not align:
        return MISSING, f'the probe did not leave {VALUE}stack_align'
    for name in ('KW_CFG_HANDLER_STACK_SIZE', 'KW_CFG_IDLE_STACK_SIZE'):
        if p.fact(name) % align:
            return MISSING, f'{name}={p.fact(name)} is no multiple of KW_ARCH_STACK_ALIGN={align}'
    return DONE, f'handler {p.fact("KW_CFG_HANDLER_STACK_SIZE")}, idle {p.fact("KW_CFG_IDLE_STACK_SIZE")}'


def rule_vector_entry(p):
    table, ram = p.elf.symbol('__kw_image_start'), p.fact('KW_DT_DATA_RAM_BASE')
    s = next((s for s in p.elf.sections if s.stored and table is not None and s.addr <= table < s.addr + s.size), None)
    if s is None or s.size < 8:
        return MISSING, 'the image does not begin with a vector table'
    data = p.elf.contents(s)[table - s.addr:]
    stack, entry = int.from_bytes(data[:4], 'little'), int.from_bytes(data[4:8], 'little')
    low, high = p.elf.load_range()
    lines = p.fact('KW_DT_NUM_IRQS')
    if p.fact('KW_CFG_NUM_CORES') > 1:
        lines = max(lines, p.fact('KW_DT_IPI_IRQ', -1) + p.fact('KW_DT_IPI_IRQ_COUNT', 1))
    align = 4
    if p.facts.get('KW_CFG_VECTOR_MODE') == 'KW_VECTOR_VTOR':
        align = max(128, 1 << (4 * (16 + lines) - 1).bit_length())
    if stack % 8 or not ram < stack <= ram + p.fact('KW_DT_DATA_RAM_SIZE'):
        return MISSING, f'word 0, {stack:#x}, is no stack in the data RAM'
    if not entry & 1 or not low <= entry - 1 < high:
        return MISSING, f'word 1, {entry:#x}, is no Thumb code of the image'
    if table % align:
        return MISSING, f'the table at {table:#x} is no multiple of {align}'
    return DONE, f'aligned to {align}'


def images(p):
    return sorted(os.path.basename(os.path.dirname(f)) for f in glob.glob(os.path.join(glob.escape(p.tree), 'images', '*', 'objects.txt')))


def rule_budget_lines(p):
    if not os.path.exists(p.at('size.json')):
        return MISSING, 'size.json is not there: the size check failed'
    names = images(p)
    for name in names:
        try:
            kwsize.read_budgets(p.budgets(), name)
        except ElfError as e:
            return MISSING, str(e)
    return DONE, f'{len(names)} images'


def rule_budget_ram(p):
    if not os.path.exists(p.at('size.json')):
        return SKIP, 'not judged: see rule.budget.lines'
    size = json.loads(p.text('size.json'))
    for key, what in (('load', 'code RAM'), ('ram', 'data RAM')):
        if size['sizes'][key] > size['room'][key]:
            return MISSING, f'{size["sizes"][key]} bytes, but {size["room"][key]} of {what}'
    return DONE, ', '.join(f'{k} {size["sizes"][k]} of {size["room"][k]}' for k in ('load', 'ram'))


def rule_isa_lint(p):
    return (DONE, p.cpu) if os.path.exists(p.at('lint.txt')) else (MISSING, 'lint.txt is not there: the instruction check failed')


def rule_identity_set(p):
    have = {n: number(v) for n, v in re.findall(r'^#define (KW_BOOT_\w+|KW_CPU_KIND) (\w+)', p.text('kw_autoconf.h'), re.M)}
    chip, board, accept, kind = (have.get(n) for n in ('KW_BOOT_CHIP_ID', 'KW_BOOT_BOARD_ID', 'KW_BOOT_CPU_ACCEPT', 'KW_CPU_KIND'))
    if chip not in range(1, 0xFFFF) or board not in range(0xFFFF):
        return MISSING, f'chip id {chip} is not in 1..0xFFFE, or board id {board} not in 0..0xFFFE'
    if kind is None or not (accept or 0) >> kind & 1:
        return MISSING, f'KW_BOOT_CPU_ACCEPT={accept} does not contain the CPU kind of the build'
    return DONE, f'chip {chip:#06x}, ' + (f'board {board:#06x}' if board else 'every board of the chip')


def shared_with(p, other):
    """Whether one of two boards says that it keeps the numbers of the other, and may: a new silicon revision."""
    for a, b in ((p, other), (other, p)):
        if a.values.get('KW_BOARD_SAME_IDENTITY') == b.name and b.name in a.chain and \
                (b.soc_chain == a.soc_chain[:len(b.soc_chain)] or a.soc_chain == b.soc_chain[:len(a.soc_chain)]):
            return True
    # two revisions of one board: both keep the numbers of the board that they are derived from
    # 같은 보드의 두 리비전 모두 원본 보드의 번호를 유지한다.
    bases = [x.values.get('KW_BOARD_SAME_IDENTITY') for x in (p, other)]
    return bases[0] == bases[1] and bool(bases[0]) and all(bases[0] in x.chain for x in (p, other))


def rule_identity_unique(p):
    if p.identity() is None:
        return SKIP, 'the board has no numbers'
    shared = []
    for other in p.boards.values():
        if other.name != p.name and other.identity() is not None and same_identity(p.identity(), other.identity()):
            if not shared_with(p, other):
                return MISSING, f'{other.name} has chip {other.identity()[0]:#06x}, board {other.identity()[1]:#06x}, too'
            shared.append(other.name)
    return DONE, f'identity shared with {" ".join(shared)}' if shared else ''


def rule_options_known(p):
    table = kwconf.parse_header(os.path.join(p.root, 'include', 'kw', 'kw_config.h'))
    for folder, file in [(d, 'board.cmake') for d in p.dirs] + [(d, 'soc.cmake') for d in p.soc_dirs]:
        path = os.path.join(folder, file)
        for name in re.findall(r'\b(KW_CFG_\w+)=', re.sub(r'#[^\n]*', '', read_text(path))):
            if name not in table:
                return MISSING, f'{path}: no option {name}{kwconf.nearest(name, table)}'
    return DONE, ''


def derived(p):
    return len(p.chain) > 1 or len(p.soc_chain) > 1


def rule_derive_dangling(p):
    names = {d['name'] for d in p.dt['devices']}
    for d in p.dt['devices']:
        for need in d['needs']:
            if need not in names:
                return MISSING, f'{d["name"]} needs {need}, which is off or deleted'
    return DONE, ''


def rule_derive_budget(p):
    room = {'load': p.fact('KW_DT_CODE_RAM_SIZE') - p.fact('KW_DT_LOADER_RAM_SIZE'), 'ram': p.fact('KW_DT_DATA_RAM_SIZE')}
    limits = {}
    for path in p.budgets():
        for line, who, pairs in kwsize.budget_lines(path):
            limits.update({(who, key): (limit, f'{path}:{line}') for key, limit in pairs})
    for (who, key), (limit, where) in limits.items():
        if not who.startswith('module:') and limit > room.get(key, limit):
            return MISSING, f'{where}: {who} {key}={limit}, but the chip has {room[key]}'
    return DONE, ''


ERRATUM = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(KW_SOC_ERRATUM_\w+)\b(.*(?:\\\n.*)*)', re.M)


def rule_derive_erratum(p):
    count = 0
    levels = [[(path, read_text(path)) for path in sources(d) if path.endswith(('.h', '.inc'))] for d in reversed(p.soc_dirs)]
    known = set()
    for n, files in enumerate(levels):
        here = [(path, m) for path, text in files for m in ERRATUM.finditer(text)]
        for path, m in here:
            count += 1
            if n and m.group(1) not in known:
                return MISSING, f'{path}: no base defines {m.group(1)}'
            if not re.search(r'/\* revisions: \S', m.group(2)):
                return MISSING, f'{path}: {m.group(1)} does not say "/* revisions: ... */"'
        known |= {m.group(1) for _, m in here}
    flags = set()
    for d in (*p.dirs[:-1], *p.soc_dirs[:-1]):
        for path in sources(d):
            if path.endswith(('.dts', '.dtsi')):
                flags |= {(f, path) for f in re.findall(r'\bkw,erratum-[\w-]+', re.sub(r'/\*.*?\*/', '', read_text(path), flags=re.S))}
    texts = [read_text(f) for b in p.bindings for f in sorted(glob.glob(os.path.join(glob.escape(b), '**', '*.json'), recursive=True))] if flags else []
    for flag, path in sorted(flags):
        count += 1
        if not any(f'"{flag}"' in t for t in texts):
            return MISSING, f'{path}: no binding knows {flag}'
    return DONE, f'{count} definitions'


def rule_derive_identity(p):
    if len(p.chain) < 2 or p.identity() is None:
        return SKIP, 'the board has no base'
    for name in p.chain[:-1]:
        base = p.boards[name]
        if base.identity() is not None and same_identity(p.identity(), base.identity()):
            if not shared_with(p, base):
                return MISSING, (f'it has the numbers of {name}. Give it its own, or for a new silicon revision on the same board '
                                 f'set(KW_BOARD_SAME_IDENTITY {name})')
            return DONE, f'identity shared with {name}'
    return DONE, ''


def todos(p):
    section = p.elf and next((s for s in p.elf.sections if s.name == '.kw_todo'), None)
    return [t.decode('utf-8', 'replace') for t in p.elf.contents(section).split(b'\0') if t] if section else []


def rule_todo_list(p):
    free = sorted({t for t in todos(p) if t not in p.items})
    return (PLACEHOLDER, '; '.join(free)) if free else (DONE, '')


RULES = {name[5:]: f for name, f in list(globals().items()) if name.startswith('rule_')}
FILES_ONLY = {'files_alone', 'identity_unique', 'options_known', 'derive_erratum', 'derive_identity'}
CONFIGURED = {'dt_placeholder', 'mem_overlap', 'irq_range', 'derive_dangling', 'derive_budget', 'identity_set'}


# ---- the comparison
# ---- 비교

def in_devicetree(p, name):
    """name: a fact, the path of a node, or a path and a property of that node."""
    if name.startswith('KW_DT_'):
        return name in p.facts
    parent, _, prop = name.rpartition('/')
    return name in p.dt['origin'] or prop in p.dt['origin'].get(parent or '/', {})


def judge(p, item, found):
    """(status, detail) of an item that applies and is no group. found: what the log of a failed build says."""
    kind, name, built = item['kind'], item.get('name'), p.elf is not None
    if item['id'] in found:
        return MISSING, found[item['id']]
    if kind == 'file':
        for d in p.soc_dirs if item['layer'] == 'soc' else p.dirs:
            if os.path.exists(os.path.join(d, name)):
                return DONE, os.path.basename(d) + '/' + name
        dirs = p.soc_dirs if item['layer'] == 'soc' else p.dirs             # the result may be kept as evidence: no path of this machine
            # 결과를 증빙 자료로 보관할 수 있도록 이 머신의 경로를 뺀다.
        return MISSING, f'no {name} in {" ".join("/".join(d.split(os.sep)[-2:]) for d in dirs)}'
    if kind == 'set':
        return (DONE, p.values[name]) if p.values.get(name) else (MISSING, f'no file of the chain sets {name}')
    if kind == 'start':
        return SKIP, 'proven by a run: ' + ' '.join(item.get('tests', ()))
    if kind == 'rule':
        rule = name.replace('.', '_')
        if rule.startswith('derive_') and not derived(p):
            return SKIP, 'neither the board nor its chip has a base'
        if rule not in FILES_ONLY and (p.folder is None or not built and rule not in CONFIGURED):
            return SKIP, 'not judged: the image was not built'
        return RULES[rule](p)
    if kind == 'dt':
        if p.folder is None:
            return SKIP, 'not judged: the configure step failed'
        if not in_devicetree(p, name):
            return MISSING, f'{name} is not in the devicetree'
        origin = p.dt['origin'].get(name.rpartition('/')[0], {}).get(name.rpartition('/')[2], '')
        if re.search(r'\.overlay\.dts:\d+$', origin):                      # tests/port adds it to its images, no other image has it
            # tests/port만 자체 이미지에 추가하며 다른 이미지에는 없다.
            return SKIP, f'only in the conformance images, from {origin}: the board itself has none'
        return DONE, origin
    if not built:
        return SKIP, 'not judged: the image was not built'
    if item['id'] in p.absent:
        return (DONE, '') if p.elf.symbol(HAS + item['id']) else (MISSING, f'{name} is not defined')
    if kind == 'function':
        own = [y for y in p.elf.symbols if y.name == name and y.shndx]
        if not own:
            return MISSING, f'the image does not define {name}'
        return DONE, 'the default of the tree' if own[0].bind == 2 else ''   # 2: STB_WEAK
            # 2는 STB_WEAK다.
    return DONE, ''


def compare(p, contract):
    """[{id, status, detail}] in the order of the contract, and the tests that apply."""
    items, tests = contract
    p.items, p.absent = items, may_be_absent(items)
    found, other = ({}, '') if p.elf else log_findings(p.log, read_map(p.at('probe.map')) if p.folder else {}, items)
    marks, results = {*todos(p)}, {}
    for i, item in items.items():
        if 'any_of' in item:
            continue
        # Without the options the conditions are not known: only a condition on nothing or on the architecture can hold.
        # 옵션이 없으면 조건을 알 수 없다. 무조건 적용되거나 아키텍처에만 의존하는 조건만 참일 수 있다.
        if not holds(item['when'], p.facts):
            status, detail = SKIP, 'does not apply: ' + failed_terms(item['when'], p.facts)
        else:
            status, detail = judge(p, item, found)
            if status == MISSING and i in p.absent and i not in found:
                status = SKIP
            if status == DONE and i in marks:
                status, detail = PLACEHOLDER, 'KW_PORT_TODO: a stub'
        results[i] = {'id': i, 'status': status, 'detail': detail}
    rows = []
    for i, item in items.items():
        if 'any_of' not in item:
            rows.append(results[i])
            continue
        if not holds(item['when'], p.facts):
            row = {'id': i, 'status': SKIP, 'detail': 'does not apply: ' + failed_terms(item['when'], p.facts)}
        else:
            there = [results[o] for o in item['any_of'] if results[o]['status'] in (DONE, PLACEHOLDER)]
            row = {'id': i, 'status': SKIP, 'detail': 'not judged: the image was not built'} if p.elf is None else \
                  {'id': i, 'status': there[0]['status'], 'detail': there[0]['id']} if there else \
                  {'id': i, 'status': MISSING, 'detail': 'one of ' + ' '.join(item['any_of'])}
        rows.append(row)
    if p.elf is None and not any(r['status'] == MISSING for r in rows):
        rows.append({'id': 'build', 'status': MISSING, 'detail': other or f'the image {IMAGE} was not built'})
    return rows, [t for t, row in tests.items() if holds(row['when'], p.facts)]


def ports(ctx):
    """{name: Port} of every board that ctx (kwcli.run.Context) knows, without a build."""
    from kwcli import boards
    folders = {k: boards.directories(ctx, *k) for k in (('boards', 'board.cmake'), ('soc', 'soc.cmake'))}
    of_board, of_soc = folders.values()
    found = {}
    for name, b in boards.load(ctx).items():
        p = Port(name, b.chain, b.soc_chain, [of_board[n] for n in reversed(b.chain)], [of_soc[n] for n in reversed(b.soc_chain)],
                 {k: v[0] for k, v in b.values.items()}, b.cpu, b.arch)
        p.root, p.roots, p.boards = ctx.root, ctx.search_roots(), found
        p.bindings = [d for r in p.roots if os.path.isdir(d := os.path.join(r, 'dts', 'bindings'))]
        found[name] = p
    return found


def check(a):
    """kwcheck.py port"""
    from kwcli import run
    ctx = run.Context(os.path.abspath(a.root), a.app and os.path.abspath(a.app), [os.path.abspath(r) for r in a.extra])
    contract = load_contract(a.contract)
    try:
        every = ports(ctx)
        if a.board not in every:
            raise PortError(f'no board "{a.board}"{kwconf.nearest(a.board, every)}')
        p = every[a.board]
        p.read(a.tree, read_text(a.log) if a.log and os.path.exists(a.log) else '')
        rows, applies = compare(p, contract)
    except (run.Stop, kwconf.ConfError, ElfError) as e:
        raise PortError(str(e)) from None
    counts = {s: sum(r['status'] == s for r in rows) for s in (DONE, MISSING, PLACEHOLDER, SKIP)}
    ids = p.identity()
    result = {'format': 1, 'board': p.name, 'chain': p.chain, 'soc_chain': p.soc_chain, 'cpu': p.cpu, 'identity': ids and list(ids),
              'placeholder': bool(p.dt and p.dt['placeholder']), 'results': rows, 'tests': applies, 'counts': counts}
    text = json.dumps(result, indent=1) + '\n'
    if a.output:
        with open(a.output, 'w', encoding='utf-8') as f:
            f.write(text)
    if a.json:
        print(text, end='')
    else:
        width = max(len(r['id']) for r in rows)
        for r in rows:
            print(f'{r["status"]:<11} {r["id"]:<{width}}  {r["detail"]}'.rstrip())
        print(f'{p.name}: ' + ', '.join(f'{n} {s}' for s, n in counts.items()))
    return 1 if counts[MISSING] or a.strict and counts[PLACEHOLDER] else 0
