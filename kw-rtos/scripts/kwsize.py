#!/usr/bin/env python3
"""kwsize: how many bytes an image takes, against the memory regions and the budgets of the board.

  kwsize.py check   ELF --image NAME --board NAME --cpu NAME --facts devicetree_facts.h
                    [--map FILE] --budgets FILE... [--path-names DIR=NAME...] -o size.json
  kwsize.py module  FILE.kwm --name NAME --board NAME --budgets FILE... [--path-names DIR=NAME...] -o size.json
  kwsize.py limits  NAME FILE...                    (the merged limits of an image; status 2 if no line matches)
  kwsize.py unused  --names NAME[,NAME]... FILE...  (status 1 if a line names an image or module that is not among NAME)
  kwsize.py suggest SIZE.json...                    (budget lines: measured + 3 %, rounded up to 64)
  kwsize.py report  [--md] [--skip PREFIX]... [-o FILE] FILE.json...   (size.json files, or summary.json of kwbuild.py;
                    without the images and modules whose name begins with PREFIX, which a note counts)
  kwsize.py headroom [--md] TABLE.md FILE.json...  (changes in bytes since TABLE.md and remaining load/RAM budgets)
  kwsize.py compare TABLE.md FILE.json...           (doc/SIZES.md against such files: status 1 if an image or module of a
                    board is only in one of them, or a size differs by more than 5 % and 64 bytes; a small difference is left
                    to the next target doc-sizes, and to another version of the compiler)
  kwsize.py exports ELF --exports exports.json [--without ELF] [--md] [-o FILE]
                                                    (per export group the names in the table of the image and what they
                                                    cost; --without: the same image linked with an empty table)
  kwsize.py drivers --root DIR [--md] [-o FILE] --column NAME FILE.json [FILE.json...] [--column ...]...
                                                    (bytes of each source of drivers/, subsys/emmc/ and subsys/storage/ in
                                                    the images of each column; the largest one if several images have it)

FILE of limits, unused and --budgets: the budgets.conf files of the board and its bases, base first.
--path-names: what size.json writes in the place of a directory, the last one that matches, "." for nothing: the report of
a build does not depend on where it was made.  Messages keep the path of the file.
Exit status: 0 ok, 1 a limit is exceeded or a line names nothing, 2 bad input.  size.json is written only when
every limit holds.
"""
import argparse
import difflib
import glob
import json
import os
import re
import struct
import sys

from kwelf import (Elf, ElfError, SHF_ALLOC, SHF_EXECINSTR, SHF_WRITE, SHT_NOBITS, STT_FUNC, STT_OBJECT, remove_report,
                   write_report)

CATEGORIES = ('code', 'rodata', 'data', 'bss', 'stacks', 'noinit', 'shared')
IMAGE_KEYS = ('load', 'ram') + CATEGORIES[:-1]
MODULE_KEYS = ('file', 'ram')
MODULE_PARTS = ('file', 'image', 'bss', 'stack', 'ram')
MODULE_FORMAT = 2                       # byte 2 of a .kwm file
                                        # .kwm 파일의 바이트 2
FACTS = ('KW_DT_CODE_RAM_BASE', 'KW_DT_CODE_RAM_SIZE', 'KW_DT_LOADER_RAM_SIZE',
         'KW_DT_DATA_RAM_BASE', 'KW_DT_DATA_RAM_SIZE', 'KW_DT_NUM_CPUS')
BY_NAME = {'.kw_hstack': 'stacks', '.kw_noinit': 'noinit', '.kw_shared': 'shared', '.kw_boot_share': 'boot_share',
           '.kw_crash': 'noinit'}
# What the linker script or the linker itself makes: no object file, or none that the map names, accounts for it.
# 링커 스크립트나 링커 자체가 만든 부분이다. 이를 차지하는 오브젝트 파일이 없거나 맵에 그 파일 이름이 없다.
NO_OBJECT = ('.kw_boot_share', '.kw_crash', '.kw_info', '.note.gnu.build-id')


def read_text(path):
    with open(path, encoding='utf-8') as f:
        try:
            return f.read()
        except UnicodeDecodeError as e:
            raise ElfError(f'{path}: byte {e.start} is not UTF-8 text: is this the right file?') from None


def read_json(path):
    try:
        return json.loads(read_text(path))
    except ValueError as e:
        raise ElfError(f'{path}: not a JSON file ({e}): build the image again') from None


