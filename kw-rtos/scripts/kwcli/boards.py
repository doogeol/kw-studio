"""kw list, show, diff, affected and config: chips, boards and what the build makes of them.

The families come from board.cmake and soc.cmake, which hold nothing but set(). Every effective value (show, diff,
config) is read from the files that the build itself writes when it configures the tree of the board."""
import fnmatch
import glob
import json
import os
import re

import kwconf
import kwelf
import kwsize

from .run import Stop, capture

SET = re.compile(r'\bset[ \t]*\(\s*(\w+)((?:"(?:\\.|[^"\\])*"|[^"()])*)\)')
WORD = re.compile(r'"((?:\\.|[^"\\])*)"|([^\s"]+)', re.S)
NOT_BOARD = ('board', 'soc')                        # layers of kwconf.py that hold for every image of a board
                                                    # 보드의 모든 이미지에 적용되는 kwconf.py 계층


# ---- families
# 계열

class Board:
    """chain, soc_chain: names, base first. values: {variable: (value, file, number of words)} of both chains, as CMake
    sees them: a list is joined with ";"."""

    def __init__(self, name, chain, values, soc_chain, dirs, cpus):
        self.name, self.chain, self.values, self.soc_chain, self.dirs = name, chain, values, soc_chain, dirs
        self.soc, self.cpu = self.value('KW_SOC'), self.value('KW_CPU_DEFAULT')
        self.arch = cpus.get(self.cpu, '')

    def value(self, name):
        return self.values.get(name, ('', ''))[0]


def variables(path):
    """{name: [word, ...]} of the set() lines of a .cmake file."""
    with open(path, encoding='utf-8') as f:
        text = re.sub(r'("(?:\\.|[^"\\])*")|#[^\n]*', lambda m: m.group(1) or '', f.read())
    return {name: [bare or re.sub(r'\\(.)', r'\1', quoted) for quoted, bare in WORD.findall(words)]
            for name, words in SET.findall(text)}


def directories(ctx, folder, file):
    """{name: directory} of every <root>/<folder>/<name>/<file>."""
    found = {}
    for root in ctx.search_roots():
        for path in sorted(glob.glob(os.path.join(glob.escape(root), folder, '*', file))):
            folder_of = os.path.dirname(path)
            name = os.path.basename(folder_of)
            if name in found:
                raise Stop(f'{name} exists more than once: {found[name]} {folder_of}', 1)
            found[name] = folder_of
    return found


def chain_of(name, dirs, file, base, who):
    """[(name, {variable: words}, path)], base first."""
    chain = []
    while name:
        if name not in dirs or name in [n for n, _, _ in chain]:
            raise Stop(f'{who}: no {file[:-6]} "{name}"{kwconf.nearest(name, dirs)}' if name not in dirs
                       else f'{who}: {name} is derived from itself', 1)
        path = os.path.join(dirs[name], file)
        values = variables(path)
        chain.insert(0, (name, values, path))
        name, who = ';'.join(values.get(base, [])), f'{base} in {path}'
    return chain


def cpu_table(ctx):
    """{CPU kind: architecture}"""
    with open(os.path.join(ctx.root, 'cmake', 'kw_cpu.cmake'), encoding='utf-8') as f:
        return dict(re.findall(r'^\s*kw_cpu_row\((\S+)\s+ARCH\s+(\w+)', f.read(), re.M))


def load(ctx):
    """{name: Board}, sorted by name."""
    boards, socs, cpus = directories(ctx, 'boards', 'board.cmake'), directories(ctx, 'soc', 'soc.cmake'), cpu_table(ctx)
    found = {}
    for name in sorted(boards):
        chain = chain_of(name, boards, 'board.cmake', 'KW_BOARD_BASE', 'board')
        values = {key: (';'.join(words), path, len(words)) for _, own, path in chain for key, words in own.items()}
        soc_chain = chain_of(values['KW_SOC'][0] if 'KW_SOC' in values else '', socs, 'soc.cmake', 'KW_SOC_BASE', f'KW_SOC of board {name}')
        values.update((key, (';'.join(words), path, len(words))) for _, own, path in soc_chain for key, words in own.items())
        dirs = [boards[n] for n, _, _ in reversed(chain)] + [socs[n] for n, _, _ in reversed(soc_chain)]
        found[name] = Board(name, [n for n, _, _ in chain], values, [n for n, _, _ in soc_chain], dirs, cpus)
    if not found:
        raise Stop(f'no boards/<board>/board.cmake below {" ".join(ctx.search_roots())}')
    return found


