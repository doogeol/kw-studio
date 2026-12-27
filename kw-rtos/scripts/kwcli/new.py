"""kw new board|soc|driver|arch|app|module: files made from templates/ and from the porting contract. Nothing that exists is
overwritten; what is written builds at once. A derivative gets its base and its identity number, nothing else."""
import json
import os
import re

import kwport
from kwport import holds, number

from . import boards
from .run import Stop

TEMPLATES = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'templates')
TEST_CHIPS = range(0x4B70, 0x4B80)                  # numbers for tests, never for a part (boot contract)
                                                    # 테스트용 번호다. 실제 부품에 쓰면 안 된다(부팅 계약).
C_NAME = re.compile(r'[a-z][a-z0-9_]*$')


# ---- files
# 파일

def template(name, **values):
    """A file of templates/ with every @NAME@ replaced. A name that is not given is a mistake in this program."""
    with open(os.path.join(TEMPLATES, name + '.in'), encoding='utf-8') as f:
        return fill(f.read(), values)


def fill(text, values):
    return re.sub(r'@([A-Z_]+)@', lambda m: str(values[m.group(1)]), text)


def write(ctx, a, files, after=()):
    """files: {absolute path: text}. All or none; after: what the user has to do next."""
    there = [p for p in files if os.path.exists(p)]
    if there:
        raise Stop(f'{" ".join(ctx.path(p) for p in there)} exists: nothing was written', 1)
    dry = a.dry or ctx.dry
    for path, text in files.items():
        if not dry:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'x', encoding='utf-8') as f:
                f.write(text)
        print(ctx.path(path))
    for line in after:
        ctx.say(line)
    return 0


def c_name(name, what):
    if not C_NAME.match(name):
        raise Stop(f'"{name}": the name of {what} is a C identifier in lower case')


def place(ctx):
    """Where boards, chips and drivers are written: the last --root, else the application, else the tree."""
    return ctx.roots[-1] if ctx.roots else ctx.app or ctx.root


def other_name(name, names, what):
    if name in names:
        raise Stop(f'{what} {name} exists: {names[name]}', 1)


# ---- identity
# 식별 정보

def chips(ctx):
    """{chip: (its number or None, the chain of the chip, base first)}"""
    dirs = boards.directories(ctx, 'soc', 'soc.cmake')
    found = {}
    for name in dirs:
        chain = boards.chain_of(name, dirs, 'soc.cmake', 'KW_SOC_BASE', 'soc')
        value = [v['KW_BOARD_BOOT_CHIP_ID'][0] for _, v, _ in chain if v.get('KW_BOARD_BOOT_CHIP_ID')]
        found[name] = (number(value[-1]) if value else None, [n for n, _, _ in chain])
    return found


def chip_id(ctx, a):
    """(number, text behind it in the comment) for a new chip."""
    taken = {}
    for name, (value, _) in chips(ctx).items():
        taken.setdefault(value, name)
    value = a.chip_id
    if value is None:
        value = next((n for n in TEST_CHIPS if n not in taken), None)
        if value is None:
            raise Stop('every test number 0x4B70..0x4B7F is taken: give the number of the chip with --chip-id', 1)
    if value not in range(1, 0xFFFF):
        raise Stop(f'--chip-id {value:#x} is not in 1..0xFFFE')
    if value in taken:
        raise Stop(f'chip id {value:#06x} belongs to {taken[value]}', 1)
    test = ' PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.' if value in TEST_CHIPS else ''
    return f'0x{value:04X}', test


def board_id(ctx, a, soc, base=None):
    """The number of a new board on this chip. base: boards on its chain, whose numbers it must not have either."""
    chip = chips(ctx)[soc][0]
    if a.chip_id is not None and a.chip_id != chip:
        raise Stop('the chip id belongs to the chip, not to the board: kw new soc NAME --chip-id N')
    ids = {p.name: p.identity() for p in kwport.ports(ctx).values() if p.identity()}
    if a.board_id is None:
        value = next(n for n in range(1, 0xFFFF) if (chip, n) not in ids.values())
    else:
        value = a.board_id
    if value not in range(0xFFFF):
        raise Stop(f'--board-id {value:#x} is not in 0..0xFFFE')
    if chip is not None:
        for name, other in ids.items():
            if kwport.same_identity((chip, value), other):
                raise Stop(f'{name} has chip {other[0]:#06x}, board {other[1]:#06x}: 0x{value:04X} is taken'
                           + (' (0 stands for every board of a chip)' if 0 in (value, other[1]) else ''), 1)
    return f'0x{value:04X}'