def read_elf(path):
    """Elf(path); a file whose tables lead outside of it is bad input like any other."""
    try:
        return Elf(path)
    except (struct.error, IndexError, ValueError, OverflowError) as e:
        raise ElfError(f'{path}: damaged ELF file ({e}): link it again') from None


def category(s):
    if s.name in BY_NAME:
        return BY_NAME[s.name]
    if s.type == SHT_NOBITS:
        return 'bss'
    if s.flags & SHF_WRITE:
        return 'data'
    return 'code' if s.flags & SHF_EXECINSTR else 'rodata'


def read_facts(path):
    """The numeric #defines of devicetree_facts.h."""
    facts = {}
    for number, line in enumerate(read_text(path).split('\n'), 1):
        m = re.match(r'#define (KW_DT_\w+)\s+([0-9]\w*)', line)
        if not m:
            continue
        try:
            facts[m.group(1)] = int(m.group(2).rstrip('uU'), 0)
        except ValueError:
            raise ElfError(f'{path}:{number}: {m.group(1)}: "{m.group(2)}" is not a decimal or 0x number') from None
    needed = FACTS + (('KW_DT_SHARED_RAM_SIZE',) if 'KW_DT_SHARED_RAM_BASE' in facts else ())
    missing = [name for name in needed if name not in facts]
    if missing:
        raise ElfError(f'{path}: missing fact {", ".join(missing)}: the memory map of the board must define it')
    return facts


def budget_lines(path):
    """(number, selector, [(key, bytes)]) of every line of a budgets.conf; the first malformed line is an error."""
    seen = {}
    for number, line in enumerate(read_text(path).split('\n'), 1):
        words = line.split('#', 1)[0].split()
        if not words:
            continue
        where, who, pairs, limits = f'{path}:{number}', words[0], words[1:], []
        keys = MODULE_KEYS if who.startswith('module:') else IMAGE_KEYS
        if not pairs or not re.fullmatch(r'image:\*|module:(\*|\w+)|[^:=]+', who):
            raise ElfError(f'{where}: expected NAME, image:* or module:<name|*>, then KEY=BYTES...')
        for pair in pairs:
            key, _, value = pair.partition('=')
            if key not in keys or not re.fullmatch(r'0x[0-9a-fA-F]+|0|[1-9][0-9]*', value):
                raise ElfError(f'{where}: "{pair}": expected KEY=BYTES with KEY one of {", ".join(keys)} and BYTES '
                               'decimal or 0x')
            if (who, key) in seen:
                raise ElfError(f'{where}: {who} {key} is set twice (also {seen[who, key]}): remove one of them')
            seen[who, key] = where
            limits.append((key, int(value, 0)))
        yield number, who, limits


def read_budgets(paths, name, module=False):
    """{key: (limit, 'file:line')} of one image or module.  paths: the files of the board and its bases, base
    first: a later file wins, key by key; within one file a line with the name wins over the line for all."""
    own, every = (f'module:{name}', 'module:*') if module else (name, 'image:*')
    limits = {}
    for path in paths:
        found = {own: {}, every: {}}
        for number, who, pairs in budget_lines(path):
            if who in found:
                found[who].update((key, (limit, f'{path}:{number}')) for key, limit in pairs)
        limits.update({**found[every], **found[own]})
    if not limits:
        raise ElfError(f'{" ".join(paths) or "no budgets.conf"}: no line for {own} or {every}: every linked image and '
                       f'module needs a budget, add "{every} {"file" if module else "load"}=BYTES ram=BYTES"')
    return limits


def region_errors(elf, facts):
    """The memory map: what must hold whatever the budgets say."""
    code = facts['KW_DT_CODE_RAM_BASE']
    loader = code + facts['KW_DT_CODE_RAM_SIZE'] - facts['KW_DT_LOADER_RAM_SIZE']
    data, cpus = facts['KW_DT_DATA_RAM_BASE'], facts['KW_DT_NUM_CPUS']
    share = 48 if cpus == 1 else (48 + 12 * (cpus - 1) + 7) // 8 * 8
    ram = [(data + share, data + facts['KW_DT_DATA_RAM_SIZE'])]
    if 'KW_DT_SHARED_RAM_BASE' in facts:
        ram.append((facts['KW_DT_SHARED_RAM_BASE'], facts['KW_DT_SHARED_RAM_BASE'] + facts['KW_DT_SHARED_RAM_SIZE']))
    errors = []
    start, end = elf.load_range()
    if not code <= start or not end <= loader:
        errors.append(f'the load image {start:#x}..{end:#x} is not inside code RAM below the area of the loader '
                      f'({code:#x}..{loader:#x})')
    for s in elf.sections:
        if not s.flags & SHF_ALLOC or not s.size or (s.stored and s.lma == s.addr):
            continue
        if s.name == '.kw_boot_share':
            if (s.addr, s.size) != (data, share):
                errors.append(f'the boot share block is at {s.addr:#x} with {s.size} bytes, not at {data:#x} with {share}')
        elif not any(a <= s.addr and s.addr + s.size <= b for a, b in ram):
            errors.append(f'section {s.name} at {s.addr:#x}..{s.addr + s.size:#x} is not inside data RAM '
                          f'({ram[0][0]:#x}..{ram[0][1]:#x} behind the boot share block)')
    room = {'load': loader - code, 'ram': ram[0][1] - ram[0][0]}
    return errors, room