def find(ctx, name):
    boards = load(ctx)
    if name not in boards:
        raise Stop(f'no board "{name}"{kwconf.nearest(name, boards)}. There are: {" ".join(boards)}')
    return boards[name]


# ---- list
# 목록

def list_boards(ctx, a):
    boards = load(ctx)
    if a.json:
        print(json.dumps([{'name': b.name, 'base': b.chain[-2] if len(b.chain) > 1 else None, 'soc': b.soc, 'cpu': b.cpu,
                           'arch': b.arch} for b in boards.values()], indent=1))
    elif not a.tree:
        print('\n'.join(boards))
    else:
        order = sorted(boards.values(), key=lambda b: b.chain)              # a base comes right before its derivatives
            # 기반 항목은 그 파생 항목 바로 앞에 둔다.
        for b in order:
            print(f'{"  " * (len(b.chain) - 1) + b.name:<24} {" <- ".join(reversed(b.soc_chain)):<28} {b.cpu}')
    return 0


def list_socs(ctx, a):
    print('\n'.join(sorted(directories(ctx, 'soc', 'soc.cmake'))))
    return 0


def list_samples(ctx, a):
    print('\n'.join(sorted(os.path.basename(os.path.dirname(p))
                           for p in glob.glob(os.path.join(glob.escape(ctx.root), 'samples', '*', 'CMakeLists.txt')))))
    return 0


def option_table(ctx):
    try:
        return kwconf.parse_header(os.path.join(ctx.root, 'include', 'kw', 'kw_config.h'))
    except kwconf.ConfError as e:
        raise Stop(str(e), 1) from None


def list_options(ctx, a):
    want = (a.pattern or '*').upper()
    want = want if re.search(r'[*?\[]', want) else f'*{want}*'
    options = [o for name, o in option_table(ctx).items() if fnmatch.fnmatchcase(name, want)]
    if not options:
        raise Stop(f'no option matches {a.pattern}', 1)
    for o in options:
        print(f'{o.name}  {o.type} {o.spec}, default {o.default}\n    {o.help}')
    return 0


def list_tests(ctx, a):
    """The areas of the host tree. Their tests are called <area>.<variant>."""
    found = set()
    for top, folders, files in os.walk(os.path.join(ctx.root, 'tests')):
        folders[:] = [d for d in folders if os.path.relpath(os.path.join(top, d), ctx.root)
                      not in ('tests/target', 'tests/build')]               # programs for a chip, compile-only sets
                          # 칩용 프로그램과 컴파일만 하는 집합
        if 'CMakeLists.txt' in files:
            with open(os.path.join(top, 'CMakeLists.txt'), encoding='utf-8') as f:
                text = re.sub(r'#.*', '', f.read())
            found.update(re.findall(r'\bkw_add_host_test\(\s*(\w+)', text) + re.findall(r'\badd_test\(\s*NAME\s+([\w.]+)\s', text))
    found.update('tool.' + os.path.basename(p)[5:-3] for p in glob.glob(os.path.join(glob.escape(ctx.root), 'tests/tools/test_*.py')))
    print('\n'.join(sorted(found)))
    return 0


# ---- show, diff, config
# show, diff, config 명령

def read(path):
    try:
        with open(path, encoding='utf-8') as f:
            return f.read()
    except FileNotFoundError:
        raise Stop(f'{path} is missing: is this a tree of kw-rtos?', 1) from None


def options_of(ctx, folder, table):
    """{option: {value, layer, file}} of an object set: every option, those that no layer set with their default."""
    layers = dict((n, w) for n, w in re.findall(r'^#define (KW_CFG_\w+) \S+ /\* (.*) \*/$',
                                                read(os.path.join(folder, 'kw_autoconf.h')), re.M))
    cache = ctx.path(os.path.normpath(os.path.join(folder, '..', '..', 'CMakeCache.txt')))
    found = {}
    for name, value in re.findall(r'^set\(CFG_(\w+) "(.*)"\)$', read(os.path.join(folder, 'kw_autoconf.cmake')), re.M):
        name = 'KW_CFG_' + name
        layer, _, file = layers.get(name, '').partition(' in ')
        if not layer:
            layer, file = 'default', os.path.relpath(table[name].where, ctx.root)
        found[name] = {'value': value, 'layer': layer, 'file': file or cache}
    return found