# ---- board
# 보드

def cells(dirs, label):
    """(base, size) of the reg property that a chain of soc directories, derivative first, gives to a label; None: not found.
    For the first budgets only: the build checks the real memory map."""
    for folder in dirs:
        for path in sorted(kwport.sources(folder)):
            if path.endswith(('.dtsi', '.dts')):
                text = re.sub(r'/\*.*?\*/', '', kwport.read_text(path), flags=re.S)
                m = re.search(rf'(?:\b{label}:|&{label})[^{{;]*\{{[^}}]*?\breg = <(\w+) (\w+)>', text)
                if m:
                    return number(m.group(1)), number(m.group(2))
    return None


def limits(ctx, soc, like):
    """(load, ram) in bytes for a board on this chip; like: another board on it, or None."""
    dirs = boards.directories(ctx, 'soc', 'soc.cmake')
    own = [dirs[n] for n in reversed(chips(ctx)[soc][1])]
    code, data = cells(own, 'code_ram'), cells(own, 'data_ram')
    if code and data:
        text = ''.join(kwport.read_text(p) for d in reversed(own) for p in kwport.sources(d) if p.endswith('.dtsi'))
        loader = re.findall(r'kw,loader-ram-size = <(\w+)>', text)
        cpus = len(re.findall(r'\bcpu@\w+ \{', text)) or 1
        return code[1] - (number(loader[-1]) if loader else 0), data[1] - (48 + 12 * (cpus - 1) + 7) // 8 * 8
    if like:
        every = {k: v[0] for k, v in kwport.kwsize.read_budgets(kwport.ports(ctx)[like.name].budgets(), '').items()}
        return every['load'], every['ram']
    raise Stop(f'no reg of code_ram and data_ram in {" ".join(own)}: a soc.dtsi gives its memories these labels', 1)


def defines(like):
    """What the boards of a chip tell its soc.dtsi in front of the include."""
    for folder in like.dirs if like else ():
        path = os.path.join(folder, 'board.dts')
        if os.path.exists(path):
            head = kwport.read_text(path).split('#include "soc.dtsi"')[0]
            return ''.join(line + '\n' for line in re.findall(r'^#define .*$', head, re.M))
    return ''