def objects_of(path, sizes):
    """Bytes per object file from the linker map, or a text that says why there is no table."""
    with open(path, encoding='utf-8', errors='replace') as f:
        lines = f.read().split('\n')
    if 'Linker script and memory map' not in lines:
        raise ElfError(f'{path}: not a GNU ld map file: link the image with -Wl,-Map')
    if any('.ltrans' in line for line in lines):
        return 'link-time optimisation: the map has no object files'
    out, table, total, pending = None, {}, {}, ''
    for line in lines[lines.index('Linker script and memory map'):]:
        line, pending = (pending + ' ' + line.strip() if pending else line), ''
        if re.fullmatch(r' ?[.\w][^\s*()]*', line):         # a long name stands alone on its line
                                                            # 긴 이름은 한 줄을 단독으로 쓴다.
            pending = line
            continue
        m = re.match(r'(\.[\w.-]+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)', line)
        if m:
            out = m.group(1)
            continue
        m = re.match(r' (\*fill\*|[.\w][^\s*()]*)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s*(\S.*)?$', line)
        if m and out in sizes and (m.group(3) or m.group(1) == '*fill*'):
            size = int(m.group(2), 16)
            total[out] = total.get(out, 0) + size
            if size and m.group(3):
                name = re.sub(r'^.*/([^/]+)$', r'\1', m.group(3))
                row = table.setdefault(name, dict.fromkeys(CATEGORIES, 0))
                kind = sizes[out][0]
                if kind in row:
                    row[kind] += size
    for name, (_, size) in sizes.items():
        # merged strings are listed at their size before merging: the inputs may be larger, never smaller
        # 합친 문자열은 합치기 전 크기로 표시한다. 입력 합계가 더 클 수는 있어도 더 작을 수는 없다.
        if total.get(name, 0) < size and name not in NO_OBJECT:
            return f'the map does not account for {name}: {total.get(name, 0)} of {size} bytes'
    return [dict(object=k, **v) for k, v in sorted(table.items(), key=lambda i: -sum(i[1].values()))]


def named(path, names):
    """The path with the name that stands for its directory (--path-names)."""
    text = path
    for entry in names:
        folder, _, name = entry.rpartition('=')
        if path.startswith(folder + '/'):
            text = path[len(folder) + 1:] if name == '.' else name + path[len(folder):]
    return text


def judge(name, sizes, limits, errors, extra, output, names=()):
    rows = []
    for key, (limit, where) in sorted(limits.items()):
        rows.append({'key': key, 'limit': limit, 'used': sizes[key], 'where': named(where, names)})
        if sizes[key] > limit:
            errors.append(f'{key} is {sizes[key]} bytes, budget {limit} ({where}): {sizes[key] - limit} bytes over: '
                          'make it smaller or raise the budget')
    if errors:
        for e in errors:
            print(f'kwsize: error: {name}: {e}', file=sys.stderr)
        return 1
    write_report(output, {'format': 1, **extra, 'sizes': sizes, 'limits': rows})
    return 0