def object_set(ctx, tree, image):
    """Directory of the image that show and config describe. Without a name: one with the devicetree of the board alone, and
    of these the one with the fewest values of its own, because the values and devices of the board are asked for; an object
    set where the board builds no image."""
    folders = sorted(f for f in glob.glob(os.path.join(glob.escape(tree), 'images', '*'))
                     if os.path.exists(os.path.join(f, 'kw_autoconf.cmake')))
    images = [f for f in folders if os.path.exists(os.path.join(f, 'objects.txt'))] or folders
    if image:
        images = [f for f in folders if os.path.basename(f) == image]
    if not images:
        names = ' '.join(os.path.basename(f) for f in folders)
        raise Stop(f'{ctx.path(tree)} has no image {image or ""}{kwconf.nearest(image or "", names.split())}. There are: {names}')

    def own_values(folder):
        layers = re.findall(r'/\* (\S+) .* in .* \*/$', read(os.path.join(folder, 'kw_autoconf.h')), re.M)
        return len([x for x in layers if x not in NOT_BOARD])

    def not_the_board(folder):
        path = os.path.join(folder, 'gen', 'board.dts.in')          # #include lines: the board file, then the overlays
            # #include 행은 보드 파일, 오버레이 순이다.
        return not os.path.exists(path) or read(path).count('#include') > 1
    return min(images, key=lambda f: (not_the_board(f), own_values(f), f))


def facts_of(folder, origin):
    """{name: {value, file}} of the numbers in devicetree_facts.h. The comment there names the node of a number or, in
    parentheses, its property in /chosen or /; a number without a comment belongs to the one before. The others are
    results of the generator, such as the highest interrupt line: "computed"."""
    found, path, prop = {}, '', ''
    for name, value, comment in re.findall(r'^#define (KW_DT_\w+)\s+(\w+)[ \t]*(?:/\* (.*) \*/)?$',
                                           read(os.path.join(folder, 'gen', 'devicetree_facts.h')), re.M):
        if comment:
            node = re.match(r'(/[\w@,./+-]*)', comment)
            path, prop = (node.group(1), 'reg') if node else ('', '')
            chosen = re.search(r'\((kw,[\w-]+)\)$', comment)
            if chosen:
                prop = chosen.group(1)
                path = '/chosen' if prop in origin.get('/chosen', {}) else '/'
        of_node = origin.get(path, {})
        found[name] = {'value': value, 'file': of_node.get('interrupts' if '_IRQ' in name else prop, 'computed')}
    return found


def describe(ctx, name, image):
    """Everything that show prints and diff compares."""
    board = find(ctx, name)
    table = option_table(ctx)
    tree = configured(ctx, board)
    folder = object_set(ctx, tree, image)
    image = os.path.basename(folder)
    dt = json.loads(read(os.path.join(folder, 'gen', 'devicetree_generated.json')))
    origin = dt.get('origin', {})
    devices = {}
    for d in dt['devices']:
        own = origin.get(d['path'], {})
        devices[d['name']] = {
            'class': d['class'], 'driver': d['driver'], 'compatible': d['compatible'],
            'reg': ' '.join(f'{base:#010x}+{size:#x}' for base, size in d['reg']),
            'irq': ' '.join(f'{line} prio {prio}' for line, prio in d['irqs']), 'aliases': ' '.join(d['aliases']),
            'file': own.get('compatible', dt['source']),
            'files': {'reg': own.get('reg', ''), 'irq': own.get('interrupts', '')}}
    budgets = [p for d in reversed(board.dirs[:len(board.chain)]) if os.path.exists(p := os.path.join(d, 'budgets.conf'))]
    if ctx.app and os.path.exists(p := os.path.join(ctx.app, 'budgets.conf')):
        budgets.append(p)
    try:
        budget = {key: {'value': str(limit), 'file': short(ctx, where)}
                  for key, (limit, where) in sorted(kwsize.read_budgets(budgets, image).items())}
    except kwelf.ElfError:                          # an object set has no budget
                                                    # 오브젝트 집합에는 크기 한도가 없다.
        budget = {}
    identity = {key: {'value': value, 'file': short(ctx, path)} for key, (value, path, _) in sorted(board.values.items())
                if key.startswith(('KW_BOARD_BOOT_', 'KW_BOARD_SAME_IDENTITY')) and value}
    return {'format': 1, 'board': name, 'chain': board.chain, 'soc_chain': board.soc_chain, 'cpu': board.cpu, 'image': image,
            'placeholder': dt['placeholder'], 'tree': ctx.path(tree), 'options': options_of(ctx, folder, table),
            'facts': facts_of(folder, origin), 'devices': devices, 'budget': budget, 'identity': identity,
            'runner': {key: {'value': value, 'file': short(ctx, path)} for key, (value, path, _) in sorted(board.values.items())
                       if key.startswith('KW_RUNNER_') and value}}


