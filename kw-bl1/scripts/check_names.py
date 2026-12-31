#!/usr/bin/env python3
"""Checks rules of the sources of BL1 that a compiler does not know.

  check_names.py [--root DIR]        DIR = the project folder, default: the one this script lies in

names      no file under arch/, drivers/, include/, lib/ and subsys/ and no build file (CMakeLists.txt, cmake/) contains the
           name of a chip or board (the directories of soc/ and boards/), in any case, as a word or as a part of an identifier
           between underscores.  So a directory there cannot have a name that these files use for something else, as "core".
identity   nothing compares a chip or board id outside hdr_check() in subsys/boot/bl1_image.c: code asks what a chip can do,
           never which one it is.
includes   devicetree_*.h, kw_soc.h and kw_board.h are included as <...>: a quoted include starts in the folder of the including
           file, so an inherited source would silently get the facts or hooks of the base.
base       a soc.dtsi, kw_soc.h, board.dts or kw_board.h of a derived chip or board includes the same file of its base, as
           <base/file>: the nearest one of the chain that KW_SOC_BASE and KW_BOARD_BASE name. Without it the facts of the base
           would be lost, with another one those in between.
guards     every kw_soc.h and kw_board.h has an include guard of its own name.
devices    no file under arch/, drivers/, include/, lib/ and subsys/ uses the fact of a device node (KW_DT_<LABEL>_<MEMBER>): a
           driver takes the numbers of its device from dev->cfg. Only include/kw/ looks into a device object for its functions.
layers     device drivers never depend on boot policy or protocols. Boot policy calls storage and recovery services.
tables     the table of a driver, <driver>_api, names every function of its class (struct kw_<class>_ops in
           include/kw/drivers/), and each one is called <driver>_<name in the table>: the tests find it by this name, and a
           function left out would be a call of address 0.
storage    the commands that write (CMD23, 24, 25; NOR 0x06, 0x02) are used in subsys/emmc/mmc_core.c and
           drivers/flash/spi_nor.c only; no other eMMC command is defined than those BL1 needs, and no NOR opcode is sent that
           it does not need, so nothing can erase. So that this can be read from the text, every command is named where it is
           sent (KW_MMC_CMDn, or a number as the opcode), and the table of a host gives each name the word of the same command.
writers    the way to a write is one line of calls: mark() in subsys/boot/bl1_image.c, medium_mark() in bl1_medium.c, then
           kw_mmc_write() or kw_flash_program(). Nobody else names one of these functions, and the opcodes 0x06 and 0x02 are in
           spi_nor_program() only, behind the list of places that it accepts.
"""
import argparse
import json
import os
import re
import sys
from pathlib import Path

EMMC_COMMANDS = {0, 1, 2, 3, 6, 7, 13, 17, 23, 24, 25}
NOR_READ, NOR_WRITE = {0x03, 0x05, 0x66, 0x99, 0xAB}, {0x02, 0x06}
IDENTITY = re.compile(r'\b(KW_DT_CHIP_ID|KW_DT_BOARD_ID|bl1_chip|board_id)\b|\bids\s*\[|(?:\.|->)\s*(?:chip|board)\b')
COMPARE = re.compile(r'[=!]=|[<>]|\b(?:if|switch|case|while)\b')
HOOKS = {'kw_soc.h': 'soc', 'kw_board.h': 'boards'}                      # header with hooks -> where it lies
    # 훅이 있는 헤더와 그 위치
LEVEL_FILES = {'soc': ('soc.cmake', 'KW_SOC_BASE', ('soc.dtsi', 'kw_soc.h')),
               'boards': ('board.cmake', 'KW_BOARD_BASE', ('board.dts', 'kw_board.h'))}
COMMON = ('arch', 'drivers', 'include', 'lib', 'subsys')
MMC_CORE, MMC_HEADER, SPI_NOR = 'subsys/emmc/mmc_core.c', 'include/kw/drivers/mmc.h', 'drivers/flash/spi_nor.c'
WRITERS = {'medium_mark': ('subsys/boot/bl1_image.c', 'mark'),                    # function -> the only one that calls it
    # 함수와 유일한 호출자
           'kw_mmc_host_write512': (MMC_CORE, 'kw_mmc_write'),
           'kw_mmc_write': ('subsys/storage/bl1_medium.c', 'medium_mark'),
           'kw_flash_program': ('subsys/storage/bl1_medium.c', 'medium_mark')}