def cmd_check(a):
    previous = {}
    if a.output and os.path.isfile(a.output):
        try:
            old = read_size(a.output)
            if (old['board'], old.get('image')) == (a.board, a.image):
                previous = old['sizes']
        except (OSError, ElfError):
            pass  # A missing or invalid last measurement cannot suppress a fresh build.
    remove_report(a.output)
    facts, elf = read_facts(a.facts), read_elf(a.elf)
    sizes, sections = dict.fromkeys(CATEGORIES + ('boot_share',), 0), {}
    for s in elf.sections:
        if s.flags & SHF_ALLOC and s.size:
            sections[s.name] = (category(s), s.size)
            sizes[category(s)] += s.size
    start, end = elf.load_range()
    sizes['load'] = end - start                             # padding between the stored sections counts
                                                            # 저장된 섹션 사이의 패딩도 센다.
    sizes['ram'] = sum(sizes[k] for k in ('data', 'bss', 'stacks', 'noinit', 'shared'))
    limits = read_budgets(a.budgets, a.image)
    errors, room = region_errors(elf, facts)
    placeholder = bool(facts.get('KW_DT_PLACEHOLDER'))
    budgets = []
    for key in ('load', 'ram'):
        if key in limits:
            limit = limits[key][0]
            change = f', delta {sizes[key] - previous[key]:+d} B' if key in previous else ''
            budgets.append(f'{key} budget {limit}, {limit - sizes[key]} B left{change}')
    print(f'kwsize: {a.image} ({a.cpu}, {a.board}{", PLACEHOLDER hardware" if placeholder else ""}): ' +
          '  '.join(f'{k} {sizes[k]}' for k in CATEGORIES if sizes[k]) +
          f'  | load {sizes["load"]} of {room["load"]}, ram {sizes["ram"]} of {room["ram"]}' +
          ''.join(f'  | {b}' for b in budgets))
    extra = {'image': a.image, 'board': a.board, 'cpu': a.cpu, 'placeholder': placeholder, 'room': room,
             'load_range': [start, end],
             'sections': [{'name': s.name, 'category': category(s), 'vma': s.addr, 'lma': s.lma, 'size': s.size}
                          for s in elf.sections if s.flags & SHF_ALLOC and s.size],
             'objects': objects_of(a.map, sections) if a.map else 'no map'}
    return judge(a.image, sizes, limits, errors, extra, a.output, a.path_names)


def cmd_module(a):
    """Header fields of a .kwm file: offset 2 format, 3 CPU kind, 4 image words, 8 bss words, 16 stack words."""
    remove_report(a.output)
    with open(a.elf, 'rb') as f:
        d = f.read()
    if len(d) < 44 or d[:2] != b'KW' or d[2] != MODULE_FORMAT:
        raise ElfError(f'{a.elf}: not a module file of format {MODULE_FORMAT}: build the module again with '
                       'kw_add_module()')
    image, bss, stack = (4 * struct.unpack_from('<H', d, at)[0] for at in (4, 8, 16))
    sizes = {'file': len(d), 'ram': image + bss + stack, 'image': image, 'bss': bss, 'stack': stack}
    print(f'kwsize: module {a.name} ({a.board}): file {len(d)}  ram {sizes["ram"]} (image {image}, bss {bss}, stack {stack})')
    return judge(a.name, sizes, read_budgets(a.budgets, a.name, module=True), [],
                 {'module': a.name, 'board': a.board, 'cpu_kind': d[3]}, a.output, a.path_names)


def cmd_limits(a):
    for key, (limit, where) in sorted(read_budgets(a.budgets, a.name).items()):
        print(f'{key}={limit}  {where}')
    return 0


def cmd_unused(a):
    """A name line that names nothing would never be applied, and the line for all would hide it."""
    names, bad = [n for n in a.names.split(',') if n], 0
    for path in a.budgets:
        for number, who, _ in budget_lines(path):
            if who in names or who in ('module:*', 'image:*'):
                continue
            close = difflib.get_close_matches(who, names, 1, 0.6)
            print(f"kwsize: error: {path}:{number}: no image or module '{who}'"
                  f'{f" (did you mean {close[0]}?)" if close else ""}: correct the name or remove the line', file=sys.stderr)
            bad += 1
    return 1 if bad else 0


def read_size(path):
    """A size.json with the fields that suggest and report use."""
    r = read_json(path)
    try:
        if 'module' in r:
            wanted = [r['module'], r['board'], *(r['sizes'][k] + 0 for k in MODULE_KEYS)]
        else:
            wanted = [r['image'], r['board'], r['cpu'], r['placeholder'], r['room']['load'] + r['room']['ram'],
                      *(r['sizes'][k] + 0 for k in IMAGE_KEYS + ('shared',)),
                      *(row['key'] + str(row['used'] + row['limit']) for row in r['limits'])]
        if r['format'] == 1 and wanted and r['limits']:
            return r
    except (KeyError, TypeError, IndexError):
        pass
    raise ElfError(f'{path}: not a size.json of this kwsize.py: build the image again')