def short(ctx, path):
    return path[len(ctx.root) + 1:] if path.startswith(ctx.root + os.sep) else path


def configured(ctx, board):
    """The tree of a board after a configure run."""
    if board.arch == 'riscv':
        from .doctor import examine                 # that module needs this one
                                                    # 해당 모듈이 이 모듈에 의존한다.
        if examine(ctx)['boards'][board.name][0] == 'FRONT END ONLY':
            # Only kwbuild.py may make a tree that parses with clang: it would take one of cmake for a tree that builds.
            # clang으로 파싱하는 트리는 kwbuild.py만 만들 수 있다. cmake가 만든 트리는 빌드 가능한 트리로 인식하기 때문이다.
            tree = ctx.tree(board.name)
            ctx.must(ctx.kwbuild('--boards', board.name), hide=True)
            return tree
    return ctx.configure(board.name)


def show_board(ctx, a):
    if ctx.dry:
        configured(ctx, find(ctx, a.name))
        return 0
    d = describe(ctx, a.name, a.image)
    if a.json:
        print(json.dumps(d, indent=1))
        return 0
    print(f'board      {" <- ".join(reversed(d["chain"]))}{"  (TEMPORARY placeholder hardware)" if d["placeholder"] else ""}')
    print(f'SoC        {" <- ".join(reversed(d["soc_chain"]))}\nCPU        {d["cpu"]}\nimage      {d["image"]} in {d["tree"]}')
    for title, rows in (('options', d['options']), ('facts', d['facts']), ('budget', d['budget']), ('identity', d['identity']),
                        ('runners', {k[10:].lower(): v for k, v in d['runner'].items()})):
        print(f'\n{title}' if rows else f'\n{title}: none')
        for name, r in rows.items():
            where = f'{r["layer"]}, {r["file"]}' if 'layer' in r else r['file']
            print(f'  {name:<30} {r["value"]:<18} {where}')
    print('\ndevices' if d['devices'] else '\ndevices: none')
    for name, r in d['devices'].items():
        print(f'  {name:<10} {r["class"]:<9} {r["driver"]:<10} {r["reg"]:<20} {"irq " + r["irq"] if r["irq"] else "":<14} {r["file"]}'.rstrip())
    return 0


def values(d):
    """{what: (value, origin)} of a description, for diff."""
    flat = {'SoC': (d['soc_chain'][-1], ''), 'CPU': (d['cpu'], '')}
    for part in ('options', 'facts', 'budget', 'identity', 'runner'):
        for name, r in d[part].items():
            flat[f'budget {name}' if part == 'budget' else name] = (r['value'], r['file'])
    for name, r in d['devices'].items():
        flat[f'device {name}'] = (r['compatible'], r['file'])
        flat.update((f'device {name} {key}', (r[key], r['files'].get(key) or r['file'])) for key in ('reg', 'irq', 'aliases'))
    return flat