def board(ctx, a):
    c_name(a.name, 'a board')
    every = boards.load(ctx)
    other_name(a.name, boards.directories(ctx, 'boards', 'board.cmake'), 'board')
    folder, known = os.path.join(place(ctx), 'boards', a.name), chips(ctx)
    if a.soc and a.soc not in known:
        raise Stop(f'no chip "{a.soc}"{boards.kwconf.nearest(a.soc, known)}. There are: {" ".join(known)}', 1)
    after = [f'next: kw port check {a.name}']
    if a.from_:
        if a.from_ not in every or every[a.from_].arch == 'sim':
            raise Stop(f'no board "{a.from_}" to derive from{boards.kwconf.nearest(a.from_, every)}', 1)
        base = every[a.from_]
        if a.cpu and a.cpu != base.cpu:
            raise Stop('--cpu: another CPU kind is another chip: --soc names it, and set(KW_CPU_DEFAULT) in board.cmake its kind')
        soc = a.soc or base.soc
        if a.same_identity:
            if a.board_id is not None or a.chip_id is not None:
                raise Stop('--same-identity: the board keeps the numbers of its base, --board-id and --chip-id give it others')
            if base.soc not in known[soc][1] and soc not in known[base.soc][1]:
                raise Stop(f'--same-identity: {soc} is no revision of {base.soc}: neither is derived from the other', 1)
            if known[soc][0] != known[base.soc][0]:
                raise Stop(f'--same-identity: {soc} has a number of its own, so it is no silicon revision of {base.soc}: '
                           'kw new soc --same-identity', 1)
            identity = ('# The same board with a new silicon revision: it has the numbers of its base on purpose.\n'
                        f'set(KW_BOARD_SAME_IDENTITY {a.from_})\n')
        else:
            identity = ('# Number of the board in the boot contract, for the header of an image file.\n'
                        f'set(KW_BOARD_BOOT_BOARD_ID {board_id(ctx, a, soc)})\n')
        text = template('board/derived.cmake', NAME=a.name, BASE=a.from_, IDENTITY=identity.rstrip('\n'),
                        SOC_LINE=f'set(KW_SOC        {a.soc})\n' if a.soc else '')
        return write(ctx, a, {os.path.join(folder, 'board.cmake'): text}, after)
    if not a.soc:
        raise Stop('a new board needs --soc CHIP, or --from BASE. kw list socs')
    if a.same_identity:
        raise Stop('--same-identity needs --from BASE')
    like = next((b for b in every.values() if b.soc == a.soc and (not a.cpu or b.cpu == a.cpu)), None)
    if a.cpu and not like:                  # only a chip derived from this one has a board with this CPU: it tells soc.dtsi the same
                                            # 이 칩의 파생 칩에만 이 CPU를 쓰는 보드가 있다. soc.dtsi에도 같은 정보를 알린다.
        like = next((b for b in every.values() if b.cpu == a.cpu and a.soc in known.get(b.soc, (0, ()))[1]), None)
    cpu = a.cpu or (like and like.cpu)
    if not cpu:
        raise Stop(f'--cpu: no other board has the chip {a.soc}: say which CPU kind it is')
    kinds = boards.cpu_table(ctx)
    if cpu not in kinds or kinds[cpu] == 'sim':
        raise Stop(f'no CPU kind "{cpu}"{boards.kwconf.nearest(cpu, kinds)}')
    load, ram = limits(ctx, a.soc, like)
    return write(ctx, a, {
        os.path.join(folder, 'board.cmake'): template('board/board.cmake', NAME=a.name, SOC=a.soc, CPU=cpu, BOARD_ID=board_id(ctx, a, a.soc)),
        os.path.join(folder, 'board.dts'): template('board/board.dts', NAME=a.name, DEFINES=defines(like)),
        os.path.join(folder, 'budgets.conf'): template('board/budgets.conf', LOAD=load, RAM=ram)}, after)


# ---- stubs from the contract
# 계약에서 만든 스텁

def condition(when):
    """The terms of an item as an #if of C, without those on the architecture; '' if none is left."""
    terms = []
    for term in when:
        no, name, op, value = kwport.TERM.match(term).groups()
        if name != 'arch':
            terms.append(no + name + ({'=': f' == {value}', '>': f' > {value}', None: ''}[op]))
    return ' && '.join(terms)


def stubs(layer, arch):
    """The items of a layer that a generator writes a stub for."""
    items, _ = kwport.load_contract()
    later = {o for i in items.values() for o in i.get('any_of', ())[1:]}          # of alternatives the first one
        # 여러 대안 중 첫 번째
    return [i for i in items.values() if i['layer'] == layer and 'stub' in i and i['id'] not in later and
            (arch is None or all(holds([t], {'arch': arch}) for t in i['when'] if t.startswith('arch=')))]


def mark(item):
    return f'KW_PORT_TODO("{item["id"]}");'


def in_header(items):
    """(numbers, which assembly sees too; the C part) for macros and inline functions."""
    numbers, calls = '', ''
    for i in items:
        if i['kind'] == 'macro' and '(' not in i['stub'].split()[1]:
            numbers += i['stub'] + '\n'
            calls += mark(i) + '\n'
        elif i['kind'] in ('macro', 'call'):
            calls += f'{i["stub"]}\n{mark(i)}\n'
        elif i['kind'] == 'inline':
            body = ' '.join(x for x in (mark(i), i['stub']) if x)
            text = f'static inline {i["decl"]} {{ {body} }}\n'
            guard = condition(i['when'])
            calls += f'#if {guard}\n{text}#endif\n' if guard else text
    return numbers + ('\n' if numbers else ''), calls + '\n'