def cmd_suggest(a):
    for path in a.files:
        r = read_size(path)
        name, keys = (f'module:{r["module"]}', MODULE_KEYS) if 'module' in r else (r['image'], ('load', 'ram'))
        print(name, ' '.join(f'{k}={(r["sizes"][k] * 103 // 100 + 64) // 64 * 64}' for k in keys))
    return 0


def size_files(tree):
    """The reports in the build tree of a board: of its images, and of the modules beside the image they are made for."""
    folder = os.path.join(glob.escape(tree), 'images', '*')
    return [f for pattern in ('size.json', 'modules/*.size.json') for f in sorted(glob.glob(os.path.join(folder, pattern)))]


def text_of(md, head, table, left):
    """Lines of a table; the first `left` columns hold names, the others numbers."""
    if md:
        return ['| ' + ' | '.join(head) + ' |', '|' + '---|' * left + '---:|' * (len(head) - left),
                *('| ' + ' | '.join(row) + ' |' for row in table)]
    width = [max(len(row[i]) for row in [list(head)] + table) for i in range(len(head))]
    return ['  '.join(c.ljust(w) if i < left else c.rjust(w) for i, (c, w) in enumerate(zip(row, width))).rstrip()
            for row in [list(head)] + table]


def size_rows(files):
    """The rows of size.json files and of the trees that a summary.json names, and a note for each board without them."""
    rows, notes = [], []
    for path in files:
        r = read_json(path)
        if not isinstance(r, dict) or 'boards' not in r:
            rows.append(read_size(path))
            continue
        try:
            boards = [(b['board'], b['state'], b['detail'], size_files(b['tree']))
                      for b in r['boards']]
        except (KeyError, TypeError):
            raise ElfError(f'{path}: not a summary.json of kwbuild.py: run kwbuild.py again') from None
        for board, state, detail, found in boards:
            if state != 'PASS':
                notes.append(f'{board}: {state} {detail}'.rstrip())
            rows += map(read_size, found)
    return rows, notes


def baseline(path):
    documented, places = {}, None
    for line in read_text(path).split('\n'):
        cells = [c.strip() for c in line.strip('|').split('|')]
        if cells[0] == 'board':
            keys = ('module', *MODULE_PARTS) if 'module' in cells else ('image', *CATEGORIES, 'load', 'ram')
            places = [(k, cells.index(k) if k in cells else len(cells)) for k in keys]
        elif places and len(cells) > 3 and not cells[0].startswith('-'):
            try:
                documented[cells[0].split()[0], cells[places[0][1]]] = {k: int(cells[i].split('/')[0]) for k, i in places[1:]}
            except (ValueError, IndexError):
                raise ElfError(f'{path}: not a table of kwsize.py report --md: {line[:80]}') from None
    return documented


def cmd_headroom(a):
    documented = baseline(a.table)
    rows, notes = size_rows(a.files)
    table = []
    for r in rows:
        if 'image' not in r:
            continue
        key = r['board'], r['image']
        old = documented.get(key, {})
        for row in sorted(r['limits'], key=lambda entry: entry['key']):
            kind, limit = row['key'], row['limit']
            if kind in ('load', 'ram'):
                used = r['sizes'][kind]
                change = f'{used - old[kind]:+d}' if kind in old else 'new'
                table.append([*key, kind, str(used), change, str(limit), str(limit - used)])
    if not table:
        raise ElfError('no image load or RAM budgets to report')
    print('\n'.join(text_of(a.md, ('board', 'image', 'budget', 'used B', 'delta B', 'limit B', 'left B'), sorted(table), 3)))
    for note in notes:
        print(note, file=sys.stderr)
    return int(bool(notes) or any(int(r[-1]) < 0 for r in table))


def cmd_compare(a):
    documented = baseline(a.table)
    skipped = re.findall(r'(?m)^- \d+ images (\w+)[*] are not listed', read_text(a.table))
    rows, notes = size_rows(a.files)
    for note in notes:
        print(note)
    measured = {(r['board'], r.get('image') or r['module']): r['sizes'] for r in rows
                if not (r.get('image') or r['module']).startswith(tuple(skipped) or '\0')}
    boards, bad = {board for board, _ in measured}, 0           # a board that was not built says nothing about the table
                                                                # 빌드하지 않은 보드로는 테이블을 판단할 수 없다.
    for key in sorted(measured.keys() | {k for k in documented if k[0] in boards}):
        old, new = documented.get(key), measured.get(key)
        if not old or not new:
            text = 'is not in the table' if new else 'is in the table and was not built'
        else:
            off = [k for k in old if far(old[k], new[k])]
            if not off:
                continue
            text = ', '.join(f'{k} is {new[k]}, the table says {old[k]}' for k in off)
        print(f'kwsize: error: {a.table}: {key[0]} {key[1]}: {text}', file=sys.stderr)
        bad += 1
    if bad:
        print(f'kwsize: error: {a.table} is out of date: build the target doc-sizes', file=sys.stderr)
    return 1 if bad else 0


