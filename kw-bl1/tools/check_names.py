#!/usr/bin/env python3
"""Checks rules of the sources of BL1 that a compiler does not know.

  check_names.py [--root DIR]        DIR = the project folder, default: the one this script lies in

names      no file under src/ contains the name of a chip or board (the directories of chips/ and boards/).
identity   nothing compares a chip or board id outside hdr_check() in src/bl1_image.c: code asks what a chip can do,
           never which one it is.
includes   chip.h, board.h and hooks.h are included as <...>: a quoted include starts in the folder of the including
           file, so an inherited source would silently get the numbers of the base. Only a derived chip.h, board.h or
           hooks.h names that of its base, as "../<base>/chip.h".
guards     every chip.h, board.h and hooks.h has an include guard of its own name.
storage    the commands that write (CMD23, 24, 25; NOR 0x06, 0x02) are used in src/emmc_card.c and src/nor.c only;
           no other eMMC command is defined than those BL1 needs, and no NOR opcode is sent that it does not need, so
           nothing can erase.
"""
import argparse
import os
import re
import sys

EMMC_COMMANDS = {0, 1, 2, 3, 6, 7, 13, 17, 23, 24, 25}
NOR_READ, NOR_WRITE = {0x03, 0x05, 0x66, 0x99, 0xAB}, {0x02, 0x06}
IDENTITY = re.compile(r'\b(KW_CHIP_ID|KW_BOARD_ID|bl1_chip|board_id)\b|\bids\s*\[|(?:\.|->)\s*(?:chip|board)\b')
COMPARE = re.compile(r'[=!]=|[<>]|\b(?:if|switch|case|while)\b')
HEADERS = ('chip.h', 'board.h', 'hooks.h')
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
    start, end = body_of(code, 'hdr_check') if path == 'src/bl1_image.c' else (0, 0)
    # A statement or a whole preprocessor line; shifts and arrows are no comparisons.
    for m in re.finditer(r'^[ \t]*#(?:[^\n]*\\\n)*[^\n]*|[^;{}#]+', code, re.M):
        s = m.group(0)
        if start <= m.start() < end or not IDENTITY.search(s):
            continue
        if COMPARE.search(re.sub(r'->|<<|>>|#\s*include[^\n]*', ' ', s)) or re.match(r'\s*#\s*(?:el)?if\b', s):
            at = m.start() + len(s) - len(s.lstrip())
            errors.append('%s:%d: compares a chip or board id' % (path, line_of(code, at)))


def check_includes(path, code, errors):
    folder, name = os.path.split(path)
    for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]*"([^"\n]+)"', code, re.M):
        base = os.path.basename(m.group(1))
        derived = name == base and re.fullmatch(r'\.\./[a-z0-9_]+/' + re.escape(base), m.group(1)) and \
            folder.split('/')[0] in ('chips', 'boards')
        if base in HEADERS and not derived:
            errors.append('%s:%d: #include "%s": write <%s>' % (path, line_of(code, m.start()), m.group(1), base))


def check_guard(path, code, errors):
    parts = path.split('/')
    if parts[-1] not in HEADERS or parts[0] not in ('chips', 'boards') or len(parts) != 3:
        return
    guard = 'KW_%s_%s_H' % (parts[-1][:-2].upper(), parts[1].upper())
    if not re.match(r'\s*#ifndef %s\s*\n#define %s\s' % (guard, guard), code):
        errors.append('%s: the include guard has to be %s' % (path, guard))


def check_emmc(path, code, errors):
    for m in re.finditer(r'#[ \t]*define[ \t]+HC_CMD(\d+)\w*[ \t]+([^\n]*)', code):
        n, value = int(m.group(1)), m.group(2)
        where = '%s:%d: ' % (path, line_of(code, m.start()))
        if n not in EMMC_COMMANDS:
            errors.append(where + 'BL1 has no use for CMD%d' % n)
        first = re.search(NUMBER, value)
        if not first or int(first.group(1), 0) & 0x3F != n:
            errors.append(where + 'the value does not begin with the index %d' % n)
    for m in re.finditer(r'\bHC_CMD(\d+)', code):
        line = code[code.rfind('\n', 0, m.start()) + 1:m.start()]
        if int(m.group(1)) in (23, 24, 25) and path != 'src/emmc_card.c' and not re.match(r'\s*#\s*define\s+$', line):
            errors.append('%s:%d: write command outside src/emmc_card.c' % (path, line_of(code, m.start())))
    if path != 'src/emmc_card.c':
        for m in re.finditer(r'(?<!int )(?<!int  )\bhost_cmd\s*\(', code):
            errors.append('%s:%d: eMMC command outside src/emmc_card.c' % (path, line_of(code, m.start())))


def check_nor(path, code, errors):
    calls = [m for m in re.finditer(r'\bspi_(?:cs|xfer)\s*\(([^()]*(?:\([^()]*\))?[^()]*)\)', code)
             if not re.search(r'\b(?:void|uint32_t)\s+$', code[:m.start()])]     # a declaration or the definition
    if path != 'src/nor.c':
        for m in calls:
            errors.append('%s:%d: SPI transfer outside src/nor.c' % (path, line_of(code, m.start())))
        return
    start, end = body_of(code, 'op')
    first = [m for m in re.finditer(r'\bspi_cs\s*\(\s*1u?\s*\)\s*;\s*(?:\w+\s*=\s*)?spi_xfer\s*\(([^()]*)\)', code)
             if not (start <= m.start() < end and m.group(1).strip() == 'code')]
    selects = len(re.findall(r'\bspi_cs\s*\((?!\s*0u?\s*\))', code))
    if selects != len(first) + (1 if end else 0):
        errors.append('%s: a spi_cs(1) is not followed by the opcode' % path)
    first += [m for m in re.finditer(r'\bop\s*\(([^()]*)\)', code) if not start <= m.start() < end]
    for m in first:
        n = re.fullmatch(r'\s*' + NUMBER + r'\s*', m.group(1))
        if not n or int(n.group(1), 0) not in NOR_READ | NOR_WRITE:
            errors.append('%s:%d: NOR opcode %s is not one BL1 needs' % (path, line_of(code, m.start()), m.group(1).strip()))


def check(root):
    errors, files = [], 0
    names = sorted(d for kind in ('chips', 'boards') for d in os.listdir(os.path.join(root, kind))
                   if os.path.isdir(os.path.join(root, kind, d)))
    pattern = re.compile('|'.join(re.escape(n) for n in names), re.I)
    for top in ('src', 'chips', 'boards'):
        for folder, _, entries in sorted(os.walk(os.path.join(root, top))):
            for entry in sorted(entries):
                if not entry.endswith(('.c', '.h', '.S', '.ld')):
                    continue
                files += 1
                full = os.path.join(folder, entry)
                path = os.path.relpath(full, root).replace(os.sep, '/')
                with open(full, encoding='utf-8') as f:
                    text = f.read()
                code = strip_comments(text)
                if top == 'src':
                    for m in pattern.finditer(text):
                        errors.append('%s:%d: name "%s" of a chip or board' % (path, line_of(text, m.start()), m.group(0)))
                check_includes(path, code, errors)
                check_guard(path, code, errors)
                if entry.endswith(('.c', '.h', '.S')):
                    check_identity(path, code, errors)
                if entry.endswith(('.c', '.h')):
                    check_emmc(path, code, errors)
                    check_nor(path, code, errors)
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