def in_source(items):
    """(includes, functions) for linked functions."""
    items = [i for i in items if i['kind'] == 'function']
    text = ''
    for i in items:
        guard = condition(i['when'])
        body = ''.join(f'    {line}\n' for line in (mark(i), i['stub']) if line)
        text += (f'\n#if {guard}' if guard else '') + f'\n/* {i["id"]} */\n{i["decl"]}\n{{\n{body}}}\n' + ('#endif\n' if guard else '')
    return ''.join(f'#include <{h}>\n' for h in dict.fromkeys(i['header'] for i in items)), text.rstrip('\n')


# ---- chip
# 칩

CORES = {'cortex-m0': ('armv6-m', 'arm,cortex-m0'), 'cortex-m0plus': ('armv6-m', 'arm,cortex-m0+')}


def soc(ctx, a):
    c_name(a.name, 'a chip')
    known = chips(ctx)
    other_name(a.name, boards.directories(ctx, 'soc', 'soc.cmake'), 'chip')
    folder = os.path.join(place(ctx), 'soc', a.name)
    if a.from_:
        if a.from_ not in known or a.from_ == 'sim':
            raise Stop(f'no chip "{a.from_}" to derive from{boards.kwconf.nearest(a.from_, known)}', 1)
        if a.cpu:
            raise Stop('--cpu: a derived chip has the core of its base until its soc.dtsi says something else')
        if a.same_identity and a.chip_id is not None:
            raise Stop('--same-identity: the chip keeps the number of its base, --chip-id gives it another')
        if a.same_identity:
            identity = '# No KW_BOARD_BOOT_CHIP_ID: a silicon revision has the number of its chip.'
        else:
            value, test = chip_id(ctx, a)
            identity = f'# Number of the chip in the boot contract.{test}\nset(KW_BOARD_BOOT_CHIP_ID {value})'
        return write(ctx, a, {os.path.join(folder, 'soc.cmake'): template('soc/derived.cmake', NAME=a.name, BASE=a.from_, IDENTITY=identity)},
                     [f'next: kw new board NAME --from BASE --soc {a.name}'])
    if a.same_identity:
        raise Stop('--same-identity needs --from BASE')
    kinds = boards.cpu_table(ctx)
    if not a.cpu:
        raise Stop('a new chip needs --cpu KIND, or --from BASE')
    if a.cpu not in kinds or kinds[a.cpu] == 'sim':
        raise Stop(f'no CPU kind "{a.cpu}"{boards.kwconf.nearest(a.cpu, kinds)}')
    arch = kinds[a.cpu]
    value, test = chip_id(ctx, a)
    items = stubs('soc', arch)
    numbers, calls = in_header(items)
    includes, functions = in_source(items)
    up = a.name.upper()
    core, compatible = CORES.get(a.cpu, ('armv7-m', cpu_compatible(ctx, a.cpu)))
    prio = '' if core == 'armv6-m' else '\n&nvic {\n\tarm,num-irq-priority-bits = <3>;\t/* PLACEHOLDER: a fact of the chip, 3 to 8 */\n};'
    dtsi = template(f'soc/{arch}.dtsi', NAME=a.name, CORE=core, CORE_COMPATIBLE=compatible, PRIO=prio) if \
        os.path.exists(os.path.join(TEMPLATES, 'soc', arch + '.dtsi.in')) else None
    if dtsi is None:
        raise Stop(f'no template of a soc.dtsi for {arch}')
    return write(ctx, a, {
        os.path.join(folder, 'soc.cmake'): template('soc/soc.cmake', NAME=a.name, CHIP_ID=value, TEST_ID=test),
        os.path.join(folder, 'soc.dtsi'): dtsi.rstrip('\n') + '\n',
        os.path.join(folder, 'kw_soc.h'): template('soc/kw_soc.h', NAME=a.name, UP=up, ARCH=arch, NUMBERS=numbers,
                                                   CALLS=calls + 'KW_PORT_TODO("soc.core_id_asm");\n\n'),
        os.path.join(folder, 'kw_soc_asm.inc'): template('soc/kw_soc_asm.inc', NAME=a.name, ZERO='movs  \\rd, #0' if arch == 'arm' else 'li    \\rd, 0'),
        os.path.join(folder, f'{a.name}_hooks.c'): template('soc/soc_hooks.c', NAME=a.name, INCLUDES=includes, FUNCTIONS=functions)},
        [f'next: kw new board NAME --soc {a.name} --cpu {a.cpu}'])