def cmd_report(a):
    rows, notes = size_rows(a.files)
    for skip in a.skip:
        kept = [r for r in rows if not (r.get('image') or r['module']).startswith(skip)]
        if len(kept) < len(rows):
            notes.append(f'{len(rows) - len(kept)} images {skip}* are not listed: programs of the tests')
        rows = kept
    rows.sort(key=lambda r: (r['board'], 'module' in r, r.get('image') or r['module']))
    temporary = {r['board'] for r in rows if r.get('placeholder')}

    def of(r):
        used, key = max((row['used'] / max(row['limit'], 1), row['key']) for row in r['limits'])
        return r['board'] + (' (placeholder)' if r['board'] in temporary else ''), f'{key} {100 * used:.0f} %'

    images, modules = [], []
    for r in rows:
        board, tightest = of(r)
        sizes = r['sizes']
        if 'image' in r:
            images.append([board, r['cpu'], r['image'], *(str(sizes[k]) for k in CATEGORIES), f'{sizes["load"]} / {r["room"]["load"]}',
                           f'{sizes["ram"]} / {r["room"]["ram"]}', tightest])
        else:
            modules.append([board, r['module'], *(str(sizes[k]) for k in MODULE_PARTS), tightest])
    out = []
    if a.md:
        out += ['<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->', '# Image sizes', '',
                'Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.', '']
    out += text_of(a.md, ('board', 'cpu', 'image', *CATEGORIES, 'load', 'ram', 'tightest limit'), images, 3)
    if modules:
        out += [''] + (['## Loadable modules', '',
                        'Bytes. file: the .kwm file. ram: image, bss and stack; the loader adds its entry of 40 bytes and the header of '
                        'the block, and to a program the thread object.', ''] if a.md else [])
        out += text_of(a.md, ('board', 'module', *MODULE_PARTS, 'tightest limit'), modules, 2)
    out += [''] * bool(a.md) + [f'- {n}' if a.md else n for n in notes]
    text = '\n'.join(out).rstrip() + '\n'
    if a.output:
        write_report(a.output, text)
    else:
        sys.stdout.write(text)
    return 0


def cmd_drivers(a):
    where = {}                                                          # object -> (class, file)
        # 오브젝트별 (분류, 파일)
    for pattern in ('drivers/*/*.c', 'subsys/emmc/*.c', 'subsys/storage/*.c'):
        for path in glob.glob(os.path.join(glob.escape(a.root), *pattern.split('/'))):
            folder, name = os.path.split(os.path.relpath(path, a.root))
            if name + '.obj' in where:
                raise ElfError(f'{path}: {"/".join(where[name + ".obj"])} has the same name: a size.json does not tell them apart')
            where[name + '.obj'] = (folder.replace(os.sep, '/').removeprefix('drivers/'), name)
    if not where:
        raise ElfError(f'{a.root}: no sources of drivers')
    columns, table = [c[0] for c in a.column], {}
    for i, (name, *files) in enumerate(a.column):
        if not files:
            raise ElfError(f'--column {name}: expected a size.json')
        for path in files:
            image = read_size(path)
            if not image.get('objects'):
                raise ElfError(f'{path}: no table of objects (a module, or an image with link-time optimisation)')
            for o in image['objects']:
                if o['object'] in where:
                    cells = table.setdefault(where[o['object']], [None] * len(columns))
                    cells[i] = max(cells[i] or 0, o['code'] + o['rodata'])
    rows = [[*key, *('-' if c is None else str(c) for c in cells)] for key, cells in sorted(table.items())]
    out = []
    if a.md:
        out += ['<!-- Generated: scripts/kwsize.py drivers --md (target doc-sizes). Do not edit. -->', '# Sizes of the drivers', '',
                'Bytes of code and constants of each source when all its functions are used, `-Os`, one device. A class costs its core and',
                'the drivers that the devicetree names; a class without a device costs nothing. A device adds its configuration, 20 bytes',
                'for its object, 4 bytes of RAM for its state, and the data of its driver.', '',
                'The images are those of `tests/target/classes`, `tests/target/dma` and `tests/target/emmc`; their `CMakeLists.txt` say which',
                'options are on. A source that is in no image of a column has a dash there.', '']
    out += text_of(a.md, ('class', 'source', *columns), rows, 2)
    text = '\n'.join(out) + '\n'
    if a.output:
        write_report(a.output, text)
    else:
        sys.stdout.write(text)
    return 0