MMC_INDICES = ['CMD0_INIT'] + ['CMD%d' % n for n in sorted(EMMC_COMMANDS)]         # KW_MMC_*, one command word each in a host
    # KW_MMC_*마다 호스트에 명령 워드가 하나씩 있다.
NUMBER = r'(0[xX][0-9a-fA-F]+|\d+)[uUlL]*'


def strip_comments(text):
    """Comments and character constants become blanks; the line numbers stay."""
    def blank(m):
        return re.sub(r'[^\n]', ' ', m.group(0))
    return re.sub(r'/\*.*?\*/|//[^\n]*|\'(?:\\.|[^\'\\\n])+\'', blank, text, flags=re.S)


def body_of(text, function):
    """(start, end) of the definition of a function, braces included."""
    m = re.search(r'\b%s\s*\([^;{]*\)\s*\{' % function, text)
    if not m:
        return 0, 0
    depth, i = 1, m.end()
    while depth and i < len(text):
        depth += {'{': 1, '}': -1}.get(text[i], 0)
        i += 1
    return m.start(), i


def line_of(text, pos):
    return text.count('\n', 0, pos) + 1


def check_identity(path, code, errors):
    start, end = body_of(code, 'hdr_check') if path == 'subsys/boot/bl1_image.c' else (0, 0)
    # A statement or a whole preprocessor line; shifts and arrows are no comparisons.
    # 문장 하나 또는 전처리기 한 줄 전체다. 시프트와 화살표 연산자는 비교에서 제외한다.
    for m in re.finditer(r'^[ \t]*#(?:[^\n]*\\\n)*[^\n]*|[^;{}#]+', code, re.M):
        s = m.group(0)
        if start <= m.start() < end or not IDENTITY.search(s):
            continue
        if COMPARE.search(re.sub(r'->|<<|>>|#\s*include[^\n]*', ' ', s)) or re.match(r'\s*#\s*(?:el)?if\b', s):
            at = m.start() + len(s) - len(s.lstrip())
            errors.append('%s:%d: compares a chip or board id' % (path, line_of(code, at)))


def check_includes(path, code, errors):
    for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]*"([^"\n]+)"', code, re.M):
        base = os.path.basename(m.group(1))
        if base in HOOKS or re.match(r'devicetree_\w+\.h$', base):
            errors.append('%s:%d: #include "%s": write <%s>' % (path, line_of(code, m.start()), m.group(1), base))


def device_facts(root):
    """A pattern for the facts of the devices: the labels of the nodes with a "compatible" in soc/ and boards/, and the members
    that the bindings give a configuration."""
    labels, members = set(), {'base'}
    for top in LEVEL_FILES:
        for path in sorted(Path(root, top).glob('*/*.dts*')):
            text = strip_comments(path.read_text('utf-8'))
            for m in re.finditer(r'\b(\w+)\s*:\s*[\w,.+-]+(?:@[\w,]+)?\s*\{(?=([^{}]*))', text):
                if re.search(r'\bcompatible\s*=', m.group(2)):
                    labels.add(m.group(1))
    for path in sorted(Path(root, 'dts', 'bindings').rglob('*.json')):
        data = json.loads(path.read_text('utf-8'))
        for entry in data.values() if path.name == 'classes.json' else [data]:
            members |= {m['name'] for m in entry.get('cfg', [])}
    return re.compile(r'\bKW_DT_(?:%s)_(?:%s)\b' % ('|'.join(sorted(labels) or ['-']).upper(), '|'.join(sorted(members)).upper()))


def check_devices(path, code, facts, errors):
    for m in facts.finditer(code):
        errors.append('%s:%d: %s is a number of one device: take it from dev->cfg' % (path, line_of(code, m.start()), m.group(0)))
    if not path.startswith('include/kw/'):
        for m in re.finditer(r'\bKW_API\b|->\s*api\b', code):
            errors.append('%s:%d: calls a device past the functions of its class' % (path, line_of(code, m.start())))