def cpu_compatible(ctx, kind):
    text = kwport.read_text(os.path.join(ctx.root, 'cmake', 'kw_cpu.cmake'))
    return re.search(rf'kw_cpu_row\({re.escape(kind)}\s[^)]*?COMPATIBLE\s+(\S+)', text).group(1)


# ---- architecture
# 아키텍처

def arch(ctx, a):
    c_name(a.name, 'an architecture')
    items = stubs('arch', None)
    numbers, calls = in_header(items)
    includes, functions = in_source([i for i in items if i['id'] not in ('arch.start_secondaries', 'arch.atomic_selftest')])
    folder, up = os.path.join(ctx.root, 'arch', a.name), a.name.upper()
    starts = [i for i in kwport.load_contract()[0].values() if i.get('kind') == 'start']
    return write(ctx, a, {
        os.path.join(folder, 'CMakeLists.txt'): template('arch/CMakeLists.txt', NAME=a.name),
        os.path.join(folder, 'include', 'kw_arch_cpu.h'): template('arch/kw_arch_cpu.h', NAME=a.name, UP=up, NUMBERS=numbers, CALLS=calls),
        os.path.join(folder, f'kw_{a.name}_boot.c'): template('arch/boot.c', NAME=a.name, TODO='\n'.join(mark(i) for i in starts)),
        os.path.join(folder, f'kw_{a.name}_port.c'): template('arch/port.c', NAME=a.name, INCLUDES=includes, FUNCTIONS=functions)},
        ['to be edited by hand, one row or branch each:',
         '  include/kw/cpu_kind.h        a number for each CPU kind',
         f'  cmake/kw_cpu.cmake           kw_cpu_row(<kind> ARCH {a.name} TOOLCHAIN <name> ...)',
         '  cmake/toolchain/<name>.cmake the compiler',
         '  arch/common/image.ld.in      sections that only this architecture has',
         '  scripts/kwlint.py            its instruction sets',
         f'  scripts/kwcli/templates/soc/{a.name}.dtsi.in, for "kw new soc"'])


# ---- driver
# 드라이버

def sections(name):
    """{part: text} of a class file of templates/driver/."""
    with open(os.path.join(TEMPLATES, 'driver', name + '.c.in'), encoding='utf-8') as f:
        parts = re.split(r'^== (\w+)\n', f.read(), flags=re.M)
    return dict(zip(parts[1::2], parts[2::2]))


def classes(ctx):
    with open(os.path.join(ctx.root, 'dts', 'bindings', 'classes.json'), encoding='utf-8') as f:
        return json.load(f)


def compatibles(ctx):
    """{compatible: binding file} of every root."""
    found = {}
    for root in ctx.search_roots():
        for top, _, files in os.walk(os.path.join(root, 'dts', 'bindings')):
            for file in sorted(files):
                if file.endswith('.json') and file != 'classes.json':
                    with open(os.path.join(top, file), encoding='utf-8') as f:
                        names = json.load(f).get('compatible', [])
                    found.update(dict.fromkeys([names] if isinstance(names, str) else names, os.path.join(top, file)))
    return found