def exported_keys(elf):
    """The keys in kw_export_table[] of an image."""
    at = {name: elf.symbol(name) for name in ('kw_export_table', 'kw_export_count')}
    if None in at.values():
        raise ElfError(f'{elf.path}: no export table: link an image with EXPORTS whose module loader refers to it '
                       '(kw_export_find())')

    def words(addr, count):
        for s in elf.sections:
            if s.stored and s.addr <= addr and addr + 4 * count <= s.addr + s.size:
                return struct.unpack_from(f'<{count}I', elf.data, s.offset + addr - s.addr)
        raise ElfError(f'{elf.path}: the export table is not in the image')

    return words(at['kw_export_table'], 2 * words(at['kw_export_count'], 1)[0])[::2]


def far(old, new):
    """More than 5 % and 64 bytes apart: a document with the old size is out of date."""
    return abs(old - new) > max(old, new) // 20 and abs(old - new) > 64


def cmd_exports(a):
    """Names, bytes of the table and of the functions, and what nothing but the table keeps in the image."""
    elf, listed = read_elf(a.elf), read_json(a.exports)
    try:
        exports = {int(e['key'], 16): (e['group'], e['owner'], e['name'], e['target'], e['v'] + 0) for e in listed['exports']}
        order = list(listed['groups'])
        cpu = listed['cpu'] + ''
        [order.index(e[0]) for e in exports.values()]
    except (KeyError, TypeError, ValueError):
        raise ElfError(f'{a.exports}: not an exports.json of kwmod.py: build the image again') from None
    keys = exported_keys(elf)
    unknown = [k for k in keys if k not in exports]
    if unknown:
        raise ElfError(f'{a.elf}: key {unknown[0]:#010x} of the table is not in {a.exports}: build the image again')

    def sizes(image):
        return {y.name: y.size for y in image.symbols if y.shndx and y.size and y.type in (STT_FUNC, STT_OBJECT)}

    have, address = sizes(elf), {y.name: y.value for y in elf.symbols if y.shndx}
    bare = read_elf(a.without) if a.without else None
    kept = have.keys() - sizes(bare).keys() if bare else set()
    groups = {}
    for key in keys:
        group, owner, name, target, version = exports[key]
        groups.setdefault(group, (owner, []))[1].append((name, target, version))
    rows, lists, counted = [], [], set()
    for group in sorted(groups, key=order.index):
        owner, names = groups[group]
        code = only = 0
        for _, target, _ in names:
            if address.get(target) not in counted:              # an alias costs its place in the table and nothing more
                                                                # 별칭은 테이블에서 차지하는 자리만큼만 비용이 든다.
                counted.add(address.get(target))
                code += have.get(target, 0)
                only += have.get(target, 0) if target in kept else 0
        rows.append([group, owner, len(names), 8 * len(names), code, only if bare else '-'])
        lists.append((group, [f'{name} {have.get(target, 0)}' + (f' (= {target})' if target != name else '') +
                              (f' v={version}' if version else '') for name, target, version in sorted(names)]))
    rows.append(['all', '', *(sum(r[i] for r in rows) for i in (2, 3, 4)), sum(r[5] for r in rows) if bare else '-'])
    notes = []
    if bare:
        table = {'kw_export_table', 'kw_export_count'}
        helpers = sum(have[n] for n in kept - table) - rows[-1][5]
        (low, high), (low2, high2) = elf.load_range(), bare.load_range()
        notes = [f'What only these functions call: {helpers} bytes more.',
                 f'The load image is {high - low - (high2 - low2)} bytes larger than with an empty table.']
    name = os.path.splitext(os.path.basename(a.elf))[0]
    title = f'Exports of {name} ({cpu}): {len(keys)} of the {len(exports)} that the image has'
    head = ('group', 'owner', 'names', 'table', 'functions', 'only for modules')
    if a.md:
        out = ['<!-- Generated: scripts/kwsize.py exports --md (target doc-sizes). Do not edit. -->', f'# {title}', '', '| ' + ' | '.join(head) + ' |', '|---|---|---:|---:|---:|---:|']
        out += ['| ' + ' | '.join(map(str, r)) + ' |' for r in rows] + ['', *notes, '']
        out += [f'- **{group}**: ' + ', '.join(f'`{n.split()[0]}`{n[len(n.split()[0]):]}' for n in names) for group, names in lists]
    else:
        cells = [list(head)] + [list(map(str, r)) for r in rows]
        width = [max(len(c[i]) for c in cells) for i in range(len(head))]
        out = [title] + ['  '.join(c.ljust(w) if i < 2 else c.rjust(w) for i, (c, w) in enumerate(zip(row, width))).rstrip()
                         for row in cells] + notes + [f'{group}: ' + ', '.join(names) for group, names in lists]
    text = '\n'.join(out) + '\n'
    if a.compare:                       # the same words in the same places; a number that stands alone may be a little off
                                        # 같은 위치에 같은 단어가 있어야 한다. 단독으로 나오는 숫자는 조금 달라도 된다.
        old, new = read_text(a.compare).split(), text.split()
        number = re.compile(r'(\d+)(,?)')

        def same(x, y):
            m, n = number.fullmatch(x), number.fullmatch(y)
            return x == y or bool(m and n and m[2] == n[2] and not far(int(m[1]), int(n[1])))

        at = next((i for i, pair in enumerate(zip(old, new)) if not same(*pair)), min(len(old), len(new)))
        if at < max(len(old), len(new)):
            print(f"kwsize: error: {a.compare} is out of date: it says '{' '.join(old[max(at - 3, 0):at + 2])}', this image "
                  f"'{' '.join(new[max(at - 3, 0):at + 2])}': build the target doc-sizes", file=sys.stderr)
            return 1
        return 0
    if a.output:
        write_report(a.output, text)
    else:
        sys.stdout.write(text)
    return 0