def diff_board(ctx, a):
    if ctx.dry:
        for name in (a.a, a.b):
            configured(ctx, find(ctx, name))
        return 0
    one, two = values(describe(ctx, a.a, None)), values(describe(ctx, a.b, None))
    rows = []
    for key in [*one, *(k for k in two if k not in one)]:
        device = ' '.join(key.split()[:2])
        if key.startswith('device ') and key != device and not (device in one and device in two):
            continue                                # the line of the device says that only one board has it
                                                    # 장치 행에 이 장치를 가진 보드가 하나뿐이라고 적혀 있다.
        (v, f), (w, g) = one.get(key, ('-', '')), two.get(key, ('-', ''))
        if v != w:
            rows.append({'name': key, a.a: v, f'{a.a} file': f, a.b: w, f'{a.b} file': g})
    if a.json:
        print(json.dumps(rows, indent=1))
    else:
        for r in rows:
            sides = [f'{r[b]}{" (" + r[b + " file"] + ")" if r[b + " file"] else ""}' for b in (a.a, a.b)]
            print(f'{r["name"]}: {sides[0]} | {sides[1]}')
    return 1 if rows else 0


def config(ctx, a):
    board, table = find(ctx, a.board), option_table(ctx)
    unknown = [n for n in a.name if n not in table]
    if unknown:
        raise Stop('\n'.join(f'no option {n}{kwconf.nearest(n, table)}' for n in unknown), 1)
    if ctx.dry:
        configured(ctx, board)
        return 0
    folder = object_set(ctx, configured(ctx, board), a.image)
    found = options_of(ctx, folder, table)
    rows = {n: {**found[n], 'type': table[n].type, 'range': table[n].spec} for n in a.name or found}
    if a.json:
        print(json.dumps({'format': 1, 'board': a.board, 'image': os.path.basename(folder), 'options': rows}, indent=1))
        return 0
    ctx.say(f'image {os.path.basename(folder)}')
    for n, r in rows.items():
        print(f'{n}={r["value"]}  ({r["type"]} {r["range"]})  {r["layer"]}, {r["file"]}')
    return 0


# ---- affected
# 영향받는 대상

def changed_files(ctx, revision):
    """Absolute paths of what differs from a revision: changed, removed and not yet added files of every root."""
    if revision.startswith('-'):
        raise Stop(f'"{revision}" is not a git revision')
    found = []
    for root in dict.fromkeys([ctx.source, *ctx.search_roots()]):
        for cmd in (['diff', '--name-only', '--no-renames', '--relative', '-z', revision, '--'],
                    ['ls-files', '--others', '--exclude-standard', '-z']):
            status, text = capture(['git', '-C', root, *cmd])
            if status:
                raise Stop(f'git -C {root} {cmd[0]}: {text.strip()}')
            found += [os.path.join(root, name) for name in text.split('\0') if name]
    return found


def select(ctx, files):
    """Names of the boards that a change of these files can reach. A file that belongs to nobody in particular
    reaches all of them."""
    boards = load(ctx)
    archs = {b.arch for b in boards.values()}
    roots = sorted(map(os.path.realpath, ctx.search_roots()), key=len, reverse=True)        # one may lie inside another
        # 한쪽이 다른 쪽 안에 있을 수 있다.
    chosen = set()
    for file in files:
        file = os.path.join(os.path.realpath(os.path.dirname(file)), os.path.basename(file))
        root = next((r for r in roots if file.startswith(r + os.sep)), None)
        parts = os.path.relpath(file, root).split(os.sep) if root else ['']
        top, name = parts[0], parts[1] if len(parts) > 2 else ''
        if top in ('build', 'ci', 'doc') or parts[:2] == ['tests', 'tools']:
            continue
        here = name and os.path.exists(os.path.join(root, top, name))      # else: what used it cannot be told any more
            # 그렇지 않으면 어느 곳에서 썼는지 더 이상 알 수 없다.
        if top == 'boards' and here:
            chosen |= {b.name for b in boards.values() if name in b.chain}
        elif top == 'soc' and here:
            chosen |= {b.name for b in boards.values() if name in b.soc_chain}
        elif top == 'arch' and name in archs:
            chosen |= {b.name for b in boards.values() if b.arch == name}
        else:
            chosen |= set(boards)
    return [name for name in boards if name in chosen]


def affected(ctx, a):
    files = changed_files(ctx, a.since) if a.since else [
        os.path.abspath(f) if os.path.exists(f) or not os.path.exists(os.path.join(ctx.root, f)) else os.path.join(ctx.root, f)
        for f in a.file]
    names = select(ctx, files)
    if names:
        print('\n'.join(names))
    return 0