def driver(ctx, a):
    c_name(a.name, 'a driver')
    known, kind = classes(ctx), a.class_
    if kind not in known or 'host tests only' in known[kind].get('doc', ''):
        raise Stop(f'no class "{kind}"{boards.kwconf.nearest(kind, known)}. There are: {" ".join(k for k in known if k != "test")}')
    if kind != 'none' and not os.path.exists(os.path.join(ctx.root, 'include', 'kw', 'drivers', kind + '.h')):
        raise Stop(f'the class {kind} is not written yet: there is no include/kw/drivers/{kind}.h')
    name = a.name
    compatible = a.compatible or 'kw,' + name.replace('_', '-')
    if not re.match(r'[a-z0-9.-]+,[A-Za-z0-9.+_-]+$', compatible):
        raise Stop(f'--compatible "{compatible}": expected "maker,name"')
    taken = compatibles(ctx)
    if compatible in taken:
        raise Stop(f'"{compatible}" belongs to {ctx.path(taken[compatible])}', 1)
    own = {**sections('default'), 'proto': '', **sections(kind)}
    values = {'NAME': name, 'UP': name.upper(), 'CLASS': kind, 'COMPATIBLE': compatible}
    waits = own['run'].strip() == 'yes'
    if not own['isr']:
        own['isr'] = template('driver/isr.c', **values, DONE='        kw_drv_wake(&d->wait);\n',
                              POLLED=' kw_drv_wait() calls it for polling, too.') if waits else \
            template('driver/isr.c', **values, DONE='', POLLED='')
    values['RUN'] = template('driver/run.c', **values) if waits else ''
    table = own.pop('api', '')
    if table:
        head, entries = table.split('\n', 1)
        values['TABLE'] = f'const {head} {name}_api = {{      /* not static: the generated device objects point to it */\n{fill(entries, values)}}};\n\n'
        values['API'] = f'    .api = &{name}_api,\n'
    else:
        values['TABLE'] = values['API'] = ''
    for part, text in own.items():
        if part != 'run':
            values[part.upper()] = fill(text, values)
    values['OPS'] = values['OPS'].rstrip('\n') + '\n'
    values['ISR'] = values['ISR'].rstrip('\n') + '\n'
    for part in ('CONFIG', 'PROPS', 'FIELDS'):
        values[part] = values[part].rstrip('\n')
    if values['PROPS']:
        values['PROPS'] = '\n' + values['PROPS'].lstrip('\n')
    top = place(ctx)
    header = template('driver/driver.h', **values)
    if values['PROTO']:
        header = header.replace(f'\n#endif /* DRV_{values["UP"]}_H */', values['PROTO'] + f'\n#endif /* DRV_{values["UP"]}_H */')
    tests = os.path.join(top, 'tests', 'drivers', kind)
    files = {
        os.path.join(top, 'drivers', kind, name + '.h'): header,
        os.path.join(top, 'drivers', kind, name + '.c'): template('driver/driver.c', **values),
        os.path.join(top, 'dts', 'bindings', kind, name + '.json'): template('driver/binding.json', **values),
        os.path.join(top, 'tests', 'models', name + '_model.h'): template('driver/model.h', **values),
        os.path.join(top, 'tests', 'models', name + '_model.c'): template('driver/model.c', **values),
        os.path.join(tests, f'test_{name}.c'): template('driver/test.c', **values),
        os.path.join(tests, name + '.cmake'): template('driver/test.cmake', **values),
        os.path.join(tests, name + '.overlay.dts'): template('driver/overlay.dts', **values)}
    if top == ctx.root and not os.path.exists(os.path.join(tests, 'CMakeLists.txt')):
        files[os.path.join(tests, 'CMakeLists.txt')] = template('driver/class.CMakeLists.txt', **values)
    more = '' if top == ctx.root else f'--root {ctx.path(top)} '
    return write(ctx, a, files, [f"next: kw {more}test -R '^drivers_{name}[.]'"])


# ---- application and module
# 애플리케이션과 모듈

def outside(ctx, a, files, after):
    folder = os.path.abspath(a.dir or a.name)
    if not os.path.exists(os.path.join(folder, '.gitignore')):      # git must not take what kw builds there for a change
        # git이 kw가 거기서 빌드한 결과를 변경 사항으로 보면 안 된다.
        files = {**files, '.gitignore': 'build/\n'}
    return write(ctx, a, {os.path.join(folder, name): text for name, text in files.items()}, [line.replace('DIR', ctx.path(folder)) for line in after])


def app(ctx, a):
    c_name(a.name, 'an application')
    return outside(ctx, a, {'CMakeLists.txt': template('app/CMakeLists.txt', NAME=a.name), 'main.c': template('app/main.c', NAME=a.name)},
                   ['next: kw --app DIR build BOARD'])


def module(ctx, a):
    c_name(a.name, 'a module')
    if len(a.name) > 15:
        raise Stop(f'"{a.name}": the loader keeps 15 characters of a name')
    kind = a.kind or 'driver'
    return outside(ctx, a, {'CMakeLists.txt': template('module/CMakeLists.txt', NAME=a.name),
                            a.name + '.c': template(f'module/{kind}.c', NAME=a.name)},
                   ['next: kw build BOARD -t IMAGE.sdk, then cmake -S DIR -B DIR/build -DKW_SDK=<tree>/images/IMAGE/sdk'])