def main():
    p = argparse.ArgumentParser(prog='kwsize.py', description=__doc__.split('\n')[0])
    sub = p.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('check')
    s.add_argument('elf')
    for name in ('image', 'board', 'cpu', 'facts'):
        s.add_argument('--' + name, required=True)
    s.add_argument('--budgets', nargs='+', required=True)
    s.add_argument('--map')
    s.add_argument('--path-names', nargs='*', default=[], metavar='DIR=NAME')
    s.add_argument('-o', dest='output', required=True)
    s = sub.add_parser('module')
    s.add_argument('elf', metavar='FILE.kwm')
    for name in ('name', 'board'):
        s.add_argument('--' + name, required=True)
    s.add_argument('--budgets', nargs='+', required=True)
    s.add_argument('--path-names', nargs='*', default=[], metavar='DIR=NAME')
    s.add_argument('-o', dest='output', required=True)
    s = sub.add_parser('limits')
    s.add_argument('name')
    s.add_argument('budgets', nargs='*')
    s = sub.add_parser('unused')
    s.add_argument('--names', required=True)
    s.add_argument('budgets', nargs='*')
    s = sub.add_parser('suggest')
    s.add_argument('files', nargs='+')
    s = sub.add_parser('report')
    s.add_argument('--md', action='store_true')
    s.add_argument('--skip', metavar='PREFIX', action='append', default=[])
    s.add_argument('-o', dest='output')
    s.add_argument('files', nargs='+')
    s = sub.add_parser('headroom')
    s.add_argument('--md', action='store_true')
    s.add_argument('table')
    s.add_argument('files', nargs='+')
    s = sub.add_parser('compare')
    s.add_argument('table')
    s.add_argument('files', nargs='+')
    s = sub.add_parser('exports')
    s.add_argument('elf')
    s.add_argument('--exports', required=True, metavar='exports.json')
    s.add_argument('--without', metavar='ELF')
    s.add_argument('--md', action='store_true')
    s.add_argument('--compare', metavar='FILE.md', help='an earlier report with --md: is it still true?')
    s.add_argument('-o', dest='output')
    s = sub.add_parser('drivers')
    s.add_argument('--root', required=True, metavar='DIR')
    s.add_argument('--column', action='append', nargs='+', required=True, metavar='NAME FILE.json')
    s.add_argument('--md', action='store_true')
    s.add_argument('-o', dest='output')
    a = p.parse_args()
    try:
        return globals()['cmd_' + a.cmd](a)
    except (ElfError, OSError) as e:
        print(f'kwsize: error: {e}', file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