def check_layers(path, code, errors):
    """Check direct dependencies of the boot policy, services and device classes."""
    hw = path.startswith(('drivers/', 'include/kw/drivers/')) or path in {
        'include/kw/driver.h', 'include/kw/class.h', 'include/kw/device.h', 'lib/utils/kw_delay.c'}
    for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]*[<"]([^>"\n]+)[>"]', code, re.M):
        name = os.path.normpath(m.group(1))
        base = os.path.basename(name)
        if hw:
            bad = base in {'bl1.h', 'bl1_main.h', 'boot_policy.h', 'storage.h', 'stream.h', 'block.h', 'emmc.h', 'typed.h'}
        elif path.startswith('subsys/boot/'):
            bad = 'drivers/' in name or base in {'emmc.h', 'typed.h', 'class.h', 'device.h'}
        elif path.startswith('subsys/'):
            bad = base in {'bl1.h', 'bl1_main.h', 'boot_policy.h'} or (
                not path.startswith('subsys/storage/') and base == 'storage.h')
        else:
            continue
        if bad:
            errors.append('%s:%d: layer violation: includes %s' % (path, line_of(code, m.start()), name))


def without_forwarders(code):
    """Only a same-name, same-class handle conversion is a declaration, never a new command site."""
    allowed = {'#define %s(d, ...) %s(KW_HANDLE_ARG(%s, d), __VA_ARGS__)' % (api, api, cls)
               for cls, apis in [('spi', ('kw_spi_cs', 'kw_spi_xfer')), ('flash', ('kw_flash_program',)),
                                 ('mmc', ('kw_mmc_host_cmd', 'kw_mmc_host_write512', 'kw_mmc_write'))] for api in apis}
    return '\n'.join('' if line in allowed else line for line in code.split('\n'))


def check_guard(path, code, errors):
    parts = path.split('/')
    if len(parts) != 3 or HOOKS.get(parts[2]) != parts[0]:
        return
    guard = '%s_%s_H' % (parts[2][:-2].upper(), parts[1].upper())
    if not re.match(r'\s*#ifndef %s\s*\n#define %s\s' % (guard, guard), code):
        errors.append('%s: the include guard has to be %s' % (path, guard))


def check_bases(root, errors):
    """The files of a derived chip or board include those of the base that its .cmake file names."""
    for top, (listing, variable, files) in LEVEL_FILES.items():
        base = {}
        for level in sorted(os.listdir(os.path.join(root, top))):
            full = os.path.join(root, top, level, listing)
            if os.path.exists(full):
                with open(full, encoding='utf-8') as f:
                    m = re.search(r'^\s*set\(%s\s+(\w+)\s*\)' % variable, f.read(), re.M)
                base[level] = m.group(1) if m else None
        for level in base:
            for name in files:
                path = '%s/%s/%s' % (top, level, name)
                if not os.path.exists(os.path.join(root, path)):
                    continue
                want, seen = base[level], {level}
                while want in base and want not in seen and not os.path.exists(os.path.join(root, top, want, name)):
                    seen.add(want)
                    want = base[want]
                include = r'^[ \t]*#[ \t]*include[ \t]*[<"]([^>"\n]*/%s)[>"]' % re.escape(name)
                with open(os.path.join(root, path), encoding='utf-8') as f:
                    found = re.findall(include, strip_comments(f.read()), re.M)
                if found != (['%s/%s' % (want, name)] if want else []):
                    errors.append('%s: includes %s, but its base is %s' % (path, ' and '.join(found) or 'no ' + name, want or 'none'))


def calls(code, pattern):
    """[(match, [argument, ...])] of every call of a function whose name fits; a declaration or a definition is none."""
    found = []
    for m in re.finditer(r'\b(?:%s)\s*\(' % pattern, code):
        if re.search(r'\b(?:void|int|uint32_t)\s+$', code[:m.start()]):
            continue
        depth, arguments, i = 1, [''], m.end()
        while depth and i < len(code):
            depth += {'(': 1, ')': -1}.get(code[i], 0)
            if code[i] == ',' and depth == 1:
                arguments.append('')
            elif depth:
                arguments[-1] += code[i]
            i += 1
        found.append((m, [a.strip() for a in arguments]))
    return found


def check_emmc(path, code, errors):
    """The command words of the hosts, their tables, and the commands that the eMMC device code sends."""
    def error(at, text):
        errors.append('%s:%d: %s' % (path, line_of(code, at), text))

    for m in re.finditer(r'#[ \t]*define[ \t]+HC_CMD(\d+)\w*[ \t]+([^\n]*)', code):
        n, value = int(m.group(1)), m.group(2)
        if n not in EMMC_COMMANDS:
            error(m.start(), 'BL1 has no use for CMD%d' % n)
        first = re.search(NUMBER, value)
        if not first or int(first.group(1), 0) & 0x3F != n:
            error(m.start(), 'the value does not begin with the index %d' % n)
    in_table, entries = set(), []
    for m in re.finditer(r'\[\s*KW_MMC_(CMD\w+)\s*\]\s*=\s*([^,}]*)', code):
        in_table |= {m.start(1), m.start(2)}
        entries.append(m.group(1))
        if m.group(2).strip() != 'HC_' + m.group(1):
            error(m.start(), 'the word of %s has to be HC_%s' % (m.group(1), m.group(1)))
    if re.search(r'\bstruct\s+kw_mmc_ops\s+\w+_api\s*=', code) and sorted(entries) != sorted(MMC_INDICES):
        error(0, 'its table has not one word for each of ' + ' '.join(MMC_INDICES))
    for m in re.finditer(r'\b(?:HC_|KW_MMC_)(CMD(\d+))', code):
        line = code[code.rfind('\n', 0, m.start()) + 1:m.start()]
        if int(m.group(2)) in (23, 24, 25) and path not in (MMC_CORE, MMC_HEADER) and m.start(1) not in in_table and \
                not (m.start() in in_table or re.match(r'\s*#\s*define\s+$', line)):
            error(m.start(), 'write command outside ' + MMC_CORE)
    names = 'kw_mmc_host_cmd' + ('|%s_cmd' % path[12:-2] if path.startswith('drivers/mmc/') else '')
    start, end = body_of(code, 'kw_mmc_write') if path == MMC_CORE else (0, 0)
    for m, a in calls(code, names):
        if path != MMC_CORE:
            error(m.start(), 'eMMC command outside ' + MMC_CORE)
        elif len(a) < 2 or not (a[1][7:] in MMC_INDICES and a[1][:7] == 'KW_MMC_' or a[1] == 'cmd' and start <= m.start() < end):
            error(m.start(), 'the command is no name KW_MMC_CMD*')
    for m in re.finditer(r'\bcmd\s*[-+*/%&|^]?=(?!=)\s*([^,;]*)|\bcmd\s*(?:\+\+|--)|(?:\+\+|--|&)\s*cmd\b', code[start:end]):
        if not re.fullmatch(r'cmd\s*=\s*KW_MMC_(?:%s)' % '|'.join(MMC_INDICES), m.group(0).strip()):
            error(start + m.start(), 'the command is no name KW_MMC_CMD*')


def class_functions(root):
    """{name of the structure: names of its function pointers} of the classes of drivers."""
    out = {}
    for path in sorted(Path(root, 'include', 'kw', 'drivers').glob('*.h')):
        code = strip_comments(path.read_text('utf-8'))
        for m in re.finditer(r'\bstruct\s+(kw_\w+_ops)\s*\{([^}]*)\}', code):
            out[m.group(1)] = re.findall(r'\(\s*\*\s*(\w+)\s*\)\s*\(', m.group(2))
    return out


def check_tables(path, code, classes, errors):
    if not path.startswith('drivers/'):
        return
    driver = os.path.splitext(os.path.basename(path))[0]
    for m in re.finditer(r'\bstruct\s+(kw_\w+_ops)\s+(\w+)\s*=\s*\{', code):
        def error(text):
            errors.append('%s:%d: %s' % (path, line_of(code, m.start()), text))
        end = re.compile(r'\}\s*;').search(code, m.end())
        table = code[m.end():end.start() if end else len(code)]
        given = dict(re.findall(r'\.\s*(\w+)\s*=\s*([^,{}]*[^,{}\s])', table))
        if m.group(2) != driver + '_api':
            error('the table %s has to be called %s_api' % (m.group(2), driver))
        for name in classes.get(m.group(1), ()):
            if name not in given:
                error('the table has no function .%s' % name)
            elif given[name] != '%s_%s' % (driver, name):
                error('the function .%s has to be called %s_%s, not %s' % (name, driver, name, given[name]))


def check_nor(path, code, errors):
    """The SPI bus is driven by the NOR driver alone, and each transfer begins with an opcode that is a number of the lists."""
    if path != SPI_NOR:
        names = 'kw_spi_(?:cs|xfer)' + ('|%s_(?:cs|xfer)' % path[12:-2] if path.startswith('drivers/spi/') else '')
        for m, _ in calls(code, names):
            errors.append('%s:%d: SPI transfer outside %s' % (path, line_of(code, m.start()), SPI_NOR))
        return
    start, end = body_of(code, 'op')
    transfers = {m.start(): a for m, a in calls(code, 'kw_spi_xfer')}
    opcodes = [(m, a) for m, a in calls(code, 'op')]
    for m, a in calls(code, 'kw_spi_cs'):
        if len(a) == 2 and re.fullmatch('0u?', a[1]):
            continue
        follows = re.compile(r'[^;]*;\s*(?:\w+\s*=\s*)?(?=kw_spi_xfer\b)').match(code, m.start())
        first = transfers.get(follows.end()) if follows else None
        if not first or len(a) != 2 or not re.fullmatch('1u?', a[1]) or first[0] != a[0]:
            errors.append('%s:%d: a kw_spi_cs(bus, 1) is not followed by the opcode' % (path, line_of(code, m.start())))
        elif not (start <= m.start() < end and first[1:] == ['code']):          # op() itself: its callers are looked at
            # op() 자체는 제외하고 호출자를 검사한다.
            opcodes.append((m, first))
    for m, a in opcodes:
        n = re.fullmatch(NUMBER, a[1]) if len(a) == 2 else None
        if not n or int(n.group(1), 0) not in NOR_READ | NOR_WRITE:
            errors.append('%s:%d: NOR opcode %s is not one BL1 needs' % (path, line_of(code, m.start()), ', '.join(a[1:])))
        elif not re.fullmatch(r'(?:\w+->)?bus', a[0]):
            errors.append('%s:%d: %s is not the bus of the device' % (path, line_of(code, m.start()), a[0]))


def check_writers(path, code, errors):
    for name, (where, caller) in WRITERS.items():
        start, end = body_of(code, caller) if path == where else (0, 0)
        for m in re.finditer(r'\b%s\b' % name, code):
            if not start <= m.start() < end and not re.search(r'\bint\s+$', code[:m.start()]):     # declaration, definition
                # 선언과 정의
                errors.append('%s:%d: %s() outside of %s() in %s' % (path, line_of(code, m.start()), name, caller, where))
    if path == SPI_NOR:
        start, end = body_of(code, 'spi_nor_program')
        for m, a in calls(code, 'op|kw_spi_xfer'):
            n = re.fullmatch(NUMBER, a[1]) if len(a) == 2 else None
            if n and int(n.group(1), 0) in NOR_WRITE and not start <= m.start() < end:
                errors.append('%s:%d: write opcode outside of spi_nor_program()' % (path, line_of(code, m.start())))


def sources(root):
    """(path from the root, whether names are forbidden in it) of every file that is checked."""
    for top in COMMON + tuple(LEVEL_FILES) + ('cmake',):
        for folder, folders, entries in os.walk(os.path.join(root, top)):
            folders.sort()
            for entry in sorted(entries):
                if entry.endswith(('.c', '.h', '.S', '.in', '.inc', '.cmake')) and (top not in LEVEL_FILES or not entry.endswith('.cmake')):
                    yield os.path.relpath(os.path.join(folder, entry), root).replace(os.sep, '/'), top not in LEVEL_FILES
    if os.path.exists(os.path.join(root, 'CMakeLists.txt')):
        yield 'CMakeLists.txt', True


def check(root):
    errors, files = [], 0
    names = sorted(d for kind in LEVEL_FILES for d in os.listdir(os.path.join(root, kind))
                   if os.path.isdir(os.path.join(root, kind, d)))
    longest_first = sorted(names, key=len, reverse=True)
    pattern = re.compile(r'(?<![a-z0-9])(?:%s)(?![a-z0-9])' % '|'.join(map(re.escape, longest_first)), re.I)
    facts, classes = device_facts(root), class_functions(root)
    for path, common in sources(root):
        with open(os.path.join(root, path), encoding='utf-8') as f:
            text = f.read()
        files += 1
        if common:
            for m in pattern.finditer(text) if names else ():
                errors.append('%s:%d: name "%s" of a chip or board, a directory of soc/ or boards/' % (path, line_of(text, m.start()), m.group(0)))
        if path.endswith(('.cmake', '.txt')):
            continue
        code = strip_comments(text)
        check_includes(path, code, errors)
        check_guard(path, code, errors)
        if common:
            check_devices(path, code, facts, errors)
        if not path.endswith('.in'):
            check_identity(path, code, errors)
        if path.endswith(('.c', '.h')):
            check_layers(path, code, errors)
            check_tables(path, code, classes, errors)
            if path == 'include/kw/typed.h':
                code = without_forwarders(code)
            check_emmc(path, code, errors)
            check_nor(path, code, errors)
            check_writers(path, code, errors)
    check_bases(root, errors)
    if not files or not names:
        errors.append('no sources found under %s' % root)
    return files, errors


def main():
    p = argparse.ArgumentParser(description='Checks rules of the sources of BL1.')
    p.add_argument('--root', default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    files, errors = check(p.parse_args().root)
    for e in errors:
        print('check_names.py: ' + e, file=sys.stderr)
    print('%d source files, %s' % (files, 'FAILED' if errors else 'names, includes and storage commands right'))
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
